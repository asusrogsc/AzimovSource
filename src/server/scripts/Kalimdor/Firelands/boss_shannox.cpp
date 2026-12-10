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

// Azimov : Shannox (Terres de Feu), porte et adapte depuis AshamaneCore.
// Release candidate RC1 : combat, apparition, dialogues et migrations coherents.
// Les valeurs de degats/PV restent celles des DBC et de la base world.
// Voir README_FR.md pour les limites et le protocole de validation en jeu.

#include "ScriptMgr.h"
#include "firelands.h"
#include "shannox_mechanics.h"
#include "CreatureTextMgr.h"
#include "GameObject.h"
#include "Log.h"
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "ThreatManager.h"
#include <algorithm>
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
    EVENT_CAST_SPEAR,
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
    ACTION_SPEAR_RETURNED   = 3,
    POINT_SPEAR_OF_SHANNOX  = 3,
    DATA_TRAPPED_PLAYER     = 4,
    DATA_TRAPPED_DOG        = 5,
    DATA_SPEAR_GUID         = 6,
    DATA_RIPLIMB_INACTIVE   = 7,
    DATA_CAN_TRIGGER_TRAP   = 8,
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

static uint32 DifficultySpell(uint32 spellId, WorldObject const* caster)
{
    return sSpellMgr->GetSpellIdForDifficulty(spellId, caster);
}

static bool IsInCrystalPrison(Unit const* unit)
{
    return unit->HasAura(SPELL_CRYSTAL_PRISON_TRAP) ||
        unit->HasAura(DifficultySpell(SPELL_CRYSTAL_PRISON_TRAP, unit));
}

static void RemoveEncounterAura(Unit* unit, uint32 spellId, ObjectGuid caster = ObjectGuid::Empty)
{
    unit->RemoveAurasDueToSpell(spellId, caster);
    uint32 difficultyId = DifficultySpell(spellId, unit);
    if (difficultyId != spellId)
        unit->RemoveAurasDueToSpell(difficultyId, caster);
}

static void SetSeparationAnxiety(Unit* unit, bool separated)
{
    uint32 spellId = DifficultySpell(SPELL_SEPARATION_ANXIETY, unit);
    if (separated)
    {
        if (!unit->HasAura(spellId))
            unit->CastSpell(unit, SPELL_SEPARATION_ANXIETY, true);
    }
    else
        RemoveEncounterAura(unit, SPELL_SEPARATION_ANXIETY);
}

static bool EncounterInProgress(Creature const* creature)
{
    if (InstanceScript* instance = creature->GetInstanceScript())
        return instance->GetBossState(DATA_SHANNOX) == IN_PROGRESS;
    return false;
}

static void DoImmunities(Creature* me)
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
    // Shannox ET les deux chiens ne sont pas provocables.
    me->ApplySpellImmune(0, IMMUNITY_STATE, SPELL_AURA_MOD_TAUNT, true);
    me->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_ATTACK_ME, true);
}

// Spirale de Rupture de magma : 3 tours, 20 points par tour
static void CastMagmaSpiral(Unit* caster, WorldObject* center)
{
    for (uint8 i = 0; i < 60; ++i)
    {
        Position pos = center->GetNearPosition(15.0f + i * 0.75f, float(M_PI) * i / 10.0f);
        float height = center->GetMap()->GetHeight(center->GetPhaseShift(), pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(), true, MAX_HEIGHT);
        if (height > INVALID_HEIGHT)
            pos.m_positionZ = height;
        caster->CastSpell(pos, SPELL_MAGMA_RUPTURE_MISSILE, true);
    }
}

// Patrouille du depot conservee ; parcours/MMAP a valider en jeu, non certifie par sniff.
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
        DoImmunities(me);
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
        // InitializeAI/Reset runs BEFORE InstanceScript::OnCreatureCreate.
        // Reject DB spawns/duplicates before _Reset can reset the real fight.
        Creature* existing = instance->GetCreature(DATA_SHANNOX);
        if (!me->IsSummon() || instance->GetBossState(DATA_SHANNOX) == DONE ||
            (existing && existing != me))
        {
            me->DespawnOrUnsummon(1);
            return;
        }
        CleanupPlayers();
        DisengageDogs();
        _Reset();
        _riplimbGUID.Clear();
        _ragefaceGUID.Clear();
        _spearGUID.Clear();
        _hasSpear = true;
        SetEquipmentSlots(false, 70693, 0, 0);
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

    void JustReachedHome() override
    {
        // BossAI's default disables activity; this boss must keep patrolling.
        me->setActive(true);
        _patrolTimer = 1000;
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

    ObjectGuid GetGUID(int32 type) const override
    {
        return type == DATA_SPEAR_GUID ? _spearGUID : ObjectGuid::Empty;
    }

    void CleanupPlayers()
    {
        // Ne jamais supprimer tous les stuns : seulement les auras du combat.
        for (auto const& reference : me->GetMap()->GetPlayers())
            if (Player* player = reference.GetSource())
            {
                RemoveEncounterAura(player, SPELL_CRYSTAL_PRISON_TRAP);
                RemoveEncounterAura(player, SPELL_FACE_RAGE);
                RemoveEncounterAura(player, SPELL_FACE_RAGE_JUMP_DMG);
                RemoveEncounterAura(player, SPELL_RAGE);
                RemoveEncounterAura(player, SPELL_IMMOLATION_TRAP_DMG);
                RemoveEncounterAura(player, SPELL_MAGMA_RUPTURE);
                RemoveEncounterAura(player, 99833); // Riplimb: Jagged Tear
                RemoveEncounterAura(player, 99937); // Shannox: Jagged Tear
            }
    }

    void DoAction(int32 action) override
    {
        if (action == Shannox::AnnounceSpawnAction)
        {
            if (!_intro)
            {
                _intro = true;
                sCreatureTextMgr->SendChat(me, SAY_SPAWN, nullptr, CHAT_MSG_MONSTER_YELL,
                    LANG_UNIVERSAL, TEXT_RANGE_MAP);
            }
        }
        else if (action == ACTION_SPEAR_RETURNED)
        {
            _hasSpear = true;
            _spearGUID.Clear();
            SetEquipmentSlots(false, 70693, 0, 0);
        }
        else if (action == ACTION_RESURRECT)
        {
            _riplimbDead = false;
            // Le lancer existant attend Riplimb : ne pas creer une seconde boucle.
        }
    }

    void SummonedCreatureDies(Creature* summon, Unit* killer) override
    {
        BossAI::SummonedCreatureDies(summon, killer);
        if (summon->GetEntry() == NPC_RIPLIMB || summon->GetEntry() == NPC_RAGEFACE)
            instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, summon);
        if (summon->GetEntry() == NPC_RIPLIMB)
        {
            _riplimbDead = true;
            Talk(SAY_RIPLIMB);
            if (!IsHeroic())
                DoCastSelf(SPELL_FRENZY, true);
            if (!IsHeroic())
            {
                if (Creature* spear = ObjectAccessor::GetCreature(*me, _spearGUID))
                    spear->DespawnOrUnsummon();
                DoAction(ACTION_SPEAR_RETURNED);
                events.CancelEvent(EVENT_HURL_SPEAR);
                events.CancelEvent(EVENT_CAST_SPEAR);
                events.RescheduleEvent(EVENT_MAGMA_RUPTURE, urand(5000, 15000));
            }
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
        CleanupPlayers();
        DisengageDogs();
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
        // Only dogs join combat. Passive trap/spear/prison helpers must not
        // put every raid member on an independent threat list.
        summons.Summon(summon);
        if (summon->GetEntry() == NPC_RIPLIMB || summon->GetEntry() == NPC_RAGEFACE)
        {
            if (me->IsEngaged())
                DoZoneInCombat(summon);
        }
        else
            summon->SetFaction(me->GetFaction());

        switch (summon->GetEntry())
        {
            case NPC_RIPLIMB:
                _riplimbGUID = summon->GetGUID();
                break;
            case NPC_RAGEFACE:
                _ragefaceGUID = summon->GetGUID();
                break;
            case NPC_SPEAR_OF_SHANNOX:
                _hasSpear = false;
                _spearGUID = summon->GetGUID();
                SetEquipmentSlots(false, 0);
                Talk(SAY_SPEAR);
                // Defer out of the summon spell's execution. Preserve the
                // native two-second Hurl Spear cast and its ground warning.
                events.RescheduleEvent(EVENT_CAST_SPEAR, 1);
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

    void DisengageDogs()
    {
        for (bool riplimb : { true, false })
            if (Creature* dog = GetDog(riplimb))
                instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, dog);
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
        if (!me->IsInCombat() && !me->IsInEvadeMode())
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
                {
                    bool anySeparated = false;
                    for (bool r : { true, false })
                    {
                        if (Creature* dog = GetDog(r))
                        {
                            bool inactive = r && dog->IsAIEnabled() && dog->AI()->GetData(DATA_RIPLIMB_INACTIVE);
                            float limit = IsHeroic() ? Shannox::HeroicSeparationDistance : Shannox::NormalSeparationDistance;
                            bool separated = !inactive && me->GetExactDist2d(dog) > limit;
                            SetSeparationAnxiety(dog, separated);
                            anySeparated = anySeparated || separated;
                        }
                    }
                    SetSeparationAnxiety(me, anySeparated);
                    events.ScheduleEvent(EVENT_SEPARATION_ANXIETY, 1000);
                    break;
                }
                case EVENT_BERSERK:
                    DoCastSelf(SPELL_BERSERK, true);
                    break;
                case EVENT_ARCING_SLASH:
                    if (!_hasSpear)
                        events.ScheduleEvent(EVENT_ARCING_SLASH, 1000);
                    else
                    {
                        DoCastVictim(SPELL_ARCING_SLASH);
                        events.ScheduleEvent(EVENT_ARCING_SLASH, urand(10000, 15000));
                    }
                    break;
                case EVENT_CAST_SPEAR:
                    if (Creature* spear = ObjectAccessor::GetCreature(*me, _spearGUID))
                    {
                        if (DoCast(spear, SPELL_HURL_SPEAR_DMG) != SPELL_CAST_OK)
                        {
                            spear->DespawnOrUnsummon();
                            DoAction(ACTION_SPEAR_RETURNED);
                            events.RescheduleEvent(EVENT_HURL_SPEAR, 2000);
                        }
                    }
                    else
                        DoAction(ACTION_SPEAR_RETURNED);
                    break;
                case EVENT_HURL_SPEAR:
                {
                    Creature* riplimb = GetDog(true);
                    if (!_hasSpear || !riplimb || !riplimb->IsAIEnabled() || riplimb->AI()->GetData(DATA_RIPLIMB_INACTIVE))
                    {
                        events.ScheduleEvent(EVENT_HURL_SPEAR, 1000);
                        break;
                    }
                    DoCast(riplimb, SPELL_HURL_SPEAR_SUMMON, true);
                    events.ScheduleEvent(EVENT_HURL_SPEAR, 42000);
                    break;
                }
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
                    if (IsHeroic() || !_riplimbDead)
                        break;
                    Talk(SAY_MAGMA_RUPTURE);
                    DoCastSelf(SPELL_MAGMA_RUPTURE);
                    events.ScheduleEvent(EVENT_MAGMA_RUPTURE_SPIRAL, 1500);
                    events.ScheduleEvent(EVENT_MAGMA_RUPTURE, 15000);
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
    bool _hasSpear = true;
    ObjectGuid _spearGUID;
    ObjectGuid _riplimbGUID;
    ObjectGuid _ragefaceGUID;
};

struct npc_shannox_riplimb : public ScriptedAI
{
    using State = Shannox::RiplimbState;

    npc_shannox_riplimb(Creature* creature) : ScriptedAI(creature)
    {
        DoImmunities(me);
        me->setActive(true);
        me->SetSpeedRate(MOVE_RUN, 1.1f);
    }

    void Reset() override
    {
        _state = State::Fighting;
        _resumeState = State::Fighting;
        _spearGUID.Clear();
        _resurrectTimer.Reset();
        _movePending = false;
        _events.Reset();
        me->SetReactState(REACT_AGGRESSIVE);
        me->SetStandState(UNIT_STAND_STATE_STAND);
        me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        if (IsHeroic())
            DoCastSelf(SPELL_FEEDING_FRENZY, true);
    }

    void KilledUnit(Unit* who) override
    {
        if (who->IsPlayer())
            if (Creature* shannox = GetShannox(me))
                if (shannox->IsAIEnabled())
                    shannox->AI()->KilledUnit(who);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        if (EncounterInProgress(me))
            if (Creature* shannox = GetShannox(me))
                if (shannox->IsAIEnabled() && !shannox->IsInEvadeMode())
                {
                    // The boss reset owns/despawns us. Do not touch me after it.
                    shannox->AI()->EnterEvadeMode(why);
                    return;
                }
        ScriptedAI::EnterEvadeMode(why);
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
        if (InstanceScript* instance = me->GetInstanceScript())
            instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me);
        _events.RescheduleEvent(EVENT_LIMB_RIP, 6000);
    }

    uint32 GetData(uint32 type) const override
    {
        if (type == DATA_RIPLIMB_INACTIVE)
            return _state == State::Collapsed;
        if (type == DATA_CAN_TRIGGER_TRAP)
            return Shannox::CanTriggerTrap(_state);
        return 0;
    }

    void SetGUID(ObjectGuid const& guid, int32 type) override
    {
        if (type == DATA_SPEAR_GUID)
            _spearGUID = guid;
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        // Les drapeaux seuls ne bloquent pas les DOT deja presents.
        if (_state == State::Collapsed)
        {
            damage = 0;
            return;
        }
        if (!IsHeroic() || damage < me->GetHealth())
            return;

        damage = 0;
        _resumeState = _state;
        _state = State::Collapsed;
        _resurrectTimer.Start();
        _events.Reset();
        me->InterruptNonMeleeSpells(false);
        me->AttackStop();
        me->SetReactState(REACT_PASSIVE);
        me->SetHealth(1);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        me->SetStandState(UNIT_STAND_STATE_DEAD);
        me->RemoveAllAuras();
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
    }

    void DoAction(int32 action) override
    {
        if (action != ACTION_HURL_SPEAR)
            return;
        if (!ObjectAccessor::GetCreature(*me, _spearGUID))
            return;
        if (_state == State::Collapsed)
        {
            // Il peut tomber entre le lancer et l'impact : recuperer au reveil.
            _resumeState = State::Fetching;
            return;
        }

        _state = State::Fetching;
        _movePending = true;
        _events.Reset();
        me->SetReactState(REACT_PASSIVE);
        me->AttackStop();
        // Do not clear slows or a prison. The minimum-speed ramp starts on
        // the RETURN journey, not while trapped before picking up the spear.
        RemoveEncounterAura(me, SPELL_DOGGED_DETERMINATION);
    }

    void PickUpSpear()
    {
        Creature* spear = ObjectAccessor::GetCreature(*me, _spearGUID);
        if (_state != State::Fetching || IsInCrystalPrison(me) || !spear || !me->IsWithinDistInMap(spear, 3.0f))
            return;
        spear->DespawnOrUnsummon();
        _spearGUID.Clear();
        DoCastSelf(SPELL_FETCH_SPEAR, true);
        DoCastSelf(SPELL_DOGGED_DETERMINATION, true);
        _state = State::Returning;
        _movePending = true;
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type == POINT_MOTION_TYPE && id == POINT_SPEAR_OF_SHANNOX)
            PickUpSpear();
    }

    void ResumeCombat()
    {
        _state = State::Fighting;
        _movePending = false;
        _spearGUID.Clear();
        RemoveEncounterAura(me, SPELL_DOGGED_DETERMINATION);
        RemoveEncounterAura(me, SPELL_FETCH_SPEAR);
        me->GetMotionMaster()->Clear();
        me->SetReactState(REACT_AGGRESSIVE);
        _events.RescheduleEvent(EVENT_LIMB_RIP, 5000);
        // Conserver la table de menace : Riplimb retrouve son tank.
        if (Unit* victim = me->SelectVictim())
            AttackStart(victim);
    }

    void ReturnSpear(Creature* shannox)
    {
        if (shannox && shannox->IsAIEnabled())
            shannox->AI()->DoAction(ACTION_SPEAR_RETURNED);
        ResumeCombat();
    }

    void Resurrect()
    {
        me->SetStandState(UNIT_STAND_STATE_STAND);
        me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        me->SetFullHealth();
        DoCastSelf(SPELL_FEEDING_FRENZY, true);
        _state = _resumeState;
        _movePending = true;

        if (_state == State::Returning)
        {
            DoCastSelf(SPELL_FETCH_SPEAR, true);
            DoCastSelf(SPELL_DOGGED_DETERMINATION, true);
        }
        else if (_state == State::Fetching)
        {
            if (!ObjectAccessor::GetCreature(*me, _spearGUID))
                ReturnSpear(GetShannox(me));
        }
        else
            ResumeCombat();

        if (Creature* shannox = GetShannox(me))
            if (shannox->IsAIEnabled())
                shannox->AI()->DoAction(ACTION_RESURRECT);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!EncounterInProgress(me))
            return;

        // Ces etats sont traites sans victime et avant UpdateVictim().
        if (_state == State::Collapsed)
        {
            if (_resurrectTimer.Update(diff))
                Resurrect();
            return;
        }

        if (_state == State::Fetching || _state == State::Returning)
        {
            if (IsInCrystalPrison(me) || me->HasUnitState(UNIT_STATE_STUNNED))
            {
                _movePending = true;
                return;
            }

            Creature* shannox = GetShannox(me);
            if (!shannox || !shannox->IsAlive())
                return;

            if (_state == State::Fetching)
            {
                Creature* spear = ObjectAccessor::GetCreature(*me, _spearGUID);
                if (!spear)
                {
                    // Garde-fou si l'objet disparait : ne pas bloquer le combat.
                    ReturnSpear(shannox);
                    return;
                }
                if (me->IsWithinDistInMap(spear, 1.0f))
                    PickUpSpear();
                else if (_movePending || me->GetMotionMaster()->GetCurrentMovementGeneratorType() != POINT_MOTION_TYPE)
                {
                    _movePending = false;
                    me->GetMotionMaster()->Clear();
                    me->GetMotionMaster()->MovePoint(POINT_SPEAR_OF_SHANNOX, spear->GetPosition());
                }
            }
            else if (me->IsWithinDistInMap(shannox, 3.0f))
                ReturnSpear(shannox);
            else if (_movePending || me->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
            {
                _movePending = false;
                me->GetMotionMaster()->Clear();
                me->GetMotionMaster()->MoveFollow(shannox, 0.0f, 0.0f);
            }
            return; // Ni melee ni Limb Rip pendant le trajet.
        }

        if (!UpdateVictim())
            return;
        _events.Update(diff);
        if (IsInCrystalPrison(me) || me->HasUnitState(UNIT_STATE_CASTING | UNIT_STATE_STUNNED))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            if (eventId == EVENT_LIMB_RIP)
            {
                DoCastVictim(SPELL_LIMB_RIP);
                _events.ScheduleEvent(EVENT_LIMB_RIP, urand(8000, 10000));
            }
        }
        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
    State _state = State::Fighting;
    State _resumeState = State::Fighting;
    ObjectGuid _spearGUID;
    Shannox::ResurrectionTimer _resurrectTimer;
    bool _movePending = false;
};

struct npc_shannox_rageface : public ScriptedAI
{
    npc_shannox_rageface(Creature* creature) : ScriptedAI(creature)
    {
        DoImmunities(me);
        me->setActive(true);
        me->SetSpeedRate(MOVE_RUN, 1.1f);
    }

    void Reset() override
    {
        _events.Reset();
        _faceTarget.Clear();
        _jumping = false;
        _mauling = false;
        _jumpTimer = 0;
        _rageTimer = 0;
        me->GetThreatManager().ClearFixate();
        if (IsHeroic())
            DoCastSelf(SPELL_FEEDING_FRENZY, true);
    }

    void KilledUnit(Unit* who) override
    {
        if (who->IsPlayer())
            if (Creature* shannox = GetShannox(me))
                if (shannox->IsAIEnabled())
                    shannox->AI()->KilledUnit(who);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        if (EncounterInProgress(me))
            if (Creature* shannox = GetShannox(me))
                if (shannox->IsAIEnabled() && !shannox->IsInEvadeMode())
                {
                    // The boss reset owns/despawns us. Do not touch me after it.
                    shannox->AI()->EnterEvadeMode(why);
                    return;
                }
        ScriptedAI::EnterEvadeMode(why);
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
        if (InstanceScript* instance = me->GetInstanceScript())
            instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me);
        _events.RescheduleEvent(EVENT_FACE_RAGE, 7000);
        _events.RescheduleEvent(EVENT_CHANGE_TARGET, 5000);
    }

    uint32 FaceRageDummy() const
    {
        return RAID_MODE<uint32>(SPELL_FACE_RAGE_DUMMY_10N, SPELL_FACE_RAGE_DUMMY_25N, SPELL_FACE_RAGE_DUMMY_10H, SPELL_FACE_RAGE_DUMMY_25H);
    }

    Unit* RandomPlayer()
    {
        return SelectTarget(SELECT_TARGET_RANDOM, 0, [this](Unit* unit)
        {
            return unit->IsPlayer() && unit->IsAlive() && !unit->ToPlayer()->IsGameMaster() &&
                !IsInCrystalPrison(unit) && me->IsValidAttackTarget(unit);
        });
    }

    void Focus(Unit* target)
    {
        if (!target)
            return;
        me->GetThreatManager().ClearFixate();
        ResetThreatList();
        AddThreat(target, 10000000.0f);
        me->GetThreatManager().FixateTarget(target);
        AttackStart(target);
    }

    void EndFaceRage(bool reschedule)
    {
        me->InterruptSpell(CURRENT_CHANNELED_SPELL, false);
        if (Unit* target = ObjectAccessor::GetUnit(*me, _faceTarget))
        {
            RemoveEncounterAura(target, SPELL_FACE_RAGE, me->GetGUID());
            RemoveEncounterAura(target, SPELL_FACE_RAGE_JUMP_DMG, me->GetGUID());
        }
        for (uint32 spellId : { uint32(SPELL_FACE_RAGE_DUMMY_10N), uint32(SPELL_FACE_RAGE_DUMMY_25N),
                                uint32(SPELL_FACE_RAGE_DUMMY_10H), uint32(SPELL_FACE_RAGE_DUMMY_25H) })
            me->RemoveAurasDueToSpell(spellId);
        _faceTarget.Clear();
        _jumping = false;
        _mauling = false;
        me->GetThreatManager().ClearFixate();
        if (reschedule)
            _events.RescheduleEvent(EVENT_FACE_RAGE, 27000);
    }

    void DamageTaken(Unit* who, uint32& damage) override
    {
        if (!_mauling || !who || damage < Shannox::BreakFaceRageDamage(Is25ManRaid()))
            return;
        // Les familiers peuvent aussi porter le coup qui libere la victime.
        Player* player = who->GetCharmerOrOwnerPlayerOrPlayerItself();
        if (!player)
            return;
        EndFaceRage(true);
        if (player->IsAlive())
        {
            DoCast(player, SPELL_RAGE, true);
            _rageTimer = 15000;
            Focus(player);
        }
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != EFFECT_MOTION_TYPE || id != EVENT_JUMP || !_jumping)
            return;
        _jumping = false;
        Unit* target = ObjectAccessor::GetUnit(*me, _faceTarget);
        if (!target || !target->IsAlive() || IsInCrystalPrison(me))
        {
            EndFaceRage(true);
            return;
        }
        if (DoCast(target, SPELL_FACE_RAGE_JUMP_DMG) != SPELL_CAST_OK)
        {
            EndFaceRage(true);
            return;
        }
        _mauling = true;
        // L'effet declenche normalement cette aura ; ne pas la dupliquer.
        if (!me->HasAura(FaceRageDummy()))
            DoCastSelf(FaceRageDummy(), true);
    }

    void JustDied(Unit* /*killer*/) override { EndFaceRage(false); }
    void LeavingWorld() override { EndFaceRage(false); }

    void UpdateAI(uint32 diff) override
    {
        if (!EncounterInProgress(me))
            return;
        _events.Update(diff);
        if (_rageTimer)
            _rageTimer = _rageTimer > diff ? _rageTimer - diff : 0;

        if (_jumping)
        {
            if (IsInCrystalPrison(me) || _jumpTimer <= diff)
                EndFaceRage(true);
            else
                _jumpTimer -= diff;
            return;
        }

        if (_mauling)
        {
            Unit* target = ObjectAccessor::GetUnit(*me, _faceTarget);
            if (IsInCrystalPrison(me) || !target || !target->IsAlive() ||
                !me->GetCurrentSpell(CURRENT_CHANNELED_SPELL) ||
                !target->HasAura(DifficultySpell(SPELL_FACE_RAGE_JUMP_DMG, me), me->GetGUID()))
                EndFaceRage(true);
            else
                return; // Pas d'attaques automatiques pendant Face Rage.
        }

        if (!UpdateVictim() || IsInCrystalPrison(me) || me->HasUnitState(UNIT_STATE_CASTING | UNIT_STATE_STUNNED))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_FACE_RAGE:
                {
                    Unit* target = RandomPlayer();
                    if (!target)
                    {
                        _events.ScheduleEvent(EVENT_FACE_RAGE, 1000);
                        break;
                    }
                    if (Creature* shannox = GetShannox(me))
                        if (shannox->IsAIEnabled())
                            shannox->AI()->Talk(SAY_DOG);
                    Focus(target);
                    _faceTarget = target->GetGUID();
                    _rageTimer = 0;
                    _jumping = true;
                    _jumpTimer = 5000;
                    if (DoCast(target, SPELL_FACE_RAGE) != SPELL_CAST_OK)
                        EndFaceRage(true);
                    return;
                }
                case EVENT_CHANGE_TARGET:
                    if (!_rageTimer)
                        Focus(RandomPlayer());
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
    ObjectGuid _faceTarget;
    uint32 _jumpTimer = 0;
    uint32 _rageTimer = 0;
    bool _jumping = false;
    bool _mauling = false;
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
        _landed = false;
        _impactWatchdog = 8000;
        // NON_ATTACKABLE would reject the delayed 100002 impact in Spell.cpp.
        me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);
        DoCastSelf(SPELL_SPEAR_TARGET, true);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override { damage = 0; }

    void SpellHit(WorldObject* /*caster*/, SpellInfo const* spellInfo) override
    {
        if (_landed || (spellInfo->Id != SPELL_HURL_SPEAR_DMG &&
            spellInfo->Id != DifficultySpell(SPELL_HURL_SPEAR_DMG, me)))
            return;
        Land();
    }

    void Land()
    {
        if (_landed)
            return;
        _landed = true;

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
            {
                riplimb->AI()->SetGUID(me->GetGUID(), DATA_SPEAR_GUID);
                riplimb->AI()->DoAction(ACTION_HURL_SPEAR);
            }
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (!EncounterInProgress(me))
        {
            me->DespawnOrUnsummon();
            return;
        }
        if (!_landed)
        {
            if (_impactWatchdog > diff)
                _impactWatchdog -= diff;
            else
            {
                // Missing DBC/script target binding: fail visibly, not by
                // silently running the entire fight without a spear.
                TC_LOG_ERROR("scripts", "Shannox: spear impact callback missing; restoring weapon. Check spell 100002 and difficulty mappings.");
                if (Creature* shannox = GetShannox(me))
                    if (shannox->IsAIEnabled())
                        shannox->AI()->DoAction(ACTION_SPEAR_RETURNED);
                me->DespawnOrUnsummon();
            }
        }
    }

private:
    bool _landed = false;
    uint32 _impactWatchdog = 8000;
};

// Pieges : 2 secondes d'armement ; une seule cible eligible par declenchement.
struct npc_shannox_trap_base : public ScriptedAI
{
    npc_shannox_trap_base(Creature* creature, uint32 spellId) : ScriptedAI(creature), _spellId(spellId)
    {
        SetCombatMovement(false);
        me->SetReactState(REACT_PASSIVE);
    }

    void Reset() override
    {
        _readyTimer = Shannox::TrapArmTime;
        _triggered = false;
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        RemoveDisarmObject();
        uint32 objectEntry = _spellId == SPELL_IMMOLATION_TRAP_DMG ?
            Shannox::ImmolationDisarmObject : Shannox::CrystalDisarmObject;
        if (GameObject* object = me->SummonGameObject(objectEntry, me->GetPosition(), QuaternionData(), 0))
        {
            if (Creature* shannox = GetShannox(me))
                object->SetFaction(shannox->GetFaction());
            _disarmObject = object->GetGUID();
        }
        else
            TC_LOG_ERROR("scripts", "Shannox: missing disarm GO %u; apply the RC1 world SQL.", objectEntry);
    }

    void RemoveDisarmObject()
    {
        if (GameObject* object = ObjectAccessor::GetGameObject(*me, _disarmObject))
            object->Delete();
        _disarmObject.Clear();
    }

    void LeavingWorld() override { RemoveDisarmObject(); }
    virtual void OnTrigger(Unit* /*victim*/) { }

    bool Eligible(Unit* unit) const
    {
        if (!unit || !unit->IsAlive() || IsInCrystalPrison(unit))
            return false;
        if (Player* player = unit->ToPlayer())
            return !player->IsGameMaster();
        if (IsWary(unit))
            return false;
        if (unit->GetEntry() == NPC_RIPLIMB)
            return unit->IsAIEnabled() && unit->GetAI()->GetData(DATA_CAN_TRIGGER_TRAP);
        return unit->GetEntry() == NPC_RAGEFACE;
    }

    void UpdateAI(uint32 diff) override
    {
        if (!EncounterInProgress(me))
        {
            me->DespawnOrUnsummon();
            return;
        }
        if (_triggered)
            return;
        if (!_disarmObject.IsEmpty())
        {
            GameObject* object = ObjectAccessor::GetGameObject(*me, _disarmObject);
            // The native rogue spell sets GO_JUST_DEACTIVATED (or deletes it).
            if (!object || object->getLootState() == GO_JUST_DEACTIVATED)
            {
                _triggered = true;
                me->DespawnOrUnsummon();
                return;
            }
        }
        if (_readyTimer > diff)
        {
            _readyTimer -= diff;
            return;
        }
        _readyTimer = 0;

        Unit* victim = nullptr;
        for (auto const& reference : me->GetMap()->GetPlayers())
        {
            Player* player = reference.GetSource();
            if (Eligible(player) && me->IsWithinDistInMap(player, 2.0f) &&
                (!victim || me->GetExactDist(player) < me->GetExactDist(victim)))
                victim = player;
        }
        for (uint32 entry : { uint32(NPC_RIPLIMB), uint32(NPC_RAGEFACE) })
            if (Creature* dog = me->FindNearestCreature(entry, 2.0f))
                if (Eligible(dog) && (!victim || me->GetExactDist(dog) < me->GetExactDist(victim)))
                    victim = dog;
        if (!victim)
            return;

        _triggered = true;
        RemoveDisarmObject();
        // Self-targeted effects retain the native encounter visuals and auras.
        victim->CastSpell(victim, _spellId, true);
        OnTrigger(victim);
        me->DespawnOrUnsummon(1000);
    }

protected:
    uint32 _spellId;
    uint32 _readyTimer = Shannox::TrapArmTime;
    ObjectGuid _disarmObject;
    bool _triggered = false;
};

struct npc_shannox_immolation_trap : public npc_shannox_trap_base
{
    npc_shannox_immolation_trap(Creature* creature) : npc_shannox_trap_base(creature, SPELL_IMMOLATION_TRAP_DMG) { }

    void OnTrigger(Unit* victim) override
    {
        if (victim->GetEntry() == NPC_RIPLIMB || victim->GetEntry() == NPC_RAGEFACE)
            victim->CastSpell(victim, SPELL_WARY_10N, true); // La core resout SpellDifficulty.dbc.
    }
};

struct npc_shannox_crystal_prison_trap : public npc_shannox_trap_base
{
    npc_shannox_crystal_prison_trap(Creature* creature) : npc_shannox_trap_base(creature, SPELL_CRYSTAL_PRISON_TRAP) { }

    void OnTrigger(Unit* victim) override
    {
        if (!IsInCrystalPrison(victim))
            return;
        if (Creature* shannox = GetShannox(me))
        {
            // Le boss possede la prison : elle sera nettoyee au wipe / kill.
            if (Creature* prison = shannox->SummonCreature(NPC_CRYSTAL_PRISON, victim->GetPosition(), TEMPSUMMON_MANUAL_DESPAWN))
            {
                if (prison->IsAIEnabled())
                {
                    prison->AI()->SetGUID(victim->GetGUID(), victim->IsPlayer() ? DATA_TRAPPED_PLAYER : DATA_TRAPPED_DOG);
                    return;
                }
                prison->DespawnOrUnsummon();
            }
        }
        // Une invocation ratee ne doit pas emprisonner definitivement la cible.
        RemoveEncounterAura(victim, SPELL_CRYSTAL_PRISON_TRAP);
    }
};

struct npc_shannox_crystal_prison : public ScriptedAI
{
    npc_shannox_crystal_prison(Creature* creature) : ScriptedAI(creature)
    {
        SetCombatMovement(false);
        me->setRegeneratingHealth(false);
        me->SetReactState(REACT_PASSIVE);
        me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
    }

    void SetGUID(ObjectGuid const& guid, int32 type) override
    {
        _trapped = guid;
        _dog = type == DATA_TRAPPED_DOG;
    }

    void FreeTarget(bool reward)
    {
        if (_done)
            return;
        _done = true;
        if (Unit* unit = ObjectAccessor::GetUnit(*me, _trapped))
        {
            RemoveEncounterAura(unit, SPELL_CRYSTAL_PRISON_TRAP);
            if (_dog && unit->IsAlive() && EncounterInProgress(me))
                unit->CastSpell(unit, SPELL_WARY_10N, true);
            else if (!_dog && reward && EncounterInProgress(me))
                DoCastSelf(SPELL_CREATE_EMBERSTONE_FRAGMENT, true);
        }
        _trapped.Clear();
    }

    void JustDied(Unit* /*killer*/) override
    {
        FreeTarget(true);
        me->DespawnOrUnsummon(800);
    }

    void LeavingWorld() override { FreeTarget(false); }

    void UpdateAI(uint32 diff) override
    {
        if (_done)
            return;
        if (!EncounterInProgress(me))
        {
            FreeTarget(false);
            me->DespawnOrUnsummon();
            return;
        }
        if (_trapped.IsEmpty())
            return;

        Unit* unit = ObjectAccessor::GetUnit(*me, _trapped);
        if (!unit || !unit->IsAlive() || !IsInCrystalPrison(unit))
        {
            FreeTarget(false);
            me->DespawnOrUnsummon();
            return;
        }
        if (!_dog)
        {
            // Un joueur doit etre libere par la destruction de la prison.
            // Azimov : si personne d'autre ne peut la casser (joueur seul, ou
            // tous les autres morts / emprisonnes), c'est un wipe : Shannox
            // et ses chiens reinitialisent la rencontre et la prison est liberee.
            _soloTimer += diff;
            if (_soloTimer < 1000)
                return;
            _soloTimer = 0;
            if (HasFreeRescuer(unit))
            {
                _soloSeconds = 0;
                return;
            }
            if (++_soloSeconds >= SOLO_PRISON_SECONDS)
            {
                FreeTarget(false);
                if (Creature* shannox = GetShannox(me))
                    if (shannox->IsAlive() && shannox->IsAIEnabled() && !shannox->IsInEvadeMode())
                        shannox->AI()->EnterEvadeMode(CreatureAI::EVADE_REASON_OTHER);
                if (unit->IsInCombat())
                    unit->CombatStop(true);
                me->DespawnOrUnsummon();
            }
            return;
        }

        _damageTimer += diff;
        while (_damageTimer >= 1000 && !_done)
        {
            _damageTimer -= 1000;
            uint32 damage = Shannox::CrystalDecayDamage(me->GetMaxHealth());
            if (me->GetHealth() <= damage)
            {
                FreeTarget(false);
                me->DespawnOrUnsummon();
            }
            else
                me->SetHealth(me->GetHealth() - damage);
        }
    }

    // Un autre joueur vivant, libre et a portee peut-il casser la prison ?
    bool HasFreeRescuer(Unit const* trapped) const
    {
        for (auto const& reference : me->GetMap()->GetPlayers())
        {
            Player* player = reference.GetSource();
            if (!player || player == trapped || player->IsGameMaster() || !player->IsAlive())
                continue;
            if (IsInCrystalPrison(player) || !player->IsWithinDistInMap(me, 100.0f))
                continue;
            return true;
        }
        return false;
    }

private:
    static constexpr uint32 SOLO_PRISON_SECONDS = 3;
    ObjectGuid _trapped;
    uint32 _soloTimer = 0;
    uint32 _soloSeconds = 0;
    uint32 _damageTimer = 0;
    bool _dog = false;
    bool _done = false;
};

// 101111 Détermination obstinée : la vitesse de Riplimb augmente pendant qu'il rapporte la lance
class spell_shannox_dogged_determination : public AuraScript
{
    void PeriodicTick(AuraEffect const* /*aurEff*/)
    {
        if (AuraEffect* eff = GetAura()->GetEffect(EFFECT_0))
            if (eff->GetAmount() < 100)
                eff->ChangeAmount(std::min<int32>(100, eff->GetAmount() + 5));
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_shannox_dogged_determination::PeriodicTick, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY);
    }
};

// Le passif DBC declenche 100656 ; ce filtre exclut Face Rage et les coups rates.
class spell_shannox_feeding_frenzy : public AuraScript
{
    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return (eventInfo.GetTypeMask() & PROC_FLAG_DEAL_MELEE_SWING) &&
            (eventInfo.GetHitMask() & (PROC_HIT_NORMAL | PROC_HIT_CRITICAL | PROC_HIT_BLOCK | PROC_HIT_ABSORB));
    }

    void Register() override
    {
        DoCheckProc.Register(&spell_shannox_feeding_frenzy::CheckProc);
    }
};

// 99947: the DBC supplies the starting amount/500ms trigger, not the ramp.
// Do not trigger 99948 again here: the core performs exactly one native tick.
class spell_shannox_face_rage : public AuraScript
{
    bool Load() override
    {
        return GetCaster() && GetCaster()->GetEntry() == NPC_RAGEFACE;
    }

    void UpdatePeriodic(AuraEffect* effect)
    {
        if (!_initialAmount)
            _initialAmount = effect->GetAmount();
        effect->SetAmount(Shannox::FaceRageTickAmount(_initialAmount, effect->GetTickNumber()));
    }

    void Register() override
    {
        OnEffectUpdatePeriodic.Register(&spell_shannox_face_rage::UpdatePeriodic,
            EFFECT_1, SPELL_AURA_PERIODIC_TRIGGER_SPELL_WITH_VALUE);
    }

    int32 _initialAmount = 0;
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
    RegisterSpellScript(spell_shannox_feeding_frenzy);
    RegisterSpellScript(spell_shannox_face_rage);
    new achievement_bucket_list();
}