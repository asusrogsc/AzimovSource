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

// Azimov : Shannox (Terres de Feu), porté et adapté depuis AshamaneCore (boss_shannox.cpp)

#include "ScriptMgr.h"
#include "firelands.h"
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "TemporarySummon.h"

namespace Firelands
{

enum ShannoxTexts
{
    SAY_AGGRO           = 0,
    SAY_DEATH           = 1,
    SAY_SPEAR           = 2,
    SAY_DOG             = 3,
    SAY_RIPLIMB         = 4,
    SAY_RAGEFACE        = 5,
    SAY_MAGMA_RUPTURE   = 6,
    SAY_KILL            = 7,
    SAY_SPAWN           = 8,
};

enum ShannoxSpells
{
    // Shannox
    SPELL_BERSERK                   = 26662,
    SPELL_ARCING_SLASH              = 99931,
    SPELL_HURL_SPEAR_SUMMON         = 99978,
    SPELL_HURL_SPEAR_DMG            = 100002,
    SPELL_SPEAR_TARGET              = 99988,
    SPELL_SPEAR_VISUAL              = 100005,
    SPELL_FETCH_SPEAR               = 100026,
    SPELL_MAGMA_RUPTURE             = 99840,
    SPELL_MAGMA_RUPTURE_MISSILE     = 99841,
    SPELL_MAGMA_FLARE               = 100495,
    SPELL_FRENZY                    = 100522,
    SPELL_THROW_IMMOLATION_TRAP     = 99839,
    SPELL_IMMOLATION_TRAP_DMG       = 99838,
    SPELL_THROW_CRYSTAL_PRISON_TRAP = 99836,
    SPELL_CRYSTAL_PRISON_TRAP       = 99837,

    // Riplimb
    SPELL_LIMB_RIP                  = 99832,
    SPELL_DOGGED_DETERMINATION      = 101111,

    // Rageface
    SPELL_FACE_RAGE                 = 99945,
    SPELL_FACE_RAGE_JUMP_DMG        = 99947,
    SPELL_FACE_RAGE_DUMMY_10N       = 100129,
    SPELL_FACE_RAGE_DUMMY_25N       = 101212,
    SPELL_FACE_RAGE_DUMMY_10H       = 101213,
    SPELL_FACE_RAGE_DUMMY_25H       = 101214,
    SPELL_RAGE                      = 100415,

    // Communs
    SPELL_SEPARATION_ANXIETY        = 99835,
    SPELL_FEEDING_FRENZY            = 100655,
    SPELL_FRENZIED_DEVOTION         = 100064,
    SPELL_WARY_10N                  = 100167,
    SPELL_WARY_25N                  = 101215,
    SPELL_WARY_10H                  = 101216,
    SPELL_WARY_25H                  = 101217,

    // Dragonwrath (quête légendaire)
    SPELL_CREATE_EMBERSTONE_FRAGMENT         = 100518,
    SPELL_TRANSFORM_CHARGED_EMBERSTONE_FOCUS = 100496,
};

enum ShannoxEvents
{
    EVENT_BERSERK = 1,
    EVENT_ARCING_SLASH,
    EVENT_IMMOLATION_TRAP,
    EVENT_CRYSTAL_PRISON_TRAP,
    EVENT_HURL_SPEAR,
    EVENT_MAGMA_RUPTURE,
    EVENT_MAGMA_RUPTURE_SPIRAL,
    EVENT_SEPARATION_ANXIETY,
    EVENT_CHECK_COMBAT,
    EVENT_LIMB_RIP,
    EVENT_FETCH_SPEAR,
    EVENT_RESURRECT,
    EVENT_FACE_RAGE,
    EVENT_CHANGE_TARGET,
};

enum ShannoxNpcs
{
    NPC_RIPLIMB                 = 53694,
    NPC_RAGEFACE                = 53695,
    NPC_SPEAR_OF_SHANNOX        = 53752,
    NPC_CRYSTAL_PRISON_TRAP     = 53713,
    NPC_CRYSTAL_PRISON          = 53819,
    NPC_IMMOLATION_TRAP         = 53724,
    NPC_DULL_EMBERSTONE_FOCUS   = 53968,
};

enum ShannoxMisc
{
    ACTION_HURL_SPEAR       = 1,
    ACTION_RESURRECT        = 2,
    POINT_SPEAR_OF_SHANNOX  = 3,
    DATA_TRAPPED_PLAYER     = 4,
    DATA_TRAPPED_DOG        = 5,
};

enum ShannoxAreas
{
    AREA_1 = 5764,
    AREA_2 = 5821,
    AREA_3 = 5766,
    AREA_4 = 5791,
    AREA_5 = 5765,
};

static bool IsWary(Unit const* unit)
{
    return unit->HasAura(SPELL_WARY_10N) || unit->HasAura(SPELL_WARY_25N) || unit->HasAura(SPELL_WARY_10H) || unit->HasAura(SPELL_WARY_25H);
}

static void DoImmunities(Creature* me, bool dog)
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
    if (dog)
    {
        me->ApplySpellImmune(0, IMMUNITY_STATE, SPELL_AURA_MOD_TAUNT, true);
        me->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_ATTACK_ME, true);
    }
}

// Spirale de Rupture de magma : 3 tours, 20 points par tour
static void CastMagmaSpiral(Unit* caster, WorldObject* center)
{
    for (uint8 i = 0; i < 60; ++i)
    {
        Position pos = center->GetNearPosition(15.0f + i * 0.75f, float(M_PI) * i / 10.0f);
        pos.m_positionZ = center->GetMap()->GetHeight(center->GetPhaseShift(), pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(), true, MAX_HEIGHT);
        caster->CastSpell(pos, SPELL_MAGMA_RUPTURE_MISSILE, true);
    }
}

Position const DogOffset[2] =
{
    { -153.604f, 198.994f, 46.174f, 3.68f }, // Riplimb (position AshamaneCore, non utilisée si Shannox est ailleurs)
    { -145.179f, 184.976f, 46.168f, 3.34f }  // Rageface
};

// Patrouille en boucle : point d'apparition, points .gps relevés en jeu, puis retour au départ
Position const ShannoxPatrol[] =
{
    { -174.85141f, -301.92270f, 57.909206f },
    { -205.37508f, -219.89580f, 54.416191f },
    { -263.58206f, -153.24693f, 51.838982f },
    { -318.65356f,  -53.95564f, 46.157623f },
    { -318.57095f,   64.61957f, 46.158669f },
    { -194.20815f,  164.64806f, 46.799908f },
    {   16.20749f,  171.24602f, 46.159447f },
    {  -61.05356f,  -63.12384f, 57.597881f },
    {  -71.79469f,  -87.29095f, 56.839954f },
};
uint32 const POINT_PATROL = 100;

static Creature* GetShannox(Creature* me)
{
    if (InstanceScript* instance = me->GetInstanceScript())
        if (Creature* shannox = instance->GetCreature(DATA_SHANNOX))
            return shannox;
    return me->FindNearestCreature(BOSS_SHANNOX, 300.0f);
}

struct boss_shannox : public BossAI
{
    boss_shannox(Creature* creature) : BossAI(creature, DATA_SHANNOX), _intro(false), _riplimbDead(false), _ragefaceDead(false), _frenzy(false)
    {
        DoImmunities(me, false);
        me->setActive(true);
        _areas.fill(false);
    }

    bool AllowAchieve() const
    {
        for (bool b : _areas)
            if (!b)
                return false;
        return true;
    }

    void Reset() override
    {
        _Reset();
        _riplimbDead = false;
        _ragefaceDead = false;
        _frenzy = false;
        _areas.fill(false);
        _patrolIndex = 0;
        _patrolTimer = 3000;

        // les chiens accompagnent Shannox, à gauche et à droite
        if (Creature* riplimb = me->SummonCreature(NPC_RIPLIMB, me->GetNearPosition(5.0f, float(M_PI) / 2)))
            riplimb->GetMotionMaster()->MoveFollow(me, 5.0f, float(M_PI) / 2);
        if (Creature* rageface = me->SummonCreature(NPC_RAGEFACE, me->GetNearPosition(5.0f, -float(M_PI) / 2)))
            rageface->GetMotionMaster()->MoveFollow(me, 5.0f, -float(M_PI) / 2);
    }

    void MoveInLineOfSight(Unit* who) override
    {
        if (!_intro && who->GetTypeId() == TYPEID_PLAYER && me->GetDistance2d(who) < 100.0f && !who->ToPlayer()->IsGameMaster())
        {
            _intro = true;
            Talk(SAY_SPAWN);
        }
        BossAI::MoveInLineOfSight(who);
    }

    void DamageTaken(Unit* attacker, uint32& damage) override
    {
        if (attacker == me)
            damage = 0;
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type == POINT_MOTION_TYPE && id >= POINT_PATROL && !me->IsInCombat())
            _patrolTimer = 1000;
    }

    void UpdatePatrol(uint32 diff)
    {
        if (!_patrolTimer)
            return;
        if (_patrolTimer > diff)
        {
            _patrolTimer -= diff;
            return;
        }
        _patrolTimer = 0;

        uint8 const count = uint8(std::size(ShannoxPatrol));
        if (count < 2)
            return;
        _patrolIndex = uint8((_patrolIndex + 1) % count);

        me->SetWalk(true);
        me->GetMotionMaster()->MovePoint(POINT_PATROL + _patrolIndex, ShannoxPatrol[_patrolIndex]);
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_RESURRECT)
        {
            _riplimbDead = false;
            events.CancelEvent(EVENT_MAGMA_RUPTURE);
            events.ScheduleEvent(EVENT_HURL_SPEAR, urand(5000, 10000));
        }
    }

    void SummonedCreatureDies(Creature* summon, Unit* killer) override
    {
        BossAI::SummonedCreatureDies(summon, killer);
        if (summon->GetEntry() == NPC_RIPLIMB)
        {
            _riplimbDead = true;
            Talk(SAY_RIPLIMB);
            if (!IsHeroic())
                DoCastSelf(SPELL_FRENZY, true);
            events.CancelEvent(EVENT_HURL_SPEAR);
            events.ScheduleEvent(EVENT_MAGMA_RUPTURE, urand(5000, 15000));
        }
        else if (summon->GetEntry() == NPC_RAGEFACE)
        {
            _ragefaceDead = true;
            Talk(SAY_RAGEFACE);
            if (!IsHeroic())
                DoCastSelf(SPELL_FRENZY, true);
        }
    }

    void JustEngagedWith(Unit* who) override
    {
        BossAI::JustEngagedWith(who);
        _patrolTimer = 0;
        me->SetWalk(false);
        Talk(SAY_AGGRO);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me);
        PullDogs();

        _areas.fill(false);
        events.ScheduleEvent(EVENT_BERSERK, 10 * MINUTE * IN_MILLISECONDS);
        events.ScheduleEvent(EVENT_HURL_SPEAR, 15000);
        events.ScheduleEvent(EVENT_SEPARATION_ANXIETY, 2000);
        events.ScheduleEvent(EVENT_IMMOLATION_TRAP, urand(10000, 20000));
        events.ScheduleEvent(EVENT_CRYSTAL_PRISON_TRAP, urand(10000, 25500));
        events.ScheduleEvent(EVENT_ARCING_SLASH, urand(10000, 12000));
        events.ScheduleEvent(EVENT_CHECK_COMBAT, 5000);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        BossAI::EnterEvadeMode(why);
    }

    void JustDied(Unit* /*killer*/) override
    {
        _JustDied();
        Talk(SAY_DEATH);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
    }

    void KilledUnit(Unit* who) override
    {
        if (who->GetTypeId() == TYPEID_PLAYER)
            Talk(SAY_KILL);
    }

    void JustSummoned(Creature* summon) override
    {
        BossAI::JustSummoned(summon);

        switch (summon->GetEntry())
        {
            case NPC_RIPLIMB:
                _riplimbGUID = summon->GetGUID();
                break;
            case NPC_RAGEFACE:
                _ragefaceGUID = summon->GetGUID();
                break;
            case NPC_SPEAR_OF_SHANNOX:
                Talk(SAY_SPEAR);
                DoCast(summon, SPELL_HURL_SPEAR_DMG);
                break;
            default:
                break;
        }
    }

    Creature* GetDog(bool riplimb) const
    {
        Creature* dog = ObjectAccessor::GetCreature(*me, riplimb ? _riplimbGUID : _ragefaceGUID);
        return (dog && dog->IsAlive()) ? dog : nullptr;
    }

    void PullDogs()
    {
        for (bool r : { true, false })
            if (Creature* dog = GetDog(r))
                if (!dog->IsInCombat() && !dog->IsInEvadeMode())
                    DoZoneInCombat(dog);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!me->IsInCombat())
            UpdatePatrol(diff);

        if (!UpdateVictim())
            return;

        switch (me->GetAreaId())
        {
            case AREA_1: _areas[0] = true; break;
            case AREA_2: _areas[1] = true; break;
            case AREA_3: _areas[2] = true; break;
            case AREA_4: _areas[3] = true; break;
            case AREA_5: _areas[4] = true; break;
            default: break;
        }

        events.Update(diff);

        if (!IsHeroic() && !_frenzy && me->HealthBelowPct(30))
        {
            _frenzy = true;
            for (bool r : { true, false })
                if (Creature* dog = GetDog(r))
                    dog->CastSpell(dog, SPELL_FRENZIED_DEVOTION, true);
        }

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_CHECK_COMBAT:
                    PullDogs();
                    events.ScheduleEvent(EVENT_CHECK_COMBAT, 5000);
                    break;
                case EVENT_SEPARATION_ANXIETY:
                    for (bool r : { true, false })
                        if (Creature* dog = GetDog(r))
                            if (!me->IsWithinDist(dog, 80.0f) && !me->HasAura(SPELL_SEPARATION_ANXIETY))
                                DoCastSelf(SPELL_SEPARATION_ANXIETY, true);
                    events.ScheduleEvent(EVENT_SEPARATION_ANXIETY, 2000);
                    break;
                case EVENT_BERSERK:
                    DoCastSelf(SPELL_BERSERK, true);
                    break;
                case EVENT_ARCING_SLASH:
                    DoCastVictim(SPELL_ARCING_SLASH);
                    events.ScheduleEvent(EVENT_ARCING_SLASH, urand(18000, 22000));
                    break;
                case EVENT_HURL_SPEAR:
                    if (Creature* riplimb = GetDog(true))
                        DoCast(riplimb, SPELL_HURL_SPEAR_SUMMON, true);
                    events.ScheduleEvent(EVENT_HURL_SPEAR, 42000);
                    break;
                case EVENT_IMMOLATION_TRAP:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 0.0f, true))
                        DoCast(target, SPELL_THROW_IMMOLATION_TRAP);
                    events.ScheduleEvent(EVENT_IMMOLATION_TRAP, urand(23000, 30000));
                    break;
                case EVENT_CRYSTAL_PRISON_TRAP:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 1, 0.0f, true))
                        DoCast(target, SPELL_THROW_CRYSTAL_PRISON_TRAP);
                    events.ScheduleEvent(EVENT_CRYSTAL_PRISON_TRAP, 25500);
                    break;
                case EVENT_MAGMA_RUPTURE:
                    Talk(SAY_MAGMA_RUPTURE);
                    DoCastSelf(SPELL_MAGMA_RUPTURE);
                    events.ScheduleEvent(EVENT_MAGMA_RUPTURE_SPIRAL, 1500);
                    events.ScheduleEvent(EVENT_MAGMA_RUPTURE, 20000);
                    break;
                case EVENT_MAGMA_RUPTURE_SPIRAL:
                    CastMagmaSpiral(me, me);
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
    std::array<bool, 5> _areas;
    uint8 _patrolIndex = 0;
    uint32 _patrolTimer = 0;
    bool _intro;
    bool _riplimbDead;
    bool _ragefaceDead;
    bool _frenzy;
    ObjectGuid _riplimbGUID;
    ObjectGuid _ragefaceGUID;
};

struct npc_shannox_riplimb : public ScriptedAI
{
    npc_shannox_riplimb(Creature* creature) : ScriptedAI(creature), _fetch(false), _dead(false)
    {
        DoImmunities(me, true);
        me->setActive(true);
        me->SetSpeedRate(MOVE_RUN, 1.1f);
    }

    void Reset() override
    {
        _fetch = false;
        _dead = false;
        _events.Reset();
        if (IsHeroic())
            DoCastSelf(SPELL_FEEDING_FRENZY, true);
    }

    void JustReachedHome() override
    {
        if (Creature* shannox = GetShannox(me))
            me->GetMotionMaster()->MoveFollow(shannox, 5.0f, float(M_PI) / 2);
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        if (Creature* shannox = GetShannox(me))
            if (!shannox->IsInCombat())
                DoZoneInCombat(shannox);

        _events.ScheduleEvent(EVENT_LIMB_RIP, 6000);
        _events.ScheduleEvent(EVENT_SEPARATION_ANXIETY, 3000);
    }

    // héroïque : Riplimb tombe, puis se relève au bout de 30 s
    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        if (!IsHeroic() || _dead || damage < me->GetHealth())
            return;

        _dead = true;
        damage = 0;
        me->SetReactState(REACT_PASSIVE);
        me->AttackStop();
        _events.Reset();
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        me->SetStandState(UNIT_STAND_STATE_DEAD);
        me->RemoveAllAuras();
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
        _events.ScheduleEvent(EVENT_RESURRECT, 30000);
    }

    void DoAction(int32 action) override
    {
        if (action != ACTION_HURL_SPEAR)
            return;

        if (_dead)
        {
            if (Creature* spear = me->FindNearestCreature(NPC_SPEAR_OF_SHANNOX, 300.0f))
                spear->DespawnOrUnsummon();
            return;
        }

        _events.Reset();
        me->SetReactState(REACT_PASSIVE);
        me->AttackStop();
        me->RemoveMovementImpairingAuras(true);
        DoCastSelf(SPELL_DOGGED_DETERMINATION, true);
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != POINT_MOTION_TYPE || id != POINT_SPEAR_OF_SHANNOX)
            return;

        if (Creature* spear = me->FindNearestCreature(NPC_SPEAR_OF_SHANNOX, 300.0f))
            spear->DespawnOrUnsummon();
        DoCastSelf(SPELL_FETCH_SPEAR, true);
        _events.ScheduleEvent(EVENT_FETCH_SPEAR, 500);
    }

    void UpdateAI(uint32 diff) override
    {
        if (_fetch)
        {
            Creature* shannox = GetShannox(me);
            if (!shannox || me->IsWithinDist(shannox, 3.0f))
            {
                _fetch = false;
                me->RemoveAurasDueToSpell(SPELL_DOGGED_DETERMINATION);
                me->RemoveAurasDueToSpell(SPELL_FETCH_SPEAR);
                me->GetMotionMaster()->Clear();
                me->SetReactState(REACT_AGGRESSIVE);
                _events.ScheduleEvent(EVENT_LIMB_RIP, 5000);
                if (Unit* victim = me->GetVictim())
                    AttackStart(victim);
                else if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 0.0f, true))
                    AttackStart(target);
            }
            return;
        }

        if (!_dead && !UpdateVictim())
            return;

        _events.Update(diff);

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_SEPARATION_ANXIETY:
                    if (!me->FindNearestCreature(BOSS_SHANNOX, 80.0f) && !me->HasAura(SPELL_SEPARATION_ANXIETY))
                        DoCastSelf(SPELL_SEPARATION_ANXIETY, true);
                    _events.ScheduleEvent(EVENT_SEPARATION_ANXIETY, 2000);
                    break;
                case EVENT_FETCH_SPEAR:
                    if (Creature* shannox = GetShannox(me))
                    {
                        _fetch = true;
                        me->GetMotionMaster()->Clear();
                        me->GetMotionMaster()->MoveFollow(shannox, 0.0f, 0.0f);
                    }
                    break;
                case EVENT_LIMB_RIP:
                    DoCastVictim(SPELL_LIMB_RIP);
                    _events.ScheduleEvent(EVENT_LIMB_RIP, urand(20000, 22000));
                    break;
                case EVENT_RESURRECT:
                    _dead = false;
                    me->SetReactState(REACT_AGGRESSIVE);
                    me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
                    me->SetStandState(UNIT_STAND_STATE_STAND);
                    me->SetFullHealth();
                    DoCastSelf(SPELL_FEEDING_FRENZY, true);
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 0.0f, true))
                        AttackStart(target);
                    _events.ScheduleEvent(EVENT_LIMB_RIP, 5000);
                    _events.ScheduleEvent(EVENT_SEPARATION_ANXIETY, 2000);
                    if (Creature* shannox = GetShannox(me))
                        if (shannox->IsAIEnabled())
                            shannox->AI()->DoAction(ACTION_RESURRECT);
                    break;
                default:
                    break;
            }
        }

        if (!_dead)
            DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
    bool _fetch;
    bool _dead;
};

struct npc_shannox_rageface : public ScriptedAI
{
    npc_shannox_rageface(Creature* creature) : ScriptedAI(creature)
    {
        DoImmunities(me, true);
        me->setActive(true);
        me->SetSpeedRate(MOVE_RUN, 1.1f);
    }

    void Reset() override
    {
        _events.Reset();
        if (IsHeroic())
            DoCastSelf(SPELL_FEEDING_FRENZY, true);
    }

    void JustReachedHome() override
    {
        if (Creature* shannox = GetShannox(me))
            me->GetMotionMaster()->MoveFollow(shannox, 5.0f, -float(M_PI) / 2);
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        if (Creature* shannox = GetShannox(me))
            if (!shannox->IsInCombat())
                DoZoneInCombat(shannox);

        _events.ScheduleEvent(EVENT_FACE_RAGE, 7000);
        _events.ScheduleEvent(EVENT_CHANGE_TARGET, 5000);
        _events.ScheduleEvent(EVENT_SEPARATION_ANXIETY, 3000);
    }

    uint32 FaceRageDummy() const
    {
        return RAID_MODE<uint32>(SPELL_FACE_RAGE_DUMMY_10N, SPELL_FACE_RAGE_DUMMY_25N, SPELL_FACE_RAGE_DUMMY_10H, SPELL_FACE_RAGE_DUMMY_25H);
    }

    // Visage de rage : un gros coup sur Rageface libère la cible
    void DamageTaken(Unit* who, uint32& damage) override
    {
        if (!who || who->GetTypeId() != TYPEID_PLAYER)
            return;

        if (AuraEffect const* aurEff = me->GetAuraEffect(FaceRageDummy(), EFFECT_1))
        {
            if (int32(damage) >= aurEff->GetAmount())
            {
                me->InterruptSpell(CURRENT_CHANNELED_SPELL, false);
                ResetThreatList();
                DoCast(who, SPELL_RAGE, true);
                AddThreat(who, 10000000.0f);
                AttackStart(who);
                _events.RescheduleEvent(EVENT_FACE_RAGE, 27000);
                me->RemoveAurasDueToSpell(FaceRageDummy());
            }
        }
    }

    void MovementInform(uint32 /*type*/, uint32 id) override
    {
        if (id == EVENT_JUMP)
            if (Unit* victim = me->GetVictim())
                DoCast(victim, SPELL_FACE_RAGE_JUMP_DMG, true);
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
                case EVENT_SEPARATION_ANXIETY:
                    if (!me->FindNearestCreature(BOSS_SHANNOX, 80.0f) && !me->HasAura(SPELL_SEPARATION_ANXIETY))
                        DoCastSelf(SPELL_SEPARATION_ANXIETY, true);
                    _events.ScheduleEvent(EVENT_SEPARATION_ANXIETY, 2000);
                    break;
                case EVENT_FACE_RAGE:
                    if (Creature* shannox = GetShannox(me))
                        if (shannox->IsAIEnabled())
                            shannox->AI()->Talk(SAY_DOG);
                    DoCastVictim(SPELL_FACE_RAGE);
                    break;
                case EVENT_CHANGE_TARGET:
                    if (!(me->GetVictim() && me->GetVictim()->HasAura(SPELL_RAGE)) && !me->HasAura(FaceRageDummy()))
                    {
                        // n'importe qui sauf le tank de Shannox si possible
                        Unit* target = nullptr;
                        if (Creature* shannox = GetShannox(me))
                            if (shannox->IsAIEnabled())
                                target = shannox->AI()->SelectTarget(SELECT_TARGET_RANDOM, 1, 0.0f, true);
                        if (!target)
                            target = SelectTarget(SELECT_TARGET_RANDOM, 0, 0.0f, true);
                        if (target)
                        {
                            ResetThreatList();
                            AddThreat(target, 10000000.0f);
                            AttackStart(target);
                        }
                    }
                    _events.ScheduleEvent(EVENT_CHANGE_TARGET, 7000);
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

struct npc_shannox_spear_of_shannox : public ScriptedAI
{
    npc_shannox_spear_of_shannox(Creature* creature) : ScriptedAI(creature)
    {
        SetCombatMovement(false);
        me->SetReactState(REACT_PASSIVE);
    }

    void Reset() override
    {
        DoCastSelf(SPELL_SPEAR_TARGET, true);
    }

    void SpellHit(WorldObject* /*caster*/, SpellInfo const* spellInfo) override
    {
        if (spellInfo->Id != SPELL_HURL_SPEAR_DMG && spellInfo->GetFirstRankSpell()->Id != SPELL_HURL_SPEAR_DMG)
            return;

        // Dragonwrath : la lance charge les focus de pierre de braise proches
        std::list<Creature*> foci;
        me->GetCreatureListWithEntryInGrid(foci, NPC_DULL_EMBERSTONE_FOCUS, 50.0f);
        for (Creature* focus : foci)
        {
            focus->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
            focus->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
            focus->CastSpell(focus, SPELL_TRANSFORM_CHARGED_EMBERSTONE_FOCUS, true);
        }

        me->RemoveAurasDueToSpell(SPELL_SPEAR_TARGET);
        DoCastSelf(SPELL_MAGMA_FLARE, true);
        DoCastSelf(SPELL_SPEAR_VISUAL, true);

        if (Creature* shannox = GetShannox(me))
            CastMagmaSpiral(shannox, me);

        if (Creature* riplimb = me->FindNearestCreature(NPC_RIPLIMB, 300.0f))
        {
            if (riplimb->IsAIEnabled())
                riplimb->AI()->DoAction(ACTION_HURL_SPEAR);
            riplimb->GetMotionMaster()->MovePoint(POINT_SPEAR_OF_SHANNOX, me->GetPosition());
        }
    }

    void UpdateAI(uint32 /*diff*/) override { }
};

// Pièges : armés au bout de 3 s, déclenchés par un joueur ou un chien (sauf chien « méfiant »)
struct npc_shannox_trap_base : public ScriptedAI
{
    npc_shannox_trap_base(Creature* creature, uint32 spellId) : ScriptedAI(creature), _spellId(spellId), _readyTimer(3000), _ready(false), _triggered(false)
    {
        SetCombatMovement(false);
        me->SetReactState(REACT_PASSIVE);
    }

    virtual void OnTrigger(Unit* /*victim*/) { }

    void UpdateAI(uint32 diff) override
    {
        if (_triggered)
            return;

        if (!_ready)
        {
            if (_readyTimer <= diff)
                _ready = true;
            else
                _readyTimer -= diff;
            return;
        }

        Unit* victim = me->SelectNearestPlayer(2.0f);
        if (!victim)
        {
            for (uint32 entry : { uint32(NPC_RIPLIMB), uint32(NPC_RAGEFACE) })
                if (Creature* dog = me->FindNearestCreature(entry, 2.0f))
                    if (!IsWary(dog))
                    {
                        victim = dog;
                        break;
                    }
        }

        if (!victim)
            return;

        _triggered = true;
        victim->CastSpell(victim, _spellId, true);
        OnTrigger(victim);
        me->DespawnOrUnsummon(1000);
    }

protected:
    uint32 _spellId;
    uint32 _readyTimer;
    bool _ready;
    bool _triggered;
};

struct npc_shannox_immolation_trap : public npc_shannox_trap_base
{
    npc_shannox_immolation_trap(Creature* creature) : npc_shannox_trap_base(creature, SPELL_IMMOLATION_TRAP_DMG) { }

    void OnTrigger(Unit* victim) override
    {
        if (victim->GetEntry() == NPC_RIPLIMB || victim->GetEntry() == NPC_RAGEFACE)
            victim->CastSpell(victim, SPELL_WARY_10N, true);
    }
};

struct npc_shannox_crystal_prison_trap : public npc_shannox_trap_base
{
    npc_shannox_crystal_prison_trap(Creature* creature) : npc_shannox_trap_base(creature, SPELL_CRYSTAL_PRISON_TRAP) { }

    void OnTrigger(Unit* victim) override
    {
        if (Creature* prison = me->SummonCreature(NPC_CRYSTAL_PRISON, victim->GetPosition(), TEMPSUMMON_MANUAL_DESPAWN))
            if (prison->IsAIEnabled())
                prison->AI()->SetGUID(victim->GetGUID(), victim->GetTypeId() == TYPEID_PLAYER ? DATA_TRAPPED_PLAYER : DATA_TRAPPED_DOG);
    }
};

// Prison de cristal : à détruire pour libérer le joueur ; un chien se libère seul au bout de 10 s
struct npc_shannox_crystal_prison : public ScriptedAI
{
    npc_shannox_crystal_prison(Creature* creature) : ScriptedAI(creature), _checkTimer(1000), _dog(false), _dogTimer(0), _done(false)
    {
        SetCombatMovement(false);
    }

    void Reset() override
    {
        me->SetReactState(REACT_PASSIVE);
    }

    void SetGUID(ObjectGuid const& guid, int32 type) override
    {
        _trapped = guid;
        _checkTimer = 1000;
        if (type == DATA_TRAPPED_DOG)
        {
            _dog = true;
            _dogTimer = 10000;
        }
    }

    void Release()
    {
        if (_done)
            return;
        _done = true;

        if (!_dog)
            DoCastSelf(SPELL_CREATE_EMBERSTONE_FRAGMENT, true);

        if (Unit* unit = ObjectAccessor::GetUnit(*me, _trapped))
        {
            unit->RemoveAurasByType(SPELL_AURA_MOD_STUN);
            if (unit->GetEntry() == NPC_RIPLIMB || unit->GetEntry() == NPC_RAGEFACE)
                unit->CastSpell(unit, SPELL_WARY_10N, true);
        }
        _trapped.Clear();
        me->DespawnOrUnsummon(800);
    }

    void JustDied(Unit* /*killer*/) override
    {
        Release();
    }

    void UpdateAI(uint32 diff) override
    {
        if (_done || _trapped.IsEmpty())
            return;

        if (_checkTimer <= diff)
        {
            Unit* unit = ObjectAccessor::GetUnit(*me, _trapped);
            if (!unit || !unit->IsAlive() || !unit->HasAuraType(SPELL_AURA_MOD_STUN))
            {
                Release();
                return;
            }
            _checkTimer = 1000;
        }
        else
            _checkTimer -= diff;

        if (_dog)
        {
            if (_dogTimer <= diff)
                Release();
            else
                _dogTimer -= diff;
        }
    }

private:
    ObjectGuid _trapped;
    uint32 _checkTimer;
    bool _dog;
    uint32 _dogTimer;
    bool _done;
};

// 101111 Détermination obstinée : la vitesse de Riplimb augmente pendant qu'il rapporte la lance
class spell_shannox_dogged_determination : public AuraScript
{
    void PeriodicTick(AuraEffect const* /*aurEff*/)
    {
        if (AuraEffect* eff = GetAura()->GetEffect(EFFECT_0))
            if (eff->GetAmount() < 100)
                eff->ChangeAmount(eff->GetAmount() + 5);
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_shannox_dogged_determination::PeriodicTick, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY);
    }
};

class achievement_bucket_list : public AchievementCriteriaScript
{
public:
    achievement_bucket_list() : AchievementCriteriaScript("achievement_bucket_list") { }

    bool OnCheck(Player* /*source*/, Unit* target) override
    {
        if (!target || !target->IsAIEnabled())
            return false;

        if (boss_shannox* ai = dynamic_cast<boss_shannox*>(target->GetAI()))
            return ai->AllowAchieve();

        return false;
    }
};

} // namespace Firelands

using namespace Firelands;

void AddSC_boss_shannox()
{
    RegisterFirelandsCreatureAI(boss_shannox);
    RegisterFirelandsCreatureAI(npc_shannox_riplimb);
    RegisterFirelandsCreatureAI(npc_shannox_rageface);
    RegisterFirelandsCreatureAI(npc_shannox_spear_of_shannox);
    RegisterFirelandsCreatureAI(npc_shannox_immolation_trap);
    RegisterFirelandsCreatureAI(npc_shannox_crystal_prison_trap);
    RegisterFirelandsCreatureAI(npc_shannox_crystal_prison);
    RegisterSpellScript(spell_shannox_dogged_determination);
    new achievement_bucket_list();
}