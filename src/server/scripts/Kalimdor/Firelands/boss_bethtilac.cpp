/*
 * This file is part of the TrinityCore Project. See AUTHORS for copyright.
 * GPL version 2 or (at your option) any later version; see COPYING.
 * AzimovSource adaptation, revised encounter implementation (Beth'tilac RC1.2 mobility hotfix).
 * See MECANIQUES_ET_SOURCES.md for timings, deliberate fallbacks and limits.
 */

#include "ScriptMgr.h"
#include "AzimovLootBeam.h"
#include "firelands.h"
#include "bethtilac_mechanics.h"
#include "Containers.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "ThreatManager.h"
#include "Vehicle.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace Firelands
{
namespace
{
namespace BM = BethMechanics;
enum BethSpell : uint32
{
    B_FLARE_WEB = 98934, B_FLARE_GROUND = 99859, B_RAIN = 99333,
    B_DEVASTATION = 99052, B_DEVASTATION_VISUAL = 99048,
    B_METEOR = 99073, B_METEOR_IMPACT = 99076, B_HOLE = 99071,
    B_HOLE_SEARCH = 99083, B_FILAMENT = 98623, B_FILAMENT_DOWN = 98149,
    B_FILAMENT_CLICK = 97196, B_TEMPERAMENT = 98958, B_ZERO_POWER = 96301,
    B_ACID_SPINNER = 98471, B_ACID_DRONE = 99934, B_WEB_SPIN = 97202,
    B_SPATTER = 99463, B_FIXATE = 99526, B_FIXATE_BUFF = 99559,
    B_LEECH = 99411, B_DRONE_ENERGIZE = 99211,
    B_CONSUME_DRONE = 99304, B_CONSUME_BOSS = 99332, B_CONSUME_BUFF = 100634,
    B_SEEPING_VENOM = 97079, B_AMBUSH_MARKER = 99127,
    B_BROOD_FIXATE = 99999, B_BURST = 99990, B_POISON = 99276,
    B_KISS = 99476, B_KISS_STACK = 99506, B_FRENZY = 99497,
    B_FRAGMENT = 100520, B_CHARGED_FOCUS = 100498
};
enum BethNpc : uint32
{
    B_SPINNER = 52524, B_DRONE = 52581, B_SPIDERLING = 52447,
    B_BROODLING = 53745, B_FILAMENT_NPC = 53082, B_WEB_RIP = 53450,
    B_CHITINOUS_FOCUS = 53970
};
enum BethData : uint32
{
    B_DATA_PHASE = 72001, B_DATA_ACHIEVEMENT, B_DATA_DRONE_DEATH,
    B_DATA_DRONE_ON_WEB, B_DATA_CONSUMED, B_DATA_CLAIMANT,
    B_DATA_WEB_KILLS, B_DATA_FIXATE_TARGET, B_DATA_ANCHOR_TARGET
};
enum BethPhase : uint8 { B_IDLE, B_ASCENDING, B_WEB, B_DEVASTATING, B_DESCENDING, B_GROUND };
enum BethPoint : uint32 { B_POINT_WEB = 72001, B_POINT_GROUND, B_POINT_SPINNER, B_POINT_LIFT };
enum BethEvent : uint32
{
    B_EVENT_FLARE = 1, B_EVENT_RAIN, B_EVENT_METEOR, B_EVENT_SPINNERS,
    B_EVENT_DRONE, B_EVENT_SPIDERLINGS, B_EVENT_FRENZY, B_EVENT_KISS,
    B_EVENT_ACID, B_EVENT_SPATTER, B_EVENT_WEB_SPIN, B_EVENT_FIXATE
};
enum BethAction : int32 { B_ACTION_P2 = 72001, B_ACTION_CLEANUP };

Position const BethWeb = { 58.05f, 379.35f, BM::WebZ, 3.91f };
Position const BethGround = { BM::CenterX, BM::CenterY, BM::GroundZ, 3.91f };
Position const BethDroneSpawn = { 11.773f, 479.865f, 78.510f, 0.0f };
std::array<Position, 3> const BethLanes = {{
    { 24.691f, 298.297f, 81.540f, 0.0f },
    { 134.570f, 360.037f, 85.420f, 0.0f },
    { 86.338f, 442.826f, 76.720f, 0.0f }
}};

bool BethOnWeb(WorldObject const* object) { return object && BM::OnWeb(object->GetPositionZ()); }
bool BethInRoom(WorldObject const* object)
{
    return object && BM::InRoom(object->GetPositionX(), object->GetPositionY(), object->GetPositionZ());
}
Creature* BethBoss(WorldObject const* object)
{
    if (InstanceScript* instance = object->GetInstanceScript())
        return instance->GetCreature(DATA_BETHTILAC);
    return nullptr;
}
bool BethInProgress(WorldObject const* object)
{
    InstanceScript* instance = object->GetInstanceScript();
    return instance && instance->GetBossState(DATA_BETHTILAC) == IN_PROGRESS;
}
bool BethP1(WorldObject const* object)
{
    if (Creature* boss = BethBoss(object))
        if (boss->IsAIEnabled())
        {
            uint32 phase = boss->AI()->GetData(B_DATA_PHASE);
            return phase == B_ASCENDING || phase == B_WEB || phase == B_DEVASTATING;
        }
    return false;
}
bool BethPlayer(Unit const* unit, bool web, bool canBeFeigned = false)
{
    Player const* player = unit ? unit->ToPlayer() : nullptr;
    return player && player->IsAlive() && !player->IsGameMaster() && BethInRoom(player)
        && BethOnWeb(player) == web && (canBeFeigned || !player->HasUnitState(UNIT_STATE_DIED));
}
Player* BethRandomPlayer(Creature* source, bool web, uint32 excludedAura = 0)
{
    std::vector<Player*> candidates;
    for (MapReference const& ref : source->GetMap()->GetPlayers())
        if (Player* player = ref.GetSource())
            if (BethPlayer(player, web) && (!excludedAura || !player->HasAura(excludedAura))
                && source->IsValidAttackTarget(player))
                candidates.push_back(player);
    return candidates.empty() ? nullptr : candidates[urand(0, uint32(candidates.size() - 1))];
}
void BethEngageRoom(Creature* creature)
{
    for (MapReference const& ref : creature->GetMap()->GetPlayers())
        if (Player* player = ref.GetSource())
            if (player->IsAlive() && !player->IsGameMaster() && BethInRoom(player))
                creature->EngageWithTarget(player);
}
Unit* BethThreatTarget(Creature* source, bool web)
{
    Unit* target = source->GetThreatManager().GetCurrentVictim();
    if (BethPlayer(target, web) && source->IsValidAttackTarget(target))
        return target;
    for (ThreatReference const* ref : source->GetThreatManager().GetSortedThreatList())
        if (BethPlayer(ref->GetVictim(), web) && source->IsValidAttackTarget(ref->GetVictim()))
            return ref->GetVictim();
    return nullptr;
}
void BethImmunities(Creature* creature)
{
    creature->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_KNOCK_BACK, true);
    creature->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_KNOCK_BACK_DEST, true);
    for (uint32 mechanic : { MECHANIC_GRIP, MECHANIC_STUN, MECHANIC_FEAR, MECHANIC_ROOT,
                            MECHANIC_FREEZE, MECHANIC_POLYMORPH, MECHANIC_HORROR,
                            MECHANIC_SAPPED, MECHANIC_CHARM, MECHANIC_DISORIENTED })
        creature->ApplySpellImmune(0, IMMUNITY_MECHANIC, mechanic, true);
    creature->ApplySpellImmune(0, IMMUNITY_STATE, SPELL_AURA_MOD_CONFUSE, true);
}
void BethFlight(Creature* creature, bool enabled)
{
    creature->SetCanFly(enabled);
    creature->SetDisableGravity(enabled);
    if (enabled)
        creature->AddUnitState(UNIT_STATE_IGNORE_PATHFINDING);
    else
        creature->ClearUnitState(UNIT_STATE_IGNORE_PATHFINDING);
}
// A completed ascent is a surface state, not an indefinite flying animation.
// Keep this boss-only: spinners, drones and filament carriers still need their
// own flight transitions. Surface posture does not prohibit combat chasing.
void BethStandOnSurface(Creature* creature)
{
    BethFlight(creature, false);
    creature->SetFall(false);
    // The core's automatic animation update is skipped for dead creatures and
    // can be skipped when a movement flag already has its requested value.
    creature->SetPlayHoverAnim(false);
    creature->SetAnimTier(AnimTier::Ground);
}
void BethRemovePlayerAura(Creature* source, uint32 spell)
{
    for (MapReference const& ref : source->GetMap()->GetPlayers())
        if (Player* player = ref.GetSource())
            player->RemoveAura(spell, source->GetGUID());
}
void BethDropPlayer(Player* player)
{
    // A local passage through the web collision, NOT a map-wide Z teleport.
    if (!BethInRoom(player) || !BethOnWeb(player) || player->GetVehicle())
        return;
    float ground = player->GetMap()->GetHeight(player->GetPhaseShift(), player->GetPositionX(),
        player->GetPositionY(), BM::GroundZ + 10.0f, true, 25.0f);
    if (ground < 50.0f || ground > 95.0f)
        ground = BM::GroundZ;
    player->NearTeleportTo(player->GetPositionX(), player->GetPositionY(), ground + 1.0f, player->GetOrientation());
    // Controlled pets must not remain stranded above the collision surface.
    for (Unit* pet : player->m_Controlled)
        if (pet->IsAlive() && BethInRoom(pet) && BethOnWeb(pet))
            pet->NearTeleportTo(player->GetPositionX(), player->GetPositionY(), ground + 1.0f, pet->GetOrientation());
}
bool BethCanConsume(Creature* eater, Creature* prey)
{
    return prey && prey->IsAlive() && prey->GetEntry() == B_SPIDERLING && prey->IsAIEnabled()
        && BM::CanConsume(eater->GetExactDist2d(prey), eater->GetPositionZ() - prey->GetPositionZ());
}
bool BethTryConsume(Creature* eater, uint32 spell)
{
    if (eater->HasUnitState(UNIT_STATE_CASTING))
        return false;
    std::list<Creature*> prey;
    eater->GetCreatureListWithEntryInGrid(prey, B_SPIDERLING, 10.0f);
    for (Creature* spiderling : prey)
        if (BethCanConsume(eater, spiderling) && !spiderling->AI()->GetGUID(B_DATA_CLAIMANT))
        {
            // Map update is single-threaded. Claim before casting: two eaters
            // cannot both receive the same spiderling's heal/buff.
            spiderling->AI()->SetGUID(eater->GetGUID(), B_DATA_CLAIMANT);
            if (eater->CastSpell(spiderling, spell) == SPELL_CAST_OK)
                return true;
            spiderling->AI()->SetGUID(ObjectGuid::Empty, B_DATA_CLAIMANT);
        }
    return false;
}
bool BethIsSpell(uint32 actual, uint32 base, WorldObject const* caster)
{
    return actual == base || actual == sSpellMgr->GetSpellIdForDifficulty(base, caster);
}
}

struct boss_bethtilac : BossAI
{
    explicit boss_bethtilac(Creature* creature) : BossAI(creature, DATA_BETHTILAC)
    {
        BethImmunities(me);
        me->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_INTERRUPT_CAST, true);
        me->setActive(true);
    }

    void Reset() override
    {
        // Reset also runs before InstanceScript::OnCreatureCreate.
        _phase = B_IDLE;
        _chaseTarget.Clear();
        _cycle.Reset();
        _achievement = {};
        _finishDevastation = false;
        _energyRemainder = _emptyTime = _consumeTimer = 0;
        _movementWatch = _devastationWatch = 0;
        _waveMask = _waveRemaining = _broodRemaining = _spinnerWaves = 0;
        _waveTimer = _broodTimer = 0;
        CleanupPlayers();
        CleanupSummons();
        _Reset();
        me->SetReactState(REACT_PASSIVE);
        me->SetPowerType(POWER_MANA);
        me->SetMaxPower(POWER_MANA, BM::BossEnergy);
        me->SetPower(POWER_MANA, BM::BossEnergy);
        DoCastSelf(B_ZERO_POWER, true);
        me->RemoveAurasDueToSpell(B_FRENZY);
        me->RemoveAurasDueToSpell(B_DEVASTATION_VISUAL);
        BethFlight(me, BethOnWeb(me));
        if (instance)
            instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
    }
    void JustEngagedWith(Unit* who) override
    {
        _JustEngagedWith(who);
        if (!BethInProgress(me))
            return;
        _phase = B_ASCENDING;
        _cycle.Reset();
        _achievement = {};
        _emptyTime = _energyRemainder = 0;
        me->SetReactState(REACT_PASSIVE);
        me->AttackStop();
        me->RemoveAurasByType(SPELL_AURA_MOD_TAUNT);
        BethFlight(me, true);
        me->GetMotionMaster()->MovePoint(B_POINT_WEB, BethWeb, false, 12.0f);
        _movementWatch = 12000;
        if (instance)
            instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me);
    }
    void MoveInLineOfSight(Unit* /*who*/) override { } // Pull by an attack, not by nearby trash.
    bool CanAIAttack(Unit const* target) const override
    {
        if (_phase == B_WEB || _phase == B_DEVASTATING)
            return BethPlayer(target, true);
        if (_phase == B_GROUND)
            return BethPlayer(target, false);
        return _phase == B_IDLE && BethInRoom(target);
    }
    void StopCombatMovement()
    {
        // MoveIdle alone only replaces the idle slot in this fork: it does NOT
        // remove an active chase. Never cancel the scripted ascent/descent here.
        if (me->GetMotionMaster()->GetMotionSlotType(MOTION_SLOT_ACTIVE) == CHASE_MOTION_TYPE)
        {
            me->StopMoving();
            me->GetMotionMaster()->Clear(MOTION_SLOT_ACTIVE);
            me->GetMotionMaster()->MoveIdle();
        }
        _chaseTarget.Clear();
    }
    void AttackStart(Unit* target) override
    {
        if (!target || !CanAIAttack(target) || !me->IsValidAttackTarget(target)
            || _phase == B_DEVASTATING || me->HasUnitState(UNIT_STATE_CASTING))
            return;

        if (me->GetVictim() != target && !me->Attack(target, true))
        {
            StopCombatMovement();
            return;
        }

        // Attack may have engaged the encounter and started the ascent. Check
        // the phase AFTER it: never replace a transit MovePoint with MoveChase.
        if (_phase != B_WEB && _phase != B_GROUND)
            return;

        // Follow the current valid target on its own floor, including the web.
        // Tracking the GUID also catches an external taunt/retarget when a
        // chase towards the previous target is still in the active slot.
        if (_chaseTarget != target->GetGUID()
            || me->GetMotionMaster()->GetMotionSlotType(MOTION_SLOT_ACTIVE) != CHASE_MOTION_TYPE)
        {
            me->GetMotionMaster()->MoveChase(target);
            _chaseTarget = target->GetGUID();
        }
    }
    void UpdateCombatPursuit()
    {
        if (_phase != B_WEB && _phase != B_GROUND)
            return;

        // This is deliberately checked even during casts: a target which
        // falls/dies/leaves the room must not retain a running chase spline.
        Unit* victim = BethThreatTarget(me, _phase == B_WEB);
        if (!victim)
        {
            me->AttackStop();
            StopCombatMovement();
            return;
        }
        if (me->HasUnitState(UNIT_STATE_CASTING))
        {
            StopCombatMovement();
            return;
        }

        AttackStart(victim);
        if (me->GetVictim() == victim)
            DoMeleeAttackIfReady();
    }
    void MovementInform(uint32 type, uint32 point) override
    {
        if (type != POINT_MOTION_TYPE)
            return;
        if (point == B_POINT_WEB && _phase == B_ASCENDING)
            BeginWeb();
        else if (point == B_POINT_GROUND && _phase == B_DESCENDING)
            BeginGround();
    }
    void BeginWeb()
    {
        _movementWatch = 0;
        _phase = B_WEB;
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
        BethStandOnSurface(me); // Ground animation; pursuit starts when a valid web target is available.
        me->SetPower(POWER_MANA, BM::BossEnergy);
        events.ScheduleEvent(B_EVENT_SPINNERS, 6000);
        events.ScheduleEvent(B_EVENT_DRONE, 40000);
        events.ScheduleEvent(B_EVENT_SPIDERLINGS, 12000);
        events.ScheduleEvent(B_EVENT_FLARE, 7000);
        events.ScheduleEvent(B_EVENT_RAIN, 5000);
        events.ScheduleEvent(B_EVENT_METEOR, 12000);
        // The central exit persists through all three Devastations.
        Position hole(BethGround);
        hole.m_positionZ = BM::WebZ;
        me->SummonCreature(B_WEB_RIP, hole, TEMPSUMMON_MANUAL_DESPAWN);
    }
    void BeginDescent()
    {
        _phase = B_DESCENDING;
        StopCombatMovement();
        events.Reset(); // Cancels pending add events as well as major wave events.
        _waveRemaining = _broodRemaining = _waveMask = 0;
        me->AttackStop();
        me->InterruptNonMeleeSpells(false);
        me->RemoveAurasDueToSpell(B_DEVASTATION_VISUAL);
        BethFlight(me, true);
        Talk(2);
        for (ObjectGuid const& guid : _owned)
            if (Creature* add = ObjectAccessor::GetCreature(*me, guid))
                if (add->IsAIEnabled())
                    add->AI()->DoAction(B_ACTION_P2);
        me->GetMotionMaster()->MovePoint(B_POINT_GROUND, BethGround, false, 8.0f);
        _movementWatch = 12000;
        // No automatic teleport of players who remained above.
    }
    void BeginGround()
    {
        _phase = B_GROUND;
        _movementWatch = 0;
        BethStandOnSurface(me);
        me->SetReactState(REACT_AGGRESSIVE);
        me->SetPower(POWER_MANA, 0);
        events.ScheduleEvent(B_EVENT_FLARE, 6000);
        events.ScheduleEvent(B_EVENT_FRENZY, 5000);
        events.ScheduleEvent(B_EVENT_KISS, 32000);
        _consumeTimer = 0;
    }
    void OnSpellCastFinished(SpellInfo const* spell, SpellFinishReason reason) override
    {
        if (BethIsSpell(spell->Id, B_DEVASTATION, me) && _phase == B_DEVASTATING
            && reason == SPELL_FINISHED_SUCCESSFUL_CAST)
            _finishDevastation = true; // Process after the native spell callback unwinds.
    }
    void JustSummoned(Creature* summon) override
    {
        summons.Summon(summon);
        _owned.push_back(summon->GetGUID());
        if (summon->GetEntry() == B_DRONE || summon->GetEntry() == B_SPINNER
            || summon->GetEntry() == B_SPIDERLING || summon->GetEntry() == B_BROODLING)
            BethEngageRoom(summon);
    }
    void SummonedCreatureDespawn(Creature* summon) override
    {
        BossAI::SummonedCreatureDespawn(summon);
        _owned.erase(std::remove(_owned.begin(), _owned.end(), summon->GetGUID()), _owned.end());
    }
    uint32 GetData(uint32 id) const override
    {
        switch (id)
        {
            case B_DATA_PHASE: return _phase;
            case B_DATA_ACHIEVEMENT: return _achievement.eligible;
            case B_DATA_WEB_KILLS: return _achievement.killsOnWeb;
            default: return 0;
        }
    }
    void SetData(uint32 id, uint32 value) override
    {
        if (id == B_DATA_DRONE_DEATH && BethInProgress(me))
            _achievement.Death(value != 0);
    }
    void CleanupPlayers()
    {
        for (MapReference const& ref : me->GetMap()->GetPlayers())
            if (Player* player = ref.GetSource())
            {
                if (player->HasAura(B_KISS, me->GetGUID()))
                    player->RemoveAurasDueToSpell(B_KISS_STACK);
                player->RemoveAura(B_KISS, me->GetGUID());
            }
    }
    void CleanupSummons()
    {
        // A copy is mandatory: a despawn callback may erase from _owned.
        std::vector<ObjectGuid> owned(_owned);
        for (ObjectGuid const& guid : owned)
            if (Creature* summon = ObjectAccessor::GetCreature(*me, guid))
            {
                if (summon->IsAIEnabled())
                    summon->AI()->DoAction(B_ACTION_CLEANUP);
                summon->DespawnOrUnsummon();
            }
        _owned.clear();
    }
    void RecoverLocalPlayers()
    {
        // Only encounter cleanup, never the normal phase-two transition.
        for (MapReference const& ref : me->GetMap()->GetPlayers())
            if (Player* player = ref.GetSource())
                if (player->IsAlive() && !player->IsGameMaster() && BethInRoom(player) && BethOnWeb(player))
                    BethDropPlayer(player);
    }
    void EnterEvadeMode(EvadeReason why) override
    {
        StopCombatMovement();
        _phase = B_IDLE;
        events.Reset();
        _waveRemaining = _broodRemaining = 0;
        CleanupPlayers();
        CleanupSummons();
        RecoverLocalPlayers();
        if (instance)
        {
            instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
            instance->SetBossState(DATA_BETHTILAC, FAIL);
        }
        BethFlight(me, true);
        BossAI::EnterEvadeMode(why);
    }
    void RecoverCorpse(bool diedAboveGround)
    {
        // JustDied is invoked after Unit::Kill has created the real corpse and
        // assigned its loot. Reposition that SAME object, never spawn a copy or
        // postpone death to force a fake health-based phase-two transition.
        me->StopMoving();
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
        BethStandOnSurface(me);
        if (!diedAboveGround || !BethInRoom(me))
            return;

        // Search BELOW the canopy, at the already-used phase-two landing point.
        // A top-down height query from WebZ would just find the web again.
        float ground = me->GetMap()->GetHeight(me->GetPhaseShift(), BethGround.GetPositionX(),
            BethGround.GetPositionY(), BM::GroundZ + 10.0f, true, 25.0f);
        if (!std::isfinite(ground) || ground < 50.0f || ground > 95.0f)
            ground = BM::GroundZ;
        AzimovLootBeam::Remove(me);
        me->NearTeleportTo(BethGround.GetPositionX(), BethGround.GetPositionY(), ground + 0.1f,
            BethGround.GetOrientation());
        // This fork creates a separate GO beam before JustDied. Refresh its
        // position from the existing loot; this function does NOT reroll loot.
        AzimovLootBeam::OnLootGenerated(me);
    }
    void JustDied(Unit* /*killer*/) override
    {
        // Preserve the transit state before switching to idle: a lethal hit
        // during the lower half of a descent can occur below WebThreshold.
        bool const diedAboveGround = BethOnWeb(me) || _phase == B_ASCENDING || _phase == B_DESCENDING;
        _phase = B_IDLE;
        _chaseTarget.Clear();
        _movementWatch = _devastationWatch = 0;
        _finishDevastation = false;
        events.Reset();
        _waveRemaining = _broodRemaining = _waveMask = 0;
        RecoverCorpse(diedAboveGround);
        CleanupPlayers();
        CleanupSummons();
        RecoverLocalPlayers();
        _JustDied();
        if (instance)
            instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        // The CriteriaScript reads the per-pull state. Never force-award 5821.
    }
    void LeavingWorld() override
    {
        CleanupPlayers();
        CleanupSummons();
    }
    bool AnyLivingPlayer() const
    {
        for (MapReference const& ref : me->GetMap()->GetPlayers())
            if (Player* p = ref.GetSource())
                if (p->IsAlive() && !p->IsGameMaster() && BethInRoom(p) && !p->HasUnitState(UNIT_STATE_DIED))
                    return true;
        return false;
    }
    void SpawnSpinners()
    {
        Talk(0);
        uint8 count = BM::SpinnersPerBatch(Is25ManRaid());
        ++_spinnerWaves;
        for (uint8 i = 0; i < count; ++i)
        {
            Position pos(BethWeb);
            pos.m_positionX += float(irand(-17, 17));
            pos.m_positionY += float(irand(-17, 17));
            if (Creature* spinner = me->SummonCreature(B_SPINNER, pos, TEMPSUMMON_MANUAL_DESPAWN))
                if (Creature* anchor = me->SummonCreature(B_FILAMENT_NPC, pos, TEMPSUMMON_MANUAL_DESPAWN))
                    if (anchor->IsAIEnabled())
                        anchor->AI()->SetGUID(spinner->GetGUID(), B_DATA_ANCHOR_TARGET);
        }
    }
    void UpdateWave(uint32 diff)
    {
        if (!BethP1(me)) return;
        if (_waveRemaining)
        {
            if (_waveTimer > diff) _waveTimer -= diff;
            else
            {
                _waveTimer = 500;
                for (uint8 lane = 0; lane < 3; ++lane)
                    if (_waveMask & (1u << lane))
                    {
                        Position pos(BethLanes[lane]);
                        pos.m_positionX += float(irand(-1, 1));
                        pos.m_positionY += float(irand(-1, 1));
                        me->SummonCreature(B_SPIDERLING, pos, TEMPSUMMON_MANUAL_DESPAWN);
                    }
                --_waveRemaining;
            }
        }
        if (_broodRemaining)
        {
            if (_broodTimer > diff) _broodTimer -= diff;
            else
            {
                _broodTimer = BM::BroodlingSpacing;
                for (uint8 lane = 0; lane < 3; ++lane)
                    if (_waveMask & (1u << lane))
                        me->SummonCreature(B_BROODLING, BethLanes[lane], TEMPSUMMON_MANUAL_DESPAWN);
                --_broodRemaining;
            }
        }
    }
    void UpdateAI(uint32 diff) override
    {
        if (_phase == B_IDLE || !me->IsAlive() || !BethInProgress(me))
            return;
        // Encounter clocks and wipe recovery MUST run without UpdateVictim().
        if (!AnyLivingPlayer())
        {
            _emptyTime += std::min(diff, 5000u);
            if (_emptyTime >= 5000)
            {
                EnterEvadeMode(EVADE_REASON_NO_HOSTILES);
                return;
            }
        }
        else
            _emptyTime = 0;
        if (!BethInRoom(me))
        {
            EnterEvadeMode(EVADE_REASON_BOUNDARY);
            return;
        }
        if (_movementWatch)
        {
            if (_movementWatch <= diff)
            {
                TC_LOG_WARN("scripts", "Beth'tilac: movement watchdog, checking maps/mmaps is recommended.");
                Position const& pos = _phase == B_ASCENDING ? BethWeb : BethGround;
                me->NearTeleportTo(pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(), pos.GetOrientation());
                me->GetMotionMaster()->Clear();
                if (_phase == B_ASCENDING) BeginWeb();
                else if (_phase == B_DESCENDING) BeginGround();
            }
            else
                _movementWatch -= diff;
        }
        events.Update(diff);
        UpdateWave(diff);
        if (_phase == B_DEVASTATING)
        {
            if (_finishDevastation)
            {
                _finishDevastation = false;
                _cycle.Finish(true);
                me->RemoveAurasDueToSpell(B_DEVASTATION_VISUAL);
                if (_cycle.Done())
                    BeginDescent();
                else
                {
                    _phase = B_WEB;
                    _energyRemainder = 0;
                    me->SetPower(POWER_MANA, BM::BossEnergy);
                    _spinnerWaves = 0;
                    events.RescheduleEvent(B_EVENT_SPINNERS, 12000);
                    events.RescheduleEvent(B_EVENT_RAIN, 5000);
                    events.RescheduleEvent(B_EVENT_FLARE, 7000);
                    events.RescheduleEvent(B_EVENT_METEOR, 12000);
                }
            }
            else if (!me->HasUnitState(UNIT_STATE_CASTING) || _devastationWatch <= diff)
            {
                // No false count on failed/interrupted casts, no permanent lock.
                me->InterruptNonMeleeSpells(false);
                _cycle.Finish(false);
                _phase = B_WEB;
                me->SetPower(POWER_MANA, 0);
            }
            else
                _devastationWatch -= diff;
        }
        if (_phase == B_WEB)
        {
            uint32 ticks = BM::ElapsedSeconds(diff, _energyRemainder);
            me->SetPower(POWER_MANA, BM::SubtractEnergy(uint32(std::max(0, me->GetPower(POWER_MANA))), uint64(ticks) * 100));
            if (!me->GetPower(POWER_MANA) && !me->HasUnitState(UNIT_STATE_CASTING) && _cycle.Begin())
            {
                StopCombatMovement();
                me->AttackStop();
                _phase = B_DEVASTATING;
                _devastationWatch = 12000;
                Talk(1);
                if (DoCastAOE(B_DEVASTATION) != SPELL_CAST_OK)
                {
                    _cycle.Finish(false);
                    _phase = B_WEB;
                }
            }
        }
        if (_phase == B_GROUND)
        {
            if (_consumeTimer <= diff)
            {
                _consumeTimer = 1000;
                BethTryConsume(me, B_CONSUME_BOSS);
            }
            else
                _consumeTimer -= diff;
        }
        // Add spawn clocks continue during the eight-second Devastation cast.
        while (uint32 event = events.ExecuteEvent())
        {
            if (me->HasUnitState(UNIT_STATE_CASTING)
                && event != B_EVENT_SPINNERS && event != B_EVENT_DRONE && event != B_EVENT_SPIDERLINGS)
            {
                events.ScheduleEvent(event, 250);
                continue;
            }
            switch (event)
            {
                case B_EVENT_SPINNERS:
                    if (BethP1(me) && _spinnerWaves < BM::SpinnerBatches)
                    {
                        SpawnSpinners();
                        if (_spinnerWaves < BM::SpinnerBatches) events.ScheduleEvent(event, 22000);
                    }
                    break;
                case B_EVENT_DRONE:
                    if (BethP1(me)) { me->SummonCreature(B_DRONE, BethDroneSpawn, TEMPSUMMON_MANUAL_DESPAWN); events.ScheduleEvent(event, 60000); }
                    break;
                case B_EVENT_SPIDERLINGS:
                    if (BethP1(me))
                    {
                        _waveMask = BM::LaneMask(Is25ManRaid(), urand(0, 2));
                        _waveRemaining = 5;
                        _waveTimer = 1;
                        _broodRemaining = BM::BroodlingsPerLane(IsHeroic());
                        _broodTimer = 1;
                        events.ScheduleEvent(event, 30000);
                    }
                    break;
                case B_EVENT_RAIN:
                    if (_phase == B_WEB && !BethRandomPlayer(me, true))
                        DoCastAOE(B_RAIN);
                    if (BethP1(me)) events.ScheduleEvent(event, 5000);
                    break;
                case B_EVENT_METEOR:
                    if (_phase == B_WEB)
                        if (Player* player = BethRandomPlayer(me, true))
                            me->CastSpell(player->GetPosition(), B_METEOR, true);
                    if (BethP1(me)) events.ScheduleEvent(event, 15000);
                    break;
                case B_EVENT_FLARE:
                    if (_phase == B_WEB) DoCastAOE(B_FLARE_WEB);
                    else if (_phase == B_GROUND) DoCastAOE(B_FLARE_GROUND);
                    events.ScheduleEvent(event, 6500);
                    break;
                case B_EVENT_FRENZY:
                    if (_phase == B_GROUND) { DoCastSelf(B_FRENZY, true); events.ScheduleEvent(event, 5000); }
                    break;
                case B_EVENT_KISS:
                    if (_phase == B_GROUND)
                    {
                        if (Unit* tank = BethThreatTarget(me, false))
                        {
                            DoCast(tank, B_KISS, true);
                            events.ScheduleEvent(event, 34000);
                        }
                        else events.ScheduleEvent(event, 1000);
                    }
                    break;
                default: break;
            }
        }
        UpdateCombatPursuit();
    }
private:
    BethPhase _phase = B_IDLE;
    BM::DevastationCycle _cycle;
    BM::DroneAchievement _achievement;
    ObjectGuid _chaseTarget;
    std::vector<ObjectGuid> _owned;
    bool _finishDevastation = false;
    uint32 _energyRemainder = 0, _emptyTime = 0, _consumeTimer = 0;
    uint32 _movementWatch = 0, _devastationWatch = 0, _waveTimer = 0, _broodTimer = 0;
    uint8 _waveMask = 0, _waveRemaining = 0, _broodRemaining = 0, _spinnerWaves = 0;
};

struct npc_bethtilac_cinderweb_spinner : ScriptedAI
{
    explicit npc_bethtilac_cinderweb_spinner(Creature* creature) : ScriptedAI(creature)
    {
        me->SetReactState(REACT_PASSIVE);
    }
    void IsSummonedBy(Unit* /*summoner*/) override
    {
        BethFlight(me, true);
        DoCastSelf(B_TEMPERAMENT, true);
        me->GetMotionMaster()->MovePoint(B_POINT_SPINNER, me->GetPositionX(), me->GetPositionY(), BM::GroundZ + 7.0f, false, 9.0f);
        _events.ScheduleEvent(B_EVENT_ACID, urand(5000, 10000));
        if (IsHeroic()) _events.ScheduleEvent(B_EVENT_WEB_SPIN, urand(12000, 18000));
    }
    void MakeFilament()
    {
        if (!_filament.Claim(BethInProgress(me) && BethP1(me))) return;
        if (Creature* boss = BethBoss(me))
        {
            Position pos(me->GetPosition());
            pos.m_positionZ = BM::GroundZ;
            boss->SummonCreature(B_FILAMENT_NPC, pos, TEMPSUMMON_TIMED_DESPAWN, 45000);
        }
    }
    void Drop()
    {
        if (_grounded) return;
        _grounded = true;
        MakeFilament(); // A taunt severs the strand; death must not make a second one.
        _events.CancelEvent(B_EVENT_WEB_SPIN);
        me->InterruptNonMeleeSpells(false);
        BethRemovePlayerAura(me, B_WEB_SPIN);
        me->RemoveAurasDueToSpell(B_FILAMENT);
        me->RemoveAurasDueToSpell(B_TEMPERAMENT);
        me->SetReactState(REACT_AGGRESSIVE);
        me->GetMotionMaster()->Clear();
        BethFlight(me, true);
        me->GetMotionMaster()->MovePoint(B_POINT_GROUND, me->GetPositionX(), me->GetPositionY(), BM::GroundZ, false, 12.0f);
        _falling = 3000;
    }
    void SpellHit(WorldObject* /*caster*/, SpellInfo const* spell) override
    {
        if (spell->HasEffect(SPELL_EFFECT_ATTACK_ME) || spell->HasAura(SPELL_AURA_MOD_TAUNT)) Drop();
    }
    void MovementInform(uint32 type, uint32 point) override
    {
        if (type == POINT_MOTION_TYPE && point == B_POINT_GROUND) { _falling = 0; BethFlight(me, false); }
    }
    void JustDied(Unit* /*killer*/) override
    {
        MakeFilament();
        BethRemovePlayerAura(me, B_WEB_SPIN);
        BethFlight(me, false);
    }
    void DoAction(int32 action) override
    {
        if (action == B_ACTION_CLEANUP) BethRemovePlayerAura(me, B_WEB_SPIN);
        if (action == B_ACTION_P2) Drop();
    }
    void LeavingWorld() override { BethRemovePlayerAura(me, B_WEB_SPIN); }
    bool CanAIAttack(Unit const* target) const override { return _grounded && !_falling && BethPlayer(target, false); }
    void AttackStart(Unit* victim) override
    {
        if (CanAIAttack(victim)) ScriptedAI::AttackStart(victim);
    }
    void SpellInterrupted(uint32 spell, uint32 /*duration*/) override
    {
        if (BethIsSpell(spell, B_WEB_SPIN, me))
        {
            BethRemovePlayerAura(me, B_WEB_SPIN);
            _events.RescheduleEvent(B_EVENT_WEB_SPIN, urand(25000, 30000));
        }
    }
    void UpdateAI(uint32 diff) override
    {
        if (!BethInProgress(me)) { me->DespawnOrUnsummon(); return; }
        if (_falling)
        {
            if (_falling <= diff)
            {
                _falling = 0;
                me->NearTeleportTo(me->GetPositionX(), me->GetPositionY(), BM::GroundZ, me->GetOrientation());
                BethFlight(me, false);
            }
            else _falling -= diff;
        }
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING)) return;
        while (uint32 event = _events.ExecuteEvent())
        {
            if (event == B_EVENT_ACID)
            {
                if (Player* target = BethRandomPlayer(me, false)) DoCast(target, B_ACID_SPINNER);
                _events.ScheduleEvent(event, urand(7000, 12000));
            }
            else if (event == B_EVENT_WEB_SPIN && !_grounded)
            {
                if (Player* target = BethRandomPlayer(me, false, B_WEB_SPIN)) DoCast(target, B_WEB_SPIN);
                _events.ScheduleEvent(event, 30000);
            }
            if (me->HasUnitState(UNIT_STATE_CASTING)) break;
        }
        if (_grounded && !_falling)
            if (Unit* victim = BethThreatTarget(me, false))
            {
                if (victim != me->GetVictim()) AttackStart(victim);
                if (me->GetMotionMaster()->GetCurrentMovementGeneratorType() != CHASE_MOTION_TYPE) me->GetMotionMaster()->MoveChase(victim);
                DoMeleeAttackIfReady();
            }
    }
private:
    EventMap _events;
    BM::SingleUse _filament;
    bool _grounded = false;
    uint32 _falling = 0;
};

struct npc_bethtilac_spiderweb_filament : ScriptedAI
{
    explicit npc_bethtilac_spiderweb_filament(Creature* creature) : ScriptedAI(creature)
    {
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE);
        me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);
        me->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_SPELLCLICK);
    }
    void DamageTaken(Unit* /*attacker*/, uint32& damage) override { damage = 0; }
    void IsSummonedBy(Unit* /*summoner*/) override { DoCastSelf(B_FILAMENT_DOWN, true); }
    void SetGUID(ObjectGuid const& guid, int32 id) override
    {
        if (id != B_DATA_ANCHOR_TARGET || !guid) return;
        // 98623 is an indefinite CHANNEL. A dedicated, boss-owned upper anchor
        // channels it: neither Beth nor the spinner may be locked by a visual.
        _anchorTarget = guid;
        me->RemoveFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_SPELLCLICK);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);
        me->RemoveAurasDueToSpell(B_FILAMENT_DOWN);
        BethFlight(me, true);
        if (Creature* spinner = ObjectAccessor::GetCreature(*me, guid))
            DoCast(spinner, B_FILAMENT, true);
    }
    void OnSpellClick(Unit* clicker, bool& result) override
    {
        bool eligible = !_anchorTarget && BethInProgress(me) && BethP1(me) && BethPlayer(clicker, false)
            && clicker->GetExactDist(me) <= 5.0f && !clicker->GetVehicle()
            && !clicker->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED);
        result = _claim.Claim(eligible);
        if (!result) return;
        _rider = clicker->GetGUID();
        me->RemoveFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_SPELLCLICK);
        _destination = me->GetPosition();
        _destination.m_positionZ = BM::WebZ + 0.5f;
        _destination.m_positionX += 3.0f; // Don't land exactly over the strand.
        // Use a configured, valid vehicle when the installation has one. Do not
        // invent a Vehicle.dbc ID: the public 4.3.4 template has VehicleId=0.
        if (me->GetVehicleKit())
        {
            clicker->EnterVehicle(me);
            _watch = 12000;
        }
        else
        {
            // Native upward spline fallback, not the old instant teleport.
            // MoveTakeoff does not grant the player permanent flying capability.
            clicker->GetMotionMaster()->MoveTakeoff(B_POINT_LIFT, _destination, 12.0f);
            _splineId = clicker->movespline->GetId();
            _boardingDelay = 500;
            _fallback = true;
            _watch = 10000;
        }
    }
    void PassengerBoarded(Unit* passenger, int8 /*seat*/, bool apply) override
    {
        if (passenger->GetGUID() != _rider) return;
        if (apply)
        {
            BethFlight(me, true);
            me->GetMotionMaster()->MovePoint(B_POINT_LIFT, _destination, false, 12.0f);
        }
    }
    void Release(bool arrived)
    {
        if (Player* rider = ObjectAccessor::GetPlayer(*me, _rider))
        {
            bool wasPassenger = rider->GetVehicleBase() == me;
            if (wasPassenger) rider->ExitVehicle();
            if (!arrived && _fallback && rider->movespline->GetId() == _splineId && !rider->movespline->Finalized())
            {
                rider->GetMotionMaster()->Clear();
                rider->StopMoving();
            }
            if (arrived && rider->IsAlive() && BethInRoom(rider))
            {
                if (wasPassenger)
                    rider->NearTeleportTo(_destination.GetPositionX(), _destination.GetPositionY(), _destination.GetPositionZ(), rider->GetOrientation());
                for (Unit* pet : rider->m_Controlled)
                    if (pet->IsAlive() && BethInRoom(pet) && !BethOnWeb(pet))
                        pet->NearTeleportTo(_destination.GetPositionX(), _destination.GetPositionY(), _destination.GetPositionZ(), pet->GetOrientation());
            }
        }
        _rider.Clear();
    }
    void MovementInform(uint32 type, uint32 point) override
    {
        if (type == POINT_MOTION_TYPE && point == B_POINT_LIFT)
        {
            Release(true); // Correct the small native vehicle exit offset only.
            me->DespawnOrUnsummon(1ms);
        }
    }
    void DoAction(int32 action) override
    {
        if (action == B_ACTION_CLEANUP || (action == B_ACTION_P2 && !_claim.used))
        {
            Release(false);
            me->DespawnOrUnsummon(1ms);
        }
    }
    void LeavingWorld() override
    {
        Release(false);
        if (_anchorTarget)
        {
            me->InterruptNonMeleeSpells(false);
            if (Creature* spinner = ObjectAccessor::GetCreature(*me, _anchorTarget))
                spinner->RemoveAura(B_FILAMENT, me->GetGUID());
        }
    }
    void UpdateAI(uint32 diff) override
    {
        if (!BethInProgress(me)) { Release(false); me->DespawnOrUnsummon(); return; }
        if (_anchorTarget)
        {
            Creature* spinner = ObjectAccessor::GetCreature(*me, _anchorTarget);
            if (!spinner || !spinner->IsAlive() || !BethP1(me) || !spinner->HasAura(B_FILAMENT, me->GetGUID()))
                me->DespawnOrUnsummon();
            return;
        }
        if (!_claim.used) return;
        Player* player = ObjectAccessor::GetPlayer(*me, _rider);
        if (!player || !player->IsAlive()) { Release(false); me->DespawnOrUnsummon(); return; }
        if (_boardingDelay > diff) { _boardingDelay -= diff; return; }
        _boardingDelay = 0;
        if (_fallback && (player->movespline->Finalized() || player->movespline->GetId() != _splineId))
        {
            Release(BethOnWeb(player) && player->GetExactDist(_destination) <= 5.0f);
            me->DespawnOrUnsummon();
            return;
        }
        if (_watch <= diff)
        {
            // Do not teleport a failed boarding or a disconnected player upstairs.
            Release(false);
            me->DespawnOrUnsummon();
        }
        else _watch -= diff;
    }
private:
    BM::SingleUse _claim;
    ObjectGuid _rider, _anchorTarget;
    Position _destination;
    uint32 _watch = 0, _boardingDelay = 0, _splineId = 0;
    bool _fallback = false;
};

struct npc_bethtilac_cinderweb_drone : ScriptedAI
{
    enum State : uint8 { Ground, Climbing, Siphoning, Returning };
    explicit npc_bethtilac_cinderweb_drone(Creature* creature) : ScriptedAI(creature)
    {
        BethImmunities(me);
    }
    void Reset() override
    {
        _events.Reset();
        _state = Ground;
        _energyRemainder = _travelWatch = _siphonTime = _fixateTime = _consumeTimer = 0;
        _siphonFinished = false;
        EndFixate();
        me->SetReactState(REACT_AGGRESSIVE);
        me->SetPowerType(POWER_MANA);
        me->SetMaxPower(POWER_MANA, BM::DroneEnergy);
        me->SetPower(POWER_MANA, BM::DroneEnergy);
        DoCastSelf(B_ZERO_POWER, true);
        // 99211 is a native power-burn aura. Do NOT combine it with our clock.
        me->RemoveAurasDueToSpell(B_DRONE_ENERGIZE);
        BethFlight(me, false);
    }
    void IsSummonedBy(Unit* /*summoner*/) override
    {
        _events.ScheduleEvent(B_EVENT_ACID, urand(7000, 12000));
        _events.ScheduleEvent(B_EVENT_SPATTER, urand(14000, 20000));
        if (IsHeroic()) _events.ScheduleEvent(B_EVENT_FIXATE, urand(12000, 15000));
    }
    bool CanAIAttack(Unit const* target) const override { return _state == Ground && BethPlayer(target, false); }
    void AttackStart(Unit* target) override
    {
        if (CanAIAttack(target)) ScriptedAI::AttackStart(target);
    }
    void EndFixate()
    {
        if (Player* player = ObjectAccessor::GetPlayer(*me, _fixate)) player->RemoveAura(B_FIXATE, me->GetGUID());
        _fixate.Clear();
        _fixateTime = 0;
        me->GetThreatManager().ClearFixate();
        me->RemoveAurasDueToSpell(B_FIXATE_BUFF);
        me->ApplySpellImmune(0, IMMUNITY_STATE, SPELL_AURA_MOD_TAUNT, false);
        me->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_ATTACK_ME, false);
        // Deliberately no ResetThreatList / ClearAllThreat / huge added threat.
    }
    void StartFixate(Player* player)
    {
        _fixate = player->GetGUID();
        if (DoCast(player, B_FIXATE, true) != SPELL_CAST_OK) { _fixate.Clear(); return; }
        _fixateTime = BM::FixateDuration;
        me->GetThreatManager().AddThreat(player, 0.0f);
        me->GetThreatManager().FixateTarget(player);
        // Preserve the native -75% physical damage and immunity effects, not
        // the taunt effect. Native taunt priority must not alter threat return.
        if (SpellInfo const* buff = sSpellMgr->GetSpellInfo(B_FIXATE_BUFF)) me->AddAura(buff, 6, me);
        me->ApplySpellImmune(0, IMMUNITY_STATE, SPELL_AURA_MOD_TAUNT, true);
        me->ApplySpellImmune(0, IMMUNITY_EFFECT, SPELL_EFFECT_ATTACK_ME, true);
        AttackStart(player);
    }
    void StartClimb()
    {
        EndFixate();
        me->InterruptNonMeleeSpells(false);
        _state = Climbing;
        me->SetReactState(REACT_PASSIVE);
        me->AttackStop();
        _returnPosition = me->GetPosition();
        _returnPosition.m_positionZ = std::min(_returnPosition.GetPositionZ(), 95.0f);
        Position pos(BethWeb);
        pos.m_positionX -= 8.0f;
        BethFlight(me, true);
        me->GetMotionMaster()->MovePoint(B_POINT_WEB, pos, false, 8.0f);
        _travelWatch = 20000;
    }
    void StartSiphon()
    {
        if (!BethP1(me)) { StartReturn(); return; }
        _state = Siphoning;
        _travelWatch = 0;
        _siphonTime = BM::SiphonDuration;
        _siphonFinished = false;
        me->GetMotionMaster()->MoveIdle();
        if (Creature* boss = BethBoss(me))
            if (DoCast(boss, B_LEECH) == SPELL_CAST_OK) return;
        // A failed cast must not quietly steal energy without a channel.
        StartReturn();
    }
    void StartReturn()
    {
        if (_state == Returning || _state == Ground) return;
        me->InterruptNonMeleeSpells(false);
        if (Creature* boss = BethBoss(me)) boss->RemoveAura(B_LEECH, me->GetGUID());
        _state = Returning;
        BethFlight(me, true);
        me->GetMotionMaster()->MovePoint(B_POINT_GROUND, _returnPosition, false, 10.0f);
        _travelWatch = 20000;
    }
    void FinishReturn()
    {
        _state = Ground;
        _travelWatch = 0;
        _energyRemainder = 0;
        me->SetPower(POWER_MANA, BM::DroneEnergy);
        BethFlight(me, false);
        me->SetReactState(REACT_AGGRESSIVE);
    }
    void MovementInform(uint32 type, uint32 point) override
    {
        if (type != POINT_MOTION_TYPE) return;
        if (point == B_POINT_WEB && _state == Climbing) StartSiphon();
        else if (point == B_POINT_GROUND && _state == Returning) FinishReturn();
    }
    void OnSpellCastFinished(SpellInfo const* spell, SpellFinishReason reason) override
    {
        if (spell->Id == B_LEECH && reason == SPELL_FINISHED_CHANNELING_COMPLETE) _siphonFinished = true;
    }
    void DoAction(int32 action) override
    {
        if (action == B_ACTION_P2 && _state != Ground) StartReturn();
        if (action == B_ACTION_CLEANUP)
        {
            EndFixate();
            if (Creature* boss = BethBoss(me)) boss->RemoveAura(B_LEECH, me->GetGUID());
        }
    }
    ObjectGuid GetGUID(int32 id) const override { return id == B_DATA_FIXATE_TARGET ? _fixate : ObjectGuid::Empty; }
    uint32 GetData(uint32 id) const override
    {
        return id == B_DATA_DRONE_ON_WEB && BethOnWeb(me)
            && (_state == Siphoning || (_state == Returning && me->GetPositionZ() >= BM::WebZ - 1.0f));
    }
    void JustDied(Unit* /*killer*/) override
    {
        if (Creature* boss = BethBoss(me))
            if (boss->IsAIEnabled()) boss->AI()->SetData(B_DATA_DRONE_DEATH, GetData(B_DATA_DRONE_ON_WEB));
        EndFixate();
        if (Creature* boss = BethBoss(me)) boss->RemoveAura(B_LEECH, me->GetGUID());
        for (uint8 i = 0; i < 3; ++i) DoCastSelf(B_FRAGMENT, true);
    }
    void LeavingWorld() override { DoAction(B_ACTION_CLEANUP); }
    void UpdateAI(uint32 diff) override
    {
        if (!BethInProgress(me)) { DoAction(B_ACTION_CLEANUP); me->DespawnOrUnsummon(); return; }
        if (_fixate)
        {
            Player* target = ObjectAccessor::GetPlayer(*me, _fixate);
            if (_fixateTime <= diff || !BethPlayer(target, false) || !target->HasAura(B_FIXATE, me->GetGUID())) EndFixate();
            else _fixateTime -= diff;
        }
        if (!BethP1(me) && _state != Ground && _state != Returning) StartReturn();
        if (_state == Climbing || _state == Returning)
        {
            if (_travelWatch <= diff)
            {
                // Preserve a predictable landing when a path/spline callback is lost.
                TC_LOG_WARN("scripts", "Beth'tilac: drone movement watchdog; check maps/mmaps.");
                if (_state == Climbing)
                {
                    Position pos(BethWeb); pos.m_positionX -= 8.0f;
                    me->NearTeleportTo(pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(), pos.GetOrientation());
                    me->GetMotionMaster()->Clear();
                    StartSiphon();
                }
                else
                {
                    me->NearTeleportTo(_returnPosition.GetPositionX(), _returnPosition.GetPositionY(), _returnPosition.GetPositionZ(), _returnPosition.GetOrientation());
                    me->GetMotionMaster()->Clear();
                    FinishReturn();
                }
            }
            else _travelWatch -= diff;
            return;
        }
        if (_state == Siphoning)
        {
            // 99411 itself drains 100 per second. No parallel manual drain.
            if (_siphonFinished || _siphonTime <= diff || !me->GetCurrentSpell(CURRENT_CHANNELED_SPELL)) StartReturn();
            else _siphonTime -= diff;
            return;
        }
        if (BethP1(me))
        {
            uint32 ticks = BM::ElapsedSeconds(diff, _energyRemainder);
            me->SetPower(POWER_MANA, BM::SubtractEnergy(uint32(std::max(0, me->GetPower(POWER_MANA))), ticks));
            if (!me->GetPower(POWER_MANA)) { StartClimb(); return; }
        }
        _events.Update(diff);
        if (_consumeTimer <= diff) { _consumeTimer = 1000; BethTryConsume(me, B_CONSUME_DRONE); }
        else _consumeTimer -= diff;
        if (me->HasUnitState(UNIT_STATE_CASTING)) return;
        Unit* victim = _fixate ? ObjectAccessor::GetPlayer(*me, _fixate) : BethThreatTarget(me, false);
        if (victim)
        {
            if (victim != me->GetVictim()) AttackStart(victim);
            if (me->GetMotionMaster()->GetCurrentMovementGeneratorType() != CHASE_MOTION_TYPE) me->GetMotionMaster()->MoveChase(victim);
        }
        else { me->AttackStop(); me->GetMotionMaster()->MoveIdle(); }
        while (uint32 event = _events.ExecuteEvent())
        {
            switch (event)
            {
                case B_EVENT_ACID:
                    if (Player* player = BethRandomPlayer(me, false)) DoCast(player, B_ACID_DRONE);
                    _events.ScheduleEvent(event, urand(10000, 15000));
                    break;
                case B_EVENT_SPATTER:
                    if (victim) { me->SetFacingToObject(victim); DoCastAOE(B_SPATTER); }
                    _events.ScheduleEvent(event, urand(15000, 20000));
                    break;
                case B_EVENT_FIXATE:
                    if (Player* player = BethRandomPlayer(me, false)) StartFixate(player);
                    _events.ScheduleEvent(event, 30000);
                    break;
                default: break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING)) break;
        }
        if (victim && !me->HasUnitState(UNIT_STATE_CASTING)) DoMeleeAttackIfReady();
    }
private:
    EventMap _events;
    State _state = Ground;
    Position _returnPosition = BethGround;
    ObjectGuid _fixate;
    uint32 _energyRemainder = 0, _travelWatch = 0, _siphonTime = 0;
    uint32 _fixateTime = 0, _consumeTimer = 0;
    bool _siphonFinished = false;
};

struct npc_bethtilac_cinderweb_spiderling : ScriptedAI
{
    explicit npc_bethtilac_cinderweb_spiderling(Creature* creature) : ScriptedAI(creature)
    {
        me->SetReactState(REACT_PASSIVE);
    }
    void AttackStart(Unit* /*target*/) override { }
    void SetGUID(ObjectGuid const& guid, int32 id) override
    {
        if (id != B_DATA_CLAIMANT || _consumed) return;
        if (guid && _claimant) return;
        _claimant = guid;
        _claimTime = guid ? 2500 : 0;
        if (guid) me->GetMotionMaster()->MoveIdle();
    }
    ObjectGuid GetGUID(int32 id) const override { return id == B_DATA_CLAIMANT ? _claimant : ObjectGuid::Empty; }
    void SetData(uint32 id, uint32 value) override { if (id == B_DATA_CONSUMED) _consumed = value != 0; }
    uint32 GetData(uint32 id) const override { return id == B_DATA_CONSUMED && _consumed; }
    void DoAction(int32 action) override
    {
        if (action == B_ACTION_CLEANUP)
        {
            BethRemovePlayerAura(me, B_SEEPING_VENOM);
            BethRemovePlayerAura(me, B_AMBUSH_MARKER);
        }
    }
    void LeavingWorld() override { DoAction(B_ACTION_CLEANUP); }
    Creature* FindDrone()
    {
        std::list<Creature*> drones;
        me->GetCreatureListWithEntryInGrid(drones, B_DRONE, 150.0f);
        Creature* best = nullptr;
        float distance = 150.0f;
        for (Creature* drone : drones)
            if (drone->IsAlive() && !BethOnWeb(drone) && std::abs(me->GetPositionZ() - drone->GetPositionZ()) < 12.0f)
            {
                float current = me->GetExactDist2d(drone);
                if (current < distance) { best = drone; distance = current; }
            }
        return best;
    }
    void UpdateAI(uint32 diff) override
    {
        if (!BethInProgress(me)) { DoAction(B_ACTION_CLEANUP); me->DespawnOrUnsummon(); return; }
        if (_consumed) return;
        if (_claimant)
        {
            if (_claimTime > diff) { _claimTime -= diff; return; }
            _claimant.Clear(); // Failed/interrupted consumes must release their reservation.
        }
        if (_venomCooldown > diff) _venomCooldown -= diff;
        else _venomCooldown = 0;
        if (_tick > diff) { _tick -= diff; return; }
        _tick = 500;
        if (_ambush)
        {
            Player* player = ObjectAccessor::GetPlayer(*me, _ambush);
            if (BethPlayer(player, false) && player->HasAura(B_SEEPING_VENOM, me->GetGUID()))
            {
                if (!me->HasUnitState(UNIT_STATE_JUMPING)) me->GetMotionMaster()->MoveFollow(player, 0.5f, 0.0f);
                return;
            }
            _ambush.Clear();
        }
        if (!_venomCooldown)
        {
            std::vector<Player*> nearby;
            for (MapReference const& ref : me->GetMap()->GetPlayers())
                if (Player* player = ref.GetSource())
                    if (BethPlayer(player, false) && me->GetExactDist(player) <= 6.0f && !player->HasAura(B_SEEPING_VENOM)) nearby.push_back(player);
            if (!nearby.empty())
            {
                Player* player = nearby[urand(0, uint32(nearby.size() - 1))];
                if (DoCast(player, B_SEEPING_VENOM, true) == SPELL_CAST_OK)
                {
                    _ambush = player->GetGUID();
                    _venomCooldown = 20000;
                    me->GetMotionMaster()->MoveJump(player->GetPosition(), 10.0f, 6.0f);
                    return;
                }
            }
        }
        Unit* destination = FindDrone();
        if (!destination && !BethP1(me)) destination = BethBoss(me);
        if (destination && destination->IsAlive() && !BethOnWeb(destination))
        {
            if (_destination != destination->GetGUID() || me->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
            {
                _destination = destination->GetGUID();
                me->GetMotionMaster()->MoveFollow(destination, 0.0f, 0.0f);
            }
        }
        else if (me->GetMotionMaster()->GetCurrentMovementGeneratorType() != POINT_MOTION_TYPE && me->GetExactDist2d(BethGround) > 2.0f)
        {
            _destination.Clear();
            me->GetMotionMaster()->MovePoint(0, BethGround);
        }
    }
private:
    ObjectGuid _claimant, _ambush, _destination;
    uint32 _claimTime = 0, _venomCooldown = 0, _tick = 500;
    bool _consumed = false;
};

struct npc_bethtilac_engorged_broodling : ScriptedAI
{
    explicit npc_bethtilac_engorged_broodling(Creature* creature) : ScriptedAI(creature)
    {
        BethImmunities(me);
        me->SetReactState(REACT_PASSIVE);
        me->SetSpeedRate(MOVE_RUN, 2.0f);
    }
    void AttackStart(Unit* /*target*/) override { }
    void Retarget()
    {
        BethRemovePlayerAura(me, B_BROOD_FIXATE);
        _target.Clear();
        if (Player* player = BethRandomPlayer(me, false))
        {
            _target = player->GetGUID();
            DoCast(player, B_BROOD_FIXATE, true);
            me->GetMotionMaster()->MoveFollow(player, 0.0f, 0.0f);
        }
    }
    ObjectGuid GetGUID(int32 id) const override { return id == B_DATA_FIXATE_TARGET ? _target : ObjectGuid::Empty; }
    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        // Existing player DoTs must not destroy the invisible poison carrier.
        if (_burst) damage = 0;
    }
    void Burst()
    {
        if (_burst) return;
        _burst = true;
        BethRemovePlayerAura(me, B_BROOD_FIXATE);
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
        me->StopMoving();
        me->AttackStop();
        DoCastAOE(B_BURST, true);
        DoCastSelf(B_POISON, true);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        me->SetDisplayId(11686);
        _poolTime = BM::PoisonDuration;
    }
    void JustDied(Unit* /*killer*/) override { BethRemovePlayerAura(me, B_BROOD_FIXATE); }
    void DoAction(int32 action) override
    {
        if (action == B_ACTION_CLEANUP)
        {
            BethRemovePlayerAura(me, B_BROOD_FIXATE);
            for (uint32 spell : { uint32(99278), uint32(101133) }) BethRemovePlayerAura(me, spell);
        }
    }
    void LeavingWorld() override { DoAction(B_ACTION_CLEANUP); }
    void UpdateAI(uint32 diff) override
    {
        if (!BethInProgress(me) || !IsHeroic()) { DoAction(B_ACTION_CLEANUP); me->DespawnOrUnsummon(); return; }
        if (_burst)
        {
            if (_poolTime <= diff) me->DespawnOrUnsummon();
            else _poolTime -= diff;
            return;
        }
        if (_tick > diff) { _tick -= diff; return; }
        _tick = 100;
        Player* target = ObjectAccessor::GetPlayer(*me, _target);
        if (!BethPlayer(target, false)) { Retarget(); target = ObjectAccessor::GetPlayer(*me, _target); }
        if (target && me->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
            me->GetMotionMaster()->MoveFollow(target, 0.0f, 0.0f);
        // Any living player may intercept it; pets and the upper floor may not.
        for (MapReference const& ref : me->GetMap()->GetPlayers())
            if (Player* player = ref.GetSource())
                if (BethPlayer(player, false) && me->GetExactDist(player) <= 3.0f) { Burst(); break; }
    }
private:
    ObjectGuid _target;
    uint32 _tick = 100, _poolTime = 0;
    bool _burst = false;
};

struct npc_bethtilac_web_rip : ScriptedAI
{
    explicit npc_bethtilac_web_rip(Creature* creature) : ScriptedAI(creature)
    {
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        BethFlight(me, true);
    }
    void DamageTaken(Unit* /*attacker*/, uint32& damage) override { damage = 0; }
    void IsSummonedBy(Unit* /*summoner*/) override { DoCastSelf(B_HOLE, true); }
    void AttackStart(Unit* /*target*/) override { }
    void UpdateAI(uint32 /*diff*/) override
    {
        if (!BethInProgress(me)) me->DespawnOrUnsummon();
    }
};

// One floor filter for all four difficulties. Hook registration uses the
// actual loaded SpellInfo targets instead of assuming an effect index/target
// that only happens to work in the 10-normal spell.
class spell_bethtilac_area_targets : public SpellScript
{
    bool WebOnly() const { return GetSpellInfo()->Id == B_DEVASTATION || GetSpellInfo()->Id == B_METEOR_IMPACT; }
    bool Flare() const
    {
        return BethIsSpell(GetSpellInfo()->Id, B_FLARE_WEB, GetCaster()) || BethIsSpell(GetSpellInfo()->Id, B_FLARE_GROUND, GetCaster());
    }
    bool Acid() const
    {
        return BethIsSpell(GetSpellInfo()->Id, B_ACID_SPINNER, GetCaster()) || BethIsSpell(GetSpellInfo()->Id, B_ACID_DRONE, GetCaster());
    }
    bool Allowed(WorldObject const* object) const
    {
        Unit const* unit = object ? object->ToUnit() : nullptr;
        if (!unit || !unit->IsAlive() || !BethInRoom(unit)) return false;
        Player const* player = unit->ToPlayer();
        if (player && player->IsGameMaster()) return false;
        bool web = WebOnly() || (Flare() && BethOnWeb(GetCaster()));
        return BethOnWeb(unit) == web;
    }
    void Filter(std::list<WorldObject*>& targets)
    {
        targets.remove_if([this](WorldObject* object) { return !Allowed(object); });
        if (Acid())
        {
            targets.remove_if([](WorldObject* object) { return !object->ToPlayer(); });
            Trinity::Containers::RandomResize(targets, 1);
        }
        if (BethIsSpell(GetSpellInfo()->Id, B_BURST, GetCaster()))
            targets.remove_if([this](WorldObject* object) { return object->GetExactDist2d(GetCaster()) > 8.0f; });
    }
    void Protect(SpellEffIndex effect)
    {
        // The burst's self-instakill is replaced with an inert, timed pool.
        if (GetSpellInfo()->Effects[effect].Effect == SPELL_EFFECT_INSTAKILL
            || (BethIsSpell(GetSpellInfo()->Id, B_BURST, GetCaster()) && GetHitUnit() == GetCaster()
                && GetSpellInfo()->Effects[effect].Effect == SPELL_EFFECT_SCHOOL_DAMAGE)
            || (GetHitUnit() && GetHitUnit() != GetCaster() && !Allowed(GetHitUnit())))
            PreventHitDefaultEffect(effect);
    }
    void ProtectDamage()
    {
        // School damage may already have been calculated at LAUNCH_TARGET;
        // preventing a HIT_TARGET default effect alone would not cancel it.
        if (GetHitUnit() && (!Allowed(GetHitUnit())
            || (BethIsSpell(GetSpellInfo()->Id, B_BURST, GetCaster()) && GetHitUnit() == GetCaster())))
            SetHitDamage(0);
    }
    void After()
    {
        if (GetSpellInfo()->Id != B_DEVASTATION) return;
        std::list<Creature*> foci;
        GetCaster()->GetCreatureListWithEntryInGrid(foci, B_CHITINOUS_FOCUS, 100.0f);
        for (Creature* focus : foci)
            if (BethInRoom(focus) && BethOnWeb(focus))
            {
                focus->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
                focus->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
                focus->CastSpell(focus, B_CHARGED_FOCUS, true);
            }
    }
    void Register() override
    {
        if (SpellInfo const* info = sSpellMgr->GetSpellInfo(m_scriptSpellId))
            for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
            {
                SpellEffectInfo const& effect = info->Effects[i];
                if (!effect.IsEffect()) continue;
                for (SpellImplicitTargetInfo const& target : { effect.TargetA, effect.TargetB })
                    if (target.IsArea() && target.GetObjectType() == TARGET_OBJECT_TYPE_UNIT)
                        OnObjectAreaTargetSelect.Register(&spell_bethtilac_area_targets::Filter, SpellEffIndex(i), target.GetTarget());
            }
        OnEffectHitTarget.Register(&spell_bethtilac_area_targets::Protect, SpellEffIndex(EFFECT_ALL), SPELL_EFFECT_ANY);
        OnHit.Register(&spell_bethtilac_area_targets::ProtectDamage);
        AfterCast.Register(&spell_bethtilac_area_targets::After);
    }
};

class spell_bethtilac_hole : public SpellScript
{
    void Prevent(SpellEffIndex effect) { PreventHitDefaultEffect(effect); }
    void Drop()
    {
        if (!BethInProgress(GetCaster())) return;
        if (Player* player = GetHitPlayer())
            if (player->IsAlive() && !player->IsGameMaster() && BethOnWeb(player)
                && player->GetExactDist2d(GetCaster()) <= 6.0f
                && std::abs(player->GetPositionZ() - GetCaster()->GetPositionZ()) <= 8.0f)
                BethDropPlayer(player);
    }
    void Register() override
    {
        OnEffectHitTarget.Register(&spell_bethtilac_hole::Prevent, SpellEffIndex(EFFECT_ALL), SPELL_EFFECT_ANY);
        OnHit.Register(&spell_bethtilac_hole::Drop);
    }
};

// Keep the native one-second channel aura, but never let its script effect,
// triggered buff and native heal ALSO reward the same spiderling.
class spell_bethtilac_consume : public SpellScript
{
    void Suppress(SpellEffIndex effect) { PreventHitDefaultEffect(effect); }
    void Register() override
    {
        if (SpellInfo const* info = sSpellMgr->GetSpellInfo(m_scriptSpellId))
            for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
                if (info->Effects[i].IsEffect() && info->Effects[i].ApplyAuraName != SPELL_AURA_PERIODIC_TRIGGER_SPELL)
                {
                    // TriggerSpell executes at LAUNCH(_TARGET), while the
                    // script/percent-heal effects execute at HIT_TARGET.
                    OnEffectLaunch.Register(&spell_bethtilac_consume::Suppress, SpellEffIndex(i), SPELL_EFFECT_ANY);
                    OnEffectLaunchTarget.Register(&spell_bethtilac_consume::Suppress, SpellEffIndex(i), SPELL_EFFECT_ANY);
                    OnEffectHitTarget.Register(&spell_bethtilac_consume::Suppress, SpellEffIndex(i), SPELL_EFFECT_ANY);
                }
    }
};
class aura_bethtilac_consume : public AuraScript
{
    void Tick(AuraEffect const* /*effect*/)
    {
        PreventDefaultAction();
        Creature* eater = GetCaster() ? GetCaster()->ToCreature() : nullptr;
        Creature* prey = GetTarget()->ToCreature();
        if (!eater || !BethInProgress(eater) || !BethCanConsume(eater, prey) || prey->AI()->GetData(B_DATA_CONSUMED)
            || prey->AI()->GetGUID(B_DATA_CLAIMANT) != eater->GetGUID()) return;
        prey->AI()->SetData(B_DATA_CONSUMED, 1);
        if (eater->GetEntry() == B_DRONE) eater->CastSpell(eater, B_CONSUME_BUFF, true);
        else if (eater->GetEntry() == BOSS_BETHTILAC)
        {
            // This is the single heal; the native HEAL_PCT effect was suppressed.
            uint32 percent = 10;
            for (SpellEffectInfo const& effect : GetSpellInfo()->Effects)
                if (effect.Effect == SPELL_EFFECT_HEAL_PCT) percent = uint32(std::max(0, effect.CalcValue(eater)));
            HealInfo heal(eater, eater, eater->CountPctFromMaxHealth(percent), GetSpellInfo(), SPELL_SCHOOL_MASK_NORMAL);
            eater->HealBySpell(heal);
        }
        prey->DespawnOrUnsummon(1ms);
    }
    void Release(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
    {
        if (Creature* prey = GetTarget()->ToCreature())
            if (prey->IsAIEnabled() && !prey->AI()->GetData(B_DATA_CONSUMED)
                && prey->AI()->GetGUID(B_DATA_CLAIMANT) == GetCasterGUID())
                prey->AI()->SetGUID(ObjectGuid::Empty, B_DATA_CLAIMANT);
    }
    void Register() override
    {
        OnEffectPeriodic.Register(&aura_bethtilac_consume::Tick, SpellEffIndex(EFFECT_ALL), SPELL_AURA_PERIODIC_TRIGGER_SPELL);
        AfterEffectRemove.Register(&aura_bethtilac_consume::Release, SpellEffIndex(EFFECT_ALL), SPELL_AURA_PERIODIC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
    }
};

class spell_bethtilac_fixate : public SpellScript
{
    void Prevent(SpellEffIndex effect) { PreventHitDefaultEffect(effect); }
    void Filter(std::list<WorldObject*>& targets)
    {
        Creature* source = GetCaster()->ToCreature();
        ObjectGuid selected = source && source->IsAIEnabled() ? source->AI()->GetGUID(B_DATA_FIXATE_TARGET) : ObjectGuid::Empty;
        targets.remove_if([selected](WorldObject* target) { return target->GetGUID() != selected; });
    }
    void Register() override
    {
        if (SpellInfo const* info = sSpellMgr->GetSpellInfo(m_scriptSpellId))
            for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
            {
                SpellEffectInfo const& effect = info->Effects[i];
                if (!effect.IsEffect()) continue;
                if (effect.Effect == SPELL_EFFECT_SCRIPT_EFFECT)
                    OnEffectHitTarget.Register(&spell_bethtilac_fixate::Prevent, SpellEffIndex(i), SPELL_EFFECT_SCRIPT_EFFECT);
                for (SpellImplicitTargetInfo const& target : { effect.TargetA, effect.TargetB })
                    if (target.IsArea() && target.GetObjectType() == TARGET_OBJECT_TYPE_UNIT)
                        OnObjectAreaTargetSelect.Register(&spell_bethtilac_fixate::Filter, SpellEffIndex(i), target.GetTarget());
            }
    }
};
class spell_bethtilac_seeping_venom : public SpellScript
{
    void Prevent(SpellEffIndex effect) { PreventHitDefaultEffect(effect); }
    void Register() override
    {
        // The AI controls the ambush cooldown. Do not apply a 50,000-yard dummy.
        OnEffectLaunch.Register(&spell_bethtilac_seeping_venom::Prevent, SpellEffIndex(EFFECT_ALL), SPELL_EFFECT_TRIGGER_SPELL);
        OnEffectLaunchTarget.Register(&spell_bethtilac_seeping_venom::Prevent, SpellEffIndex(EFFECT_ALL), SPELL_EFFECT_TRIGGER_SPELL);
    }
};
class aura_bethtilac_seeping_venom : public AuraScript
{
    void Prevent(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/) { PreventDefaultAction(); }
    void Register() override
    {
        // A player is not assumed to own a vehicle kit. Preserve the native DoT,
        // while the spiderling's visible jump/follow is controlled by its AI.
        OnEffectApply.Register(&aura_bethtilac_seeping_venom::Prevent, SpellEffIndex(EFFECT_ALL), SPELL_AURA_CONTROL_VEHICLE, AURA_EFFECT_HANDLE_REAL);
        OnEffectRemove.Register(&aura_bethtilac_seeping_venom::Prevent, SpellEffIndex(EFFECT_ALL), SPELL_AURA_CONTROL_VEHICLE, AURA_EFFECT_HANDLE_REAL);
    }
};
class aura_bethtilac_widows_kiss : public AuraScript
{
    bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ B_KISS_STACK }); }
    void Tick(AuraEffect const* effect)
    {
        PreventDefaultAction();
        Unit* target = GetTarget();
        if (!target->IsAlive()) return;
        uint32 tick = std::min(effect->GetTickNumber(), uint32(10));
        SpellInfo const* pulse = sSpellMgr->GetSpellInfo(B_KISS_STACK);
        int32 damage = pulse->Effects[EFFECT_0].CalcValue(target) * int32(tick);
        target->CastSpell(target, B_KISS_STACK, CastSpellExtraArgs(true).AddSpellBP0(damage));
        if (tick == 10) target->RemoveAurasDueToSpell(B_KISS_STACK);
    }
    void Clear(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/) { GetTarget()->RemoveAurasDueToSpell(B_KISS_STACK); }
    void Register() override
    {
        OnEffectPeriodic.Register(&aura_bethtilac_widows_kiss::Tick, SpellEffIndex(EFFECT_ALL), SPELL_AURA_PERIODIC_TRIGGER_SPELL);
        AfterEffectRemove.Register(&aura_bethtilac_widows_kiss::Clear, SpellEffIndex(EFFECT_ALL), SPELL_AURA_PERIODIC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
    }
};
class spell_bethtilac_kiss_pulse : public SpellScript
{
    void ProtectDamage()
    {
        Unit* target = GetHitUnit();
        if (target && (target == GetCaster() || !target->ToPlayer() || !BethInRoom(target)
            || BethOnWeb(target) != BethOnWeb(GetCaster()) || target->GetExactDist2d(GetCaster()) > 10.0f))
            SetHitDamage(0);
    }
    void Filter(std::list<WorldObject*>& targets)
    {
        targets.remove_if([this](WorldObject* target)
        {
            return target == GetCaster() || !target->ToPlayer() || !BethInRoom(target)
                || BethOnWeb(target) != BethOnWeb(GetCaster()) || target->GetExactDist2d(GetCaster()) > 10.0f;
        });
    }
    void Register() override
    {
        OnHit.Register(&spell_bethtilac_kiss_pulse::ProtectDamage);
        if (SpellInfo const* info = sSpellMgr->GetSpellInfo(m_scriptSpellId))
            for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
                if (info->Effects[i].Effect == SPELL_EFFECT_SCHOOL_DAMAGE)
                    for (SpellImplicitTargetInfo const& target : { info->Effects[i].TargetA, info->Effects[i].TargetB })
                        if (target.IsArea() && target.GetObjectType() == TARGET_OBJECT_TYPE_UNIT)
                            OnObjectAreaTargetSelect.Register(&spell_bethtilac_kiss_pulse::Filter, SpellEffIndex(i), target.GetTarget());
    }
};
class aura_bethtilac_kiss_pulse : public AuraScript
{
    void PreventImmunity(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/) { PreventDefaultAction(); }
    void Register() override
    {
        // The kissed tank is excluded from its own AoE, not made immune to
        // Beth'tilac's Ember Flare and other unrelated fire damage.
        OnEffectApply.Register(&aura_bethtilac_kiss_pulse::PreventImmunity, SpellEffIndex(EFFECT_ALL), SPELL_AURA_SCHOOL_IMMUNITY, AURA_EFFECT_HANDLE_REAL);
        OnEffectRemove.Register(&aura_bethtilac_kiss_pulse::PreventImmunity, SpellEffIndex(EFFECT_ALL), SPELL_AURA_SCHOOL_IMMUNITY, AURA_EFFECT_HANDLE_REAL);
    }
};

class achievement_bethtilac_death_from_above : public AchievementCriteriaScript
{
public:
    achievement_bethtilac_death_from_above() : AchievementCriteriaScript("achievement_bethtilac_death_from_above") { }
    bool OnCheck(Player* /*source*/, Unit* target) override
    {
        Creature* boss = target ? target->ToCreature() : nullptr;
        return boss && boss->GetEntry() == BOSS_BETHTILAC && boss->IsAIEnabled() && boss->AI()->GetData(B_DATA_ACHIEVEMENT);
    }
};
}

using namespace Firelands;
void AddSC_boss_bethtilac()
{
    RegisterFirelandsCreatureAI(boss_bethtilac);
    RegisterFirelandsCreatureAI(npc_bethtilac_cinderweb_spinner);
    RegisterFirelandsCreatureAI(npc_bethtilac_cinderweb_drone);
    RegisterFirelandsCreatureAI(npc_bethtilac_cinderweb_spiderling);
    RegisterFirelandsCreatureAI(npc_bethtilac_engorged_broodling);
    RegisterFirelandsCreatureAI(npc_bethtilac_spiderweb_filament);
    RegisterFirelandsCreatureAI(npc_bethtilac_web_rip);
    RegisterSpellScript(spell_bethtilac_area_targets);
    RegisterSpellScript(spell_bethtilac_hole);
    RegisterSpellAndAuraScriptPair(spell_bethtilac_consume, aura_bethtilac_consume);
    RegisterSpellScript(spell_bethtilac_fixate);
    RegisterSpellAndAuraScriptPair(spell_bethtilac_seeping_venom, aura_bethtilac_seeping_venom);
    RegisterSpellScript(aura_bethtilac_widows_kiss);
    RegisterSpellAndAuraScriptPair(spell_bethtilac_kiss_pulse, aura_bethtilac_kiss_pulse);
    // Optional existing binding only: an absent, unknown criteria ID must not
    // generate a startup error or grant an achievement unconditionally.
    if (sObjectMgr->GetScriptId("achievement_bethtilac_death_from_above"))
        new achievement_bethtilac_death_from_above();
}
