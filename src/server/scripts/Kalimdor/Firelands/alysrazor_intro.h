/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 * Copyright (C) 2026 AzimovSource contributors
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * Alysrazor INTRO ONLY. This does not implement the raid encounter.
 * The summoned preview is deliberately passive and cannot be killed normally.
 * No boss state is set and no raid reward/progression is granted.
 */

#ifndef AZIMOV_ALYSRAZOR_INTRO_H
#define AZIMOV_ALYSRAZOR_INTRO_H

#include "Creature.h"
#include "CreatureTextMgr.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptMgr.h"
#include "SpellAuras.h"
#include "SpellMgr.h"
#include "TemporarySummon.h"
#include "firelands.h"
#include <list>

namespace Firelands::AlysrazorIntro
{
// 54015 is the intro actor, NOT the actual raid boss 52571.
constexpr uint32 StaghelmEntry = 54015;
constexpr uint32 AlysrazorEntry = 52530;
constexpr uint32 RootsSpell = 100555;
constexpr uint32 FireHawkDisplay = 38013;
constexpr uint32 RoleQuery = 0xA170;
constexpr uint32 StaghelmRole = 0xA171;
constexpr uint32 PreviewRole = 0xA172;
constexpr uint32 ProtectedFlags = UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC;
constexpr float TriggerRadius = 20.0f;
constexpr float AudienceRadius = 100.0f;
constexpr uint32 RootsLimitMs = 40000;

// Reconstructed staging coordinates/timings, not a sniff-certified movement path.
// The ground actor uses its real DB home position; these points are flight-only.
Position const DeparturePosition = { 270.0f, -175.0f, 165.0f, 0.0f };
Position const EmergencePosition = { 94.0f, -386.0f, 92.0f, 2.40f };
Position const PreviewPosition = { -15.0f, -294.0f, 82.0f, 2.40f };

enum IntroPoints : uint32
{
    PointTakeoff = 5401501,
    PointDeparture = 5401502,
    PointPreview = 5253001
};

enum class Stage : uint8
{
    Idle, FirstLine, SecondLine, Farewell, TakingOff, Departing, Complete, Blocked
};

// Saturating timer: lag and large diffs cannot wrap or execute several speeches
// in one tick. Each transition starts a fresh timer.
inline bool Expired(uint32& remaining, uint32 diff)
{
    if (diff < remaining)
    {
        remaining -= diff;
        return false;
    }
    remaining = 0;
    return true;
}

inline bool CorrectActor(Creature const* actor, uint32 entry)
{
    return actor && actor->GetEntry() == entry && actor->GetMapId() == 720 && actor->GetInstanceScript();
}

inline bool AudiencePlayer(Creature const* actor, Player const* player, float radius)
{
    return player && player->IsInWorld() && player->IsAlive() && !player->IsGameMaster()
        && player->GetMap() == actor->GetMap() && actor->IsInPhase(player)
        && actor->GetExactDist(player) <= radius;
}

inline void ProtectActor(Creature* actor)
{
    actor->SetReactState(REACT_PASSIVE);
    actor->SetFlag(UNIT_FIELD_FLAGS, ProtectedFlags);
    actor->SetLootRecipient(nullptr);
}

// creature_text provides native broadcast/localisation when available. The
// canonical English line and native sound remain a fallback, not a silent intro.
inline void SayLine(Creature* actor, uint8 group, char const* fallback, uint32 sound)
{
    if (sCreatureTextMgr->TextExist(actor->GetEntry(), group))
        sCreatureTextMgr->SendChat(actor, group, nullptr, CHAT_MSG_MONSTER_YELL,
            LANG_UNIVERSAL, TEXT_RANGE_NORMAL, sound);
    else
    {
        TC_LOG_ERROR("scripts", "Alysrazor intro RC1: missing creature_text %u/%u; using fallback.", actor->GetEntry(), unsigned(group));
        actor->Yell(fallback, LANG_UNIVERSAL);
        actor->PlayDirectSound(sound);
    }
}

struct npc_alysrazor_intro_preview : public ScriptedAI
{
    explicit npc_alysrazor_intro_preview(Creature* creature) : ScriptedAI(creature) { }

    uint32 GetData(uint32 type) const override { return type == RoleQuery ? PreviewRole : 0; }

    void Reset() override
    {
        _moving = false;
        _watchdog = 0;
        if (!CorrectActor(me, AlysrazorEntry))
            return;
        SetCombatMovement(false);
        ProtectActor(me);
        me->CombatStop(true);
        me->SetCanFly(true);
        me->SetDisableGravity(true);
    }

    void AttackStart(Unit* /*target*/) override { }
    void MoveInLineOfSight(Unit* /*who*/) override { }
    void DamageTaken(Unit* /*attacker*/, uint32& damage) override { damage = 0; }
    void JustEngagedWith(Unit* /*who*/) override { me->CombatStop(true); }

    // Preserve the cinematic flight started by IsSummonedBy.
    void JustAppeared() override { }

    void IsSummonedBy(Unit* summoner) override
    {
        Creature* owner = summoner ? summoner->ToCreature() : nullptr;
        if (!CorrectActor(me, AlysrazorEntry) || !owner || owner->GetEntry() != StaghelmEntry
            || !owner->AI() || owner->AI()->GetData(RoleQuery) != StaghelmRole)
        {
            TC_LOG_ERROR("scripts", "Alysrazor intro RC1: rejected preview without its intro controller.");
            me->DespawnOrUnsummon();
            return;
        }
        me->setActive(true);
        SayLine(me, 240, "I serve a new master now, mortals!", 24426);
        _moving = true;
        _watchdog = 15000;
        // Only aerial movement bypasses ground pathfinding; no global flag change.
        me->GetMotionMaster()->MovePoint(PointPreview, PreviewPosition, false, 18.0f);
    }

    void MovementInform(uint32 type, uint32 point) override
    {
        if (type == POINT_MOTION_TYPE && point == PointPreview && _moving
            && me->GetExactDist(&PreviewPosition) <= 3.0f)
        {
            _moving = false;
            _watchdog = 0;
            // Remain in the air, passive. There is no fabricated phase-one fight.
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (_moving && Expired(_watchdog, diff))
        {
            _moving = false;
            me->GetMotionMaster()->Clear();
            me->GetMotionMaster()->MoveIdle();
            TC_LOG_ERROR("scripts", "Alysrazor intro RC1: preview flight watchdog; encounter remains disabled.");
        }
    }

private:
    bool _moving = false;
    uint32 _watchdog = 0;
};

struct npc_alysrazor_intro_staghelm : public ScriptedAI
{
    explicit npc_alysrazor_intro_staghelm(Creature* creature) : ScriptedAI(creature), _summons(creature) { }

    uint32 GetData(uint32 type) const override { return type == RoleQuery ? StaghelmRole : 0; }

    void ReleaseRoots()
    {
        // Only this actor's aura. Never remove every root/stun from the raid.
        for (auto const& reference : me->GetMap()->GetPlayers())
            if (Player* player = reference.GetSource())
                player->RemoveAurasDueToSpell(RootsSpell, me->GetGUID());
    }

    void Reset() override
    {
        bool const recoveringFlight = _stage == Stage::TakingOff || _stage == Stage::Departing || _stage == Stage::Complete;
        ReleaseRoots();
        _summons.DespawnAll();
        _preview.Clear();
        _timer = 0;
        _poll = 500;
        // UnSummon queues removal in this core; do not treat our old preview
        // as a foreign boss during the same map update.
        _retryMs = recoveringFlight ? 1000 : 0;
        _audienceGrace = 3000;
        _stage = Stage::Blocked;
        if (!CorrectActor(me, StaghelmEntry))
            return;
        me->setActive(false);
        me->CombatStop(true);
        SetCombatMovement(false);
        ProtectActor(me);
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
        me->SetCanFly(false);
        me->SetDisableGravity(false);
        me->RestoreDisplayId();
        me->SetVisible(true);
        // Abort recovery only; never a normal intro flight transition.
        if (recoveringFlight && me->GetExactDist(&me->GetHomePosition()) > 1.0f)
            me->NearTeleportTo(me->GetHomePosition());
        if (me->GetInstanceScript()->GetBossState(DATA_ALYSRAZOR) == DONE)
        {
            me->SetVisible(false);
            return;
        }
        _stage = Stage::Idle;
    }

    // InitializeAI/respawn already call Reset. Do not replay a line if LOS
    // started the scene before the first Creature::Update callback.
    void JustAppeared() override { }
    void AttackStart(Unit* /*target*/) override { }
    void DamageTaken(Unit* /*attacker*/, uint32& damage) override { damage = 0; }
    void JustEngagedWith(Unit* /*who*/) override { me->CombatStop(true); }
    void EnterEvadeMode(EvadeReason /*why*/) override { Reset(); }
    void JustDied(Unit* /*killer*/) override { ReleaseRoots(); _summons.DespawnAll(); }

    void JustSummoned(Creature* summon) override { _summons.Summon(summon); }
    void SummonedCreatureDespawn(Creature* summon) override { _summons.Despawn(summon); }

    bool ExistingAlysrazor() const
    {
        if (me->GetInstanceScript()->GetCreature(DATA_ALYSRAZOR))
            return true;
        for (uint32 entry : { AlysrazorEntry, 54044u, 54045u, 54046u })
        {
            std::list<Creature*> creatures;
            GetCreatureListWithEntryInGrid(creatures, me, entry, 500.0f);
            if (!creatures.empty())
                return true; // Includes a corpse: never create a second boss/loot.
        }
        return false;
    }

    bool HasAudience() const
    {
        // Fixed home anchor: the audience must not chase the departing actor.
        for (auto const& reference : me->GetMap()->GetPlayers())
            if (Player* player = reference.GetSource())
                if (player->IsAlive() && !player->IsGameMaster() && me->IsInPhase(player)
                    && player->GetExactDist(&me->GetHomePosition()) <= AudienceRadius)
                    return true;
        return false;
    }

    void TryStart(Player* player)
    {
        if (_stage != Stage::Idle || _retryMs != 0 || !AudiencePlayer(me, player, TriggerRadius)
            || player->IsInCombat() || !me->IsWithinLOSInMap(player))
            return;
        EncounterState state = me->GetInstanceScript()->GetBossState(DATA_ALYSRAZOR);
        if (state == DONE || state == IN_PROGRESS || ExistingAlysrazor())
        {
            _stage = Stage::Blocked;
            TC_LOG_ERROR("scripts", "Alysrazor intro RC1: encounter already active/done or another Alysrazor present; no duplicate summoned.");
            return;
        }
        // Acquire the per-actor latch BEFORE any callback-producing effect.
        _stage = Stage::FirstLine;
        _timer = 8000;
        _audienceGrace = 3000;
        me->setActive(true);
        me->SetFacingToObject(player);
        SayLine(me, 240, "What have we here - visitors to our kingdom in the Firelands?", 24466);
        if (!sSpellMgr->GetSpellInfo(RootsSpell))
            TC_LOG_ERROR("scripts", "Alysrazor intro RC1: missing Smouldering Roots 100555; dialogue continues without immobilisation.");
        else
            for (auto const& reference : me->GetMap()->GetPlayers())
                if (Player* member = reference.GetSource())
                    if (AudiencePlayer(me, member, AudienceRadius) && !member->HasAura(RootsSpell))
                        if (Aura* aura = me->AddAura(RootsSpell, member))
                        {
                            // Apply only the aura, NOT the unverified Jump Behind
                            // Target/Force Cast destination chain of 100559.
                            aura->SetMaxDuration(RootsLimitMs);
                            aura->SetDuration(RootsLimitMs);
                        }
    }

    void MoveInLineOfSight(Unit* who) override
    {
        if (who)
            TryStart(who->ToPlayer());
    }

    void RevealAlysrazor()
    {
        ReleaseRoots();
        if (ExistingAlysrazor())
        {
            TC_LOG_ERROR("scripts", "Alysrazor intro RC1: a boss appeared during the scene; preserving it and cancelling the preview.");
            HideController();
            return;
        }
        Creature* preview = me->SummonCreature(AlysrazorEntry, EmergencePosition, TEMPSUMMON_MANUAL_DESPAWN);
        if (!preview || !preview->AI() || preview->AI()->GetData(RoleQuery) != PreviewRole)
        {
            if (preview)
                preview->DespawnOrUnsummon(); // Only our newly created summon.
            TC_LOG_ERROR("scripts", "Alysrazor intro RC1: summon failed or preview ScriptName missing; resetting safely.");
            Reset();
            _retryMs = 10000;
            return;
        }
        _preview = preview->GetGUID();
        _stage = Stage::Departing;
        _timer = 20000;
        me->GetMotionMaster()->MovePoint(PointDeparture, DeparturePosition, false, 28.0f);
    }

    void HideController()
    {
        ReleaseRoots();
        _stage = Stage::Complete;
        _timer = 0;
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
        me->SetVisible(false);
        // Keep this one hidden controller active for this map's lifetime so a
        // grid unload/reload cannot restart the scene and duplicate the preview.
        // Nothing is written to the instance save or the WORLD database.
    }

    void MovementInform(uint32 type, uint32 point) override
    {
        // GenericMovementGenerator also informs on interruption/finalization.
        // The point ID alone is NOT proof that the takeoff destination was reached.
        if (_stage == Stage::TakingOff && type == EFFECT_MOTION_TYPE && point == PointTakeoff
            && me->GetExactDist(&_takeoffTarget) <= 3.0f)
            RevealAlysrazor();
        else if (_stage == Stage::Departing && type == POINT_MOTION_TYPE && point == PointDeparture
            && me->GetExactDist(&DeparturePosition) <= 3.0f)
            HideController();
    }

    void UpdateAI(uint32 diff) override
    {
        if (_stage == Stage::Blocked || _stage == Stage::Complete)
            return;
        if (_stage == Stage::Idle)
        {
            if (_retryMs && !Expired(_retryMs, diff))
                return;
            if (Expired(_poll, diff))
            {
                _poll = 500;
                for (auto const& reference : me->GetMap()->GetPlayers())
                    if (Player* player = reference.GetSource())
                        TryStart(player);
            }
            return;
        }
        if (HasAudience())
            _audienceGrace = 3000;
        else if (Expired(_audienceGrace, diff))
        {
            Reset();
            return;
        }
        if (!Expired(_timer, diff))
            return;
        switch (_stage)
        {
            case Stage::FirstLine:
                _stage = Stage::SecondLine;
                _timer = 14000;
                SayLine(me, 241, "You mortals may remember Alysra, who spirited me to freedom in Mount Hyjal. She, too has been reborn. Born of flame!", 24467);
                break;
            case Stage::SecondLine:
                _stage = Stage::Farewell;
                _timer = 9000;
                SayLine(me, 242, "I wish I could watch her reduce your pitiful band to cinders, but I am needed elsewhere. Farewell!", 24468);
                break;
            case Stage::Farewell:
            {
                _stage = Stage::TakingOff;
                _timer = 12000;
                me->SetDisplayId(FireHawkDisplay);
                me->SetCanFly(true);
                me->SetDisableGravity(true);
                _takeoffTarget = me->GetPosition();
                _takeoffTarget.m_positionZ += 25.0f;
                me->GetMotionMaster()->MoveTakeoff(PointTakeoff, _takeoffTarget, 12.0f);
                break;
            }
            case Stage::TakingOff:
                TC_LOG_ERROR("scripts", "Alysrazor intro RC1: takeoff did not complete; resetting, no stuck roots.");
                Reset();
                _retryMs = 10000;
                break;
            case Stage::Departing:
                TC_LOG_ERROR("scripts", "Alysrazor intro RC1: departure watchdog; hiding only the intro actor.");
                HideController();
                break;
            default:
                break;
        }
    }

private:
    SummonList _summons;
    ObjectGuid _preview;
    Position _takeoffTarget;
    Stage _stage = Stage::Blocked;
    uint32 _timer = 0;
    uint32 _poll = 500;
    uint32 _retryMs = 0;
    uint32 _audienceGrace = 3000;
};

class alysrazor_intro_staghelm_script : public CreatureScript
{
public:
    alysrazor_intro_staghelm_script() : CreatureScript("npc_alysrazor_intro_staghelm") { }
    CreatureAI* GetAI(Creature* creature) const override
    {
        return CorrectActor(creature, StaghelmEntry) ? GetFirelandsAI<npc_alysrazor_intro_staghelm>(creature) : nullptr;
    }
};

class alysrazor_intro_preview_script : public CreatureScript
{
public:
    alysrazor_intro_preview_script() : CreatureScript("npc_alysrazor_intro_preview") { }
    CreatureAI* GetAI(Creature* creature) const override
    {
        return CorrectActor(creature, AlysrazorEntry) ? GetFirelandsAI<npc_alysrazor_intro_preview>(creature) : nullptr;
    }
};

inline void RegisterIntroScripts()
{
    new alysrazor_intro_staghelm_script();
    new alysrazor_intro_preview_script();
}
}

#endif
