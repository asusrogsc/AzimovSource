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
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "ThreatManager.h"
#include "zulaman.h"
#include "zulaman_rc1_logic.h"
#include <array>
#include <cmath>

namespace ZulAman::Daakara
{
// Azimov : textes (creature_text 23863)
enum Texts : uint8
{
    SAY_INTRO = 0, SAY_AGGRO = 1, SAY_PLAYER_KILL = 2, SAY_FIRE_BREATH = 3,
    SAY_TRANSFORMS_BEAR = 4, SAY_TRANSFORMS_EAGLE = 5, SAY_TRANSFORMS_LYNX = 6, SAY_TRANSFORMS_DRAGONHAWK = 7,
    SAY_DEATH = 12
};
enum Spells : uint32
{
    SPELL_WHIRLWIND = 17207, SPELL_GRIEVOUS = 43093, SPELL_GRIEVOUS_H = 97639,
    SPELL_BEAR = 42594, SPELL_LYNX = 42607, SPELL_EAGLE = 42606, SPELL_DRAGONHAWK = 42608,
    SPELL_SURGE = 42402, SPELL_OVERPOWER = 43456, SPELL_PARALYSIS = 43095,
    SPELL_SUMMON_LYNX = 97686, SPELL_LYNX_RUSH = 43153,
    SPELL_CLAW_CHARGE = 42583, SPELL_CLAW_HIT = 43150, SPELL_CLAW_HIT_H = 97672,
    SPELL_SWEEPING = 97647,
    SPELL_FEATHER_VISUAL = 97835, SPELL_FEATHER_PASSIVE = 43120,
    SPELL_LIGHTNING_TOTEM = 97930,
    SPELL_BREATH = 97495, SPELL_BREATH_AREA = 97497, SPELL_WHIRL = 43213,
    SPELL_PILLAR = 43216, SPELL_PILLAR_AURA = 43218, SPELL_PILLAR_VISUAL = 43541,
    SPELL_FERAL_SWIPE = 43357
};
enum Events : uint32
{
    EVENT_WHIRLWIND = 1, EVENT_GRIEVOUS, EVENT_SURGE, EVENT_OVERPOWER, EVENT_PARALYSIS,
    EVENT_CLAW, EVENT_CLAW_HIT, EVENT_CLAW_TIMEOUT, EVENT_RUSH, EVENT_RUSH_HIT,
    EVENT_SWEEP, EVENT_LIGHTNING, EVENT_BREATH, EVENT_WHIRL, EVENT_PILLAR, EVENT_SWIPE
};
enum class Form : uint8 { Troll, Bear, Lynx, Eagle, Dragonhawk };
constexpr uint32 NPC_LYNX = 52839, NPC_VORTEX = 24136, NPC_PILLAR = 24187;
constexpr uint32 FORM_GROUP = 1;
constexpr int32 ACTION_SWEEP = 40;

struct boss_daakara : public BossAI
{
    boss_daakara(Creature* creature) : BossAI(creature, DATA_DAAKARA) { }

    void ClearClaw()
    {
        if (Unit* oldTarget = ObjectAccessor::GetUnit(*me, _clawTarget))
        {
            oldTarget->RemoveAurasDueToSpell(SPELL_CLAW_HIT, me->GetGUID());
            oldTarget->RemoveAurasDueToSpell(SPELL_CLAW_HIT_H, me->GetGUID());
        }
        _clawTarget.Clear();
        _clawHits = 0;
        _clawWaiting = false;
        me->GetThreatManager().ClearFixate();
        events.CancelEvent(EVENT_CLAW_HIT);
        events.CancelEvent(EVENT_CLAW_TIMEOUT);
    }

    void CleanupPlayers(bool all)
    {
        instance->instance->DoOnPlayers([&](Player* player)
        {
            if (all || player->IsFullHealth())
            {
                player->RemoveAurasDueToSpell(SPELL_GRIEVOUS, me->GetGUID());
                player->RemoveAurasDueToSpell(SPELL_GRIEVOUS_H, me->GetGUID());
            }
            if (all)
            {
                for (uint32 spell : {43437u, 97634u, 44090u, 43153u, 97673u, 42583u})
                    player->RemoveAurasDueToSpell(spell, me->GetGUID());
                player->RemoveAurasDueToSpell(SPELL_PARALYSIS, me->GetGUID());
                player->RemoveAurasDueToSpell(SPELL_SURGE, me->GetGUID());
                player->RemoveAurasDueToSpell(SPELL_CLAW_HIT, me->GetGUID());
                player->RemoveAurasDueToSpell(SPELL_CLAW_HIT_H, me->GetGUID());
            }
        });
    }

    void RemoveForms()
    {
        for (uint32 spell : { SPELL_BEAR, SPELL_LYNX, SPELL_EAGLE, SPELL_DRAGONHAWK,
            SPELL_WHIRLWIND, SPELL_BREATH, SPELL_WHIRL })
            me->RemoveAurasDueToSpell(spell);
    }

    void Reset() override
    {
        ClearClaw();
        RemoveForms();
        CleanupPlayers(true);
        _phase = 0;
        _pendingPhase = false;
        _form = Form::Troll;
        _rushHits = 0;
        _Reset();
        me->SetReactState(REACT_AGGRESSIVE);
        SetCombatMovement(true);
    }

    void JustEngagedWith(Unit* who) override
    {
        BossAI::JustEngagedWith(who);
        if (instance->GetBossState(DATA_DAAKARA) != IN_PROGRESS)
            return;
        Talk(SAY_AGGRO);
        events.ScheduleEvent(EVENT_GRIEVOUS, 5s, FORM_GROUP);
        events.ScheduleEvent(EVENT_WHIRLWIND, 7s, FORM_GROUP);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        if (_phase >= 2)
            return;
        uint32 threshold = _phase == 0 ? 80 : 40;
        if (_pendingPhase || RC1::ReachesThreshold(me->GetHealth(), me->GetMaxHealth(), damage, threshold))
        {
            damage = RC1::ClampToThreshold(me->GetHealth(), me->GetMaxHealth(), damage, threshold);
            _pendingPhase = true;
        }
    }

    void NextPhase()
    {
        _pendingPhase = false;
        ++_phase;
        events.CancelEventGroup(FORM_GROUP);
        ClearClaw();
        _rushHits = 0;
        me->InterruptNonMeleeSpells(false);
        RemoveForms();
        _form = _phase == 1 ? (urand(0, 1) ? Form::Bear : Form::Lynx)
                            : (urand(0, 1) ? Form::Eagle : Form::Dragonhawk);
        switch (_form)
        {
            case Form::Bear:
                Talk(SAY_TRANSFORMS_BEAR);
                DoCastSelf(SPELL_BEAR, true);
                events.ScheduleEvent(EVENT_OVERPOWER, 5s, FORM_GROUP);
                events.ScheduleEvent(EVENT_SURGE, 8s, FORM_GROUP);
                events.ScheduleEvent(EVENT_PARALYSIS, 12s, FORM_GROUP);
                break;
            case Form::Lynx:
                Talk(SAY_TRANSFORMS_LYNX);
                DoCastSelf(SPELL_LYNX, true);
                DoCastSelf(SPELL_SUMMON_LYNX, true); // DBC summons exactly2, not two double casts.
                events.ScheduleEvent(EVENT_RUSH, 8s, FORM_GROUP);
                events.ScheduleEvent(EVENT_CLAW, 15s, FORM_GROUP);
                break;
            case Form::Eagle:
                Talk(SAY_TRANSFORMS_EAGLE);
                DoCastSelf(SPELL_EAGLE, true);
                me->AttackStop();
                me->SetReactState(REACT_PASSIVE);
                SetCombatMovement(false);
                me->GetMotionMaster()->MovePoint(1, me->GetHomePosition());
                instance->instance->DoOnPlayers([&](Player* player)
                {
                    if (player->IsAlive() && !player->IsGameMaster() && me->IsWithinDistInMap(player, 100.0f))
                        me->SummonCreature(NPC_VORTEX, player->GetPosition(), TEMPSUMMON_MANUAL_DESPAWN);
                });
                events.ScheduleEvent(EVENT_SWEEP, 2s, FORM_GROUP);
                events.ScheduleEvent(EVENT_LIGHTNING, 12s, FORM_GROUP);
                break;
            case Form::Dragonhawk:
                Talk(SAY_TRANSFORMS_DRAGONHAWK);
                DoCastSelf(SPELL_DRAGONHAWK, true);
                events.ScheduleEvent(EVENT_WHIRL, 5s, FORM_GROUP);
                events.ScheduleEvent(EVENT_BREATH, 9s, FORM_GROUP);
                events.ScheduleEvent(EVENT_PILLAR, 14s, FORM_GROUP);
                break;
            default: break;
        }
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type == POINT_MOTION_TYPE && (id == EVENT_CHARGE || id == EVENT_CHARGE_PREPATH) && _clawWaiting)
        {
            _clawWaiting = false;
            if (Unit* target = ObjectAccessor::GetUnit(*me, _clawTarget))
                AttackStart(target);
            _clawHits = 10;
            events.ScheduleEvent(EVENT_CLAW_HIT, 100ms, FORM_GROUP);
        }
    }

    void SpellHitTarget(WorldObject* hit, SpellInfo const* spell) override
    {
        Unit* target = hit ? hit->ToUnit() : nullptr;
        if (spell->Id == SPELL_CLAW_CHARGE && target && _form == Form::Lynx)
        {
            _clawTarget = target->GetGUID();
            _clawWaiting = true;
            me->GetThreatManager().FixateTarget(target);
            events.RescheduleEvent(EVENT_CLAW_TIMEOUT, 12s, FORM_GROUP);
        }
    }

    void SpellHit(WorldObject* source, SpellInfo const* spell) override
    {
        Unit* tank = source ? source->ToUnit() : nullptr;
        if ((_clawHits || _clawWaiting) && tank && tank->IsAlive()
            && (spell->HasEffect(SPELL_EFFECT_ATTACK_ME) || spell->HasAura(SPELL_AURA_MOD_TAUNT)))
        {
            if (Unit* oldTarget = ObjectAccessor::GetUnit(*me, _clawTarget))
            {
                oldTarget->RemoveAurasDueToSpell(SPELL_CLAW_HIT, me->GetGUID());
                oldTarget->RemoveAurasDueToSpell(SPELL_CLAW_HIT_H, me->GetGUID());
            }
            _clawTarget = tank->GetGUID();
            me->GetThreatManager().FixateTarget(tank);
            AttackStart(tank); // Taunting transfers the remaining attacks, does not restart them.
        }
    }

    void JustSummoned(Creature* summon) override
    {
        BossAI::JustSummoned(summon);
        if (summon->GetEntry() == NPC_LYNX)
            DoZoneInCombat(summon);
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->GetTypeId() == TYPEID_PLAYER)
            Talk(SAY_PLAYER_KILL);
    }

    void JustDied(Unit* /*killer*/) override
    {
        Talk(SAY_DEATH);
        ClearClaw();
        RemoveForms();
        CleanupPlayers(true);
        _JustDied();
    }

    void UpdateAI(uint32 diff) override
    {
        CleanupPlayers(false); // Include heroic97639, omitted by the PIN's generic Grievous list.
        if (!UpdateVictim())
            return;
        if (_pendingPhase)
        {
            NextPhase();
            return;
        }
        events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;
        while (uint32 id = events.ExecuteEvent())
        {
            switch (id)
            {
                case EVENT_WHIRLWIND: DoCastSelf(SPELL_WHIRLWIND); events.Repeat(14s); break;
                case EVENT_GRIEVOUS:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 100.0f, true))
                        DoCast(target, SPELL_GRIEVOUS);
                    events.Repeat(10s);
                    break;
                case EVENT_SURGE:
                    if (Unit* target = SelectTarget(SELECT_TARGET_MAXDISTANCE, 0, 100.0f, true))
                        DoCast(target, SPELL_SURGE);
                    events.Repeat(12s);
                    break;
                case EVENT_OVERPOWER: DoCastVictim(SPELL_OVERPOWER); events.Repeat(10s); break;
                case EVENT_PARALYSIS: DoCastAOE(SPELL_PARALYSIS); events.Repeat(18s); break;
                case EVENT_CLAW:
                {
                    Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 80.0f, true, false);
                    if (!target)
                        target = SelectTarget(SELECT_TARGET_RANDOM, 0, 80.0f, true);
                    if (target)
                        DoCast(target, SPELL_CLAW_CHARGE);
                    events.Repeat(25s);
                    break;
                }
                case EVENT_CLAW_HIT:
                {
                    Unit* target = ObjectAccessor::GetUnit(*me, _clawTarget);
                    if (!target || !target->IsAlive() || !_clawHits)
                    {
                        ClearClaw();
                        break;
                    }
                    if (!me->IsWithinMeleeRange(target))
                    {
                        AttackStart(target);
                        events.Repeat(100ms);
                        break;
                    }
                    DoCast(target, SPELL_CLAW_HIT, true);
                    if (--_clawHits)
                        events.Repeat(500ms);
                    else
                        ClearClaw();
                    break;
                }
                case EVENT_CLAW_TIMEOUT: ClearClaw(); break;
                case EVENT_RUSH:
                    if (_clawHits || _clawWaiting)
                    {
                        events.Repeat(1s);
                        break;
                    }
                    _rushHits = 3;
                    events.ScheduleEvent(EVENT_RUSH_HIT, 1ms, FORM_GROUP);
                    events.Repeat(20s);
                    break;
                case EVENT_RUSH_HIT:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 80.0f, true))
                        DoCast(target, SPELL_LYNX_RUSH);
                    if (_rushHits && --_rushHits)
                        events.Repeat(1s);
                    break;
                case EVENT_SWEEP: DoCastSelf(SPELL_SWEEPING); events.Repeat(13s); break;
                case EVENT_LIGHTNING: DoCastSelf(SPELL_LIGHTNING_TOTEM); events.Repeat(18s); break;
                case EVENT_BREATH:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 60.0f, true))
                    {
                        me->SetFacingToObject(target);
                        Talk(SAY_FIRE_BREATH);
                        DoCast(target, SPELL_BREATH);
                    }
                    events.Repeat(15s);
                    break;
                case EVENT_WHIRL: DoCastSelf(SPELL_WHIRL); events.Repeat(12s); break;
                case EVENT_PILLAR:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 80.0f, true))
                        DoCast(target, SPELL_PILLAR);
                    events.Repeat(18s);
                    break;
                default: break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                break;
        }
        if (_form != Form::Eagle && !_clawWaiting && !_clawHits)
            DoMeleeAttackIfReady();
    }
    // Azimov : réplique d'approche, une seule fois (premier joueur à 60 m, boss pas encore tué)
    void MoveInLineOfSight(Unit* who) override
    {
        if (!_introDone && who && who->GetTypeId() == TYPEID_PLAYER && who->IsAlive()
            && !who->ToPlayer()->IsGameMaster() && !me->IsEngaged()
            && instance->GetBossState(DATA_DAAKARA) != DONE && me->IsWithinDistInMap(who, 60.0f))
        {
            _introDone = true;
            Talk(SAY_INTRO);
        }
        BossAI::MoveInLineOfSight(who);
    }

private:
    bool _introDone = false;
    Form _form = Form::Troll;
    uint32 _phase = 0, _clawHits = 0, _rushHits = 0;
    bool _pendingPhase = false, _clawWaiting = false;
    ObjectGuid _clawTarget;
};

struct npc_zulaman_rc1_vortex : public ScriptedAI
{
    npc_zulaman_rc1_vortex(Creature* creature) : ScriptedAI(creature) { }
    void JustAppeared() override
    {
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        DoCastSelf(SPELL_FEATHER_VISUAL, true);
        DoCastSelf(SPELL_FEATHER_PASSIVE, true);
    }
    void DoAction(int32 action) override
    {
        if (action != ACTION_SWEEP)
            return;
        InstanceScript* script = me->GetInstanceScript();
        Creature* boss = script ? script->GetCreature(DATA_DAAKARA) : nullptr;
        if (!boss || !boss->IsAIEnabled())
            return;
        if (Unit* player = boss->AI()->SelectTarget(SELECT_TARGET_RANDOM, 0, 100.0f, true))
        {
            me->GetMotionMaster()->MovePoint(1, player->GetPosition());
            _movementLeft = 4500;
        }
    }
    void UpdateAI(uint32 diff) override
    {
        if (!_movementLeft)
            return;
        if (diff >= _movementLeft)
        {
            _movementLeft = 0;
            me->GetMotionMaster()->MoveIdle();
        }
        else
            _movementLeft -= diff;
    }
private:
    uint32 _movementLeft = 0;
};

struct npc_zulaman_rc1_pillar : public ScriptedAI
{
    npc_zulaman_rc1_pillar(Creature* creature) : ScriptedAI(creature) { }
    void JustAppeared() override
    {
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        DoCastSelf(SPELL_PILLAR_VISUAL, true);
        DoCastSelf(SPELL_PILLAR_AURA, true);
    }
};

struct npc_zulaman_rc1_amani_lynx : public ScriptedAI
{
    npc_zulaman_rc1_amani_lynx(Creature* creature) : ScriptedAI(creature) { }
    void Reset() override { _events.Reset(); }
    void JustEngagedWith(Unit* /*who*/) override { _events.ScheduleEvent(EVENT_SWIPE, 6s); }
    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim()) return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING)) return;
        if (_events.ExecuteEvent())
        {
            DoCastVictim(SPELL_FERAL_SWIPE);
            _events.Repeat(8s);
        }
        DoMeleeAttackIfReady();
    }
private:
    EventMap _events;
};

class spell_zulaman_rc1_sweeping_winds : public SpellScript
{
    void Filter(std::list<WorldObject*>& targets)
    {
        ObjectGuid boss = GetCaster()->GetGUID();
        targets.remove_if([&](WorldObject* object)
        {
            Creature* creature = object->ToCreature();
            TempSummon* summon = creature ? creature->ToTempSummon() : nullptr;
            return !summon || summon->GetEntry() != NPC_VORTEX || summon->GetSummonerGUID() != boss;
        });
    }
    void Hit(SpellEffIndex effect)
    {
        PreventHitDefaultEffect(effect);
        if (Creature* creature = GetHitCreature())
            if (creature->IsAIEnabled())
                creature->AI()->DoAction(ACTION_SWEEP);
    }
    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_zulaman_rc1_sweeping_winds::Filter, EFFECT_0, TARGET_UNIT_SRC_AREA_ENTRY);
        OnEffectHitTarget.Register(&spell_zulaman_rc1_sweeping_winds::Hit, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

class spell_zulaman_rc1_grievous : public AuraScript
{
    void Tick(AuraEffect const*)
    {
        if (GetTarget()->IsFullHealth())
        {
            PreventDefaultAction();
            Remove();
        }
    }
    void Register() override
    {
        OnEffectPeriodic.Register(&spell_zulaman_rc1_grievous::Tick, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

class spell_zulaman_rc1_daakara_breath : public AuraScript
{
    bool Validate(SpellInfo const*) override { return ValidateSpellInfo({ SPELL_BREATH_AREA }); }
    void Applied(AuraEffect const*, AuraEffectHandleModes)
    {
        Position const origin = GetTarget()->GetPosition();
        for (uint32 i = 0; i < _line.size(); ++i)
        {
            _line[i] = origin;
            _line[i].m_positionX += std::cos(origin.GetOrientation()) * (4.f * i);
            _line[i].m_positionY += std::sin(origin.GetOrientation()) * (4.f * i);
        }
    }
    void Tick(AuraEffect const* effect)
    {
        uint32 tick = effect->GetTickNumber();
        if (!tick || tick > _line.size())
        {
            Remove();
            return;
        }
        GetTarget()->CastSpell(_line[tick - 1], SPELL_BREATH_AREA, true);
        if (tick == _line.size())
            Remove();
    }
    void Register() override
    {
        AfterEffectApply.Register(&spell_zulaman_rc1_daakara_breath::Applied, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
        OnEffectPeriodic.Register(&spell_zulaman_rc1_daakara_breath::Tick, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY);
    }
    std::array<Position, 9> _line;
};
}

void AddSC_boss_daakara()
{
    using namespace ZulAman;
    using namespace ZulAman::Daakara;
    RegisterZulAamanCreatureAI(boss_daakara);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_vortex);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_pillar);
    RegisterZulAamanCreatureAI(npc_zulaman_rc1_amani_lynx);
    RegisterSpellScript(spell_zulaman_rc1_sweeping_winds);
    RegisterSpellScript(spell_zulaman_rc1_grievous);
    RegisterSpellScript(spell_zulaman_rc1_daakara_breath);
}
