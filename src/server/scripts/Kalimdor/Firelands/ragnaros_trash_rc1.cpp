/* Ragnaros approach trash RC1 for Azimov 089bad0415ce701db731f8905b9c87d2e6586d20.
 * GPL-2.0-or-later. No boss/door/spawn-group changes.
 * Mechanics/tuning provenance and unverified points: SOURCES_ET_LIMITES.md.
 */
#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "PassiveAI.h"
#include "SpellScript.h"
#include "SpellAuraEffects.h"
#include "SpellMgr.h"
#include "TemporarySummon.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Map.h"
#include "MotionMaster.h"
#include "Containers.h"
#include "Log.h"
#include "firelands.h"
#include "ragnaros_trash_mechanics.h"

#include <algorithm>
#include <list>
#include <set>
#include <vector>

namespace RagnarosTrash
{
enum Data : uint32 { DATA_EPOCH = 72061, DATA_ACTIVE, DATA_SURFACE, DATA_AURA_TARGET };
enum Actions : int32 { ACTION_EMERGE = 72061, ACTION_CANCEL_SUBMERGE };
enum Events : uint32 { EVENT_PRIMARY = 1, EVENT_SUBMERGE };

char const* ScriptFor(uint32 entry)
{
    switch (entry)
    {
        case Wielder: return "npc_fl_rt_wielder";
        case Spewer: return "npc_fl_rt_spewer";
        case Erupter: return "npc_fl_rt_erupter";
        case Lava: return "npc_fl_rt_lava";
        case Eruption: return "npc_fl_rt_eruption";
        default: return "";
    }
}
Creature* Scripted(Unit* unit, uint32 entry)
{
    Creature* c = unit ? unit->ToCreature() : nullptr;
    return c && c->GetMapId() == MapId && c->GetEntry() == entry && c->IsAIEnabled()
        && c->GetScriptName() == ScriptFor(entry) ? c : nullptr;
}
Creature* Fighter(Unit* unit)
{
    Creature* c = unit ? unit->ToCreature() : nullptr;
    if (!c || (c->GetEntry() != Wielder && c->GetEntry() != Spewer && c->GetEntry() != Erupter)) return nullptr;
    return Scripted(c, c->GetEntry());
}
bool Active(Creature const* c)
{
    return c && c->IsInWorld() && c->IsAlive() && c->IsAIEnabled() && c->IsEngaged()
        && !c->IsInEvadeMode() && c->AI()->GetData(DATA_ACTIVE);
}
bool SamePull(Creature const* c, uint32 epoch)
{
    return epoch && Active(c) && c->AI()->GetData(DATA_EPOCH) == epoch;
}
bool LocalPlayer(Creature const* source, Player const* player)
{
    return player && player->IsInWorld() && player->IsAlive() && !player->IsGameMaster()
        && !player->HasUnitState(UNIT_STATE_DIED) && player->GetMap() == source->GetMap()
        && source->IsInPhase(player) && source->GetExactDist(player) <= LocalRange;
}
bool Enemy(Creature const* source, Unit const* unit)
{
    if (!unit || !unit->IsAlive() || !unit->IsInWorld() || unit->HasUnitState(UNIT_STATE_DIED)
        || unit->GetMap() != source->GetMap() || !source->IsInPhase(unit)
        || !source->IsValidAttackTarget(unit) || source->GetExactDist(unit) > LeashRange)
        return false;
    return LocalPlayer(source, unit->GetCharmerOrOwnerPlayerOrPlayerItself());
}

struct TrashAI : ScriptedAI
{
    explicit TrashAI(Creature* c) : ScriptedAI(c), summons(c), originalReact(c->GetReactState()) { }
    uint32 GetData(uint32 id) const override
    {
        if (id == DATA_EPOCH) return life.Epoch();
        if (id == DATA_ACTIVE) return life.Active();
        if (id == DATA_SURFACE) return life.Active() && life.Phase() == Stage::Surface;
        return 0;
    }
    void SetGUID(ObjectGuid const& guid, int32 id) override
    {
        if (id == DATA_AURA_TARGET && life.Active()) affected.insert(guid);
    }
    void Cleanup()
    {
        life.Stop(); // invalidate projectiles BEFORE any aura/summon callback
        events.Reset();
        me->InterruptNonMeleeSpells(true);
        me->SetReactState(originalReact);
        me->RemoveAurasDueToSpell(Submerge);
        summons.DespawnAll(); // only this caster's summons, never static Lava53585
        for (ObjectGuid const& guid : affected)
            if (Unit* target = ObjectAccessor::GetUnit(*me, guid))
            {
                target->RemoveAurasDueToSpell(EruptionAura, me->GetGUID());
                target->RemoveAurasDueToSpell(Blast, me->GetGUID());
            }
        affected.clear();
        if (me->GetEntry() == Wielder)
        {
            std::list<Creature*> lava;
            me->GetCreatureListWithEntryInGrid(lava, Lava, LeashRange * 2);
            for (Creature* c : lava) c->RemoveAurasDueToSpell(RaiseLava, me->GetGUID());
        }
    }
    void Reset() override { Cleanup(); }
    void JustDied(Unit* /*killer*/) override { Cleanup(); }
    void LeavingWorld() override { Cleanup(); }
    void JustSummoned(Creature* summon) override
    {
        if (summon->GetEntry() != Eruption) return;
        if (!life.Active()) { summon->DespawnOrUnsummon(); return; }
        summons.Summon(summon);
    }
    void SummonedCreatureDespawn(Creature* summon) override { summons.Despawn(summon); }
    bool HasOpponent()
    {
        return SelectTarget(SELECT_TARGET_MAXTHREAT, 0, [this](Unit const* u) { return Enemy(me, u); }) != nullptr;
    }
    bool ReadyVictim()
    {
        if (!life.Active()) return false;
        if (!HasOpponent() || me->GetHomePosition().GetExactDist(me) > LeashRange)
        { EnterEvadeMode(EVADE_REASON_NO_HOSTILES); return false; }
        return UpdateVictim();
    }
    EventMap events;
    SummonList summons;
    Lifecycle life;
    ReactStates originalReact;
    std::set<ObjectGuid> affected;
};

struct npc_fl_rt_wielder final : TrashAI
{
    explicit npc_fl_rt_wielder(Creature* c) : TrashAI(c) { }
    void JustEngagedWith(Unit* /*who*/) override
    {
        if (me->GetMapId() != MapId) return;
        life.Start();
        events.ScheduleEvent(EVENT_PRIMARY, Milliseconds(RaiseFirstMin), Milliseconds(RaiseFirstMax));
    }
    void EnterEvadeMode(EvadeReason why) override { Cleanup(); ScriptedAI::EnterEvadeMode(why); }
    void UpdateAI(uint32 diff) override
    {
        if (!ReadyVictim()) return;
        events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING)) return;
        if (events.ExecuteEvent() == EVENT_PRIMARY)
        {
            DoCastSelf(RaiseLava);
            events.ScheduleEvent(EVENT_PRIMARY, Milliseconds(RaiseRepeatMin), Milliseconds(RaiseRepeatMax));
            return;
        }
        DoMeleeAttackIfReady();
    }
};

struct WormAI : TrashAI
{
    explicit WormAI(Creature* c) : TrashAI(c) { SetCombatMovement(false); }
    void JustAppeared() override
    {
        Reset();
        if (me->GetCombatReach() <= 0.0f)
            TC_LOG_WARN("scripts", "RagnarosTrash RC1: entry %u display %u CombatReach<=0; model unchanged, validate melee/Blast in this difficulty.", me->GetEntry(), me->GetDisplayId());
    }
    void Reset() override
    {
        TrashAI::Reset();
        SetCombatMovement(false);
        if (me->IsAlive() && !me->HasAura(MoltenVisual)) DoCastSelf(MoltenVisual, true);
    }
    void EnterEvadeMode(EvadeReason why) override
    {
        Cleanup();
        // Return the sessile worm to its own original spawn before native home/evade handling.
        // Native handling still owns threat/combat/health/reset; no copied core evade routine.
        if (me->IsAlive() && !me->IsInEvadeMode()) me->NearTeleportTo(me->GetHomePosition());
        ScriptedAI::EnterEvadeMode(why);
    }
    void MeleeOrBlast()
    {
        if (!life.Active() || life.Phase() != Stage::Surface || me->HasUnitState(UNIT_STATE_CASTING)
            || me->HasAura(Submerge) || !me->isAttackReady()) return;
        Unit* victim = me->GetVictim();
        if (!Enemy(me, victim)) return;
        // "Nobody in melee" is NOT the same as "the top threat player is ranged".
        Unit* melee = SelectTarget(SELECT_TARGET_MAXTHREAT, 0, [this](Unit const* u)
        { return Enemy(me, u) && me->IsWithinMeleeRange(u) && me->IsWithinLOSInMap(u); });
        if (melee) me->AttackerStateUpdate(melee);
        else if (me->IsWithinLOSInMap(victim)) DoCast(victim, Blast);
        me->resetAttackTimer(); // failed range/LOS casts never spin every update
    }
};

struct npc_fl_rt_spewer final : WormAI
{
    explicit npc_fl_rt_spewer(Creature* c) : WormAI(c) { }
    void JustEngagedWith(Unit* /*who*/) override
    {
        if (me->GetMapId() != MapId) return;
        life.Start();
        events.ScheduleEvent(EVENT_PRIMARY, Milliseconds(VolleyFirstMin), Milliseconds(VolleyFirstMax));
        events.ScheduleEvent(EVENT_SUBMERGE, Milliseconds(SubmergeFirst));
    }
    void RestoreSurface()
    {
        life.CancelSubmerge();
        me->SetReactState(originalReact);
        me->RemoveAurasDueToSpell(Submerge);
        if (life.Active()) UpdateVictim(); // retains threat; no stale saved tank pointer
    }
    void DoAction(int32 action) override
    {
        if (action == ACTION_CANCEL_SUBMERGE) { RestoreSurface(); return; }
        if (action != ACTION_EMERGE || !Active(me) || !life.Emerge(true)) return;
        Position const& home = me->GetHomePosition();
        if (!SupportedSpewerHome({home.GetPositionX(), home.GetPositionY(), home.GetPositionZ()}))
        {
            TC_LOG_ERROR("scripts", "RagnarosTrash RC1: Spewer home outside audited origin; no provisional teleport.");
            RestoreSurface(); return;
        }
        std::vector<Point> choices;
        for (Point p : EmergePoints)
            if (DistanceSquared(p, {me->GetPositionX(), me->GetPositionY(), me->GetPositionZ()}) > 9.0f)
                choices.push_back(p);
        if (!choices.empty())
        {
            Point p = Trinity::Containers::SelectRandomContainerElement(choices);
            me->NearTeleportTo(Position(p.x, p.y, p.z, home.GetOrientation()));
        }
        // Recovery is progressed by UpdateAI even with no victim while passive.
    }
    void UpdateAI(uint32 diff) override
    {
        if (!ReadyVictim()) return;
        if (life.Advance(diff)) RestoreSurface();
        events.Update(diff);
        if (life.Phase() != Stage::Surface || me->HasUnitState(UNIT_STATE_CASTING)) return;
        switch (events.ExecuteEvent())
        {
            case EVENT_PRIMARY:
                DoCastAOE(Volley);
                events.ScheduleEvent(EVENT_PRIMARY, Milliseconds(VolleyRepeatMin), Milliseconds(VolleyRepeatMax));
                return;
            case EVENT_SUBMERGE:
            {
                SpellInfo const* info = sSpellMgr->GetSpellInfo(Submerge);
                int32 duration = info ? info->GetDuration() : 0;
                if (duration > 0 && duration <= 10000 && life.BeginSubmerge(uint32(duration) + 1000))
                {
                    me->AttackStop();
                    me->SetReactState(REACT_PASSIVE);
                    if (me->CastSpell(me, Submerge) != SPELL_CAST_OK || !me->HasAura(Submerge)) RestoreSurface();
                }
                events.ScheduleEvent(EVENT_SUBMERGE, Milliseconds(SubmergeRepeat));
                return;
            }
            default: break;
        }
        MeleeOrBlast();
    }
};

struct npc_fl_rt_erupter final : WormAI
{
    explicit npc_fl_rt_erupter(Creature* c) : WormAI(c) { }
    void JustEngagedWith(Unit* /*who*/) override
    {
        if (me->GetMapId() != MapId) return;
        life.Start(); events.ScheduleEvent(EVENT_PRIMARY, Milliseconds(EruptionFirst));
    }
    void UpdateAI(uint32 diff) override
    {
        if (!ReadyVictim()) return;
        events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING)) return;
        if (events.ExecuteEvent() == EVENT_PRIMARY)
        {
            // Core difficulty resolver selects100577 in25, including its native heroic fallback.
            DoCastAOE(Eruption10);
            events.ScheduleEvent(EVENT_PRIMARY, Milliseconds(EruptionRepeat));
            return;
        }
        MeleeOrBlast();
    }
};

struct npc_fl_rt_lava final : PassiveAI
{
    explicit npc_fl_rt_lava(Creature* c) : PassiveAI(c) { }
    void UpdateAI(uint32 /*diff*/) override { }
    void EnterEvadeMode(EvadeReason /*why*/) override { }
    // No lift, model change, static despawn or guessed replacement placement.
};

struct npc_fl_rt_eruption final : PassiveAI
{
    explicit npc_fl_rt_eruption(Creature* c) : PassiveAI(c) { }
    void IsSummonedBy(Unit* summoner) override
    {
        Creature* erupter = Scripted(summoner, Erupter);
        if (!Active(erupter) || !me->ToTempSummon()) { me->DespawnOrUnsummon(); return; }
        owner = erupter->GetGUID(); epoch = erupter->AI()->GetData(DATA_EPOCH);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
        erupter->CastSpell(me, MoltenBolt, true);
    }
    void UpdateAI(uint32 /*diff*/) override
    {
        Creature* erupter = Scripted(ObjectAccessor::GetUnit(*me, owner), Erupter);
        if (!SamePull(erupter, epoch)) me->DespawnOrUnsummon();
    }
    void EnterEvadeMode(EvadeReason /*why*/) override { }
    ObjectGuid owner;
    uint32 epoch = 0;
};

class spell_fl_rt_raise final : public SpellScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Id == RaiseLava && info->Effects[EFFECT_0].Effect == SPELL_EFFECT_APPLY_AURA
            && info->Effects[EFFECT_0].ApplyAuraName == SPELL_AURA_PERIODIC_TRIGGER_SPELL
            && info->Effects[EFFECT_0].TriggerSpell == LavaDamage && ValidateSpellInfo({LavaDamage});
    }
    void Filter(std::list<WorldObject*>& targets)
    {
        Creature* wielder = Scripted(GetCaster(), Wielder);
        targets.remove_if([wielder](WorldObject* o)
        {
            Creature* lava = o ? o->ToCreature() : nullptr;
            return !Active(wielder) || !lava || lava->GetEntry() != Lava || !lava->IsAlive()
                || lava->GetMap() != wielder->GetMap() || !wielder->IsInPhase(lava)
                || wielder->GetExactDist(lava) > LocalRange;
        });
        Trinity::Containers::RandomResize(targets, LavaTargets);
    }
    void Register() override
    { OnObjectAreaTargetSelect.Register(&spell_fl_rt_raise::Filter, EFFECT_0, TARGET_UNIT_SRC_AREA_ENTRY); }
};
class spell_fl_rt_raise_aura final : public AuraScript
{
    bool Load() override
    {
        if (Creature* c = Scripted(GetCaster(), Wielder)) epoch = c->AI()->GetData(DATA_EPOCH);
        return true;
    }
    void Tick(AuraEffect const* /*effect*/)
    {
        if (!SamePull(Scripted(GetCaster(), Wielder), epoch) || !Scripted(GetTarget(), Lava))
        { PreventDefaultAction(); Remove(); }
    }
    void Register() override
    { OnEffectPeriodic.Register(&spell_fl_rt_raise_aura::Tick, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL); }
    uint32 epoch = 0;
};
class spell_fl_rt_lava_damage final : public SpellScript
{
    bool Load() override
    {
        Creature* lava = Scripted(GetCaster(), Lava);
        if (lava)
            if (Aura* aura = lava->GetAura(RaiseLava))
                if (Creature* c = Scripted(aura->GetCaster(), Wielder))
                { owner = c->GetGUID(); epoch = c->AI()->GetData(DATA_EPOCH); }
        return true;
    }
    void Guard(SpellEffIndex eff)
    {
        Unit* lava = GetCaster();
        if (!lava || !SamePull(Scripted(ObjectAccessor::GetUnit(*lava, owner), Wielder), epoch))
            PreventHitDefaultEffect(eff);
    }
    void Register() override
    {
        OnEffectHit.Register(&spell_fl_rt_lava_damage::Guard, EFFECT_ALL, SPELL_EFFECT_ANY);
        OnEffectHitTarget.Register(&spell_fl_rt_lava_damage::Guard, EFFECT_ALL, SPELL_EFFECT_ANY);
    }
    ObjectGuid owner;
    uint32 epoch = 0;
};

class spell_fl_rt_eruption_targets final : public SpellScript
{
    bool Validate(SpellInfo const* info) override
    {
        SpellInfo const* summon = sSpellMgr->GetSpellInfo(SummonEruption);
        return summon && summon->Effects[EFFECT_0].Effect == SPELL_EFFECT_SUMMON
            && summon->Effects[EFFECT_0].MiscValue == Eruption
            && summon->GetDuration() > 0 && summon->GetDuration() <= 30000
            && (info->Id == Eruption10 || info->Id == Eruption25)
            && info->Effects[EFFECT_0].Effect == SPELL_EFFECT_FORCE_CAST
            && info->Effects[EFFECT_0].TriggerSpell == SummonEruption
            && ValidateSpellInfo({SummonEruption, MoltenBolt, EruptionDamage, EruptionAura, EruptionTrigger, ReactionBolt});
    }
    bool Load() override
    {
        if (Creature* c = Scripted(GetCaster(), Erupter)) epoch = c->AI()->GetData(DATA_EPOCH);
        return true;
    }
    void Filter(std::list<WorldObject*>& targets)
    {
        Creature* erupter = Scripted(GetCaster(), Erupter);
        targets.remove_if([this, erupter](WorldObject* o)
        {
            Player* p = o ? o->ToPlayer() : nullptr;
            return !SamePull(erupter, epoch) || !LocalPlayer(erupter, p) || !erupter->IsEngagedBy(p);
        });
    }
    void Summon(SpellEffIndex eff)
    {
        PreventHitDefaultEffect(eff);
        Creature* erupter = Scripted(GetCaster(), Erupter);
        Player* player = GetHitPlayer();
        if (!SamePull(erupter, epoch) || !LocalPlayer(erupter, player) || !erupter->IsEngagedBy(player)) return;
        // Retain the force-cast destination (the player's position), but give the summon
        // an explicit original caster. PIN EffectSummonType uses this owner, permitting
        // exact JustSummoned/DespawnAll cleanup instead of guessing a nearest Erupter.
        player->CastSpell(player, SummonEruption, CastSpellExtraArgs(true).SetOriginalCaster(erupter->GetGUID()));
    }
    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_fl_rt_eruption_targets::Filter, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        OnEffectLaunchTarget.Register(&spell_fl_rt_eruption_targets::Summon, EFFECT_0, SPELL_EFFECT_FORCE_CAST);
    }
    uint32 epoch = 0;
};

// One guard on both destination-only HIT and unit HIT_TARGET paths. A delayed
// missile cannot create damage/auras after death, evade or a subsequent pull.
class spell_fl_rt_epoch final : public SpellScript
{
    Creature* Source()
    {
        switch (GetSpellInfo()->Id)
        {
            case MoltenBolt: case EruptionDamage: case EruptionAura:
                return Scripted(GetCaster(), Erupter);
            case ReactionBolt: case Volley:
                return Scripted(GetCaster(), Spewer);
            case Blast:
                if (Creature* c = Fighter(GetCaster()))
                    if (c->GetEntry() == Spewer || c->GetEntry() == Erupter) return c;
                break;
            default: break;
        }
        return nullptr;
    }
    bool Load() override
    {
        if (Creature* c = Source()) epoch = c->AI()->GetData(DATA_EPOCH);
        return true;
    }
    void Guard(SpellEffIndex eff)
    {
        if (!SamePull(Source(), epoch)) PreventHitDefaultEffect(eff);
    }
    void GuardTarget(SpellEffIndex eff)
    {
        Creature* c = Source();
        if (!SamePull(c, epoch)) { PreventHitDefaultEffect(eff); return; }
        if (Unit* target = GetHitUnit())
            if (GetSpellInfo()->Id == EruptionAura || GetSpellInfo()->Id == Blast)
                c->AI()->SetGUID(target->GetGUID(), DATA_AURA_TARGET);
    }
    void Register() override
    {
        OnEffectHit.Register(&spell_fl_rt_epoch::Guard, EFFECT_ALL, SPELL_EFFECT_ANY);
        OnEffectHitTarget.Register(&spell_fl_rt_epoch::GuardTarget, EFFECT_ALL, SPELL_EFFECT_ANY);
    }
    uint32 epoch = 0;
};

class spell_fl_rt_eruption_aura final : public AuraScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].TriggerSpell == EruptionTrigger && ValidateSpellInfo({EruptionTrigger, ReactionBolt});
    }
    bool Load() override
    {
        if (Creature* c = Scripted(GetCaster(), Erupter)) epoch = c->AI()->GetData(DATA_EPOCH);
        return true;
    }
    void Tick(AuraEffect const* /*effect*/)
    {
        PreventDefaultAction();
        Creature* erupter = Scripted(GetCaster(), Erupter);
        Unit* target = GetTarget();
        if (!SamePull(erupter, epoch) || !LocalPlayer(erupter, target->ToPlayer())) { Remove(); return; }
        target->CastSpell(target, EruptionTrigger, CastSpellExtraArgs(true).SetOriginalCaster(erupter->GetGUID()));
    }
    void Register() override
    { OnEffectPeriodic.Register(&spell_fl_rt_eruption_aura::Tick, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL); }
    uint32 epoch = 0;
};
class spell_fl_rt_reaction final : public SpellScript
{
    bool Validate(SpellInfo const* info) override
    { return info->Effects[EFFECT_0].Effect == SPELL_EFFECT_SCRIPT_EFFECT && ValidateSpellInfo({ReactionBolt}); }
    bool Load() override
    {
        if (Creature* c = Scripted(GetOriginalCaster(), Erupter)) epoch = c->AI()->GetData(DATA_EPOCH);
        return true;
    }
    bool Valid()
    {
        Creature* erupter = Scripted(GetOriginalCaster(), Erupter);
        Unit* caster = GetCaster();
        return caster && SamePull(erupter, epoch) && LocalPlayer(erupter, caster->ToPlayer());
    }
    void Select(WorldObject*& target)
    {
        target = nullptr;
        if (!Valid()) return;
        std::list<Creature*> spewers;
        GetCaster()->GetCreatureListWithEntryInGrid(spewers, Spewer, LocalRange);
        spewers.remove_if([this](Creature* c)
        { return !Scripted(c, Spewer) || !Active(c) || !c->AI()->GetData(DATA_SURFACE)
            || c->HasAura(Submerge) || !c->IsInPhase(GetCaster()) || !c->IsWithinLOSInMap(GetCaster()); });
        spewers.sort([this](Creature* a, Creature* b) { return GetCaster()->GetExactDist(a) < GetCaster()->GetExactDist(b); });
        if (!spewers.empty()) target = spewers.front();
    }
    void React(SpellEffIndex eff)
    {
        PreventHitDefaultEffect(eff);
        Creature* spewer = Scripted(GetHitUnit(), Spewer);
        if (Valid() && Active(spewer) && spewer->AI()->GetData(DATA_SURFACE) && !spewer->HasAura(Submerge))
            spewer->CastSpell(GetCaster(), ReactionBolt, true);
    }
    void Register() override
    {
        OnObjectTargetSelect.Register(&spell_fl_rt_reaction::Select, EFFECT_0, TARGET_UNIT_NEARBY_ENTRY);
        OnEffectHitTarget.Register(&spell_fl_rt_reaction::React, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
    }
    uint32 epoch = 0;
};
class spell_fl_rt_submerge final : public AuraScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].ApplyAuraName == SPELL_AURA_PERIODIC_TRIGGER_SPELL
            && info->Effects[EFFECT_0].TriggerSpell == 0 && info->Effects[EFFECT_1].ApplyAuraName == SPELL_AURA_MOD_STUN;
    }
    bool Load() override
    {
        if (Creature* c = Scripted(GetTarget(), Spewer)) epoch = c->AI()->GetData(DATA_EPOCH);
        return true;
    }
    void Tick(AuraEffect const* /*effect*/) { PreventDefaultAction(); } // DBC trigger0, no global core edit
    void Removed(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
    {
        Creature* spewer = Scripted(GetTarget(), Spewer);
        if (!SamePull(spewer, epoch)) return;
        bool natural = GetTargetApplication()->GetRemoveMode().HasFlag(AuraRemoveFlags::Expired);
        spewer->AI()->DoAction(natural ? ACTION_EMERGE : ACTION_CANCEL_SUBMERGE);
    }
    void Register() override
    {
        OnEffectPeriodic.Register(&spell_fl_rt_submerge::Tick, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
        AfterEffectRemove.Register(&spell_fl_rt_submerge::Removed, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
    }
    uint32 epoch = 0;
};
}

void AddSC_ragnaros_trash_rc1()
{
    using namespace RagnarosTrash;
    using namespace Firelands;
    RegisterFirelandsCreatureAI(npc_fl_rt_wielder);
    RegisterFirelandsCreatureAI(npc_fl_rt_spewer);
    RegisterFirelandsCreatureAI(npc_fl_rt_erupter);
    RegisterFirelandsCreatureAI(npc_fl_rt_lava);
    RegisterFirelandsCreatureAI(npc_fl_rt_eruption);
    RegisterSpellScript(spell_fl_rt_raise);
    RegisterSpellScript(spell_fl_rt_raise_aura);
    RegisterSpellScript(spell_fl_rt_lava_damage);
    RegisterSpellScript(spell_fl_rt_eruption_targets);
    RegisterSpellScript(spell_fl_rt_epoch);
    RegisterSpellScript(spell_fl_rt_eruption_aura);
    RegisterSpellScript(spell_fl_rt_reaction);
    RegisterSpellScript(spell_fl_rt_submerge);
}
