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
#include "Player.h"
#include "InstanceScript.h"
#include "ObjectAccessor.h"
#include "ScriptedCreature.h"
#include "SpellInfo.h"
#include "TemporarySummon.h"
#include "ThreatManager.h"
#include "zulaman.h"
#include "zulaman_rc1_logic.h"

namespace ZulAman::Halazzi
{
enum Spells : uint32
{
    SPELL_ENRAGE = 43139, SPELL_SPLIT = 43142, SPELL_HUMAN = 43573,
    SPELL_LYNX_FORM = 43271, SPELL_SUMMON_LYNX = 43143,
    SPELL_WATER_TOTEM = 97499, SPELL_STREAM = 97502,
    SPELL_LIGHTNING_TOTEM = 43302, SPELL_LIGHTNING = 43301,
    SPELL_EARTH_SHOCK = 43305, SPELL_FLAME_SHOCK = 43303,
    SPELL_FIXATE = 97486, SPELL_SHRED_ARMOR = 43243, SPELL_FLURRY = 43290
};
enum Events : uint32
{
    EVENT_ENRAGE = 1, EVENT_WATER, EVENT_LIGHTNING, EVENT_EARTH, EVENT_FLAME,
    EVENT_BEGIN_SPLIT, EVENT_BEGIN_MERGE, EVENT_FINISH_SPLIT,
    EVENT_FIXATE, EVENT_SHRED, EVENT_FLURRY, EVENT_CLEAR_FIXATE
};
constexpr uint32 GROUP_AVATAR = 1, GROUP_SPLIT = 2;
// Azimov : textes (creature_text 23577) et berserk
enum Texts : uint8 { SAY_AGGRO = 0, SAY_SPLIT = 1, SAY_MERGE = 2, SAY_BERSERK = 4, SAY_SLAY = 5, SAY_DEATH = 6, SAY_EVENT = 7 };
constexpr uint32 SPELL_BERSERK = 45078, EVENT_BERSERK = 40;
constexpr uint32 NPC_LYNX = 24143, NPC_LIGHTNING = 24224, NPC_WATER = 52755;
constexpr int32 ACTION_MERGE = 20;

struct boss_halazzi : public BossAI
{
    boss_halazzi(Creature* creature) : BossAI(creature, DATA_HALAZZI) { }

    void Reset() override
    {
        _split = _pendingSplit = _pendingMerge = _transition = _finalTotems = false;
        _splits = 0;
        _savedHealth = 0;
        _Reset();
        me->RemoveAurasDueToSpell(SPELL_SPLIT);
        me->RemoveAurasDueToSpell(SPELL_HUMAN);
        me->RemoveAurasDueToSpell(SPELL_LYNX_FORM);
        me->RemoveAurasDueToSpell(SPELL_ENRAGE);
    }

    void AvatarEvents()
    {
        events.ScheduleEvent(EVENT_ENRAGE, 5s, GROUP_AVATAR);
        events.ScheduleEvent(EVENT_WATER, 10s, GROUP_AVATAR);
    }

    void JustEngagedWith(Unit* who) override
    {
        BossAI::JustEngagedWith(who);
        if (instance->GetBossState(DATA_HALAZZI) == IN_PROGRESS)
        {
            Talk(SAY_AGGRO);
            AvatarEvents();
            events.ScheduleEvent(EVENT_BERSERK, 10min);
        }
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        if (_transition)
        {
            damage = 0;
            return;
        }
        if (_split)
        {
            if (_pendingMerge || RC1::ReachesThreshold(me->GetHealth(), me->GetMaxHealth(), damage, 20))
            {
                damage = RC1::ClampToThreshold(me->GetHealth(), me->GetMaxHealth(), damage, 20);
                DoAction(ACTION_MERGE);
            }
            return;
        }
        // Public Cataclysm client journal explicitly specifies 60/30, not TBC75/50/25.
        uint32 threshold = _splits == 0 ? 60 : 30;
        if (_splits < 2 && (_pendingSplit || RC1::ReachesThreshold(me->GetHealth(), me->GetMaxHealth(), damage, threshold)))
        {
            damage = RC1::ClampToThreshold(me->GetHealth(), me->GetMaxHealth(), damage, threshold);
            if (!_pendingSplit)
            {
                _pendingSplit = true;
                events.ScheduleEvent(EVENT_BEGIN_SPLIT, 1ms);
            }
        }
        else if (_splits == 2 && !_finalTotems && RC1::ReachesThreshold(me->GetHealth(), me->GetMaxHealth(), damage, 25))
        {
            _finalTotems = true;
            events.ScheduleEvent(EVENT_LIGHTNING, 1s, GROUP_AVATAR);
        }
    }

    void BeginSplit()
    {
        if (!_pendingSplit || _split)
            return;
        _pendingSplit = false;
        _split = _transition = true;
        ++_splits;
        _savedHealth = me->GetHealth();
        events.CancelEventGroup(GROUP_AVATAR);
        me->InterruptNonMeleeSpells(false);
        me->RemoveAurasDueToSpell(SPELL_ENRAGE);
        me->RemoveAurasDueToSpell(SPELL_LYNX_FORM);
        Talk(SAY_SPLIT);
        DoCastSelf(SPELL_SPLIT, true); // 2-second transformation, then43573 heals to full.
        events.ScheduleEvent(EVENT_FINISH_SPLIT, 2100ms, GROUP_SPLIT);
    }

    void FinishSplit()
    {
        if (!_split || !_transition)
            return;
        // The DBC's periodic transition must have delivered the real human aura.
        // Azimov : si la transformation DBC n'a pas posé l'aura humaine, on la pose au lieu de
        // réinitialiser tout le combat (sinon Halazzi repartait à zéro à chaque séparation).
        if (!me->HasAura(SPELL_HUMAN))
            DoCastSelf(SPELL_HUMAN, true);
        _transition = false;
        DoCastSelf(SPELL_SUMMON_LYNX, true);
        events.ScheduleEvent(EVENT_EARTH, 8s, GROUP_SPLIT);
        events.ScheduleEvent(EVENT_FLAME, 5s, GROUP_SPLIT);
        events.ScheduleEvent(EVENT_LIGHTNING, 3s, GROUP_SPLIT);
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_MERGE && _split && !_transition && !_pendingMerge)
        {
            _pendingMerge = true;
            events.ScheduleEvent(EVENT_BEGIN_MERGE, 1ms);
        }
    }

    void Merge()
    {
        if (!_split || !_pendingMerge)
            return;
        _split = _pendingMerge = _transition = false;
        events.CancelEventGroup(GROUP_SPLIT);
        me->InterruptNonMeleeSpells(false);
        summons.DespawnEntry(NPC_LYNX);
        me->RemoveAurasDueToSpell(SPELL_SPLIT);
        me->RemoveAurasDueToSpell(SPELL_HUMAN);
        // Removing43573 restores the native23577display. Do not cast43271:
        // its reference DBC points at missing trigger43537.
        me->SetHealth(std::max<uint32>(1, _savedHealth));
        Talk(SAY_MERGE);
        AvatarEvents();
    }

    void JustSummoned(Creature* summon) override
    {
        BossAI::JustSummoned(summon);
        if (summon->GetEntry() == NPC_LYNX)
            DoZoneInCombat(summon);
    }

    void SummonedCreatureDies(Creature* summon, Unit* /*killer*/) override
    {
        if (summon->GetEntry() == NPC_LYNX)
            DoAction(ACTION_MERGE);
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->GetTypeId() == TYPEID_PLAYER)
            Talk(SAY_SLAY);
    }

    void JustDied(Unit* /*killer*/) override { _JustDied(); Talk(SAY_DEATH); }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;
        events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;
        while (uint32 eventId = events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_BERSERK: Talk(SAY_BERSERK); DoCastSelf(SPELL_BERSERK, true); break;
                case EVENT_BEGIN_SPLIT: BeginSplit(); break;
                case EVENT_FINISH_SPLIT: FinishSplit(); break;
                case EVENT_BEGIN_MERGE: Merge(); break;
                case EVENT_ENRAGE: DoCastSelf(SPELL_ENRAGE); events.Repeat(20s); break;
                case EVENT_WATER: DoCastSelf(SPELL_WATER_TOTEM); events.Repeat(30s); break;
                case EVENT_LIGHTNING:
                    DoCastSelf(SPELL_LIGHTNING_TOTEM);
                    events.Repeat(_split ? 20s : 15s);
                    break;
                case EVENT_EARTH:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 60.0f, true))
                        DoCast(target, SPELL_EARTH_SHOCK);
                    events.Repeat(15s);
                    break;
                case EVENT_FLAME:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 60.0f, true))
                        DoCast(target, SPELL_FLAME_SHOCK);
                    events.Repeat(12s);
                    break;
                default: break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                break;
        }
        if (!_transition)
            DoMeleeAttackIfReady();
    }
    // Azimov : réplique d'approche, une seule fois (premier joueur à 50 m, boss pas encore tué)
    void MoveInLineOfSight(Unit* who) override
    {
        if (!_introDone && who && who->GetTypeId() == TYPEID_PLAYER && who->IsAlive()
            && !who->ToPlayer()->IsGameMaster() && !me->IsEngaged()
            && instance->GetBossState(DATA_HALAZZI) != DONE && me->IsWithinDistInMap(who, 50.0f))
        {
            _introDone = true;
            Talk(SAY_EVENT);
        }
        BossAI::MoveInLineOfSight(who);
    }

private:
    bool _introDone = false;
    uint32 _splits = 0, _savedHealth = 0;
    bool _split = false, _pendingSplit = false, _pendingMerge = false, _transition = false, _finalTotems = false;
};

struct npc_zulaman_rc1_spirit_lynx : public ScriptedAI
{
    npc_zulaman_rc1_spirit_lynx(Creature* creature) : ScriptedAI(creature) { }
    void Reset() override
    {
        _events.Reset();
        _merging = false;
        me->GetThreatManager().ClearFixate();
    }
    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_FIXATE, 1s);
        _events.ScheduleEvent(EVENT_SHRED, 3s);
        _events.ScheduleEvent(EVENT_FLURRY, 5s);
    }
    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        if (_merging || RC1::ReachesThreshold(me->GetHealth(), me->GetMaxHealth(), damage, 20))
        {
            damage = RC1::ClampToThreshold(me->GetHealth(), me->GetMaxHealth(), damage, 20);
            _merging = true;
            if (InstanceScript* script = me->GetInstanceScript())
                if (Creature* boss = script->GetCreature(DATA_HALAZZI))
                    if (boss->IsAIEnabled())
                        boss->AI()->DoAction(ACTION_MERGE);
        }
    }
    void UpdateAI(uint32 diff) override
    {
        if (_merging || !UpdateVictim())
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;
        while (uint32 id = _events.ExecuteEvent())
        {
            switch (id)
            {
                case EVENT_FIXATE:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 80.0f, true))
                    {
                        DoCast(target, SPELL_FIXATE, true);
                        me->GetThreatManager().FixateTarget(target);
                        AttackStart(target);
                    }
                    _events.ScheduleEvent(EVENT_CLEAR_FIXATE, 6s);
                    _events.Repeat(10s);
                    break;
                case EVENT_CLEAR_FIXATE: me->GetThreatManager().ClearFixate(); break;
                case EVENT_SHRED: DoCastVictim(SPELL_SHRED_ARMOR); _events.Repeat(7s); break;
                case EVENT_FLURRY: DoCastSelf(SPELL_FLURRY); _events.Repeat(15s); break;
                default: break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                break;
        }
        DoMeleeAttackIfReady();
    }
private:
    EventMap _events;
    bool _merging = false;
};

struct npc_zulaman_rc1_water_totem : public ScriptedAI
{
    npc_zulaman_rc1_water_totem(Creature* creature) : ScriptedAI(creature) { }
    void JustAppeared() override
    {
        me->SetReactState(REACT_PASSIVE);
        DoCastSelf(SPELL_STREAM, true); // DBC selects ALL nearby units, allies AND enemies.
    }
};

// Shared by Halazzi and Daakara, both summon the same24224template.
struct npc_zulaman_rc1_lightning_totem : public ScriptedAI
{
    npc_zulaman_rc1_lightning_totem(Creature* creature) : ScriptedAI(creature) { SetCombatMovement(false); }
    void IsSummonedBy(Unit* /*summoner*/) override
    {
        DoZoneInCombat();
        _timer = 1000;
    }
    void UpdateAI(uint32 diff) override
    {
        if (diff < _timer) { _timer -= diff; return; }
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;
        _timer = 2500;
        if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 60.0f, true))
            DoCast(target, SPELL_LIGHTNING);
    }
private:
    uint32 _timer = 1000;
};
}

void AddSC_boss_halazzi()
{
    using namespace ZulAman;
    using namespace ZulAman::Halazzi;
    RegisterZulAamanCreatureAI(boss_halazzi);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_spirit_lynx);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_water_totem);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_lightning_totem);
}
