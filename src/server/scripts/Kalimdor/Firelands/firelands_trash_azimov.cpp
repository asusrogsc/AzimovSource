/*
 * Azimov Online : trash des Terres de Feu qui demande plus qu'une SmartAI.
 * Comportement retail (guide Icy Veins) + sorts / seuils d'AshamaneCore (GPL v2).
 *
 * 53167 Pyreseigneur délié : Enflammer (101166) sur sa cible ; à 80 / 60 / 40 / 20 % de vie, il enflamme
 *       un Elémentaire fumant délié encore protégé (99916) qui perd sa Carapace incassable.
 * 53732 Elémentaire fumant délié : Carapace incassable (99913, -50 % de dégâts subis) tant qu'un Pyreseigneur
 *       ne l'a pas enflammé (99916 = aura de transformation en Elémentaire flamboyant délié).
 * 53616 / 53630 / 53622 : approche de Rhyolith RC1, voir README_FR.md.
 * Autres trashs ci-dessous conservés sans changement de logique.
 * Les cadences de la pente et limites de sécurité ne sont pas issues d'un sniff retail.
 * Sorts : 97549 Déluge de lave (projectiles sur des joueurs), 99693 L'heure du dîner et 99736 Souffle de flammes
 *         (le Chien du Magma reste sur place pendant l'effet).
 */

#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "firelands.h"
#include "rhyolith_ramp_mechanics.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "TemporarySummon.h"
#include "SpellMgr.h"
#include "Log.h"

#include <list>
#include <set>
#include <vector>

namespace Firelands
{
enum AzimovTrashSpells
{
    SPELL_IGNITE                = 101166,
    SPELL_IGNITE_ELEMENTAL      = 99916,
    SPELL_UNBREAKABLE_SHELL     = 99913,
    SPELL_SOUL_BURN             = 99567,
    SPELL_SUMMON_LAVA_SPAWN     = 99575,
    SPELL_SPLIT_1               = 101049,
    SPELL_SPLIT_2               = 101050,
    SPELL_LAVA_SHOWER_MISSILE   = 97551
};

enum AzimovTrashNpcs
{
    NPC_UNBOUND_SMOLDERING_ELEMENTAL = 53732,
    NPC_LAVA_SPAWN                   = 53622
};

enum AzimovTrashEvents
{
    EVENT_IGNITE = 1,
    EVENT_SOUL_BURN,
    EVENT_SUMMON_LAVA,
    EVENT_SPLIT
};

// 53167 - Unbound Pyrelord
struct npc_fl_pyrelord_az final : public ScriptedAI
{
    npc_fl_pyrelord_az(Creature* creature) : ScriptedAI(creature), _ignited(0) { }

    void Reset() override
    {
        _events.Reset();
        _ignited = 0;
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_IGNITE, 7s, 9s);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        static uint8 const thresholds[4] = { 80, 60, 40, 20 };
        while (_ignited < 4 && me->HealthBelowPctDamaged(thresholds[_ignited], damage))
        {
            ++_ignited;
            IgniteOneElemental();
        }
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
            if (eventId == EVENT_IGNITE)
            {
                DoCastVictim(SPELL_IGNITE);
                _events.Repeat(10s, 15s);
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    void IgniteOneElemental()
    {
        std::list<Creature*> elementals;
        me->GetCreatureListWithEntryInGrid(elementals, NPC_UNBOUND_SMOLDERING_ELEMENTAL, 60.f);
        elementals.sort([this](Creature* a, Creature* b) { return me->GetDistance(a) < me->GetDistance(b); });
        for (Creature* elemental : elementals)
        {
            if (!elemental->IsAlive() || !elemental->HasAura(SPELL_UNBREAKABLE_SHELL))
                continue;

            DoCast(elemental, SPELL_IGNITE_ELEMENTAL, true);
            elemental->RemoveAurasDueToSpell(SPELL_UNBREAKABLE_SHELL);
            break;
        }
    }

    EventMap _events;
    uint8 _ignited;
};

// 53732 - Unbound Smoldering Elemental
struct npc_fl_smolder_az final : public ScriptedAI
{
    npc_fl_smolder_az(Creature* creature) : ScriptedAI(creature) { }

    void JustAppeared() override
    {
        ApplyShell();
    }

    void Reset() override
    {
        ApplyShell();
    }

    void UpdateAI(uint32 /*diff*/) override
    {
        if (!UpdateVictim())
            return;

        DoMeleeAttackIfReady();
    }

private:
    void ApplyShell()
    {
        me->RemoveAurasDueToSpell(SPELL_IGNITE_ELEMENTAL);
        if (!me->HasAura(SPELL_UNBREAKABLE_SHELL))
            DoCastSelf(SPELL_UNBREAKABLE_SHELL, true);
    }
};

// The ramp is deliberately independent from the boss's encounter state/save.
// Kar's DB respawn remains the authority; there is no new instance save field.
namespace RhyolithApproach
{
enum Data : uint32
{
    DATA_RAMP_GENERATION = 72001,
    DATA_RAMP_ACTIVE,
    DATA_RAMP_PYRELORD_COUNT,
    DATA_RAMP_OWNER,
    DATA_RAMP_TRACK,
    DATA_RAMP_LAVA_COUNT
};
constexpr uint32 KarEntry = 53616;
constexpr uint32 PyrelordEntry = 53630;
constexpr uint32 LavaEntry = 53622;
constexpr uint32 SummonFireElementals = 99601;
constexpr uint32 FireElementalImpact = 99600;

RhyolithRamp::Point RampPoint(WorldObject const* object)
{
    return {object->GetPositionX(), object->GetPositionY(), object->GetPositionZ()};
}
bool LocalPlayer(WorldObject const* source, Player const* player)
{
    return player && player->IsInWorld() && player->IsAlive() && !player->IsGameMaster()
        && !player->HasUnitState(UNIT_STATE_DIED) && source->GetMap() == player->GetMap()
        && source->IsInPhase(player) && RhyolithRamp::InEventArea(RampPoint(player));
}
std::vector<Player*> Players(Creature const* source)
{
    std::vector<Player*> result;
    for (MapReference const& ref : source->GetMap()->GetPlayers())
        if (Player* player = ref.GetSource())
            if (LocalPlayer(source, player))
                result.push_back(player);
    return result;
}
bool AllowedTarget(Creature const* source, Unit const* target)
{
    Player const* owner = target ? target->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
    return LocalPlayer(source, owner) && target->IsAlive() && source->IsInPhase(target)
        && RhyolithRamp::InLeashArea(RampPoint(target));
}
void EngageLocal(Creature* creature)
{
    // Unlike DoZoneInCombat this does not put the entire Firelands raid in combat.
    for (Player* player : Players(creature))
        if (creature->IsValidAttackTarget(player) && creature->CanSeeOrDetect(player))
            creature->EngageWithTarget(player);
}
Creature* OwnerKar(Creature const* source, ObjectGuid const& guid)
{
    Creature* kar = ObjectAccessor::GetCreature(*source, guid);
    return kar && kar->GetEntry() == KarEntry && kar->IsAIEnabled()
        && kar->GetScriptName() == "npc_fl_kar_az" ? kar : nullptr;
}
uint32 LavaPopulation(Creature* source, ObjectGuid const& owner)
{
    if (Creature* kar = OwnerKar(source, owner))
        return kar->AI()->GetData(DATA_RAMP_LAVA_COUNT);
    // Kar's corpse may already have disappeared. Descendants retain its GUID;
    // count that family only, never another summon with the same creature entry.
    uint32 count = 0;
    std::list<Creature*> nearby;
    source->GetCreatureListWithEntryInGrid(nearby, LavaEntry, 300.0f);
    for (Creature* lava : nearby)
        if (lava->IsAlive() && lava->IsAIEnabled()
            && lava->AI()->GetGUID(DATA_RAMP_OWNER) == owner)
            ++count;
    return count;
}
} // namespace RhyolithApproach

// 53616 - Kar the Everburning: out-of-combat gauntlet AND local combat.
struct npc_fl_kar_az final : public ScriptedAI
{
    explicit npc_fl_kar_az(Creature* creature) : ScriptedAI(creature) { }

    void Reset() override
    {
        _events.Reset();
        _gauntlet.Reset(); // invalidates every projectile from the previous pull
        _combatActivated = false;
        _warnedMissile = false;
        _poll = 0;
        _elapsed = 0;
        CleanupSummons();
        me->SetReactState(REACT_PASSIVE);
        SetCombatMovement(false);
        me->SetNoCallAssistance(true);
        me->SetNoSearchAssistance(true);
        me->setActive(true); // remote ramp trigger must run before Kar has a victim
    }

    void MoveInLineOfSight(Unit* who) override
    {
        if (!_combatActivated && RhyolithApproach::AllowedTarget(me, who)
            && me->IsWithinDistInMap(who, me->GetAttackDistance(who))
            && me->IsWithinLOSInMap(who) && me->CanSeeOrDetect(who)
            && me->IsValidAttackTarget(who))
            BeginCombat(who);
    }

    void DamageTaken(Unit* attacker, uint32& /*damage*/) override
    {
        if (!_combatActivated && RhyolithApproach::AllowedTarget(me, attacker))
            BeginCombat(attacker);
    }

    void JustEngagedWith(Unit* who) override
    {
        // 99600 is a damaging spell credited to Kar. Its distant impact can
        // create threat, but must NOT make him run down the hill by itself.
        if (!_combatActivated && RhyolithApproach::AllowedTarget(me, who)
            && me->IsWithinDistInMap(who, me->GetAttackDistance(who))
            && me->IsWithinLOSInMap(who))
            BeginCombat(who);
    }

    void AttackStart(Unit* victim) override
    {
        if (_combatActivated && RhyolithApproach::AllowedTarget(me, victim))
            ScriptedAI::AttackStart(victim);
    }

    bool CanAIAttack(Unit const* target) const override
    {
        return _combatActivated && RhyolithApproach::AllowedTarget(me, target);
    }

    void JustSummoned(Creature* summon) override
    {
        using namespace RhyolithApproach;
        if (summon->GetEntry() != PyrelordEntry && summon->GetEntry() != LavaEntry)
            return;
        if (summon->GetEntry() == PyrelordEntry
            && (!_gauntlet.Running() || !me->IsAlive() || Living(PyrelordEntry) >= RhyolithRamp::MaxPyrelords))
        {
            summon->DespawnOrUnsummon();
            return;
        }
        if (summon->GetEntry() == LavaEntry && Living(LavaEntry) >= RhyolithRamp::MaxLavaSpawns)
        {
            summon->DespawnOrUnsummon();
            return;
        }
        _summons.insert(summon->GetGUID());
        // IsSummonedBy is called AFTER this callback by TempSummon::InitSummon.
        // Initial aggro/ownership is performed there, not twice here.
    }

    void SetGUID(ObjectGuid const& guid, int32 type) override
    {
        if (type == RhyolithApproach::DATA_RAMP_TRACK)
            if (Creature* summon = ObjectAccessor::GetCreature(*me, guid))
                if (summon->IsAIEnabled() && summon->AI()->GetGUID(RhyolithApproach::DATA_RAMP_OWNER) == me->GetGUID())
                    _summons.insert(guid); // includes grandchildren; set makes registration idempotent
    }

    void SummonedCreatureDespawn(Creature* summon) override
    {
        _summons.erase(summon->GetGUID());
    }

    uint32 GetData(uint32 type) const override
    {
        using namespace RhyolithApproach;
        switch (type)
        {
            case DATA_RAMP_GENERATION: return _gauntlet.Generation();
            case DATA_RAMP_ACTIVE: return _gauntlet.Running() && me->IsAlive();
            case DATA_RAMP_PYRELORD_COUNT: return Living(PyrelordEntry);
            case DATA_RAMP_LAVA_COUNT: return Living(LavaEntry);
            default: return 0;
        }
    }

    void JustDied(Unit* /*killer*/) override
    {
        _events.Reset();
        _gauntlet.Reset(); // new waves/late missiles stop; existing adds remain killable
        _combatActivated = false;
        me->setActive(false);
        for (uint32 i = 0; i < RhyolithRamp::DeathLavaCount && Living(RhyolithApproach::LavaEntry) < RhyolithRamp::MaxLavaSpawns; ++i)
        {
            // The native spell determines its caster-relative destination;
            // do not supply Kar's dead body as an explicit unit target.
            SpellCastResult result = me->CastSpell(nullptr, SPELL_SUMMON_LAVA_SPAWN, true);
            if (result != SPELL_CAST_OK)
                TC_LOG_ERROR("scripts", "Rhyolith ramp: Kar death summon 99575 failed (result %u). Check DBC/conditions.", uint32(result));
        }
        // Do NOT CleanupSummons here: the post-death lava pack is intentional.
    }

    void UpdateAI(uint32 diff) override
    {
        if (!me->IsAlive())
            return;
        _elapsed = std::min<uint64>(uint64(_elapsed) + diff, 60000u);
        if (RhyolithRamp::Tick(_poll, diff))
        {
            _poll = RhyolithRamp::PollMs;
            for (auto it = _summons.begin(); it != _summons.end();)
                if (!ObjectAccessor::GetCreature(*me, *it))
                    it = _summons.erase(it);
                else
                    ++it;
            auto players = RhyolithApproach::Players(me);
            if (!_gauntlet.Running() && !me->IsInEvadeMode())
                for (Player* player : players)
                    if (RhyolithRamp::OnSlope(RhyolithApproach::RampPoint(player)) || _combatActivated)
                    {
                        _gauntlet.Start();
                        break;
                    }
            RhyolithRamp::Gauntlet::Step step = _gauntlet.Update(_elapsed, !players.empty());
            _elapsed = 0;
            if (step == RhyolithRamp::Gauntlet::Step::Wipe)
            {
                // _gauntlet already invalidated the old generation. Core evade
                // clears threat/combat and calls Reset, cleaning all generations.
                if (me->IsEngaged())
                    ScriptedAI::EnterEvadeMode(EVADE_REASON_NO_HOSTILES);
                else
                    Reset();
                return;
            }
            if (step == RhyolithRamp::Gauntlet::Step::Wave && !players.empty())
            {
                uint32 count = RhyolithRamp::WaveBudget(Living(RhyolithApproach::PyrelordEntry));
                // No invented spawn coordinates: the native missile lands at a
                // current local player's ground position and performs the summon.
                for (uint32 i = 0; i < count; ++i)
                {
                    Player* target = players[urand(0, uint32(players.size() - 1))];
                    SpellCastResult result = me->CastSpell(target->GetPosition(), RhyolithApproach::SummonFireElementals, true);
                    if (result != SPELL_CAST_OK && !_warnedMissile)
                    {
                        _warnedMissile = true;
                        TC_LOG_ERROR("scripts", "Rhyolith ramp: missile 99601 failed (result %u). Check DBC, conditions and map LOS.", uint32(result));
                    }
                }
            }
        }

        // Important: the ramp controller above MUST run without UpdateVictim().
        if (!_combatActivated || !UpdateVictim())
            return;
        if (!RhyolithRamp::InLeashArea(RhyolithApproach::RampPoint(me)))
        {
            ScriptedAI::EnterEvadeMode(EVADE_REASON_BOUNDARY);
            return;
        }
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;
        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_SOUL_BURN:
                    DoCastVictim(SPELL_SOUL_BURN);
                    _events.Repeat(10s, 15s);
                    break;
                case EVENT_SUMMON_LAVA:
                    if (Living(RhyolithApproach::LavaEntry) < RhyolithRamp::MaxLavaSpawns)
                        DoCastSelf(SPELL_SUMMON_LAVA_SPAWN, true);
                    _events.Repeat(40s, 50s);
                    break;
                default: break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                break;
        }
        DoMeleeAttackIfReady();
    }

private:
    void BeginCombat(Unit* who)
    {
        if (_combatActivated || !me->IsAlive() || me->IsInEvadeMode())
            return;
        _combatActivated = true;
        _gauntlet.Start();
        SetCombatMovement(true);
        me->SetReactState(REACT_AGGRESSIVE);
        me->SetNoCallAssistance(true);
        me->SetNoSearchAssistance(true);
        _events.RescheduleEvent(EVENT_SOUL_BURN, 5s, 9s);
        _events.RescheduleEvent(EVENT_SUMMON_LAVA, 8s, 13s);
        me->EngageWithTarget(who);
        AttackStart(who);
    }
    uint32 Living(uint32 entry) const
    {
        uint32 count = 0;
        for (ObjectGuid const& guid : _summons)
            if (Creature* summon = ObjectAccessor::GetCreature(*me, guid))
                if (summon->IsAlive() && summon->GetEntry() == entry)
                    ++count;
        return count;
    }
    void CleanupSummons()
    {
        std::set<ObjectGuid> previous;
        previous.swap(_summons); // safe when despawn callbacks mutate the set
        for (ObjectGuid const& guid : previous)
            if (Creature* summon = ObjectAccessor::GetCreature(*me, guid))
                summon->DespawnOrUnsummon();
    }
    EventMap _events;
    RhyolithRamp::Gauntlet _gauntlet;
    std::set<ObjectGuid> _summons;
    uint32 _poll = 0;
    uint32 _elapsed = 0;
    bool _combatActivated = false;
    bool _warnedMissile = false;
};

// Shared lifecycle only for Kar's two summoned creature entries, NOT unbound
// pyrelords or the boss's fragments/sparks. No forced path through the terrain.
struct npc_fl_ramp_add_base : public ScriptedAI
{
    explicit npc_fl_ramp_add_base(Creature* creature) : ScriptedAI(creature) { }

    void Reset() override
    {
        _events.Reset();
        _empty = RhyolithRamp::EmptyGraceMs;
        _poll = 0;
        me->SetReactState(REACT_AGGRESSIVE);
        me->SetNoCallAssistance(true);
        me->SetNoSearchAssistance(true);
    }

    void IsSummonedBy(Unit* summoner) override
    {
        using namespace RhyolithApproach;
        Creature* source = summoner ? summoner->ToCreature() : nullptr;
        if (source && source->IsAIEnabled())
        {
            _owner = source->GetEntry() == KarEntry ? source->GetGUID() : source->AI()->GetGUID(DATA_RAMP_OWNER);
            _generation = source->AI()->GetData(DATA_RAMP_GENERATION);
        }
        if (_owner.IsEmpty())
        {
            // A manual GM summon or an unrelated spell must not create an
            // autonomous raid-wide wave/splitting factory.
            me->DespawnOrUnsummon(1s);
            return;
        }
        if (TempSummon* temporary = me->ToTempSummon())
            temporary->SetTempSummonType(TEMPSUMMON_CORPSE_TIMED_DESPAWN);
        // The DBC's 60/180 s duration is now a corpse timer, not a timer that
        // silently removes a living, tanked add. Wipe cleanup is explicit below.
        if (Creature* kar = OwnerKar(me, _owner))
            kar->AI()->SetGUID(me->GetGUID(), DATA_RAMP_TRACK);
        EngageLocal(me);
    }

    ObjectGuid GetGUID(int32 type) const override
    {
        return type == RhyolithApproach::DATA_RAMP_OWNER ? _owner : ObjectGuid::Empty;
    }
    uint32 GetData(uint32 type) const override
    {
        return type == RhyolithApproach::DATA_RAMP_GENERATION ? _generation : 0;
    }
    bool CanAIAttack(Unit const* target) const override
    {
        return RhyolithApproach::AllowedTarget(me, target);
    }
    void EnterEvadeMode(EvadeReason why) override
    {
        _events.Reset();
        if (me->IsSummon())
        {
            me->CombatStop(true);
            me->DespawnOrUnsummon();
        }
        else
            ScriptedAI::EnterEvadeMode(why);
    }
    void JustEngagedWith(Unit* /*who*/) override
    {
        me->SetNoCallAssistance(true);
        me->SetNoSearchAssistance(true);
        if (me->GetEntry() == RhyolithApproach::LavaEntry)
            _events.RescheduleEvent(EVENT_SPLIT, 15s, 20s);
    }
    void JustDied(Unit* /*killer*/) override
    {
        _events.Reset();
        // A child's life does not depend on its parent still being alive.
        // Kar tracks the entire family and cleans it only on reset, not death.
    }
    void UpdateAI(uint32 diff) override
    {
        if (!me->IsAlive())
            return;
        if (_owner.IsEmpty())
        {
            if (me->IsSummon())
                me->DespawnOrUnsummon();
            return; // static rows are disabled by the reversible SQL migration
        }
        if (!RhyolithRamp::InLeashArea(RhyolithApproach::RampPoint(me)))
        {
            EnterEvadeMode(EVADE_REASON_BOUNDARY);
            return;
        }
        // A live Kar changing generation means evade/repull. Kar's death also
        // changes generation, but MUST NOT erase its intentional post-death adds.
        if (Creature* kar = RhyolithApproach::OwnerKar(me, _owner))
            if (kar->IsAlive() && kar->AI()->GetData(RhyolithApproach::DATA_RAMP_GENERATION) != _generation)
            {
                me->DespawnOrUnsummon();
                return;
            }
        bool havePlayers = !RhyolithApproach::Players(me).empty();
        if (!havePlayers)
        {
            if (RhyolithRamp::Tick(_empty, diff))
                EnterEvadeMode(EVADE_REASON_NO_HOSTILES);
            return;
        }
        _empty = RhyolithRamp::EmptyGraceMs;
        if (RhyolithRamp::Tick(_poll, diff))
        {
            _poll = RhyolithRamp::PollMs;
            if (!me->IsEngaged())
                RhyolithApproach::EngageLocal(me);
        }
        if (!UpdateVictim())
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;
        while (uint32 eventId = _events.ExecuteEvent())
            if (eventId == EVENT_SPLIT)
            {
                if (RhyolithRamp::CanSplit(me->IsAlive(), me->IsEngaged(), havePlayers,
                    RhyolithApproach::LavaPopulation(me, _owner)))
                    DoCastSelf(SPELL_SPLIT_1, true); // native spell, exactly one child
                _events.Repeat(15s, 20s);
            }
        DoMeleeAttackIfReady();
    }
protected:
    EventMap _events;
    ObjectGuid _owner;
    uint32 _generation = 0;
    uint32 _empty = RhyolithRamp::EmptyGraceMs;
    uint32 _poll = 0;
};

struct npc_fl_unstable_pyrelord_az final : public npc_fl_ramp_add_base
{
    explicit npc_fl_unstable_pyrelord_az(Creature* creature) : npc_fl_ramp_add_base(creature)
    {
        // July 2011 anti-stealth behavior, implemented through the core's
        // detector (respects phase, GM visibility and invisibility). The exact
        // original aura ID/radius is not attested; no invented aura ID is used.
        me->m_stealthDetect.AddValue(STEALTH_GENERAL, 200);
    }
};
struct npc_fl_lavaspawn_az final : public npc_fl_ramp_add_base
{
    explicit npc_fl_lavaspawn_az(Creature* creature) : npc_fl_ramp_add_base(creature) { }
};

// 99601 - Cancel an in-flight missile from an old pull BEFORE it triggers
// 99600. This core handles TriggerMissile at HIT/HIT_TARGET (not LAUNCH).
class spell_fl_ramp_missile_az : public SpellScript
{
    bool Validate(SpellInfo const* info) override
    {
        SpellInfo const* impact = sSpellMgr->GetSpellInfo(RhyolithApproach::FireElementalImpact);
        return impact && impact->Effects[EFFECT_0].Effect == SPELL_EFFECT_SUMMON
            && impact->Effects[EFFECT_0].MiscValue == RhyolithApproach::PyrelordEntry
            && info->Effects[EFFECT_0].Effect == SPELL_EFFECT_TRIGGER_MISSILE
            && info->Effects[EFFECT_0].TriggerSpell == RhyolithApproach::FireElementalImpact;
    }
    bool Load() override
    {
        Creature* kar = GetCaster()->ToCreature();
        if (!kar || kar->GetEntry() != RhyolithApproach::KarEntry || !kar->IsAIEnabled()
            || kar->GetScriptName() != "npc_fl_kar_az")
            return false;
        _generation = kar->AI()->GetData(RhyolithApproach::DATA_RAMP_GENERATION);
        return true;
    }
    void Guard(SpellEffIndex effIndex)
    {
        Creature* kar = GetCaster()->ToCreature();
        if (!kar || !kar->IsAIEnabled() || !RhyolithRamp::AcceptMissile(
            kar->AI()->GetData(RhyolithApproach::DATA_RAMP_ACTIVE) != 0, kar->IsAlive(), _generation,
            kar->AI()->GetData(RhyolithApproach::DATA_RAMP_GENERATION),
            kar->AI()->GetData(RhyolithApproach::DATA_RAMP_PYRELORD_COUNT))
            || RhyolithApproach::Players(kar).empty())
            PreventHitDefaultEffect(effIndex);
    }
    void Register() override
    {
        OnEffectHit.Register(&spell_fl_ramp_missile_az::Guard, EFFECT_0, SPELL_EFFECT_TRIGGER_MISSILE);
        OnEffectHitTarget.Register(&spell_fl_ramp_missile_az::Guard, EFFECT_0, SPELL_EFFECT_TRIGGER_MISSILE);
    }
    uint32 _generation = 0;
};

// 101049 / 101050 - Gate the native summon as well as the AI timer. This keeps
// an external/repeated split cast inside the same per-Kar population limit.
class spell_fl_ramp_split_az : public SpellScript
{
    bool Validate(SpellInfo const* info) override
    {
        return info->Effects[EFFECT_0].Effect == SPELL_EFFECT_SUMMON
            && info->Effects[EFFECT_0].MiscValue == RhyolithApproach::LavaEntry;
    }
    bool Load() override
    {
        Creature* lava = GetCaster()->ToCreature();
        return lava && lava->GetEntry() == RhyolithApproach::LavaEntry && lava->IsAIEnabled()
            && lava->GetScriptName() == "npc_fl_lavaspawn_az";
    }
    void Guard(SpellEffIndex effIndex)
    {
        Creature* lava = GetCaster()->ToCreature();
        ObjectGuid owner = lava->AI()->GetGUID(RhyolithApproach::DATA_RAMP_OWNER);
        Creature* kar = RhyolithApproach::OwnerKar(lava, owner);
        bool validGeneration = !kar || !kar->IsAlive()
            || kar->AI()->GetData(RhyolithApproach::DATA_RAMP_GENERATION) == lava->AI()->GetData(RhyolithApproach::DATA_RAMP_GENERATION);
        if (owner.IsEmpty() || !validGeneration || !RhyolithRamp::CanSplit(lava->IsAlive(), lava->IsEngaged(),
            !RhyolithApproach::Players(lava).empty(), RhyolithApproach::LavaPopulation(lava, owner)))
            PreventHitDefaultEffect(effIndex);
    }
    void Register() override
    {
        OnEffectHit.Register(&spell_fl_ramp_split_az::Guard, EFFECT_0, SPELL_EFFECT_SUMMON);
    }
};

// 97549 - Lava Shower : projectiles de lave sur des joueurs au hasard
class spell_fl_lava_shower_az : public AuraScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_LAVA_SHOWER_MISSILE });
    }

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        Unit* caster = GetCaster();
        if (!caster || !caster->IsAIEnabled())
            return;

        if (Unit* target = caster->GetAI()->SelectTarget(SELECT_TARGET_RANDOM, 0, 0.0f, true))
            caster->CastSpell(target, SPELL_LAVA_SHOWER_MISSILE, true);
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_fl_lava_shower_az::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
    }
};

// 99693 - Dinner Time (aura sur la victime) / 99736 - Flame Breath (aura sur le chien) : immobilisé pendant l'effet
class spell_fl_hound_stun_az : public AuraScript
{
public:
    spell_fl_hound_stun_az(AuraType auraType) : _auraType(auraType) { }

    void OnApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->SetControlled(true, UNIT_STATE_STUNNED);
    }

    void OnRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->SetControlled(false, UNIT_STATE_STUNNED);
    }

    void Register() override
    {
        OnEffectApply.Register(&spell_fl_hound_stun_az::OnApply, EFFECT_0, _auraType, AURA_EFFECT_HANDLE_REAL);
        OnEffectRemove.Register(&spell_fl_hound_stun_az::OnRemove, EFFECT_0, _auraType, AURA_EFFECT_HANDLE_REAL);
    }

private:
    AuraType _auraType;
};
} // namespace Firelands

void AddSC_firelands_trash_azimov()
{
    using namespace Firelands;
    RegisterFirelandsCreatureAI(npc_fl_pyrelord_az);
    RegisterFirelandsCreatureAI(npc_fl_smolder_az);
    RegisterFirelandsCreatureAI(npc_fl_kar_az);
    RegisterFirelandsCreatureAI(npc_fl_lavaspawn_az);
    RegisterFirelandsCreatureAI(npc_fl_unstable_pyrelord_az);
    RegisterSpellScript(spell_fl_ramp_missile_az);
    RegisterSpellScript(spell_fl_ramp_split_az);
    RegisterSpellScript(spell_fl_lava_shower_az);
    RegisterSpellScriptWithArgs(spell_fl_hound_stun_az, "spell_fl_dinner_az", SPELL_AURA_PERIODIC_DAMAGE);
    RegisterSpellScriptWithArgs(spell_fl_hound_stun_az, "spell_fl_breath_az", SPELL_AURA_PERIODIC_TRIGGER_SPELL);
}
