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
#include "AreaBoundary.h"
#include "Containers.h"
#include "InstanceScript.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "PassiveAI.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "Vehicle.h"
#include "vortex_pinnacle.h"
#include <map>

namespace VortexPinnacle
{
enum VPTrashTexts
{
    SAY_FEIGN_DEATH = 0
};

enum VPTrashSpells
{
    // Lurking Tempest
    SPELL_LIGHTNING_BOLT                = 89105,
    SPELL_LURK                          = 85467,
    SPELL_LURK_SEARCH_PERIODIC          = 85294,
    SPELL_LURK_SEARCH_FACING_PLAYERS    = 85291,
    SPELL_LURK_SEARCH_DEATH_CHECK       = 86493,
    SPELL_LURK_SEARCH_SELECT_TARGET     = 86456,
    SPELL_LURK_RESSURECT                = 85281,
    SPELL_FEIGN_DEATH                   = 85267,

    // Young Storm Dragon
    SPELL_HEALING_WELL                  = 88201,
    SPELL_CHILLING_BLAST                = 88194,

    // Howling Gale
    SPELL_HOWLING_GALE_VISUAL_STRONG    = 85086,
    SPELL_HOWLING_GALE_KNOCKBACK_STRONG = 85159,
    SPELL_HOWLING_GALE_VISUAL_WEAK      = 85137,
    SPELL_HOWLING_GALE_KNOCKBACK_WEAK   = 85085,

    // Slipstream Landing Zone
    SPELL_GENERIC_EJECT_ALL_PASSENGERS  = 79737, // Generic Eject All Passengers - Always Allow

    // Grounding Field
    SPELL_PRISM_BEAMS                   = 87724,
    SPELL_GROUNDING_FIELD               = 87725,

    // Skyfall npc
    SPELL_SKYFALL_VISUAL                = 85719,
    SPELL_SKYFALL                       = 87850,

    // Skyfall Star npc
    SPELL_ARCANE_BARRAGE                = 87845
};

enum VPTrashEvents
{
    EVENT_NONE,

    // Young Storm Dragon
    EVENT_TAKEOFF,
    EVENT_ATTACK,
    EVENT_HEALING_WELL,
    EVENT_CHILLING_BLAST,

    // Grounding Field
    EVENT_CAST_PRISM_BEAMS,

    // Skyfall Star
    EVENT_FLY_RANDOM,

    // Slipstream Landing Zone
    EVENT_EJECT_ALL_PASSENGERS
};

enum VPTrashPoints
{
    POINT_NONE,
    POINT_RANDOM
};

// TO-DO:
// - Grounding Field npc (47085) is broken somewhere, it won't load script assigned in DB. They are summoned in
//       SummonGroundingFieldPrism() void (instance_vortex_pinnacle.cpp), same like Slipstream which acts just fine.

// 45704 - Lurking Tempest
struct npc_lurking_tempest : public NullCreatureAI
{
    npc_lurking_tempest(Creature* creature) : NullCreatureAI(creature)
    {
        me->setRegeneratingHealth(false);
    }

    void JustAppeared() override
    {
        DoCastSelf(SPELL_LURK);
        DoCastSelf(SPELL_LURK_SEARCH_PERIODIC);
    }

    void SpellHit(WorldObject* /*unit*/, SpellInfo const* spellInfo) override
    {
        if (spellInfo->Id == SPELL_FEIGN_DEATH)
            Talk(SAY_FEIGN_DEATH);
    }
};

struct npc_vp_howling_gale : public NullCreatureAI
{
    npc_vp_howling_gale(Creature* creature) : NullCreatureAI(creature) { }

    void JustEnteredCombat(Unit* /*who*/) override
    {
        me->GetThreatManager().ClearAllThreat();
        me->CombatStop(false);
    }
};

enum Slipstreams
{
    // Spells
    SPELL_SLIPSTREAM_ENTER                  = 84965,
    SPELL_SLIPSTREAM_FIRST                  = 84980,
    SPELL_SLIPSTREAM_SECOND                 = 84988,
    SPELL_SLIPSTREAM_THIRD                  = 85394,
    SPELL_SLIPSTREAM_FOURTH                 = 85397,
    SPELL_SLIPSTREAM_LAST                   = 85016,
    SPELL_SLIPSTREAM_ASAAD                  = 95911,
    SPELL_SLIPSTREAM_SHORTCUT_ALTAIRUS      = 89498,
    SPELL_SLIPSTREAM_SHORTCUT_ASAAD         = 89500,
    SPELL_SLIPSTREAM_CONTROL_VEHICLE_FIRST  = 84978,
    SPELL_SLIPSTREAM_CONTROL_VEHICLE_SECOND = 84989,
    SPELL_SLIPSTREAM_CONTROL_VEHICLE_THIRD  = 85395,
    SPELL_SLIPSTREAM_CONTROL_VEHICLE_FOURTH = 85396,
    SPELL_SLIPSTREAM_CONTROL_VEHICLE_LAST   = 85017
};

// 45455 - Slipstream
// Azimov (21/12/2026, version 3) : fonctionnement de TrinityCore cata_classic (blizzlike).
// - Le clic fait seulement monter le joueur (84965).
// - Une fois le joueur assis, le Slipstream lui lance, 500 ms plus tard, le sort de son étape (84980, 84988, 85394, 85397,
//   85016, ou 89498 / 89500 / 95911 pour les raccourcis) ; ce sort fait passer le joueur au Slipstream suivant.
// Avant : le premier sort était lancé dès le clic, avant que le joueur soit assis, et les étapes suivantes étaient
// choisies d'après les auras présentes sur le Slipstream (plusieurs joueurs = plusieurs sorts) et lancées sans délai :
// le saut échouait ou repartait sur le mauvais Slipstream, et le joueur restait bloqué dans le courant.
struct npc_slipstream : public NullCreatureAI
{
    npc_slipstream(Creature* creature) : NullCreatureAI(creature), _instance(me->GetInstanceScript())
    {
        me->SetExtraUnitMovementFlags(MOVEMENTFLAG2_NO_STRAFE | MOVEMENTFLAG2_NO_JUMPING);
    }

    // numéro de Slipstream (DATA_SLIPSTREAM_*) de cette créature, 0 si inconnue
    uint32 Slot() const
    {
        if (!_instance)
            return 0;
        for (uint32 slot = DATA_SLIPSTREAM_ERTAN_1; slot <= DATA_SLIPSTREAM_ENTRANCE_2; ++slot)
            if (_instance->GetGuidData(slot) == me->GetGUID())
                return slot;
        return 0;
    }

    // sort de l'étape : il fait passer le passager au Slipstream suivant (ou à la zone d'arrivée)
    static uint32 ChainSpell(uint32 slot)
    {
        switch (slot)
        {
            case DATA_SLIPSTREAM_ERTAN_1:     return SPELL_SLIPSTREAM_FIRST;
            case DATA_SLIPSTREAM_ERTAN_2:     return SPELL_SLIPSTREAM_SECOND;
            case DATA_SLIPSTREAM_ERTAN_3:     return SPELL_SLIPSTREAM_LAST;
            case DATA_SLIPSTREAM_ALTAIRUS_1:  return SPELL_SLIPSTREAM_FIRST;
            case DATA_SLIPSTREAM_ALTAIRUS_2:  return SPELL_SLIPSTREAM_SECOND;
            case DATA_SLIPSTREAM_ALTAIRUS_3:  return SPELL_SLIPSTREAM_THIRD;
            case DATA_SLIPSTREAM_ALTAIRUS_4:  return SPELL_SLIPSTREAM_FOURTH;
            case DATA_SLIPSTREAM_ALTAIRUS_5:  return SPELL_SLIPSTREAM_LAST;
            case DATA_SLIPSTREAM_ASAAD_1:     return SPELL_SLIPSTREAM_ASAAD;
            case DATA_SLIPSTREAM_ENTRANCE_1:  return SPELL_SLIPSTREAM_SHORTCUT_ALTAIRUS;
            case DATA_SLIPSTREAM_ENTRANCE_2:  return SPELL_SLIPSTREAM_SHORTCUT_ASAAD;
            default:                          return 0;
        }
    }

    void OnSpellClick(Unit* clicker, bool& result) override
    {
        if (!clicker || !_instance || !ChainSpell(Slot()))
            return;

        clicker->CastSpell(me, SPELL_SLIPSTREAM_ENTER);
        result = true;
    }

    void PassengerBoarded(Unit* who, int8 /*seatId*/, bool apply) override
    {
        if (!apply || !who || who->GetTypeId() != TYPEID_PLAYER)
            return;

        uint32 const spellId = ChainSpell(Slot());
        if (!spellId)
            return;

        // le sort de l'étape est lancé un peu après l'arrivée sur le siège
        me->m_Events.AddEventAtOffset([caster = me, playerGuid = who->GetGUID(), spellId]()
        {
            if (Player* player = ObjectAccessor::FindPlayer(playerGuid))
                if (player->IsOnVehicle(caster))
                    caster->CastSpell(player, spellId);
        }, 500ms);
    }

private:
    InstanceScript* _instance;
};

// 45504 - Slipstream Landing Zone (can be converted to SAI later, whatever masters say)
struct npc_slipstream_landing_zone : public ScriptedAI
{
    npc_slipstream_landing_zone(Creature* creature) : ScriptedAI(creature)
    {
        me->SetDisableGravity(true);
        me->SetExtraUnitMovementFlags(MOVEMENTFLAG2_NO_STRAFE | MOVEMENTFLAG2_NO_JUMPING);
    }

    void PassengerBoarded(Unit* who, int8 /*seatId*/, bool apply) override
    {
        // chaque joueur qui arrive repousse l'éjection : tout le groupe est éjecté ensemble (blizzlike)
        if (who && apply)
            _events.RescheduleEvent(EVENT_EJECT_ALL_PASSENGERS, 2s);
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_EJECT_ALL_PASSENGERS:
                    DoCast(me, SPELL_GENERIC_EJECT_ALL_PASSENGERS);
                    _events.ScheduleEvent(EVENT_EJECT_ALL_PASSENGERS + 100, 1s);   // Azimov : secours si le sort échoue
                    break;
                case EVENT_EJECT_ALL_PASSENGERS + 100:
                    if (Vehicle* kit = me->GetVehicleKit())
                        if (kit->GetAvailableSeatCount() < kit->Seats.size())
                            kit->RemoveAllPassengers();
                    break;
                default:
                    break;
            }
        }
    }

private:
    EventMap _events;
};

// 45919 - Young Storm Dragon
struct npc_vp_young_storm_dragon : public ScriptedAI
{
    npc_vp_young_storm_dragon(Creature* creature) : ScriptedAI(creature) { }

    void Reset() override
    {
        me->SetReactState(REACT_AGGRESSIVE);
        _events.Reset();
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        _EnterEvadeMode();
        me->SetHover(false);
        ScriptedAI::EnterEvadeMode(why);
    }

    void JustEngagedWith(Unit* /*target*/) override
    {
        me->AttackStop();
        me->SetReactState(REACT_PASSIVE);
        _events.ScheduleEvent(EVENT_HEALING_WELL, 1ms);
        _events.ScheduleEvent(EVENT_TAKEOFF, 2s + 800ms);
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
                case EVENT_TAKEOFF:
                {
                    me->SetHover(true);
                    _events.ScheduleEvent(EVENT_ATTACK, 3s);
                    break;
                }
                case EVENT_ATTACK:
                    me->SetReactState(REACT_AGGRESSIVE);
                    _events.RescheduleEvent(EVENT_CHILLING_BLAST, 14s);
                    _events.RescheduleEvent(EVENT_HEALING_WELL, 15s);
                    break;
                case EVENT_CHILLING_BLAST:
                    DoCastVictim(SPELL_CHILLING_BLAST);
                    _events.Repeat(14s);
                    break;
                case EVENT_HEALING_WELL:
                    DoCast(me, SPELL_HEALING_WELL);
                    _events.Repeat(15s);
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

// 47085 - Grounding Field
struct npc_grounding_field : public ScriptedAI
{
    npc_grounding_field(Creature* creature) : ScriptedAI(creature) { }

    void DoAction(int32 action) override
    {
        if (action != ACTION_GROUNDING_FIELD_TOP)
            return;

        DoCast(me, SPELL_GROUNDING_FIELD);
        _events.ScheduleEvent(EVENT_CAST_PRISM_BEAMS, 5s);
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_CAST_PRISM_BEAMS:
                    me->CastStop();
                    DoCast(me, SPELL_PRISM_BEAMS);
                    _events.Repeat(5s);
                    break;
                default:
                    break;
            }
        }
    }
private:
    EventMap _events;
};

// 45981 - Skyfall
struct npc_skyfall : public ScriptedAI
{
    npc_skyfall(Creature* creature) : ScriptedAI(creature), _deadStarsCounter(0) { }

    void Reset() override
    {
        me->SetReactState(REACT_AGGRESSIVE);
        DoCastSelf(SPELL_SKYFALL_VISUAL);
    }

    void JustEngagedWith(Unit* /*target*/) override
    {
        me->SetReactState(REACT_PASSIVE);
        DoCastSelf(SPELL_SKYFALL);
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_SKYFALL_STAR_DEAD)
        {
            _deadStarsCounter++;
            if (_deadStarsCounter == 8)
                me->DespawnOrUnsummon();
        }
    }

    void UpdateAI(uint32 /*diff*/) override
    {
    }
private:
    uint8 _deadStarsCounter;
};

// 45932 - Skyfall Star
struct npc_skyfall_star : public CreatureAI
{
    npc_skyfall_star(Creature* creature) : CreatureAI(creature) {  }

    void Reset() override
    {
        me->SetReactState(REACT_AGGRESSIVE);
        _events.Reset();
    }

    void JustEngagedWith(Unit* /*target*/) override
    {
        me->SetReactState(REACT_PASSIVE);
        DoCast(me, SPELL_ARCANE_BARRAGE);
        _events.ScheduleEvent(EVENT_FLY_RANDOM, 1ms);
    }

    void JustDied(Unit* /*killer*/) override
    {
        if (Creature * skyfall = me->FindNearestCreature(NPC_SKYFALL, 100.0f, true))
            skyfall->AI()->DoAction(ACTION_SKYFALL_STAR_DEAD);
        me->DespawnOrUnsummon();
    }

    void MovementInform(uint32 movementType, uint32 pointId) override
    {
        if (movementType == POINT_MOTION_TYPE || pointId == POINT_RANDOM)
            _events.ScheduleEvent(EVENT_FLY_RANDOM, 1s);
    };

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);

        uint32 eventId = _events.ExecuteEvent();
        if (!eventId || eventId != EVENT_FLY_RANDOM)
            return;

        // Fly to random near position.
        Position pos = me->GetRandomNearPosition(10.0f);
        pos.m_positionZ += frand(4.0f, 6.0f);
        me->GetMotionMaster()->MovePoint(POINT_RANDOM, pos);
    }

private:
    EventMap _events;
};

enum CatchFall
{
    SPELL_CATCH_FALL_SUMMON = 89522,
    SPELL_CATCH_FALL_TRIGGERED = 89525,
    SPELL_SLIPSTREAM_DUMMY = 85063
};

struct npc_vp_catch_fall : public NullCreatureAI
{
    npc_vp_catch_fall(Creature* creature) : NullCreatureAI(creature) { }

    void PassengerBoarded(Unit* who, int8 /*seatId*/, bool apply) override
    {
        if (apply)
            who->m_Events.AddEventAtOffset([who]()
                {
                    if (Creature * vehicle = who->GetVehicleCreatureBase())
                        vehicle->CastSpell(who, SPELL_CATCH_FALL_TRIGGERED, true);
                }, 6s);
        else
            me->DespawnOrUnsummon(400ms);

        who->SetDisableGravity(apply, true);
    }
};

// 85294 - Lurk Search
class spell_vp_lurk_search_periodic : public AuraScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
            {
                SPELL_LURK_SEARCH_FACING_PLAYERS,
                SPELL_LURK_SEARCH_SELECT_TARGET,
                SPELL_LURK_SEARCH_DEATH_CHECK
            });
    }

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        Unit* target = GetTarget();
        if (!target->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_PREVENT_EMOTES_FROM_CHAT_TEXT))
        {
            target->CastSpell(target, SPELL_LURK_SEARCH_FACING_PLAYERS, true);
            target->CastSpell(target, SPELL_LURK_SEARCH_SELECT_TARGET, true);
        }
        else
            target->CastSpell(target, SPELL_LURK_SEARCH_DEATH_CHECK, true);

        target->GetThreatManager().ClearAllThreat();
        target->ClearInCombat();
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_vp_lurk_search_periodic::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
    }
};

class spell_vp_lurk_search : public SpellScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
            {
                SPELL_LURK_SEARCH_FACING_PLAYERS,
                SPELL_LURK_SEARCH_DEATH_CHECK,
                SPELL_LURK_SEARCH_SELECT_TARGET,
                SPELL_LURK_RESSURECT
            });
    }

    void FilterTargets(std::list<WorldObject*>& targets)
    {
        if (targets.empty())
            return;

        Unit* caster = GetCaster();

        switch (GetSpellInfo()->Id)
        {
            case SPELL_LURK_SEARCH_FACING_PLAYERS:
                targets.remove_if([caster](WorldObject const* target)->bool
                {
                    return !target->HasInArc(float(M_PI), caster);
                });

                if (!caster->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_PREVENT_EMOTES_FROM_CHAT_TEXT) && !targets.empty())
                    caster->CastSpell(caster, SPELL_FEIGN_DEATH);
                break;
            case SPELL_LURK_SEARCH_DEATH_CHECK:
                targets.remove_if([caster](WorldObject const* target)->bool
                {
                    return !target->HasInArc(float(M_PI), caster);
                });

                if (caster->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_PREVENT_EMOTES_FROM_CHAT_TEXT) && targets.empty() && !caster->HasAura(SPELL_LURK_RESSURECT, caster->GetGUID()))
                    caster->CastSpell(caster, SPELL_LURK_RESSURECT);
                break;
            case SPELL_LURK_SEARCH_SELECT_TARGET:
            {
                targets.remove_if([caster](WorldObject const* target)->bool
                {
                    return target->HasInArc(float(M_PI), caster);
                });

                if (targets.size() > 1)
                    Trinity::Containers::RandomResize(targets, 1);
                break;
            }
            default:
                break;
        }
    }

    void HandleLightningBolt(SpellEffIndex /*effIndex*/)
    {
        if (GetSpellInfo()->Id != SPELL_LURK_SEARCH_SELECT_TARGET)
            return;

        Unit* caster = GetCaster();
        if (!caster || caster->HasUnitState(UNIT_STATE_CASTING))
            return;

        caster->CastSpell(GetHitUnit(), SPELL_LIGHTNING_BOLT);
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_vp_lurk_search::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        OnEffectHitTarget.Register(&spell_vp_lurk_search::HandleLightningBolt, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 85267 - Feign Death
class spell_vp_feign_death : public SpellScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_LURK });
    }

    void HandleScriptEffect(SpellEffIndex /*effIndex*/)
    {
        GetHitUnit()->RemoveAurasDueToSpell(SPELL_LURK);
    }

    void Register() override
    {
        OnEffectHitTarget.Register(&spell_vp_feign_death::HandleScriptEffect, EFFECT_2, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

class spell_vp_feign_death_AuraScript : public AuraScript
{
    void AfterApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_PREVENT_EMOTES_FROM_CHAT_TEXT);
    }

    void AfterRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_PREVENT_EMOTES_FROM_CHAT_TEXT);
    }

    void Register() override
    {
        AfterEffectApply.Register(&spell_vp_feign_death_AuraScript::AfterApply, EFFECT_0, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove.Register(&spell_vp_feign_death_AuraScript::AfterRemove, EFFECT_0, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
    }
};

// 85281 - Lurk Ressurect
class spell_vp_lurk_ressurect : public AuraScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_LURK });
    }

    void AfterRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        target->RemoveAurasDueToSpell(aurEff->GetAmount());
        target->CastSpell(target, SPELL_LURK);
    }

    void Register() override
    {
        AfterEffectRemove.Register(&spell_vp_lurk_ressurect::AfterRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 85084 - Howling Gale
class spell_vp_howling_gale : public AuraScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
            {
                SPELL_HOWLING_GALE_VISUAL_STRONG,
                SPELL_HOWLING_GALE_KNOCKBACK_STRONG,
                SPELL_HOWLING_GALE_VISUAL_WEAK,
                SPELL_HOWLING_GALE_KNOCKBACK_WEAK
            });
    }

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        _inactiveTicks = 20;
        _weakTicks = 10;
    }

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        PreventDefaultAction();
        Unit* caster = GetTarget();
        if (_inactiveTicks > 0)
        {
            --_inactiveTicks;
            return;
        }

        if (_weakTicks > 0)
        {
            --_weakTicks;
            caster->CastSpell(caster, SPELL_HOWLING_GALE_VISUAL_WEAK);
            caster->CastSpell(caster, SPELL_HOWLING_GALE_KNOCKBACK_WEAK);
        }
        else
        {
            caster->CastSpell(caster, SPELL_HOWLING_GALE_VISUAL_STRONG);
            caster->CastSpell(caster, SPELL_HOWLING_GALE_KNOCKBACK_STRONG);
        }
    }

    void Register() override
    {
        OnEffectProc.Register(&spell_vp_howling_gale::HandleProc, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
        OnEffectPeriodic.Register(&spell_vp_howling_gale::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
    }
private:
    uint8 _inactiveTicks = 0;
    uint8 _weakTicks = 0;
};

// 85159, 85085 - Howling Gale
class spell_vp_howling_gale_knockback : public AuraScript
{
    void AfterApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->ModifyAuraState(AURA_STATE_UNKNOWN22, true);
    }

    void AfterRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->ModifyAuraState(AURA_STATE_UNKNOWN22, false);
    }

    void Register() override
    {
        OnEffectApply.Register(&spell_vp_howling_gale_knockback::AfterApply, EFFECT_1, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove.Register(&spell_vp_howling_gale_knockback::AfterRemove, EFFECT_1, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 84978, 84989, 85395, 85396, 85017 - Slipstream
// Azimov : la cible dépend du Slipstream sur lequel se trouve le joueur (comme cata_classic), plus de l'identifiant du sort
class spell_slipstream : public SpellScript
{
    bool Load() override
    {
        InstanceScript* instance = GetCaster()->GetInstanceScript();
        Creature const* vehicle = GetCaster()->GetVehicleCreatureBase();
        if (!instance || !vehicle)
            return false;

        for (uint32 slot = DATA_SLIPSTREAM_ERTAN_1; slot <= DATA_SLIPSTREAM_ENTRANCE_2; ++slot)
            if (instance->GetGuidData(slot) == vehicle->GetGUID())
            {
                _slot = slot;
                break;
            }
        return _slot != 0;
    }

    void SetTarget(WorldObject*& target)
    {
        InstanceScript* instance = GetCaster()->GetInstanceScript();
        Creature* vehicle = GetCaster()->GetVehicleCreatureBase();
        if (!instance || !vehicle)
            return;

        uint32 next = 0;
        switch (_slot)
        {
            case DATA_SLIPSTREAM_ERTAN_1:    next = DATA_SLIPSTREAM_ERTAN_2;    break;
            case DATA_SLIPSTREAM_ERTAN_2:    next = DATA_SLIPSTREAM_ERTAN_3;    break;
            case DATA_SLIPSTREAM_ALTAIRUS_1: next = DATA_SLIPSTREAM_ALTAIRUS_2; break;
            case DATA_SLIPSTREAM_ALTAIRUS_2: next = DATA_SLIPSTREAM_ALTAIRUS_3; break;
            case DATA_SLIPSTREAM_ALTAIRUS_3: next = DATA_SLIPSTREAM_ALTAIRUS_4; break;
            case DATA_SLIPSTREAM_ALTAIRUS_4: next = DATA_SLIPSTREAM_ALTAIRUS_5; break;
            case DATA_SLIPSTREAM_ERTAN_3:
            case DATA_SLIPSTREAM_ALTAIRUS_5:
                // dernière étape : la zone d'arrivée de ce trajet
                if (Creature* landingZone = vehicle->FindNearestCreature(NPC_SLIPSTREAM_LANDING_ZONE, 200.0f))
                    target = landingZone;
                return;
            default:
                return;
        }

        if (Creature* slipstream = instance->GetCreature(next))
            target = slipstream;
    }

    void Register() override
    {
        OnObjectTargetSelect.Register(&spell_slipstream::SetTarget, EFFECT_0, TARGET_UNIT_NEARBY_ENTRY);
    }

private:
    uint32 _slot = 0;
};

// 87726 - Grounding Field
class spell_grounding_field : public SpellScript
{
    void GetNearbyGroundFields()
    {
        std::list<Creature*> groundingFields;
        GetCaster()->GetCreatureListWithEntryInGrid(groundingFields, NPC_GROUNDING_FIELD, 60.0f);

        if (groundingFields.size() < 3)
            prevent = true;

        int count = 0;
        for (Creature* groundingField : groundingFields)
        {
            if (GetCaster()->GetGUID() == groundingField->GetGUID())
                continue;

            GroundFieldPositions[count++] = groundingField->GetPosition();
            if (count == 3)
                break;
        }
    }

    void FilterTargets(std::list<WorldObject*>& targets)
    {
        TriangleBoundary triangle(GroundFieldPositions[0], GroundFieldPositions[1], GroundFieldPositions[2], true);
        targets.remove_if([&](WorldObject* target)
            {
                return triangle.IsWithinBoundary(target);
            });
    }

    void Register() override
    {
        BeforeCast.Register(&spell_grounding_field::GetNearbyGroundFields);
        OnObjectAreaTargetSelect.Register(&spell_grounding_field::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENTRY);
    }
private:
    bool prevent = false;
    Position GroundFieldPositions[3];
};

// 87850 - Skyfall
class spell_skyfall : public SpellScript
{
    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        if (!caster || !caster->GetVictim())
            return;

        if (Creature* creature = GetHitCreature())
            creature->EngageWithTarget(caster->GetVictim());
    }

    void Register() override
    {
        OnEffectHitTarget.Register(&spell_skyfall::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 88201 - Healing Well
class spell_vp_healing_well : public SpellScript
{
    void SetDest(SpellDestination& dest)
    {
        float offset = GetCaster()->GetFloorZ() - GetCaster()->GetPositionZ();
        dest.RelocateOffset({ 0.0f, 0.0f, offset, 0.0f });
    }

    void Register()
    {
        OnDestinationTargetSelect.Register(&spell_vp_healing_well::SetDest, EFFECT_0, TARGET_DEST_CASTER);
    }
};

Position const EntranceTeleportPos = { -361.0174f,  -6.359375f, 632.7807f, 0.0f };
Position const AltairusTeleportPos = { -906.08f,    -176.514f,  664.5053f, 0.0f };
Position const AsaadTeleportPos = { -1193.67f,   472.835f,   634.8653f, 0.0f };

class spell_vp_catch_fall : public SpellScript
{
    void SetDest(SpellDestination& dest)
    {
        float z = GetCaster()->GetPositionZ();
        float zOffset = 644.926f - z;

        if (z > 680.0f)
            zOffset = 733.072f - z;
        else if (z > 640.0f)
            zOffset = 649.714f - z;

        dest.RelocateOffset({ 0.0f, 0.0f, zOffset, 0.0f });
    }

    void Register()
    {
        OnDestinationTargetSelect.Register(&spell_vp_catch_fall::SetDest, EFFECT_0, TARGET_DEST_CASTER);
    }
};

class at_vp_catch_fall : public AreaTriggerScript
{
public:
    at_vp_catch_fall() : AreaTriggerScript("at_vp_catch_fall") { }

    bool OnTrigger(Player* player, AreaTriggerEntry const* /*areaTrigger*/)
    {
        if (player->HasAura(SPELL_SLIPSTREAM_DUMMY))
            return false;

        player->CastSpell(player, SPELL_CATCH_FALL_SUMMON, true);

        return true;
    }
};
}

void AddSC_vortex_pinnacle()
{
    using namespace VortexPinnacle;
    RegisterVortexPinnacleCreatureAI(npc_lurking_tempest);
    RegisterVortexPinnacleCreatureAI(npc_vp_howling_gale);
    RegisterVortexPinnacleCreatureAI(npc_slipstream);
    RegisterVortexPinnacleCreatureAI(npc_slipstream_landing_zone);
    RegisterVortexPinnacleCreatureAI(npc_vp_young_storm_dragon);
    RegisterVortexPinnacleCreatureAI(npc_vp_catch_fall);
    RegisterVortexPinnacleCreatureAI(npc_grounding_field);
    RegisterVortexPinnacleCreatureAI(npc_skyfall);
    RegisterVortexPinnacleCreatureAI(npc_skyfall_star);
    RegisterSpellScript(spell_vp_lurk_search_periodic);
    RegisterSpellScript(spell_vp_lurk_search);
    RegisterSpellAndAuraScriptPair(spell_vp_feign_death, spell_vp_feign_death_AuraScript);
    RegisterSpellScript(spell_vp_lurk_ressurect);
    RegisterSpellScript(spell_vp_howling_gale);
    RegisterSpellScript(spell_vp_howling_gale_knockback);
    RegisterSpellScript(spell_slipstream);
    RegisterSpellScript(spell_grounding_field);
    RegisterSpellScript(spell_skyfall);
    RegisterSpellScript(spell_vp_healing_well);
    RegisterSpellScript(spell_vp_catch_fall);
    new at_vp_catch_fall();
}
