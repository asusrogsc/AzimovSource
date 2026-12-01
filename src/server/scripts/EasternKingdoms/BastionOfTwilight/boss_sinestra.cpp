/*
 * Azimov Online : Sinestra (Bastion du Crépuscule, héroïque).
 * Porté et réécrit à partir du script AshamaneCore / Forgotten Lands (GPL v2).
 *
 * Phase 1 (60 % -> 30 %) : Supplice, Souffle de flammes, Tranche-crépuscule (2 orbes reliés par un rayon),
 *                          Explosion crépusculaire si personne au corps à corps, dragonnets (essence qui les relève).
 * Phase 2 (30 %)          : Barrière de mana, Calen apparaît et lutte contre Sinestra (rayons), les 2 œufs deviennent
 *                          vulnérables, drakes et Lanceurs de rancune arrivent. Calen perd 1 % de vie toutes les 2 s :
 *                          s'il meurt, Sinestra devient enragée.
 * Phase 3 (2 œufs morts)  : Calen se sacrifie et donne l'Essence du rouge au raid, la phase 1 reprend.
 */

#include "ScriptMgr.h"
#include "CellImpl.h"
#include "GameObject.h"
#include "GridNotifiersImpl.h"
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "Spell.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "bastion_of_twilight.h"

#include <list>
#include <vector>

namespace BastionOfTwilight
{
enum SinestraSpells
{
    SPELL_WRACK                 = 89421,
    SPELL_WRACK_JUMP            = 89435,
    SPELL_FLAME_BREATH          = 90125,
    SPELL_TWILIGHT_SLICER       = 92851,
    SPELL_TWILIGHT_PULSE        = 92957,
    SPELL_DRAINED               = 89350,
    SPELL_PURPLE_BEAM           = 88518,
    SPELL_SIN_TWILIGHT_BLAST    = 89280,
    SPELL_TWILIGHT_SPIT         = 89299,
    SPELL_TWILIGHT_ESSENCE      = 89284,
    SPELL_TWILIGHT_POWER        = 87220,
    SPELL_FIERY_RESOLVE         = 87221,
    SPELL_MANA_BARRIER          = 87299,
    SPELL_TWILIGHT_CARAPACE     = 87654,
    SPELL_ESSENCE_OF_THE_RED    = 87946,
    SPELL_ABSORB_ESSENCE        = 90107,
    SPELL_TWILIGHT_BREATH       = 110212,
    SPELL_UNLEASH_ESSENCE       = 90028
};

enum SinestraNpcs
{
    NPC_PULSING_TWILIGHT_EGG    = 46842,
    NPC_CALEN                   = 46277,
    NPC_SINESTRA_CHANNEL_TARGET = 46835,
    NPC_CHANNEL_TARGET_SUMMON   = 46288,
    NPC_TWILIGHT_WHELP          = 48050,
    NPC_TWILIGHT_ESSENCE        = 48018,
    NPC_SHADOW_ORB              = 49863,
    NPC_TWILIGHT_DRAKE          = 55636,
    NPC_TWILIGHT_SPITECALLER    = 48415
};

enum SinestraTexts
{
    // Sinestra
    SAY_AGGRO           = 0,
    SAY_SLAY            = 1,
    SAY_WHELPS          = 2,
    SAY_PHASE_2         = 3,
    SAY_CALEN_DEAD      = 4,
    SAY_PHASE_3         = 5,
    SAY_DEATH           = 6,

    // Calen
    SAY_CALEN_ARRIVE    = 0,
    SAY_CALEN_LOST      = 1,
    SAY_CALEN_SACRIFICE = 2
};

enum SinestraEvents
{
    EVENT_WRACK = 1,
    EVENT_FLAME_BREATH,
    EVENT_TWILIGHT_SLICER,
    EVENT_ORB_START_CHANNEL,
    EVENT_RESET_ORBS,
    EVENT_CHECK_MELEE,
    EVENT_WHELPS,
    EVENT_START_MAGIC_FIGHT,
    EVENT_TWILIGHT_DRAKE,
    EVENT_SPITECALLER,
    EVENT_CALEN_DRAIN,

    EVENT_SPIT,
    EVENT_TWILIGHT_BREATH,
    EVENT_UNLEASH_ESSENCE,
    EVENT_ESSENCE_CHECK
};

enum SinestraPhases
{
    PHASE_NONE  = 0,
    PHASE_ONE   = 1,
    PHASE_TWO   = 2,
    PHASE_THREE = 3
};

enum SinestraActions
{
    ACTION_EGG_DIED             = 1,
    ACTION_WHELP_REVIVED        = 2
};

static Position const AddSpawnPos[9] =
{
    { -985.92f,  -819.84f, 438.59f, 0.87f },
    { -975.81f,  -815.15f, 438.59f, 1.02f },
    { -962.71f,  -805.22f, 438.59f, 1.77f },
    { -948.02f,  -799.14f, 438.59f, 2.09f },
    { -943.09f,  -787.05f, 438.59f, 2.59f },
    { -994.34f,  -739.91f, 438.59f, 5.39f },
    { -1005.45f, -746.29f, 438.59f, 5.51f },
    { -1018.57f, -760.42f, 438.59f, 5.71f },
    { -1029.42f, -774.76f, 438.59f, 0.22f }
};

static Position const EggPos[2] =
{
    { -993.72f, -669.54f, 440.20f, 4.57f },
    { -901.25f, -768.70f, 441.35f, 3.33f }
};

static Position const CalenPos         = { -1009.35f, -801.97f, 438.59f, 0.81f };
static Position const ChannelTargetPos = { -988.828f, -787.879f, 449.618f, 0.49f };

static void PrepareEgg(Creature* egg, Unit* caster)
{
    egg->SetReactState(REACT_PASSIVE);
    egg->AttackStop();
    egg->StopMoving();
    egg->SetControlled(true, UNIT_STATE_ROOT);
    if (!egg->HasAura(SPELL_TWILIGHT_CARAPACE))
        caster->AddAura(SPELL_TWILIGHT_CARAPACE, egg);
}

struct boss_sinestra final : public BossAI
{
    boss_sinestra(Creature* creature) : BossAI(creature, DATA_SINESTRA), _phase(PHASE_NONE), _killedEggs(0) { }

    void Reset() override
    {
        _Reset();
        _phase = PHASE_NONE;
        _killedEggs = 0;
        _orbs.clear();
        CleanupEncounter(true);
    }

    void JustEngagedWith(Unit* who) override
    {
        BossAI::JustEngagedWith(who);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me);
        DoZoneInCombat();

        _phase = PHASE_ONE;
        me->SetHealth(me->CountPctFromMaxHealth(60));   // Sinestra commence à 60 %
        me->AddAura(SPELL_DRAINED, me);                 // -40 % de dégâts en phase 1
        Talk(SAY_AGGRO);

        // Œufs : ceux placés en base, sinon invoqués
        _eggGUIDs.clear();
        std::list<Creature*> eggs;
        me->GetCreatureListWithEntryInGrid(eggs, NPC_PULSING_TWILIGHT_EGG, 250.f);
        for (Creature* egg : eggs)
        {
            if (egg->IsSummon())
                continue;
            if (!egg->IsAlive())
                egg->Respawn(true);
            PrepareEgg(egg, me);
            _eggGUIDs.push_back(egg->GetGUID());
        }
        for (size_t i = _eggGUIDs.size(); i < 2; ++i)
            if (Creature* egg = me->SummonCreature(NPC_PULSING_TWILIGHT_EGG, EggPos[i], TEMPSUMMON_CORPSE_DESPAWN))
            {
                PrepareEgg(egg, me);
                _eggGUIDs.push_back(egg->GetGUID());
            }

        SchedulePhaseOneAbilities(20s, 25s);
    }

    void SchedulePhaseOneAbilities(Seconds whelpMin, Seconds whelpMax)
    {
        events.ScheduleEvent(EVENT_WRACK, 15s);
        events.ScheduleEvent(EVENT_FLAME_BREATH, 20s);
        events.ScheduleEvent(EVENT_TWILIGHT_SLICER, 28s);
        events.ScheduleEvent(EVENT_CHECK_MELEE, 2s);
        events.ScheduleEvent(EVENT_WHELPS, whelpMin, whelpMax);
    }

    void JustSummoned(Creature* summon) override
    {
        summons.Summon(summon);
        switch (summon->GetEntry())
        {
            case NPC_TWILIGHT_WHELP:
            case NPC_TWILIGHT_DRAKE:
            case NPC_TWILIGHT_SPITECALLER:
                DoZoneInCombat(summon);
                break;
            default:
                break;
        }
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->GetTypeId() == TYPEID_PLAYER)
            Talk(SAY_SLAY);
    }

    void EnterEvadeMode(EvadeReason /*why*/) override
    {
        _EnterEvadeMode();
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        CleanupEncounter(true);
        summons.DespawnAll();
        _DespawnAtEvade();
    }

    void JustDied(Unit* /*killer*/) override
    {
        _JustDied();
        Talk(SAY_DEATH);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        CleanupEncounter(false);

        // Coffre(s) de l'antre : cachés en base (spawntimesecs négatif), ils apparaissent à la mort de Sinestra
        std::list<GameObject*> chests;
        Trinity::GameObjectInRangeCheck check(me->GetPositionX(), me->GetPositionY(), me->GetPositionZ(), 150.f);
        Trinity::GameObjectListSearcher<Trinity::GameObjectInRangeCheck> searcher(me, chests, check);
        Cell::VisitGridObjects(me, searcher, 150.f);
        for (GameObject* chest : chests)
            if (chest->GetGoType() == GAMEOBJECT_TYPE_CHEST && !chest->isSpawned())
                instance->DoRespawnGameObject(chest->GetGUID(), 7 * DAY);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        if (_phase == PHASE_ONE && me->HealthBelowPctDamaged(30, damage))
            StartPhaseTwo();
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_EGG_DIED)
        {
            ++_killedEggs;
            if (_killedEggs >= 2 && _phase == PHASE_TWO)
                StartPhaseThree();
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        events.Update(diff);

        // En phase 2, Sinestra canalise : les événements continuent quand même
        if (me->HasUnitState(UNIT_STATE_CASTING) && _phase != PHASE_TWO)
            return;

        while (uint32 eventId = events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_WRACK:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 100.f, true))
                        DoCast(target, SPELL_WRACK, true);
                    events.Repeat(75s, 80s);
                    break;
                case EVENT_FLAME_BREATH:
                    DoCastAOE(SPELL_FLAME_BREATH);
                    events.Repeat(20s);
                    break;
                case EVENT_TWILIGHT_SLICER:
                    SummonOrbs();
                    events.ScheduleEvent(EVENT_ORB_START_CHANNEL, 3500ms);
                    events.ScheduleEvent(EVENT_RESET_ORBS, 18s);
                    events.Repeat(28s);
                    break;
                case EVENT_ORB_START_CHANNEL:
                    if (_orbs.size() == 2)
                    {
                        Creature* orb0 = ObjectAccessor::GetCreature(*me, _orbs[0]);
                        Creature* orb1 = ObjectAccessor::GetCreature(*me, _orbs[1]);
                        if (orb0 && orb1)
                        {
                            orb1->CastSpell(orb0, SPELL_TWILIGHT_SLICER, true);
                            for (Creature* orb : { orb0, orb1 })
                                if (Unit* victim = ObjectAccessor::GetUnit(*orb, orb->GetTarget()))
                                    orb->GetMotionMaster()->MoveFollow(victim, 0.f, 0.f);
                        }
                    }
                    break;
                case EVENT_RESET_ORBS:
                    _orbs.clear();
                    instance->DoRemoveAurasDueToSpellOnPlayers(SPELL_PURPLE_BEAM);
                    break;
                case EVENT_CHECK_MELEE:
                    if (Unit* victim = me->GetVictim())
                        if (!me->IsWithinMeleeRange(victim))
                            if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 100.f, true))
                                DoCast(target, SPELL_SIN_TWILIGHT_BLAST);
                    events.Repeat(2s);
                    break;
                case EVENT_WHELPS:
                    for (uint8 i = 0; i < 5; ++i)
                        me->SummonCreature(NPC_TWILIGHT_WHELP, AddSpawnPos[urand(0, 8)], TEMPSUMMON_CORPSE_TIMED_DESPAWN, 120000);
                    Talk(SAY_WHELPS);
                    events.Repeat(50s, 60s);
                    break;
                case EVENT_START_MAGIC_FIGHT:
                    StartMagicFight();
                    break;
                case EVENT_TWILIGHT_DRAKE:
                    me->SummonCreature(NPC_TWILIGHT_DRAKE, AddSpawnPos[urand(0, 8)], TEMPSUMMON_CORPSE_TIMED_DESPAWN, 30000);
                    events.Repeat(18s, 30s);
                    break;
                case EVENT_SPITECALLER:
                    me->SummonCreature(NPC_TWILIGHT_SPITECALLER, AddSpawnPos[urand(0, 8)], TEMPSUMMON_CORPSE_TIMED_DESPAWN, 30000);
                    events.Repeat(18s, 35s);
                    break;
                case EVENT_CALEN_DRAIN:
                    if (Creature* calen = ObjectAccessor::GetCreature(*me, _calenGUID))
                    {
                        if (!calen->IsAlive())
                            break;
                        uint32 loss = calen->CountPctFromMaxHealth(1);
                        if (calen->GetHealth() <= loss + 1)
                        {
                            calen->AI()->Talk(SAY_CALEN_LOST);
                            calen->KillSelf();
                            Talk(SAY_CALEN_DEAD);
                            DoCastSelf(SPELL_BERSERK, true);
                            break;
                        }
                        calen->SetHealth(calen->GetHealth() - loss);
                    }
                    events.Repeat(2s);
                    break;
                default:
                    break;
            }

            if (me->HasUnitState(UNIT_STATE_CASTING) && _phase != PHASE_TWO)
                return;
        }

        if (_phase != PHASE_TWO)
            DoMeleeAttackIfReady();
    }

private:
    void SummonOrbs()
    {
        _orbs.clear();
        for (uint8 i = 0; i < 2; ++i)
        {
            Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 100.f, true, true, -SPELL_PURPLE_BEAM);
            if (!target)
                continue;

            Position pos = target->GetPosition();
            float dist = frand(5.f, 20.f);
            float angle = frand(0.f, float(2 * M_PI));
            pos.Relocate(pos.GetPositionX() + std::cos(angle) * dist, pos.GetPositionY() + std::sin(angle) * dist, pos.GetPositionZ());

            if (Creature* orb = me->SummonCreature(NPC_SHADOW_ORB, pos, TEMPSUMMON_TIMED_DESPAWN, 15000))
            {
                orb->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
                orb->SetReactState(REACT_PASSIVE);
                orb->SetTarget(target->GetGUID());
                orb->SetWalk(true);
                orb->CastSpell(orb, SPELL_TWILIGHT_PULSE, true);
                if (Aura* aura = orb->AddAura(SPELL_PURPLE_BEAM, target))
                    aura->SetDuration(18000);
                _orbs.push_back(orb->GetGUID());
            }
        }
    }

    void StartPhaseTwo()
    {
        _phase = PHASE_TWO;
        events.Reset();
        me->RemoveAurasDueToSpell(SPELL_DRAINED);
        DoCastSelf(SPELL_MANA_BARRIER, true);
        Talk(SAY_PHASE_2);
        events.ScheduleEvent(EVENT_START_MAGIC_FIGHT, 2s);
        events.ScheduleEvent(EVENT_TWILIGHT_DRAKE, 18s, 30s);
        events.ScheduleEvent(EVENT_SPITECALLER, 18s, 35s);
    }

    void StartMagicFight()
    {
        Creature* calen = me->FindNearestCreature(NPC_CALEN, 250.f, true);
        if (!calen)
            calen = me->SummonCreature(NPC_CALEN, CalenPos, TEMPSUMMON_MANUAL_DESPAWN);
        if (!calen)
            return;

        _calenGUID = calen->GetGUID();
        calen->SetVisible(true);
        calen->SetFullHealth();
        calen->SetReactState(REACT_PASSIVE);
        calen->AI()->Talk(SAY_CALEN_ARRIVE);

        Creature* target = me->FindNearestCreature(NPC_SINESTRA_CHANNEL_TARGET, 250.f, true);
        if (!target)
        {
            target = me->SummonCreature(NPC_CHANNEL_TARGET_SUMMON, ChannelTargetPos, TEMPSUMMON_MANUAL_DESPAWN);
            if (target)
            {
                target->SetDisableGravity(true);
                target->SetHover(true);
            }
        }

        if (target)
        {
            target->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
            calen->CastSpell(target, SPELL_FIERY_RESOLVE, false);
            me->CastSpell(target, SPELL_TWILIGHT_POWER, false);
        }

        // Les œufs perdent leur carapace
        for (ObjectGuid const& guid : _eggGUIDs)
            if (Creature* egg = ObjectAccessor::GetCreature(*me, guid))
                egg->RemoveAurasDueToSpell(SPELL_TWILIGHT_CARAPACE);

        events.ScheduleEvent(EVENT_CALEN_DRAIN, 2s);
    }

    void StartPhaseThree()
    {
        _phase = PHASE_THREE;
        events.Reset();
        me->InterruptNonMeleeSpells(false);
        me->RemoveAurasDueToSpell(SPELL_MANA_BARRIER);
        Talk(SAY_PHASE_3);

        if (Creature* calen = ObjectAccessor::GetCreature(*me, _calenGUID))
        {
            calen->InterruptNonMeleeSpells(false);
            calen->AI()->Talk(SAY_CALEN_SACRIFICE);
            instance->instance->DoOnPlayers([calen](Player* player)
            {
                if (player->IsAlive())
                    calen->CastSpell(player, SPELL_ESSENCE_OF_THE_RED, true);
            });
            calen->DespawnOrUnsummon(3s);
        }

        SchedulePhaseOneAbilities(15s, 25s);
    }

    void CleanupEncounter(bool resetEggs)
    {
        instance->DoRemoveAurasDueToSpellOnPlayers(SPELL_ESSENCE_OF_THE_RED);
        instance->DoRemoveAurasDueToSpellOnPlayers(SPELL_PURPLE_BEAM);
        instance->DoRemoveAurasDueToSpellOnPlayers(SPELL_WRACK);

        for (uint32 entry : { uint32(NPC_TWILIGHT_WHELP), uint32(NPC_TWILIGHT_ESSENCE), uint32(NPC_SHADOW_ORB), uint32(NPC_TWILIGHT_DRAKE), uint32(NPC_TWILIGHT_SPITECALLER) })
        {
            std::list<Creature*> list;
            me->GetCreatureListWithEntryInGrid(list, entry, 250.f);
            for (Creature* c : list)
                c->DespawnOrUnsummon();
        }

        // Calen caché jusqu'à la phase 2
        std::list<Creature*> calens;
        me->GetCreatureListWithEntryInGrid(calens, NPC_CALEN, 250.f);
        for (Creature* calen : calens)
        {
            if (calen->IsSummon())
                calen->DespawnOrUnsummon();
            else
            {
                calen->InterruptNonMeleeSpells(false);
                if (!calen->IsAlive())
                    calen->Respawn(true);
                calen->SetVisible(false);
            }
        }
        _calenGUID.Clear();

        if (resetEggs)
        {
            std::list<Creature*> eggs;
            me->GetCreatureListWithEntryInGrid(eggs, NPC_PULSING_TWILIGHT_EGG, 250.f);
            for (Creature* egg : eggs)
            {
                if (egg->IsSummon())
                    egg->DespawnOrUnsummon();
                else
                {
                    if (!egg->IsAlive())
                        egg->Respawn(true);
                    PrepareEgg(egg, me);
                }
            }
        }
        _eggGUIDs.clear();
    }

    uint8 _phase;
    uint8 _killedEggs;
    ObjectGuid _calenGUID;
    std::vector<ObjectGuid> _orbs;
    std::vector<ObjectGuid> _eggGUIDs;
};

// 46842 - Œuf crépusculaire palpitant
struct npc_sinestra_twilight_egg final : public ScriptedAI
{
    npc_sinestra_twilight_egg(Creature* creature) : ScriptedAI(creature) { }

    void InitializeAI() override
    {
        me->SetReactState(REACT_PASSIVE);
        me->SetControlled(true, UNIT_STATE_ROOT);
    }

    void AttackStart(Unit* /*who*/) override { }
    void UpdateAI(uint32 /*diff*/) override { }

    void JustDied(Unit* /*killer*/) override
    {
        if (InstanceScript* instance = me->GetInstanceScript())
            if (Creature* sinestra = instance->GetCreature(DATA_SINESTRA))
                if (sinestra->IsAIEnabled())
                    sinestra->AI()->DoAction(ACTION_EGG_DIED);
    }
};

// 46277 - Calen : caché tant que la phase 2 n'a pas commencé
struct npc_sinestra_calen final : public ScriptedAI
{
    npc_sinestra_calen(Creature* creature) : ScriptedAI(creature) { }

    void InitializeAI() override
    {
        me->SetReactState(REACT_PASSIVE);
        if (!me->IsSummon())
            if (InstanceScript* instance = me->GetInstanceScript())
                if (instance->GetBossState(DATA_SINESTRA) != IN_PROGRESS)
                    me->SetVisible(false);
    }

    void AttackStart(Unit* /*who*/) override { }
    void UpdateAI(uint32 /*diff*/) override { }
};

// 48050 - Dragonnet du Crépuscule
struct npc_sinestra_twilight_whelp final : public ScriptedAI
{
    npc_sinestra_twilight_whelp(Creature* creature) : ScriptedAI(creature), _revived(false) { }

    void Reset() override
    {
        _events.Reset();
        _events.ScheduleEvent(EVENT_SPIT, 10s, 35s);
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_WHELP_REVIVED)
            _revived = true;
    }

    void JustDied(Unit* /*killer*/) override
    {
        if (_revived)
            return;

        // Laisse une essence qui relève les dragonnets morts à côté
        if (Creature* essence = me->SummonCreature(NPC_TWILIGHT_ESSENCE, me->GetPosition(), TEMPSUMMON_TIMED_DESPAWN, 120000))
        {
            essence->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
            essence->SetReactState(REACT_PASSIVE);
            essence->SetControlled(true, UNIT_STATE_ROOT);
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);

        while (uint32 eventId = _events.ExecuteEvent())
        {
            if (eventId == EVENT_SPIT)
            {
                DoCastVictim(SPELL_TWILIGHT_SPIT);
                _events.Repeat(35s, 50s);
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
    bool _revived;
};

// 48018 - Essence crépusculaire : relève les dragonnets morts dans 5 m, nourrit les drakes
struct npc_sinestra_twilight_essence final : public ScriptedAI
{
    npc_sinestra_twilight_essence(Creature* creature) : ScriptedAI(creature) { }

    void InitializeAI() override
    {
        me->SetReactState(REACT_PASSIVE);
    }

    void JustAppeared() override
    {
        DoCastSelf(SPELL_TWILIGHT_ESSENCE, true);
        _events.ScheduleEvent(EVENT_ESSENCE_CHECK, 1s);
    }

    void AttackStart(Unit* /*who*/) override { }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);

        while (uint32 eventId = _events.ExecuteEvent())
        {
            if (eventId != EVENT_ESSENCE_CHECK)
                continue;

            float range = 5.f * me->GetObjectScale();

            std::list<Creature*> whelps;
            me->GetCreatureListWithEntryInGrid(whelps, NPC_TWILIGHT_WHELP, range);
            for (Creature* whelp : whelps)
            {
                if (whelp->IsAlive())
                    continue;
                Position pos = whelp->GetPosition();
                whelp->DespawnOrUnsummon();
                if (InstanceScript* instance = me->GetInstanceScript())
                    if (Creature* sinestra = instance->GetCreature(DATA_SINESTRA))
                        if (Creature* newWhelp = sinestra->SummonCreature(NPC_TWILIGHT_WHELP, pos, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 120000))
                            newWhelp->AI()->DoAction(ACTION_WHELP_REVIVED);
            }

            std::list<Creature*> drakes;
            me->GetCreatureListWithEntryInGrid(drakes, NPC_TWILIGHT_DRAKE, range);
            for (Creature* drake : drakes)
            {
                if (!drake->IsAlive())
                    continue;
                drake->AddAura(SPELL_ABSORB_ESSENCE, drake);
                me->DespawnOrUnsummon();
                return;
            }

            _events.Repeat(1s);
        }
    }

private:
    EventMap _events;
};

// 55636 - Drake du Crépuscule / 48415 - Lanceur de rancune
struct npc_sinestra_add final : public ScriptedAI
{
    npc_sinestra_add(Creature* creature) : ScriptedAI(creature) { }

    void Reset() override
    {
        _events.Reset();
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        if (me->GetEntry() == NPC_TWILIGHT_DRAKE)
            _events.ScheduleEvent(EVENT_TWILIGHT_BREATH, 7s, 10s);
        else
            _events.ScheduleEvent(EVENT_UNLEASH_ESSENCE, 22s, 30s);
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
                case EVENT_TWILIGHT_BREATH:
                    DoCastVictim(SPELL_TWILIGHT_BREATH);
                    _events.Repeat(15s, 20s);
                    break;
                case EVENT_UNLEASH_ESSENCE:
                    DoCastAOE(SPELL_UNLEASH_ESSENCE);
                    _events.Repeat(22s, 30s);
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

// 89421 - Supplice : dissipé -> saute sur 2 joueurs proches avec la durée restante
class spell_sinestra_wrack : public AuraScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WRACK_JUMP });
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (!GetTargetApplication()->GetRemoveMode().HasFlag(AuraRemoveFlags::ByEnemySpell))
            return;

        int32 duration = GetDuration();
        if (duration <= 0)
            return;

        GetTarget()->CastSpell(GetTarget(), SPELL_WRACK_JUMP, CastSpellExtraArgs(GetCasterGUID())
            .AddSpellMod(SPELLVALUE_MAX_TARGETS, 2)
            .AddSpellMod(SPELLVALUE_BASE_POINT1, duration));
    }

    void Register() override
    {
        AfterEffectRemove.Register(&spell_sinestra_wrack::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE, AURA_EFFECT_HANDLE_REAL);
    }
};

// 89435 - Saut de Supplice
class spell_sinestra_wrack_jump : public SpellScript
{
    void FilterTargets(std::list<WorldObject*>& targets)
    {
        targets.remove(GetCaster());
        targets.remove_if([](WorldObject* obj) { return obj->GetTypeId() != TYPEID_PLAYER; });
        targets.sort(Trinity::ObjectDistanceOrderPred(GetCaster()));
        if (targets.size() > 2)
            targets.resize(2);
    }

    void HandleHit(SpellEffIndex /*effIndex*/)
    {
        Unit* target = GetHitUnit();
        Unit* origin = GetOriginalCaster();
        if (!target || !origin)
            return;

        if (Aura* debuff = origin->AddAura(SPELL_WRACK, target))
            if (int32 duration = GetSpellValue()->EffectBasePoints[EFFECT_1])
                debuff->SetDuration(duration);
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_sinestra_wrack_jump::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENTRY);
        OnEffectHitTarget.Register(&spell_sinestra_wrack_jump::HandleHit, EFFECT_0, SPELL_EFFECT_ANY);
    }
};

// 92851 - Tranche-crépuscule : ne touche que les joueurs entre les deux orbes
class spell_sinestra_twilight_slicer : public SpellScript
{
    void FilterTargets(std::list<WorldObject*>& targets)
    {
        Unit* orb0 = GetExplTargetUnit();
        Unit* orb1 = GetCaster();
        if (!orb0 || !orb1)
        {
            targets.clear();
            return;
        }

        targets.remove_if([orb0, orb1](WorldObject* obj)
        {
            return !obj->IsInBetween(orb0, orb1, 2.f);
        });
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_sinestra_twilight_slicer::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
    }
};

} // namespace BastionOfTwilight

void AddSC_boss_sinestra()
{
    using namespace BastionOfTwilight;
    RegisterBastionOfTwilightCreatureAI(boss_sinestra);
    RegisterBastionOfTwilightCreatureAI(npc_sinestra_twilight_egg);
    RegisterBastionOfTwilightCreatureAI(npc_sinestra_calen);
    RegisterBastionOfTwilightCreatureAI(npc_sinestra_twilight_whelp);
    RegisterBastionOfTwilightCreatureAI(npc_sinestra_twilight_essence);
    RegisterBastionOfTwilightCreatureAI(npc_sinestra_add);
    RegisterSpellScript(spell_sinestra_wrack);
    RegisterSpellScript(spell_sinestra_wrack_jump);
    RegisterSpellScript(spell_sinestra_twilight_slicer);
}
