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
#include "hour_of_twilight.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TemporarySummon.h"
#include <cmath>
#include <unordered_map>
#include <vector>

namespace HourOfTwilight
{
inline void EnsureHostileFaction(Creature* creature)
{
    if (!creature)
        return;
    uint32 const current = creature->GetFaction();
    if (current == 35 || current == 0)
    {
        CreatureTemplate const* baseTemplate = sObjectMgr->GetCreatureTemplate(creature->GetEntry());
        uint32 const fallback = (baseTemplate && baseTemplate->faction && baseTemplate->faction != 35)
            ? baseTemplate->faction : 14u;
        creature->SetFaction(fallback);
    }
}

inline void ApplyBossImmunities(Creature* creature)
{
    if (!creature)
        return;
    // ApplySpellImmune remplit un multimap : on retire avant d'ajouter pour ne pas empiler des doublons
    creature->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_KNOCK_BACK, false);
    creature->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_KNOCK_BACK, true);
    for (uint32 mechanic : { uint32(MECHANIC_GRIP), uint32(MECHANIC_STUN), uint32(MECHANIC_FEAR),
        uint32(MECHANIC_ROOT), uint32(MECHANIC_FREEZE), uint32(MECHANIC_POLYMORPH),
        uint32(MECHANIC_HORROR), uint32(MECHANIC_SAPPED), uint32(MECHANIC_CHARM),
        uint32(MECHANIC_DISORIENTED), uint32(MECHANIC_SLEEP) })
    {
        creature->ApplySpellImmune(0, IMMUNITY_MECHANIC, mechanic, false);
        creature->ApplySpellImmune(0, IMMUNITY_MECHANIC, mechanic, true);
    }
}

inline void PrepareBoss(Creature* creature)
{
    if (!creature)
        return;
    EnsureHostileFaction(creature);
    creature->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC | UNIT_FLAG_PACIFIED | UNIT_FLAG_NOT_SELECTABLE);
    creature->SetImmuneToPC(false);
    ApplyBossImmunities(creature);
}

inline void RemoveAuraAnyDifficulty(Unit* unit, uint32 baseSpellId)
{
    if (!unit)
        return;
    unit->RemoveAurasDueToSpell(baseSpellId);
    uint32 const diffId = sSpellMgr->GetSpellIdForDifficulty(baseSpellId, unit);
    if (diffId != baseSpellId)
        unit->RemoveAurasDueToSpell(diffId);
}

inline void RemovePlayerAuraAnyDifficulty(InstanceScript* instance, uint32 baseSpellId)
{
    if (!instance)
        return;
    for (auto const& ref : instance->instance->GetPlayers())
        if (Player* player = ref.GetSource())
            RemoveAuraAnyDifficulty(player, baseSpellId);
}

ObjectData const creatureData[] =
{
    { NPC_ARCURION, DATA_ARCURION }, // Azimov
    { NPC_ASIRA_DAWNSLAYER, DATA_ASIRA_DAWNSLAYER }, // Azimov
    { NPC_ARCHBISHOP_BENEDICTUS, DATA_ARCHBISHOP_BENEDICTUS }, // Azimov
    { 0, 0  } // END
};

ObjectData const gameobjectData[] =
{
    { 0, 0 } // END
};

DoorData const doorData[] =
{
    { GO_ICEWALL_EXIT,      DATA_ARCURION, DOOR_TYPE_PASSAGE }, // Azimov
    { GO_ICEWALL_ENTRANCE,  DATA_ARCURION, DOOR_TYPE_ROOM    }, // Azimov
    { 0, 0, DOOR_TYPE_ROOM } // END
};

class instance_hour_of_twilight : public InstanceMapScript
{
public:
    instance_hour_of_twilight() : InstanceMapScript(HOTScriptName, 940) { }

    struct instance_hour_of_twilight_InstanceMapScript : public InstanceScript
    {
        instance_hour_of_twilight_InstanceMapScript(InstanceMap* map) : InstanceScript(map)
        {
            SetHeaders(DataHeader);
            SetBossNumber(EncounterCount);
            LoadDoorData(doorData);
            LoadObjectData(creatureData, gameobjectData);
        }
    };

    InstanceScript* GetInstanceScript(InstanceMap* map) const override
    {
        return new instance_hour_of_twilight_InstanceMapScript(map);
    }
};

// ============================================================================
// Azimov : Arcurion
// ============================================================================
namespace Arcurion
{
enum Spells
{
    SPELL_HAND_OF_FROST     = 102593,
    SPELL_CHAINS_OF_FROST   = 102582,
    SPELL_TORRENT_OF_FROST  = 104050
};

enum Texts
{
    SAY_INTRO   = 0,
    SAY_AGGRO   = 1,
    SAY_TORRENT = 2,
    SAY_SLAY    = 3,
    SAY_DEATH   = 4
};

enum Events
{
    EVENT_HAND_OF_FROST = 1,
    EVENT_CHAINS_OF_FROST,
    EVENT_SERVITORS,
    EVENT_TORRENT
};

struct boss_arcurion : public BossAI
{
    boss_arcurion(Creature* creature) : BossAI(creature, DATA_ARCURION), _introDone(false), _torrent(false) { }

    void Reset() override
    {
        _Reset();
        _torrent = false;
        PrepareBoss(me);
        SetCombatMovement(false); // reste sur place, comme sur retail
    }

    void JustAppeared() override
    {
        PrepareBoss(me);
        SetCombatMovement(false); // reste sur place, comme sur retail
    }

    void MoveInLineOfSight(Unit* who) override
    {
        if (!_introDone && who->IsPlayer() && !who->ToPlayer()->IsGameMaster() && me->IsWithinDistInMap(who, 70.0f))
        {
            _introDone = true;
            Talk(SAY_INTRO);
        }

        BossAI::MoveInLineOfSight(who);
    }

    void JustEngagedWith(Unit* who) override
    {
        PrepareBoss(me);
        BossAI::JustEngagedWith(who);
        if (!me->IsInCombat())
            return;
        Talk(SAY_AGGRO, who);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me, 1);
        _torrent = false;
        events.ScheduleEvent(EVENT_HAND_OF_FROST, 2s);
        events.ScheduleEvent(EVENT_CHAINS_OF_FROST, 12s);
        events.ScheduleEvent(EVENT_SERVITORS, 5s);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        RemovePlayerAuraAnyDifficulty(instance, SPELL_CHAINS_OF_FROST);
        summons.DespawnAll();
        _EnterEvadeMode(why);
        _DespawnAtEvade();
    }

    void JustDied(Unit* killer) override
    {
        BossAI::JustDied(killer);
        Talk(SAY_DEATH);
        RemovePlayerAuraAnyDifficulty(instance, SPELL_CHAINS_OF_FROST);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->IsPlayer())
            Talk(SAY_SLAY, victim);
    }

    void JustSummoned(Creature* summon) override
    {
        EnsureHostileFaction(summon);
        summon->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_NOT_SELECTABLE);
        summons.Summon(summon);
        DoZoneInCombat(summon);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        if (!_torrent && me->HealthBelowPctDamaged(30, damage))
        {
            _torrent = true;
            Talk(SAY_TORRENT);
            events.CancelEvent(EVENT_CHAINS_OF_FROST);
            events.CancelEvent(EVENT_SERVITORS);
            events.ScheduleEvent(EVENT_TORRENT, 1s);
        }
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
                case EVENT_HAND_OF_FROST:
                    DoCastVictim(SPELL_HAND_OF_FROST);
                    events.Repeat(3s);
                    break;
                case EVENT_CHAINS_OF_FROST:
                    DoCastAOE(SPELL_CHAINS_OF_FROST);
                    events.Repeat(20s);
                    break;
                case EVENT_SERVITORS:
                    SummonServitors();
                    events.Repeat(25s);
                    break;
                case EVENT_TORRENT:
                    DoCastAOE(SPELL_TORRENT_OF_FROST);
                    events.Repeat(7s);
                    events.RescheduleEvent(EVENT_HAND_OF_FROST, 5s);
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
    // Deux Serviteurs gelés sortent de points d'apparition au hasard autour du canyon (repli si spawns 54598 absents)
    void SummonServitors()
    {
        std::list<Creature*> points;
        me->GetCreatureListWithEntryInGrid(points, NPC_FROZEN_SERVITOR_SPAWN_POINT, 120.0f);
        std::vector<Creature*> list(points.begin(), points.end());
        if (!list.empty())
        {
            for (uint8 i = 0; i < 2 && !list.empty(); ++i)
            {
                uint32 const idx = urand(0, uint32(list.size() - 1));
                me->SummonCreature(NPC_FROZEN_SERVITOR, list[idx]->GetPosition(), TEMPSUMMON_CORPSE_TIMED_DESPAWN, 10000);
                list.erase(list.begin() + idx);
            }
            return;
        }

        for (uint8 i = 0; i < 2; ++i)
        {
            float const angle = frand(0.0f, float(2.0 * M_PI));
            float const dist = frand(18.0f, 28.0f);
            float const x = me->GetPositionX() + dist * std::cos(angle);
            float const y = me->GetPositionY() + dist * std::sin(angle);
            float z = me->GetMap()->GetHeight(me->GetPhaseShift(), x, y, me->GetPositionZ() + 10.0f, true, 30.0f);
            if (!std::isfinite(z) || std::abs(z - me->GetPositionZ()) > 15.0f)
                z = me->GetPositionZ();
            me->SummonCreature(NPC_FROZEN_SERVITOR, Position{ x, y, z, angle + float(M_PI) }, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 10000);
        }
    }

    bool _introDone;
    bool _torrent;
};
}

// ============================================================================
// Azimov : Asira Aubetueuse
// ============================================================================
namespace Asira
{
enum Spells
{
    SPELL_MARK_OF_SILENCE       = 102726,
    SPELL_SILENCED              = 103587,
    SPELL_THROW_KNIFE           = 103597,
    SPELL_CHOKING_SMOKE_BOMB    = 103558,
    SPELL_BLADE_BARRIER         = 103419,
    SPELL_LESSER_BLADE_BARRIER  = 103562
};

enum Texts
{
    SAY_AGGRO   = 0,
    SAY_SMOKE   = 1,
    SAY_SLAY    = 2,
    SAY_DEATH   = 3
};

enum Events
{
    EVENT_MARK_OF_SILENCE = 1,
    EVENT_CHECK_MARKED,
    EVENT_SMOKE_BOMB,
    EVENT_THROW_KNIFE
};

struct boss_asira_dawnslayer : public BossAI
{
    boss_asira_dawnslayer(Creature* creature) : BossAI(creature, DATA_ASIRA_DAWNSLAYER), _barrier(false), _lesserBarrier(false) { }

    void Reset() override
    {
        _Reset();
        _barrier = false;
        _lesserBarrier = false;
        _markedLastSpell.clear();
        PrepareBoss(me);
        if (me->IsMounted())
            me->Dismount();
    }

    void JustAppeared() override
    {
        PrepareBoss(me);
        if (me->IsMounted())
            me->Dismount();
    }

    void JustEngagedWith(Unit* who) override
    {
        PrepareBoss(me);
        if (me->IsMounted())
            me->Dismount();
        BossAI::JustEngagedWith(who);
        if (!me->IsInCombat())
            return;
        Talk(SAY_AGGRO, who);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me, 1);
        _barrier = false;
        _lesserBarrier = false;
        _markedLastSpell.clear();
        events.ScheduleEvent(EVENT_MARK_OF_SILENCE, 3s);
        events.ScheduleEvent(EVENT_CHECK_MARKED, 250ms);
        events.ScheduleEvent(EVENT_SMOKE_BOMB, 15s);
        events.ScheduleEvent(EVENT_THROW_KNIFE, 8s);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        RemoveAuraAnyDifficulty(me, SPELL_BLADE_BARRIER);
        RemoveAuraAnyDifficulty(me, SPELL_LESSER_BLADE_BARRIER);
        RemovePlayerAuraAnyDifficulty(instance, SPELL_MARK_OF_SILENCE);
        RemovePlayerAuraAnyDifficulty(instance, SPELL_SILENCED);
        _markedLastSpell.clear();
        summons.DespawnAll();
        _EnterEvadeMode(why);
        _DespawnAtEvade();
    }

    void JustDied(Unit* killer) override
    {
        BossAI::JustDied(killer);
        Talk(SAY_DEATH);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        RemovePlayerAuraAnyDifficulty(instance, SPELL_MARK_OF_SILENCE);
        RemovePlayerAuraAnyDifficulty(instance, SPELL_SILENCED);
        _markedLastSpell.clear();
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->IsPlayer())
            Talk(SAY_SLAY, victim);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        // 30 % : Barrière de lames ; une fois brisée (ou coup >= 40k), Barrière de lames inférieure
        uint32 const diffBarrier = sSpellMgr->GetSpellIdForDifficulty(SPELL_BLADE_BARRIER, me);
        uint32 const diffLesser = sSpellMgr->GetSpellIdForDifficulty(SPELL_LESSER_BLADE_BARRIER, me);
        bool const hasBarrier = me->HasAura(SPELL_BLADE_BARRIER) || me->HasAura(diffBarrier);
        bool const hasLesser = me->HasAura(SPELL_LESSER_BLADE_BARRIER) || me->HasAura(diffLesser);

        if (!_barrier && me->HealthBelowPctDamaged(30, damage))
        {
            _barrier = true;
            DoCastSelf(SPELL_BLADE_BARRIER, true);
            return;
        }

        if (_barrier && !_lesserBarrier)
        {
            if (hasBarrier && damage >= 40000)
                RemoveAuraAnyDifficulty(me, SPELL_BLADE_BARRIER);

            if (!me->HasAura(SPELL_BLADE_BARRIER) && !me->HasAura(diffBarrier))
            {
                _lesserBarrier = true;
                DoCastSelf(SPELL_LESSER_BLADE_BARRIER, true);
            }
        }
        else if (_lesserBarrier && hasLesser && damage >= 30000)
            RemoveAuraAnyDifficulty(me, SPELL_LESSER_BLADE_BARRIER);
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
                case EVENT_MARK_OF_SILENCE:
                {
                    // Marque jusqu'à deux joueurs non marqués (hors tank)
                    uint32 const diffMark = sSpellMgr->GetSpellIdForDifficulty(SPELL_MARK_OF_SILENCE, me);
                    std::list<Unit*> targets;
                    Unit* victim = me->GetVictim();
                    SelectTargetList(targets, 2, SELECT_TARGET_RANDOM, 0, [diffMark, victim](Unit const* u)
                    {
                        return u && u != victim && u->IsPlayer() && u->IsAlive() && !u->HasAura(SPELL_MARK_OF_SILENCE) && !u->HasAura(diffMark);
                    });
                    for (Unit* target : targets)
                        me->AddAura(SPELL_MARK_OF_SILENCE, target);
                    events.Repeat(25s);
                    break;
                }
                case EVENT_CHECK_MARKED:
                {
                    // Un joueur marqué qui incante déclenche un couteau (interceptable par un allié devant lui) sans retirer la marque
                    uint32 const diffMark = sSpellMgr->GetSpellIdForDifficulty(SPELL_MARK_OF_SILENCE, me);
                    for (auto const& ref : me->GetMap()->GetPlayers())
                    {
                        Player* player = ref.GetSource();
                        if (!player || !player->IsAlive() || player->IsGameMaster())
                            continue;
                        if (!player->HasAura(SPELL_MARK_OF_SILENCE) && !player->HasAura(diffMark))
                        {
                            _markedLastSpell.erase(player->GetGUID());
                            continue;
                        }

                        Spell const* currentSpell = player->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                        if (!currentSpell)
                            currentSpell = player->GetCurrentSpell(CURRENT_CHANNELED_SPELL);

                        if (!currentSpell || !me->IsWithinDistInMap(player, 60.0f))
                        {
                            _markedLastSpell.erase(player->GetGUID());
                            continue;
                        }

                        if (_markedLastSpell[player->GetGUID()] == currentSpell)
                            continue;
                        _markedLastSpell[player->GetGUID()] = currentSpell;

                        Player* hitTarget = FindKnifeIntercept(player);
                        if (hitTarget == player)
                            player->InterruptNonMeleeSpells(false);

                        DoCast(hitTarget, SPELL_THROW_KNIFE, true);
                        me->CastSpell(hitTarget, SPELL_SILENCED, true);
                    }
                    events.Repeat(250ms);
                    break;
                }
                case EVENT_SMOKE_BOMB:
                    Talk(SAY_SMOKE);
                    DoCastSelf(SPELL_CHOKING_SMOKE_BOMB);
                    events.Repeat(25s);
                    break;
                case EVENT_THROW_KNIFE:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 50.0f, true))
                        DoCast(target, SPELL_THROW_KNIFE);
                    events.Repeat(10s, 14s);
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
    Player* FindKnifeIntercept(Player* target) const
    {
        Player* best = target;
        float bestDist = me->GetExactDist(target);
        for (auto const& ref : me->GetMap()->GetPlayers())
        {
            Player* candidate = ref.GetSource();
            if (!candidate || candidate == target || !candidate->IsAlive() || candidate->IsGameMaster())
                continue;
            if (candidate->IsInBetween(me, target, 2.5f))
            {
                float const dist = me->GetExactDist(candidate);
                if (dist < bestDist)
                {
                    bestDist = dist;
                    best = candidate;
                }
            }
        }
        return best;
    }

    std::unordered_map<ObjectGuid, Spell const*> _markedLastSpell;
    bool _barrier;
    bool _lesserBarrier;
};
}

// ============================================================================
// Azimov : Archevêque Benedictus
// ============================================================================
namespace Benedictus
{
enum Spells
{
    // Phase Lumière
    SPELL_SMITE                 = 104503,
    SPELL_RIGHTEOUS_SHEAR       = 103151,
    SPELL_PURIFIED              = 103653, // explosion des orbes de Lumière purificatrice
    SPELL_WAVE_OF_VIRTUE_HIT    = 103684, // dégâts + projection de la Vague de vertu
    // Phase Crépuscule
    SPELL_TWILIGHT_BLAST        = 104504,
    SPELL_TWILIGHT_SHEAR        = 103363,
    SPELL_TWILIGHT              = 103775, // explosion des orbes de Crépuscule corrupteur
    SPELL_WAVE_OF_TWILIGHT_HIT  = 103781  // dégâts + projection de la Vague du Crépuscule
};

enum Creatures
{
    NPC_WAVE_OF_VIRTUE          = 55441,
    NPC_WAVE_OF_TWILIGHT        = 55469
};

enum Texts
{
    SAY_AGGRO       = 0,
    SAY_EPIPHANY    = 1,
    SAY_WAVE        = 2,
    SAY_DEATH       = 3
};

enum Events
{
    EVENT_SMITE = 1,
    EVENT_SHEAR,
    EVENT_ORBS,
    EVENT_WAVE,
    EVENT_WAVE_TICK,
    EVENT_TWILIGHT_PHASE
};

struct boss_archbishop_benedictus : public BossAI
{
    boss_archbishop_benedictus(Creature* creature) : BossAI(creature, DATA_ARCHBISHOP_BENEDICTUS), _twilight(false), _transition(false) { }

    void Reset() override
    {
        _Reset();
        _twilight = false;
        _transition = false;
        _waveGuid.Clear();
        _waveHit.clear();
        me->SetObjectScale(1.0f);
        PrepareBoss(me);
    }

    void JustAppeared() override
    {
        PrepareBoss(me);
    }

    void JustEngagedWith(Unit* who) override
    {
        PrepareBoss(me);
        BossAI::JustEngagedWith(who);
        if (!me->IsInCombat())
            return;
        Talk(SAY_AGGRO, who);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me, 1);
        _twilight = false;
        _transition = false;
        _waveGuid.Clear();
        _waveHit.clear();
        events.ScheduleEvent(EVENT_SMITE, 2s);
        events.ScheduleEvent(EVENT_SHEAR, 8s);
        events.ScheduleEvent(EVENT_ORBS, 14s);
        events.ScheduleEvent(EVENT_WAVE, 30s);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        me->SetObjectScale(1.0f);
        RemovePlayerAuraAnyDifficulty(instance, 103755);
        _waveGuid.Clear();
        _waveHit.clear();
        summons.DespawnAll();
        _EnterEvadeMode(why);
        _DespawnAtEvade();
    }

    void JustDied(Unit* killer) override
    {
        BossAI::JustDied(killer);
        Talk(SAY_DEATH);
        RemovePlayerAuraAnyDifficulty(instance, 103755);
        _waveGuid.Clear();
        _waveHit.clear();
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
    }

    void JustSummoned(Creature* summon) override
    {
        summons.Summon(summon);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        // 60 % : Epiphanie du Crépuscule, passage en phase Crépuscule
        if (!_transition && me->HealthBelowPctDamaged(60, damage))
        {
            _transition = true;
            events.Reset();
            me->InterruptNonMeleeSpells(false);
            if (Creature* wave = ObjectAccessor::GetCreature(*me, _waveGuid))
                wave->DespawnOrUnsummon();
            _waveGuid.Clear();
            _waveHit.clear();
            Talk(SAY_EPIPHANY);
            // Pas de sort 103754 : son effet 103755 place les joueurs dans une autre phase (le boss devient invisible)
            me->SetObjectScale(1.15f);
            RemovePlayerAuraAnyDifficulty(instance, 103755);
            events.ScheduleEvent(EVENT_TWILIGHT_PHASE, 5s);
        }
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
                case EVENT_SMITE:
                    DoCastVictim(_twilight ? SPELL_TWILIGHT_BLAST : SPELL_SMITE);
                    events.Repeat(4s, 6s);
                    break;
                case EVENT_SHEAR:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 60.0f, true))
                        DoCast(target, _twilight ? SPELL_TWILIGHT_SHEAR : SPELL_RIGHTEOUS_SHEAR);
                    events.Repeat(15s);
                    break;
                case EVENT_ORBS:
                {
                    // Orbes de Lumière purificatrice / Crépuscule corrupteur : explosion sur 3 joueurs
                    std::list<Unit*> targets;
                    SelectTargetList(targets, 3, SELECT_TARGET_RANDOM, 0, 60.0f, true);
                    for (Unit* target : targets)
                        me->CastSpell(target, _twilight ? SPELL_TWILIGHT : SPELL_PURIFIED, true);
                    events.Repeat(20s);
                    break;
                }
                case EVENT_WAVE:
                    Talk(SAY_WAVE);
                    SendWave();
                    events.Repeat(30s);
                    break;
                case EVENT_WAVE_TICK:
                    if (UpdateWave())
                        events.Repeat(250ms);
                    break;
                case EVENT_TWILIGHT_PHASE:
                    _twilight = true;
                    events.ScheduleEvent(EVENT_SMITE, 1s);
                    events.ScheduleEvent(EVENT_SHEAR, 6s);
                    events.ScheduleEvent(EVENT_ORBS, 12s);
                    events.ScheduleEvent(EVENT_WAVE, 20s);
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
    // Vague de vertu / du Crépuscule : une vague part de derrière l'archevêque et traverse la salle
    void SendWave()
    {
        Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 80.0f, true);
        if (!target)
            return;

        if (Creature* oldWave = ObjectAccessor::GetCreature(*me, _waveGuid))
            oldWave->DespawnOrUnsummon();

        float const angle = me->GetAngle(target);
        Position start = me->GetPosition();
        start.m_positionX -= 15.0f * std::cos(angle);
        start.m_positionY -= 15.0f * std::sin(angle);
        float startZ = me->GetMap()->GetHeight(me->GetPhaseShift(), start.GetPositionX(), start.GetPositionY(), me->GetPositionZ() + 8.0f, true, 25.0f);
        if (std::isfinite(startZ) && std::abs(startZ - me->GetPositionZ()) <= 15.0f)
            start.m_positionZ = startZ;

        Position end = me->GetPosition();
        end.m_positionX += 70.0f * std::cos(angle);
        end.m_positionY += 70.0f * std::sin(angle);
        float endZ = me->GetMap()->GetHeight(me->GetPhaseShift(), end.GetPositionX(), end.GetPositionY(), me->GetPositionZ() + 8.0f, true, 25.0f);
        if (std::isfinite(endZ) && std::abs(endZ - me->GetPositionZ()) <= 15.0f)
            end.m_positionZ = endZ;

        start.SetOrientation(angle);

        if (Creature* wave = me->SummonCreature(_twilight ? NPC_WAVE_OF_TWILIGHT : NPC_WAVE_OF_VIRTUE, start, TEMPSUMMON_TIMED_DESPAWN, 15000))
        {
            wave->SetFaction(me->GetFaction());
            wave->SetReactState(REACT_PASSIVE);
            wave->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
            wave->SetDisableGravity(true);
            wave->SetSpeedRate(MOVE_RUN, 1.2f);
            // Azimov : 103676 / 103778 non vérifiés ; lancés seulement s'ils ne portent qu'une aura factice
            // (une aura périodique ou un effet de dégâts referait frapper la vague plusieurs fois)
            if (IsCosmeticSpell(_twilight ? 103778u : 103676u))
                wave->CastSpell(wave, _twilight ? 103778u : 103676u, true);
            wave->GetMotionMaster()->MovePoint(0, end, false);
            _waveGuid = wave->GetGUID();
            _waveHit.clear();
            events.ScheduleEvent(EVENT_WAVE_TICK, 250ms);
        }
    }

    static bool IsCosmeticSpell(uint32 spellId)
    {
        SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
        if (!info)
            return false;
        bool hasEffect = false;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            uint32 const effect = info->Effects[i].Effect;
            if (!effect)
                continue;
            if (effect != SPELL_EFFECT_APPLY_AURA || info->Effects[i].ApplyAuraName != SPELL_AURA_DUMMY)
                return false;
            hasEffect = true;
        }
        return hasEffect;
    }

    // Chaque joueur n'est touché qu'une fois par vague
    bool UpdateWave()
    {
        Creature* wave = ObjectAccessor::GetCreature(*me, _waveGuid);
        if (!wave || !wave->IsAlive())
            return false;

        std::vector<Player*> newlyHit;
        for (auto const& ref : me->GetMap()->GetPlayers())
        {
            Player* player = ref.GetSource();
            if (!player || !player->IsAlive() || player->IsGameMaster() || _waveHit.count(player->GetGUID()))
                continue;
            if (wave->IsWithinDist2d(player, 5.0f))
                newlyHit.push_back(player);
        }

        if (!newlyHit.empty())
        {
            uint32 const hitSpellId = _twilight ? SPELL_WAVE_OF_TWILIGHT_HIT : SPELL_WAVE_OF_VIRTUE_HIT;
            SpellInfo const* hitInfo = sSpellMgr->GetSpellInfo(hitSpellId);
            bool const isArea = hitInfo && hitInfo->Effects[EFFECT_0].TargetA.IsArea();
            CastSpellExtraArgs args(SPELLVALUE_BASE_POINT0, 48750);
            args.SetTriggerFlags(TRIGGERED_FULL_MASK);

            if (isArea)
            {
                for (auto const& ref : me->GetMap()->GetPlayers())
                    if (Player* player = ref.GetSource())
                        if (wave->IsWithinDist2d(player, 8.0f))
                            _waveHit.insert(player->GetGUID());
                wave->CastSpell(wave, hitSpellId, args);
            }
            else
            {
                for (Player* player : newlyHit)
                {
                    _waveHit.insert(player->GetGUID());
                    wave->CastSpell(player, hitSpellId, args);
                }
            }
        }

        return true;
    }

    ObjectGuid _waveGuid;
    GuidSet _waveHit;

    bool _twilight;
    bool _transition;
};
}
}

void AddSC_instance_hour_of_twilight()
{
    using namespace HourOfTwilight;
    new instance_hour_of_twilight();

    // Azimov : Arcurion
    using namespace HourOfTwilight::Arcurion;
    RegisterHourOfTwilightCreatureAI(boss_arcurion);

    // Azimov : Asira Aubetueuse
    using namespace HourOfTwilight::Asira;
    RegisterHourOfTwilightCreatureAI(boss_asira_dawnslayer);

    // Azimov : Archeveque Benedictus
    using namespace HourOfTwilight::Benedictus;
    RegisterHourOfTwilightCreatureAI(boss_archbishop_benedictus);
}
