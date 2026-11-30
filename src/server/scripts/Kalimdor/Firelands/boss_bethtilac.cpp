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

// Azimov : Beth'tilac (Terres de Feu), porté et adapté depuis AshamaneCore (boss_bethtilac.cpp)
// Phase 1 : Beth'tilac reste sur sa toile (Z > 100), les joueurs montent par les filaments.
// Après 3 Dévastations couvantes, elle descend (phase 2) et les joueurs restés en haut sont ramenés au sol.

#include "ScriptMgr.h"
#include "firelands.h"
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "TemporarySummon.h"

namespace Firelands
{

enum BethtilacSpells
{
    SPELL_EMBER_FLARE_1                     = 98934, // phase 1 (en haut)
    SPELL_EMBER_FLARE_2                     = 99859, // phase 2
    SPELL_VENOM_RAIN                        = 99333,
    SPELL_SPIDERWEB_FILAMENT_ANY            = 98623,
    SPELL_SPIDERWEB_FILAMENT_DOWN           = 98149,
    SPELL_TEMPERAMENT                       = 98958,
    SPELL_SMOLDERING_DEVASTATION            = 99052,
    SPELL_BURNING_ACID                      = 98471,
    SPELL_FIERY_WEB_SPIN                    = 97202,
    SPELL_BOILING_SPATTER                   = 99463,
    SPELL_FIXATE                            = 99526,
    SPELL_FIXATE_SELF                       = 99599,
    SPELL_FIXATE_BROODLING                  = 99999,
    SPELL_VOLATILE_BURST                    = 99990,
    SPELL_THE_WIDOW_KISS                    = 99476,
    SPELL_BETHTILAC_FRENZY                  = 99497,
    SPELL_ZERO_POWER                        = 96301,
    SPELL_CONSUME_DRONE                     = 99304,
    SPELL_DRONE_ENERGIZE                    = 99211,
    SPELL_VOLATILE_POISON                   = 99276,

    // Dragonwrath (quête légendaire)
    SPELL_CREATE_CHITINOUS_FRAGMENT         = 100520,
    SPELL_TRANSFORM_CHARGED_CHITINOUS_FOCUS = 100498,
};

enum BethtilacNpcs
{
    NPC_CINDERWEB_SPINNER       = 52524,
    NPC_CINDERWEB_DRONE         = 52581,
    NPC_CINDERWEB_SPIDERLING    = 52447,
    NPC_ENGORGED_BROODLING      = 53745,
    NPC_SPIDERWEB_FILAMENT      = 53082,
    NPC_DULL_CHITINOUS_FOCUS    = 53970,
};

enum BethtilacEvents
{
    EVENT_CHECK_HIGH = 1,
    EVENT_EMBER_FLARE,
    EVENT_FILAMENT,
    EVENT_ENERGY,
    EVENT_GO_DOWN,
    EVENT_BETHTILAC_FRENZY,
    EVENT_THE_WIDOW_KISS,
    EVENT_SUMMON_DRONE,
    EVENT_SUMMON_SPIDERLINGS,
    EVENT_SUMMON_SPIDERLING_ONE,
    EVENT_SUMMON_BROODLING_ONE,
    EVENT_BURNING_ACID,
    EVENT_FIERY_WEB_SPIN,
    EVENT_BOILING_SPATTER,
    EVENT_CHECK_TARGET,
    EVENT_CHECK_SPIDERLING,
    EVENT_CHECK_DRONE,
    EVENT_FIXATE,
    EVENT_FIXATE_OFF,
};

enum BethtilacMisc
{
    POINT_HIGH  = 1,
    POINT_DOWN  = 3,
    PHASE_HIGH  = 0,
    PHASE_LOW   = 1,
};

float const WEB_HEIGHT    = 100.0f; // au-dessus = sur la toile
float const GROUND_HEIGHT = 74.05f;

Position const HighPos = { 58.05f, 379.35f, 111.0f, 3.91f };
Position const AddsPos[9] =
{
    {  24.691f, 298.297f,  81.540f, 0.0f  }, // petites araignées (3 entrées)
    { 134.570f, 360.037f,  85.420f, 0.0f  },
    {  86.338f, 442.826f,  76.720f, 0.0f  },
    {  11.773f, 479.865f,  78.510f, 0.0f  }, // drone
    {  48.428f, 376.850f, 106.879f, 0.0f  }, // filaments
    {  41.594f, 378.043f,  74.050f, 0.0f  }, // centre de la salle
    {  55.301f, 375.729f, 111.000f, 0.94f }, // arrivées sur la toile
    {  75.372f, 374.039f, 111.000f, 2.18f },
    {  59.665f, 406.437f, 111.000f, 5.02f },
};

static bool IsOnWeb(WorldObject const* obj) { return obj->GetPositionZ() > WEB_HEIGHT; }

// sélection : au sol (ground = true) ou sur la toile, sans l'aura donnée
struct BethtilacPositionSelector
{
    BethtilacPositionSelector(bool ground, uint32 spellId) : _ground(ground), _spellId(spellId) { }

    bool operator()(Unit const* target) const
    {
        if (target->GetTypeId() != TYPEID_PLAYER)
            return false;
        if (_spellId && target->HasAura(_spellId))
            return false;
        return _ground ? !IsOnWeb(target) : IsOnWeb(target);
    }

    bool _ground;
    uint32 _spellId;
};

static void BethtilacImmunities(Creature* me, bool taunt)
{
    me->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_KNOCK_BACK, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_GRIP, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_STUN, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_FEAR, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_ROOT, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_FREEZE, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_POLYMORPH, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_HORROR, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_SAPPED, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_CHARM, true);
    me->ApplySpellImmune(0, IMMUNITY_MECHANIC, MECHANIC_DISORIENTED, true);
    me->ApplySpellImmune(0, IMMUNITY_STATE, SPELL_AURA_MOD_CONFUSE, true);
    if (taunt)
    {
        me->ApplySpellImmune(0, IMMUNITY_STATE, SPELL_AURA_MOD_TAUNT, true);
        me->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_ATTACK_ME, true);
    }
}

static bool BethtilacInProgress(Creature* me)
{
    InstanceScript* instance = me->GetInstanceScript();
    return instance && instance->GetBossState(DATA_BETHTILAC) == IN_PROGRESS;
}

struct boss_bethtilac : public BossAI
{
    boss_bethtilac(Creature* creature) : BossAI(creature, DATA_BETHTILAC), _phase(PHASE_HIGH), _devastationCount(0), _side(0)
    {
        BethtilacImmunities(me, false);
        me->setActive(true);
    }

    void Reset() override
    {
        _Reset();
        DoCastSelf(SPELL_ZERO_POWER, true);
        me->SetReactState(REACT_PASSIVE);
        _phase = PHASE_HIGH;
        _devastationCount = 0;
        _side = 0;
        me->SetMaxPower(POWER_MANA, 9000);
        me->SetPower(POWER_MANA, 9000);
        me->AddUnitState(UNIT_STATE_IGNORE_PATHFINDING);
        me->SetCanFly(true);
    }

    void JustEngagedWith(Unit* who) override
    {
        BossAI::JustEngagedWith(who);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me);
        _phase = PHASE_HIGH;
        _devastationCount = 0;
        me->RemoveAurasByType(SPELL_AURA_MOD_TAUNT);
        me->SetCanFly(true);
        me->SetDisableGravity(true);
        me->GetMotionMaster()->MovePoint(POINT_HIGH, HighPos, false);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        me->SetCanFly(true);
        me->SetDisableGravity(true);
        BossAI::EnterEvadeMode(why);
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != POINT_MOTION_TYPE || id != POINT_HIGH)
            return;

        me->RemoveAurasByType(SPELL_AURA_MOD_TAUNT);
        me->SetReactState(REACT_AGGRESSIVE);
        me->SetCanFly(false);
        me->SetDisableGravity(false);
        events.ScheduleEvent(EVENT_CHECK_HIGH, 5000);
        events.ScheduleEvent(EVENT_FILAMENT, 6000);
        events.ScheduleEvent(EVENT_SUMMON_DRONE, 60000);
        events.ScheduleEvent(EVENT_SUMMON_SPIDERLINGS, 30000);
        events.ScheduleEvent(EVENT_EMBER_FLARE, urand(7000, 8000));
        events.ScheduleEvent(EVENT_ENERGY, 1000);
    }

    void JustDied(Unit* /*killer*/) override
    {
        _JustDied();
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
    }

    bool AnyPlayerOnWeb() const
    {
        std::list<Player*> players;
        me->GetPlayerListInGrid(players, 300.0f);
        for (Player* p : players)
            if (p->IsAlive() && !p->IsGameMaster() && IsOnWeb(p))
                return true;
        return false;
    }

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
                case EVENT_CHECK_HIGH:
                    // personne sur la toile : Pluie de venin sur tout le monde
                    if (_phase == PHASE_HIGH && !AnyPlayerOnWeb())
                        DoCastAOE(SPELL_VENOM_RAIN);
                    events.ScheduleEvent(EVENT_CHECK_HIGH, 5000);
                    break;
                case EVENT_EMBER_FLARE:
                    if (_phase == PHASE_HIGH)
                    {
                        if (AnyPlayerOnWeb())
                            DoCastAOE(SPELL_EMBER_FLARE_1);
                    }
                    else
                        DoCastAOE(SPELL_EMBER_FLARE_2);
                    events.ScheduleEvent(EVENT_EMBER_FLARE, urand(6000, 7000));
                    break;
                case EVENT_FILAMENT:
                    for (uint8 i = 0; i < RAID_MODE<uint8>(2, 4, 2, 4); ++i)
                        if (Creature* filament = me->SummonCreature(NPC_SPIDERWEB_FILAMENT, AddsPos[4].GetPositionX() + irand(-8, 8), AddsPos[4].GetPositionY() + irand(-8, 8), AddsPos[4].GetPositionZ(), 0.0f, TEMPSUMMON_MANUAL_DESPAWN))
                            filament->SetCanFly(true);
                    events.ScheduleEvent(EVENT_FILAMENT, urand(20000, 25000));
                    break;
                case EVENT_SUMMON_DRONE:
                    if (Creature* drone = me->SummonCreature(NPC_CINDERWEB_DRONE, AddsPos[3], TEMPSUMMON_MANUAL_DESPAWN))
                        if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, BethtilacPositionSelector(true, 0)))
                            if (drone->IsAIEnabled())
                                drone->AI()->AttackStart(target);
                    events.ScheduleEvent(EVENT_SUMMON_DRONE, 60000);
                    break;
                case EVENT_SUMMON_SPIDERLINGS:
                    _side = uint8(urand(0, 2));
                    for (uint8 i = 0; i < 8; ++i)
                        events.ScheduleEvent(EVENT_SUMMON_SPIDERLING_ONE, i * 500 + 1);
                    if (IsHeroic())
                        for (uint8 i = 0; i < RAID_MODE<uint8>(1, 2, 1, 2); ++i)
                            events.ScheduleEvent(EVENT_SUMMON_BROODLING_ONE, i * 1000 + 1);
                    events.ScheduleEvent(EVENT_SUMMON_SPIDERLINGS, 30000);
                    break;
                case EVENT_SUMMON_SPIDERLING_ONE:
                    if (Creature* spiderling = me->SummonCreature(NPC_CINDERWEB_SPIDERLING, AddsPos[_side], TEMPSUMMON_MANUAL_DESPAWN))
                        spiderling->GetMotionMaster()->MovePoint(0, AddsPos[5]);
                    break;
                case EVENT_SUMMON_BROODLING_ONE:
                    if (Creature* broodling = me->SummonCreature(NPC_ENGORGED_BROODLING, AddsPos[_side], TEMPSUMMON_MANUAL_DESPAWN))
                        if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, BethtilacPositionSelector(true, 0)))
                        {
                            broodling->CastSpell(target, SPELL_FIXATE_BROODLING, true);
                            broodling->GetMotionMaster()->MoveFollow(target, 0.0f, 0.0f);
                        }
                    break;
                case EVENT_ENERGY:
                {
                    uint32 energy = me->GetPower(POWER_MANA);
                    energy = energy > 100 ? energy - 100 : 0;
                    me->SetPower(POWER_MANA, energy);
                    if (energy == 0)
                    {
                        DoCastAOE(SPELL_SMOLDERING_DEVASTATION);
                        if (++_devastationCount < 3)
                        {
                            me->SetPower(POWER_MANA, 9000);
                            events.RescheduleEvent(EVENT_FILAMENT, 23000);
                            events.RescheduleEvent(EVENT_CHECK_HIGH, 12000);
                            events.RescheduleEvent(EVENT_EMBER_FLARE, 14000);
                            events.ScheduleEvent(EVENT_ENERGY, 10000);
                        }
                        else
                        {
                            events.CancelEvent(EVENT_FILAMENT);
                            events.CancelEvent(EVENT_CHECK_HIGH);
                            events.CancelEvent(EVENT_SUMMON_DRONE);
                            events.CancelEvent(EVENT_SUMMON_SPIDERLINGS);
                            events.RescheduleEvent(EVENT_EMBER_FLARE, 15000);
                            events.ScheduleEvent(EVENT_GO_DOWN, 10000);
                        }
                    }
                    else
                        events.ScheduleEvent(EVENT_ENERGY, 1000);
                    break;
                }
                case EVENT_GO_DOWN:
                {
                    _phase = PHASE_LOW;
                    me->GetMotionMaster()->MoveJump(AddsPos[5], 40.0f, 40.0f);
                    events.ScheduleEvent(EVENT_BETHTILAC_FRENZY, 10000);
                    events.ScheduleEvent(EVENT_THE_WIDOW_KISS, 32000);
                    for (MapReference const& ref : me->GetMap()->GetPlayers())
                        if (Player* player = ref.GetSource())
                            if (IsOnWeb(player))
                                player->NearTeleportTo(AddsPos[5].GetPositionX(), AddsPos[5].GetPositionY(), AddsPos[5].GetPositionZ(), 0.0f);
                    break;
                }
                case EVENT_BETHTILAC_FRENZY:
                    DoCastSelf(SPELL_BETHTILAC_FRENZY);
                    events.ScheduleEvent(EVENT_BETHTILAC_FRENZY, 7000);
                    break;
                case EVENT_THE_WIDOW_KISS:
                    DoCastVictim(SPELL_THE_WIDOW_KISS);
                    events.ScheduleEvent(EVENT_THE_WIDOW_KISS, 34000);
                    break;
                default:
                    break;
            }

            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    uint8 _phase;
    uint8 _devastationCount;
    uint8 _side;
};

// Filament : descend de la toile ; clic droit = monter sur la toile
struct npc_bethtilac_spiderweb_filament : public ScriptedAI
{
    npc_bethtilac_spiderweb_filament(Creature* creature) : ScriptedAI(creature)
    {
        SetCombatMovement(false);
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
    }

    void JustSummoned(Creature* summon) override
    {
        if (me->IsInCombat())
            DoZoneInCombat(summon);
    }

    void OnSpellClick(Unit* who, bool& /*result*/) override
    {
        if (who->GetTypeId() == TYPEID_PLAYER)
        {
            Position const& dest = AddsPos[urand(6, 8)];
            who->NearTeleportTo(dest.GetPositionX(), dest.GetPositionY(), dest.GetPositionZ(), dest.GetOrientation());
        }

        if (TempSummon* summon = me->ToTempSummon())
            if (Unit* owner = summon->GetSummoner())
                if (owner->GetEntry() == NPC_SPIDERWEB_FILAMENT)
                    owner->ToCreature()->DespawnOrUnsummon();
        me->DespawnOrUnsummon();
    }

    void IsSummonedBy(Unit* owner) override
    {
        if (!owner)
        {
            me->DespawnOrUnsummon();
            return;
        }

        if (owner->GetEntry() == BOSS_BETHTILAC)
        {
            // le filament amène une Tisseuse
            if (Creature* spinner = owner->SummonCreature(NPC_CINDERWEB_SPINNER, me->GetPosition(), TEMPSUMMON_MANUAL_DESPAWN))
            {
                spinner->SetCanFly(true);
                spinner->SetDisableGravity(true);
                DoCast(spinner, SPELL_SPIDERWEB_FILAMENT_ANY, true);
                spinner->CastSpell(spinner, SPELL_TEMPERAMENT, true);
                spinner->GetMotionMaster()->MovePoint(0, spinner->GetPositionX(), spinner->GetPositionY(), GROUND_HEIGHT + 5.0f, false);
            }
        }
        else if (owner->GetEntry() == NPC_CINDERWEB_SPINNER)
        {
            DoCastSelf(SPELL_SPIDERWEB_FILAMENT_DOWN, true);
            me->SetDisableGravity(true);
            me->GetMotionMaster()->MovePoint(POINT_DOWN, me->GetPositionX(), me->GetPositionY(), GROUND_HEIGHT, false);
        }
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type == POINT_MOTION_TYPE && id == POINT_DOWN)
        {
            me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
            me->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_SPELLCLICK);
        }
    }

    void UpdateAI(uint32 /*diff*/) override
    {
        if (!BethtilacInProgress(me))
            me->DespawnOrUnsummon();
    }
};

// Tisseuse : pend au filament ; une provocation la fait tomber et laisse un filament pour monter
struct npc_bethtilac_cinderweb_spinner : public ScriptedAI
{
    npc_bethtilac_cinderweb_spinner(Creature* creature) : ScriptedAI(creature), _taunted(false)
    {
        me->SetReactState(REACT_PASSIVE);
    }

    void Reset() override
    {
        _events.Reset();
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_BURNING_ACID, urand(7000, 15000));
        if (IsHeroic())
            _events.ScheduleEvent(EVENT_FIERY_WEB_SPIN, urand(5000, 15000));
    }

    void IsSummonedBy(Unit* who) override
    {
        if (who)
            _ownerGUID = who->GetGUID();
    }

    void JustDied(Unit* /*killer*/) override
    {
        me->SetCanFly(false);
        me->SetDisableGravity(false);
    }

    void SpellHit(WorldObject* /*caster*/, SpellInfo const* spellInfo) override
    {
        if (_taunted)
            return;

        if (!spellInfo->HasEffect(SPELL_EFFECT_ATTACK_ME) && !spellInfo->HasAura(SPELL_AURA_MOD_TAUNT))
            return;

        _taunted = true;
        me->SetReactState(REACT_AGGRESSIVE);

        if (Unit* owner = ObjectAccessor::GetUnit(*me, _ownerGUID))
            if (owner->GetEntry() == BOSS_BETHTILAC)
                if (Creature* filament = me->SummonCreature(NPC_SPIDERWEB_FILAMENT, owner->GetPositionX(), owner->GetPositionY(), owner->GetPositionZ(), 0.0f, TEMPSUMMON_TIMED_DESPAWN, 15000))
                {
                    filament->SetCanFly(true);
                    owner->CastSpell(filament, SPELL_SPIDERWEB_FILAMENT_ANY, true);
                }

        _events.CancelEvent(EVENT_FIERY_WEB_SPIN);
        me->InterruptNonMeleeSpells(false);
        me->RemoveAurasDueToSpell(SPELL_SPIDERWEB_FILAMENT_ANY);
        me->RemoveAurasDueToSpell(SPELL_TEMPERAMENT);
        me->SetCanFly(false);
        me->SetDisableGravity(false);
        me->GetMotionMaster()->MoveFall();
    }

    void UpdateAI(uint32 diff) override
    {
        if (!BethtilacInProgress(me))
        {
            me->DespawnOrUnsummon();
            return;
        }

        if (!UpdateVictim())
            return;

        _events.Update(diff);

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_BURNING_ACID:
                    DoCastAOE(SPELL_BURNING_ACID);
                    _events.ScheduleEvent(EVENT_BURNING_ACID, urand(7000, 15000));
                    break;
                case EVENT_FIERY_WEB_SPIN:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, BethtilacPositionSelector(true, SPELL_FIERY_WEB_SPIN)))
                        DoCast(target, SPELL_FIERY_WEB_SPIN);
                    _events.ScheduleEvent(EVENT_FIERY_WEB_SPIN, urand(25000, 30000));
                    break;
                default:
                    break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
    ObjectGuid _ownerGUID;
    bool _taunted;
};

// Drone : mange les petites araignées pour recharger Beth'tilac en énergie
struct npc_bethtilac_cinderweb_drone : public ScriptedAI
{
    npc_bethtilac_cinderweb_drone(Creature* creature) : ScriptedAI(creature)
    {
        BethtilacImmunities(me, false);
    }

    void Reset() override
    {
        DoCastSelf(SPELL_ZERO_POWER, true);
        me->SetMaxPower(POWER_MANA, 90);
        me->SetPower(POWER_MANA, 90);
        DoCastSelf(SPELL_DRONE_ENERGIZE, true);
        _events.Reset();
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_BURNING_ACID, urand(7000, 15000));
        _events.ScheduleEvent(EVENT_BOILING_SPATTER, urand(14000, 20000));
        _events.ScheduleEvent(EVENT_CHECK_TARGET, 2000);
        _events.ScheduleEvent(EVENT_CHECK_SPIDERLING, 3000);
        if (IsHeroic())
            _events.ScheduleEvent(EVENT_FIXATE, urand(12000, 15000));
    }

    void JustDied(Unit* /*killer*/) override
    {
        for (uint8 i = 0; i < 3; ++i)
            DoCastSelf(SPELL_CREATE_CHITINOUS_FRAGMENT, true);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_FIXATE:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, BethtilacPositionSelector(true, 0)))
                    {
                        me->ApplySpellImmune(0, IMMUNITY_STATE, SPELL_AURA_MOD_TAUNT, true);
                        me->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_ATTACK_ME, true);
                        ResetThreatList();
                        DoCastSelf(SPELL_FIXATE_SELF, true);
                        DoCast(target, SPELL_FIXATE, true);
                        AddThreat(target, 1000000.0f);
                        AttackStart(target);
                        _events.ScheduleEvent(EVENT_FIXATE_OFF, 10000);
                    }
                    break;
                case EVENT_FIXATE_OFF:
                    ResetThreatList();
                    me->ApplySpellImmune(0, IMMUNITY_STATE, SPELL_AURA_MOD_TAUNT, false);
                    me->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_ATTACK_ME, false);
                    _events.ScheduleEvent(EVENT_FIXATE, urand(20000, 25000));
                    break;
                case EVENT_BOILING_SPATTER:
                    DoCastSelf(SPELL_BOILING_SPATTER);
                    _events.ScheduleEvent(EVENT_BOILING_SPATTER, urand(15000, 20000));
                    break;
                case EVENT_BURNING_ACID:
                    DoCastAOE(SPELL_BURNING_ACID);
                    _events.ScheduleEvent(EVENT_BURNING_ACID, urand(10000, 15000));
                    break;
                case EVENT_CHECK_TARGET:
                    if (Unit* victim = me->GetVictim())
                        if (IsOnWeb(victim))
                            if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, BethtilacPositionSelector(true, 0)))
                                AttackStart(target);
                    _events.ScheduleEvent(EVENT_CHECK_TARGET, 2000);
                    break;
                case EVENT_CHECK_SPIDERLING:
                    if (Creature* spiderling = me->FindNearestCreature(NPC_CINDERWEB_SPIDERLING, 8.0f))
                        DoCast(spiderling, SPELL_CONSUME_DRONE, true);
                    _events.ScheduleEvent(EVENT_CHECK_SPIDERLING, 3000);
                    break;
                default:
                    break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
};

// Petite araignée : court vers le drone le plus proche (sinon le centre de la salle)
struct npc_bethtilac_cinderweb_spiderling : public ScriptedAI
{
    npc_bethtilac_cinderweb_spiderling(Creature* creature) : ScriptedAI(creature), _checkTimer(2000)
    {
        me->SetReactState(REACT_PASSIVE);
    }

    void UpdateAI(uint32 diff) override
    {
        if (_checkTimer > diff)
        {
            _checkTimer -= diff;
            return;
        }
        _checkTimer = 2000;

        Creature* drone = ObjectAccessor::GetCreature(*me, _droneGUID);
        if (drone && drone->IsAlive())
            return;

        if (Creature* target = me->FindNearestCreature(NPC_CINDERWEB_DRONE, 500.0f))
        {
            _droneGUID = target->GetGUID();
            me->GetMotionMaster()->Clear();
            me->GetMotionMaster()->MoveFollow(target, 0.0f, 0.0f);
        }
        else if (!me->isMoving())
            me->GetMotionMaster()->MovePoint(0, AddsPos[5]);
    }

private:
    ObjectGuid _droneGUID;
    uint32 _checkTimer;
};

// Couvée gorgée (héroïque) : explose au contact d'un joueur
struct npc_bethtilac_engorged_broodling : public ScriptedAI
{
    npc_bethtilac_engorged_broodling(Creature* creature) : ScriptedAI(creature), _burst(false)
    {
        BethtilacImmunities(me, true);
        me->SetReactState(REACT_PASSIVE);
        me->SetSpeedRate(MOVE_RUN, 2.0f);
    }

    void UpdateAI(uint32 /*diff*/) override
    {
        if (_burst || !me->SelectNearestPlayer(3.0f))
            return;

        _burst = true;
        DoCastAOE(SPELL_VOLATILE_BURST);
        DoCastSelf(SPELL_VOLATILE_POISON, true);
        me->DespawnOrUnsummon(30000);
    }

private:
    bool _burst;
};

// 99052 Dévastation couvante : ne touche que les joueurs restés au sol ; charge les focus de Dragonwrath
class spell_bethtilac_smoldering_devastation : public SpellScript
{
    void FilterTargets(std::list<WorldObject*>& targets)
    {
        targets.remove_if([](WorldObject* obj) { return IsOnWeb(obj); });
    }

    void HandleAfterCast()
    {
        std::list<Creature*> foci;
        GetCaster()->GetCreatureListWithEntryInGrid(foci, NPC_DULL_CHITINOUS_FOCUS, 100.0f);
        for (Creature* focus : foci)
        {
            focus->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
            focus->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
            focus->CastSpell(focus, SPELL_TRANSFORM_CHARGED_CHITINOUS_FOCUS, true);
        }
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_bethtilac_smoldering_devastation::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        AfterCast.Register(&spell_bethtilac_smoldering_devastation::HandleAfterCast);
    }
};

// 98934 / 99859 Fusée de braise : seulement les joueurs au même niveau que Beth'tilac
class spell_bethtilac_ember_flare : public SpellScript
{
    void FilterTargets(std::list<WorldObject*>& targets)
    {
        bool casterOnWeb = IsOnWeb(GetCaster());
        targets.remove_if([casterOnWeb](WorldObject* obj) { return IsOnWeb(obj) != casterOnWeb; });
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_bethtilac_ember_flare::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
    }
};

// 98471 Acide brûlant : seulement les joueurs au sol
class spell_bethtilac_burning_acid : public SpellScript
{
    void FilterTargets(std::list<WorldObject*>& targets)
    {
        targets.remove_if([](WorldObject* obj) { return IsOnWeb(obj); });
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_bethtilac_burning_acid::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
    }
};

} // namespace Firelands

using namespace Firelands;

void AddSC_boss_bethtilac()
{
    RegisterFirelandsCreatureAI(boss_bethtilac);
    RegisterFirelandsCreatureAI(npc_bethtilac_spiderweb_filament);
    RegisterFirelandsCreatureAI(npc_bethtilac_cinderweb_spinner);
    RegisterFirelandsCreatureAI(npc_bethtilac_cinderweb_drone);
    RegisterFirelandsCreatureAI(npc_bethtilac_cinderweb_spiderling);
    RegisterFirelandsCreatureAI(npc_bethtilac_engorged_broodling);
    RegisterSpellScript(spell_bethtilac_smoldering_devastation);
    RegisterSpellScript(spell_bethtilac_ember_flare);
    RegisterSpellScript(spell_bethtilac_burning_acid);
}
