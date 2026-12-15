/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "ScriptMgr.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "zulaman.h"
#include <array>
#include <algorithm>
#include <vector>

namespace ZulAman::HexlordMalacrass
{
constexpr uint32 SPELL_BOLTS = 43383, SPELL_DRAIN = 44131, SPELL_SIPHON = 43501;
constexpr std::array<uint32, 4> ServantEntries = { 24240, 24242, 24244, 24246 };
enum Events : uint32 { EVENT_BOLTS = 1, EVENT_DRAIN, EVENT_SIPHON, EVENT_COPY_END, EVENT_COPY_0 = 20 };
constexpr uint32 COPY_GROUP = 2;
// Azimov : textes (creature_text 24239)
enum Texts : uint8 { SAY_AGGRO = 0, SAY_BERSERK = 1, SAY_SLAY = 2, SAY_CHARM = 3, SAY_DRAIN_POWER = 4, SAY_SPIRIT_BOLTS = 5, SAY_PET_DIES = 6, SAY_DEATH = 7 };
enum class Target : uint8 { Victim, Random, Self, Friendly, Ground };
struct Ability { uint32 spell; Target target; uint32 repeat; };
using Abilities = std::array<Ability, 4>;

// Cataclysm journal roster, NOT the old TBC class table (and no Pandaria monk).
Abilities CopiedAbilities(uint8 classId)
{
    switch (classId)
    {
        case CLASS_WARRIOR: return {{{43441,Target::Victim,7000},{43443,Target::Self,12000},{97521,Target::Random,13000},{0,Target::Self,0}}};
        case CLASS_PALADIN: return {{{43429,Target::Self,15000},{43451,Target::Friendly,10000},{43430,Target::Self,15000},{0,Target::Self,0}}};
        case CLASS_HUNTER: return {{{43444,Target::Self,12000},{43447,Target::Self,12000},{43449,Target::Self,15000},{0,Target::Self,0}}};
        case CLASS_ROGUE: return {{{43461,Target::Victim,6000},{43547,Target::Self,20000},{97644,Target::Ground,14000},{0,Target::Self,0}}};
        case CLASS_PRIEST: return {{{43431,Target::Self,12000},{43432,Target::Self,15000},{97642,Target::Random,12000},{97640,Target::Self,18000}}};
        case CLASS_DEATH_KNIGHT: return {{{61600,Target::Victim,8000},{61603,Target::Ground,16000},{97628,Target::Self,15000},{0,Target::Self,0}}};
        case CLASS_SHAMAN: return {{{43435,Target::Random,7000},{43548,Target::Self,12000},{43436,Target::Self,15000},{0,Target::Self,0}}};
        case CLASS_MAGE: return {{{43426,Target::Self,12000},{43428,Target::Random,6000},{43427,Target::Random,5000},{0,Target::Self,0}}};
        case CLASS_WARLOCK: return {{{43439,Target::Random,18000},{43440,Target::Ground,13000},{43522,Target::Random,12000},{0,Target::Self,0}}};
        case CLASS_DRUID: return {{{43421,Target::Self,12000},{43545,Target::Random,9000},{97637,Target::Self,15000},{0,Target::Self,0}}};
        default: return {};
    }
}

std::vector<Creature*> FindServants(Creature* boss)
{
    std::vector<Creature*> found;
    for (uint32 entry : ServantEntries)
    {
        std::list<Creature*> candidates;
        boss->GetCreatureListWithEntryInGrid(candidates, entry, 60.0f);
        for (Creature* candidate : candidates)
            if (CreatureData const* spawn = candidate->GetCreatureData())
                if (spawn->id == 24240 || spawn->id == 24246)
                    found.push_back(candidate);
    }
    std::sort(found.begin(), found.end(), [](Creature* left, Creature* right) { return left->GetSpawnId() < right->GetSpawnId(); });
    found.erase(std::unique(found.begin(), found.end()), found.end());
    return found;
}

Unit* InjuredFriendly(Creature* actor)
{
    Creature* boss = actor;
    if (actor->GetEntry() != BOSS_HEXLORD_MALACRASS)
        if (InstanceScript* script = actor->GetInstanceScript())
            boss = script->GetCreature(DATA_HEXLORD_MALACRASS);
    Unit* chosen = actor->IsAlive() ? actor : nullptr;
    if (!boss)
        return chosen;
    auto consider = [&](Unit* candidate)
    {
        if (candidate && candidate->IsAlive() && actor->IsWithinDistInMap(candidate, 50.0f)
            && (!chosen || candidate->GetHealthPct() < chosen->GetHealthPct()))
            chosen = candidate;
    };
    consider(boss);
    for (Creature* servant : FindServants(boss))
        consider(servant);
    return chosen;
}

struct boss_hexlord_malacrass : public BossAI
{
    boss_hexlord_malacrass(Creature* creature) : BossAI(creature, DATA_HEXLORD_MALACRASS) { }

    void Reset() override
    {
        _Reset();
        me->RemoveAllGameObjects();
        _copiedClass = 0;
        _copyTarget.Clear();
        _servantsReady = false;
        _setupTimer = 1000;
        uint32 first = urand(0, 3);
        uint32 second = urand(0, 2);
        if (second >= first)
            ++second;
        _roles = { ServantEntries[first], ServantEntries[second] };
        instance->instance->DoOnPlayers([&](Player* player) { player->RemoveAurasDueToSpell(SPELL_SIPHON, me->GetGUID()); });
    }

    bool EnsureServants()
    {
        if (_servantsReady)
            return true;
        std::vector<Creature*> actors = FindServants(me);
        // Reuse the two real DB actors; never add two summons on top of two static adds.
        if (actors.size() != 2)
            return false;
        for (uint32 i = 0; i < 2; ++i)
        {
            Creature* actor = actors[i];
            if (!actor->IsAlive())
                actor->Respawn();
            if (actor->IsEngaged())
                actor->AI()->EnterEvadeMode();
            if (actor->GetEntry() != _roles[i])
                actor->UpdateEntry(_roles[i], actor->GetCreatureData());
            // All four templates deliberately bind the SAME generic servant AI.
            if (actor->IsAIEnabled())
                actor->AI()->Reset();
        }
        _servantsReady = true;
        return true;
    }

    void JustEngagedWith(Unit* who) override
    {
        // Azimov : sans exactement 2 serviteurs placés en base, le combat se lance quand même
        // (avant : Malacrass se réinitialisait à chaque engagement et devenait intuable).
        if (!EnsureServants())
            TC_LOG_ERROR("scripts", "ZUL_AMAN_RC1: Malacrass sans ses 2 serviteurs (24240/24246) a moins de 60 m ; combat lance sans eux.");
        BossAI::JustEngagedWith(who);
        if (instance->GetBossState(DATA_HEXLORD_MALACRASS) != IN_PROGRESS)
            return;
        for (Creature* servant : FindServants(me))
            if (servant->IsAlive())
                DoZoneInCombat(servant);
        Talk(SAY_AGGRO);
        events.ScheduleEvent(EVENT_BOLTS, 20s);
    }

    void SpellHitTarget(WorldObject* hit, SpellInfo const* spell) override
    {
        Player* target = hit ? hit->ToPlayer() : nullptr;
        if (spell->Id != SPELL_SIPHON || !target)
            return;
        events.CancelEventGroup(COPY_GROUP);
        _copiedClass = target->getClass();
        _copyTarget = target->GetGUID();
        Abilities set = CopiedAbilities(_copiedClass);
        for (uint32 i = 0; i < set.size(); ++i)
            if (set[i].spell)
                events.ScheduleEvent(EVENT_COPY_0 + i, Milliseconds(3000 + 1500 * i), COPY_GROUP);
        events.ScheduleEvent(EVENT_COPY_END, 30s, COPY_GROUP);
    }

    bool Busy() const
    {
        if (Spell* channel = me->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
            if (channel->GetSpellInfo()->Id == SPELL_SIPHON)
                return me->IsNonMeleeSpellCast(false, true, true);
        return me->HasUnitState(UNIT_STATE_CASTING);
    }

    void UseCopy(uint32 index)
    {
        Abilities set = CopiedAbilities(_copiedClass);
        if (index >= set.size() || !set[index].spell)
            return;
        Ability const& ability = set[index];
        Unit* target = nullptr;
        switch (ability.target)
        {
            case Target::Self: target = me; break;
            case Target::Victim: target = me->GetVictim(); break;
            case Target::Friendly: target = InjuredFriendly(me); break;
            case Target::Random:
            case Target::Ground: target = SelectTarget(SELECT_TARGET_RANDOM, 0, 60.0f, true); break;
        }
        if (target)
        {
            // Keep the explicit unit even for ground effects: Smoke Bomb and Heroic
            // Leap use DEST_TARGET/DEST_DEST. Position-only casts lose that target.
            me->CastSpell(target, ability.spell, CastSpellExtraArgs(TRIGGERED_IGNORE_CAST_IN_PROGRESS));
        }
        events.Repeat(Milliseconds(ability.repeat));
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->GetTypeId() == TYPEID_PLAYER)
            Talk(SAY_SLAY);
    }

    void JustDied(Unit* /*killer*/) override
    {
        _JustDied();
        Talk(SAY_DEATH);
        me->RemoveAllGameObjects();
        instance->instance->DoOnPlayers([&](Player* player) { player->RemoveAurasDueToSpell(SPELL_SIPHON, me->GetGUID()); });
        for (Creature* servant : FindServants(me))
            servant->DespawnOrUnsummon();
    }

    void UpdateAI(uint32 diff) override
    {
        if (!me->IsEngaged())
        {
            if (diff < _setupTimer) _setupTimer -= diff;
            else
            {
                _setupTimer = 1000;
                if (instance->GetBossState(DATA_HEXLORD_MALACRASS) != DONE)
                    EnsureServants();
            }
        }
        if (!UpdateVictim())
            return;
        if (_copiedClass)
        {
            Unit* target = ObjectAccessor::GetUnit(*me, _copyTarget);
            if (!target || !target->IsAlive() || !target->HasAura(SPELL_SIPHON, me->GetGUID()))
            {
                events.CancelEventGroup(COPY_GROUP);
                _copiedClass = 0;
            }
        }
        events.Update(diff);
        if (Busy())
            return;
        while (uint32 id = events.ExecuteEvent())
        {
            if (id >= EVENT_COPY_0 && id < EVENT_COPY_0 + 4)
                UseCopy(id - EVENT_COPY_0);
            else switch (id)
            {
                case EVENT_BOLTS:
                    events.CancelEventGroup(COPY_GROUP);
                    _copiedClass = 0;
                    Talk(SAY_SPIRIT_BOLTS);
                    DoCastSelf(SPELL_BOLTS);
                    events.ScheduleEvent(EVENT_DRAIN, 6s);
                    events.ScheduleEvent(EVENT_SIPHON, 7s);
                    events.Repeat(45s);
                    break;
                case EVENT_DRAIN: Talk(SAY_DRAIN_POWER); DoCastAOE(SPELL_DRAIN); break;
                case EVENT_SIPHON:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 100.0f, true))
                    {
                        Talk(SAY_CHARM);
                        DoCast(target, SPELL_SIPHON);
                    }
                    //43501 has ALLOW_ACTIONS_DURING_CHANNEL. Never clear engine cast state.
                    break;
                case EVENT_COPY_END:
                    events.CancelEventGroup(COPY_GROUP);
                    _copiedClass = 0;
                    break;
                default: break;
            }
            if (Busy())
                break;
        }
        if (!Busy())
            DoMeleeAttackIfReady();
    }
private:
    uint8 _copiedClass = 0;
    ObjectGuid _copyTarget;
    std::array<uint32, 2> _roles = { 24240, 24246 };
    bool _servantsReady = false;
    uint32 _setupTimer = 1000;
};

struct npc_zulaman_rc1_malacrass_servant : public ScriptedAI
{
    npc_zulaman_rc1_malacrass_servant(Creature* creature) : ScriptedAI(creature) { }
    void Reset() override { _events.Reset(); }
    void JustDied(Unit* /*killer*/) override
    {
        // Azimov : réplique de Malacrass à la mort d'un serviteur
        if (InstanceScript* script = me->GetInstanceScript())
            if (Creature* boss = script->GetCreature(DATA_HEXLORD_MALACRASS))
                if (boss->IsAlive() && boss->IsAIEnabled())
                    boss->AI()->Talk(SAY_PET_DIES);
    }
    void JustAppeared() override
    {
        if (InstanceScript* script = me->GetInstanceScript())
            if (script->GetBossState(DATA_HEXLORD_MALACRASS) == DONE)
                me->DespawnOrUnsummon();
    }
    void JustEngagedWith(Unit* who) override
    {
        InstanceScript* script = me->GetInstanceScript();
        if (!script || !script->CheckRequiredBosses(DATA_HEXLORD_MALACRASS))
        {
            EnterEvadeMode(EVADE_REASON_SEQUENCE_BREAK);
            return;
        }
        if (Creature* boss = script->GetCreature(DATA_HEXLORD_MALACRASS))
            if (boss->IsAIEnabled() && !boss->IsEngaged())
                boss->AI()->AttackStart(who);
        _events.ScheduleEvent(1, 2s);
        if (me->GetEntry() == 24240)
            _events.ScheduleEvent(2, 6s);
    }
    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim()) return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING)) return;
        while (uint32 event = _events.ExecuteEvent())
        {
            switch (me->GetEntry())
            {
                case 24240:
                    if (Unit* ally = InjuredFriendly(me))
                    {
                        if (event == 1 && !ally->IsFullHealth()) DoCast(ally, 43575);
                        else if (event == 2) DoCast(ally, 43577);
                    }
                    _events.Repeat(event == 1 ? 4s : 10s);
                    break;
                case 24242:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 60.0f, true)) DoCast(target, 43579);
                    _events.Repeat(8s);
                    break;
                case 24244: DoCastVictim(43584); _events.Repeat(2500ms); break;
                case 24246: DoCastAOE(43590); _events.Repeat(12s); break;
                default: break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING)) break;
        }
        DoMeleeAttackIfReady();
    }
private:
    EventMap _events;
};

struct npc_zulaman_rc1_bloodworm : public ScriptedAI
{
    npc_zulaman_rc1_bloodworm(Creature* creature) : ScriptedAI(creature) { }
    void JustAppeared() override
    {
        me->SetReactState(REACT_PASSIVE);
        if (InstanceScript* script = me->GetInstanceScript())
            if (Creature* boss = script->GetCreature(DATA_HEXLORD_MALACRASS))
            {
                me->SetFaction(boss->GetFaction());
                me->GetMotionMaster()->MoveFollow(boss, 0.0f, 0.0f);
            }
    }
    void UpdateAI(uint32 diff) override
    {
        if (_used) return;
        if (diff < _timer) { _timer -= diff; return; }
        _timer = 250;
        InstanceScript* script = me->GetInstanceScript();
        Creature* boss = script ? script->GetCreature(DATA_HEXLORD_MALACRASS) : nullptr;
        if (!boss || script->GetBossState(DATA_HEXLORD_MALACRASS) != IN_PROGRESS)
        {
            me->DespawnOrUnsummon();
            return;
        }
        if (me->IsWithinDistInMap(boss, 2.0f))
        {
            _used = true;
            DoCastSelf(97630, true);
            me->DespawnOrUnsummon(500ms);
        }
    }
private:
    uint32 _timer = 250;
    bool _used = false;
};

struct npc_zulaman_rc1_fire_nova_totem : public ScriptedAI
{
    npc_zulaman_rc1_fire_nova_totem(Creature* creature) : ScriptedAI(creature) { }
    void JustAppeared() override { me->SetReactState(REACT_PASSIVE); }
    void UpdateAI(uint32 diff) override
    {
        if (_exploded) return;
        if (diff < _timer) { _timer -= diff; return; }
        _exploded = true;
        DoCastAOE(43464, true);
        me->DespawnOrUnsummon(500ms);
    }
private:
    uint32 _timer = 5000;
    bool _exploded = false;
};

struct npc_zulaman_rc1_amani_snake : public ScriptedAI
{
    npc_zulaman_rc1_amani_snake(Creature* creature) : ScriptedAI(creature) { }
    void JustAppeared() override
    {
        DoCastSelf(43580, true);
        DoZoneInCombat();
    }
    void UpdateAI(uint32) override
    {
        if (UpdateVictim()) DoMeleeAttackIfReady();
    }
};

class spell_zulaman_rc1_bloodworms : public SpellScript
{
    void Filter(std::list<WorldObject*>& targets)
    {
        targets.remove_if([](WorldObject* object) { Player* player = object->ToPlayer(); return !player || !player->IsAlive() || player->IsGameMaster(); });
        if (targets.empty()) return;
        uint32 chosen = urand(0, uint32(targets.size() - 1));
        auto position = targets.begin();
        std::advance(position, chosen);
        WorldObject* target = *position;
        targets.clear();
        targets.push_back(target);
    }
    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_zulaman_rc1_bloodworms::Filter, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
    }
};

class spell_zulaman_rc1_bloodworm_heal : public SpellScript
{
    void Filter(std::list<WorldObject*>& targets)
    {
        targets.remove_if([](WorldObject* object) { return object->GetEntry() != BOSS_HEXLORD_MALACRASS || !object->IsCreature(); });
    }
    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_zulaman_rc1_bloodworm_heal::Filter, EFFECT_0, TARGET_UNIT_SRC_AREA_ENTRY);
    }
};

class spell_zulaman_rc1_leap_of_faith : public SpellScript
{
    bool Validate(SpellInfo const*) override { return ValidateSpellInfo({97817}); }
    void Filter(std::list<WorldObject*>& targets)
    {
        targets.remove_if([&](WorldObject* object)
        {
            Creature* creature = object->ToCreature();
            return !creature || !creature->IsAlive() || creature == GetCaster()
                || std::find(ServantEntries.begin(), ServantEntries.end(), creature->GetEntry()) == ServantEntries.end();
        });
        if (targets.size() > 1)
        {
            auto chosen = targets.begin();
            std::advance(chosen, urand(0, uint32(targets.size() - 1)));
            WorldObject* target = *chosen;
            targets.clear();
            targets.push_back(target);
        }
    }
    void Hit(SpellEffIndex effect)
    {
        PreventHitDefaultEffect(effect);
        if (Unit* target = GetHitUnit())
            target->CastSpell(GetCaster(), 97817, true);
    }
    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_zulaman_rc1_leap_of_faith::Filter, EFFECT_0, TARGET_UNIT_SRC_AREA_ALLY);
        OnEffectHitTarget.Register(&spell_zulaman_rc1_leap_of_faith::Hit, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// Isolated replacement for43421 only: the PIN generic handler uses HasAllFlags
// (Expired|ByEnemySpell), so an ordinary expiry does not bloom. Other users unchanged.
class spell_zulaman_rc1_lifebloom : public AuraScript
{
    bool Validate(SpellInfo const*) override { return ValidateSpellInfo({43422}); }
    void Removed(AuraEffect const*, AuraEffectHandleModes)
    {
        if (GetTarget()->IsAlive() && GetTargetApplication()->GetRemoveMode().HasFlag(AuraRemoveFlags::Expired | AuraRemoveFlags::ByEnemySpell))
            GetTarget()->CastSpell(GetTarget(), 43422, true);
    }
    void Register() override
    {
        AfterEffectRemove.Register(&spell_zulaman_rc1_lifebloom::Removed, EFFECT_0, SPELL_AURA_PERIODIC_HEAL, AURA_EFFECT_HANDLE_REAL);
    }
};

class spell_zulaman_rc1_unstable_affliction : public AuraScript
{
    bool Validate(SpellInfo const*) override { return ValidateSpellInfo({43523}); }
    void Dispel(DispelInfo* info)
    {
        if (Unit* caster = GetCaster())
            if (WorldObject* object = info->GetDispeller())
                if (Unit* dispeller = object->ToUnit())
                    caster->CastSpell(dispeller, 43523, true);
    }
    void Register() override
    {
        AfterDispel.Register(&spell_zulaman_rc1_unstable_affliction::Dispel);
    }
};
}

void AddSC_boss_hex_lord_malacrass()
{
    using namespace ZulAman;
    using namespace ZulAman::HexlordMalacrass;
    RegisterZulAamanCreatureAI(boss_hexlord_malacrass);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_malacrass_servant);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_bloodworm);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_fire_nova_totem);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_amani_snake);
    RegisterSpellScript(spell_zulaman_rc1_bloodworms);
    RegisterSpellScript(spell_zulaman_rc1_bloodworm_heal);
    RegisterSpellScript(spell_zulaman_rc1_leap_of_faith);
    RegisterSpellScript(spell_zulaman_rc1_unstable_affliction);
    RegisterSpellScript(spell_zulaman_rc1_lifebloom);
}
