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

#include "firelands.h"
#include "CombatAI.h"
#include "GameTime.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include <algorithm>
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptMgr.h"
#include "SpellScript.h"
#include "SpellAuraEffects.h"

namespace Firelands::MajordomoStaghelm
{
enum Spells
{
    // Majordomo Staghelm
    SPELL_ZERO_ENERGY_ZERO_REGEN    = 72242,
    SPELL_FORM_CONTROLLER           = 98386,
    SPELL_CONCENTRATION             = 98256,
    SPELL_CLUMP_CHECK               = 98399,
    SPELL_SCORPION_FORM             = 98379,
    SPELL_CAT_FORM                  = 98374,
    SPELL_FURY                      = 97235,
    SPELL_ADRENALINE                = 97238,
    SPELL_FLAME_SCYTHE              = 98474,
    SPELL_LEAPING_FLAMES_TARGETING  = 101165,
    SPELL_LEAPING_FLAMES_SUMMON     = 101222,
    SPELL_FIERY_CYCLONE             = 98443,
    SPELL_SEARING_SEEDS             = 98450,
    SPELL_BURNING_ORBS              = 98451,
    SPELL_BURNING_ORBS_SUMMON       = 98565,

    // Spirit of the Flame
    SPELL_STUN_AND_HATE             = 101224,

    // Player
    SPELL_SEARING_SEED              = 98620,
    SPELL_UNCOMMON_CONCENTRTATION   = 98254,
    SPELL_RARE_CONCENTRTATION       = 98253,
    SPELL_EPIC_CONCENTRTATION       = 98252,
    SPELL_LEGENDARY_CONCENTRATION   = 98245
};

enum Events
{
    // Majordomo Staghelm
    EVENT_ALLOW_COMBAT = 1,
    EVENT_FORM_ABILITY,
    EVENT_BALEROC_DIED_1,
    EVENT_BALEROC_DIED_2,
    EVENT_BALEROC_DIED_3
};

enum Actions
{
    ACTION_PLAYERS_CLUSTERED        = 0,
    ACTION_PLAYERS_SPLIT            = 1,
    ACTION_BALEROC_DIED             = 2,
    ACTION_DRUID_OF_THE_FLAME_DIED  = 3
};

// Internal AI query, not an instance-save key or a new spell binding.
enum CombatData
{
    DATA_SEED_EXPLOSIONS_ENABLED = 100
};

enum Phases
{
    PHASE_INTRO     = 1,
    PHASE_COMBAT    = 2
};

enum Texts
{
    // Majordomo Staghelm
    SAY_INTRO                   = 0,
    SAY_SCORPION_FORM           = 1,
    SAY_ANNOUNCE_SCORPION_FORM  = 2,
    SAY_CAT_FORM                = 3,
    SAY_ANNOUNCE_CAT_FORM       = 4,
    SAY_SEARING_SEEDS           = 5,
    SAY_ANNOUNCE_SEARING_SEEDS  = 6,
    SAY_BURNING_ORBS            = 7,
    SAY_ANNOUNCE_BURNING_ORBS   = 8,
    SAY_SLAY                    = 9,
    SAY_DEATH                   = 10,
    SAY_BALEROC_DIED_1          = 11,
    SAY_BALEROC_DIED_2          = 12,
    SAY_BALEROC_DIED_3          = 13
};

enum Points
{
    // Majordomo Staghelm
    POINT_INTRO = 0
};

enum class Forms
{
    Druid       = 0,
    Cat         = 1,
    Scorpion    = 2
};

Position const MajordomoStaghelmMovePosition = { 523.4965f, -61.987846f, 83.94701f };

// Approach only. The existing melee AI and the DB cat/reactive auras are kept.
uint32 constexpr ApproachGroup = 448;
uint32 constexpr ApproachDruid = 53619;
uint32 constexpr ApproachCatForm = 99574;
uint32 constexpr KneelSpell = 99705;
uint32 constexpr KneelSpell25 = 100101;
uint32 constexpr KneelCycleMs = 6000; // 5 s cast + nominal 1 s pause; not a sniffed retail timer.
char const* const KneelScriptName = "spell_firelands_kneel_to_the_flame";

bool HasSupportedKneelLayout(SpellInfo const* spell)
{
    // Read the installed DBC, do not manufacture radius, damage or difficulty data.
    // Refuse to auto-cast if a changed layout could bypass the posture filter.
    return spell && (spell->Id == KneelSpell || spell->Id == KneelSpell25)
        && spell->CalcCastTime() == 5000 && spell->Speed == 0.0f
        && spell->HasAttribute(SPELL_ATTR1_NO_THREAT)
        && spell->Effects[EFFECT_0].IsEffect(SPELL_EFFECT_SCHOOL_DAMAGE)
        && spell->Effects[EFFECT_0].TargetA.GetTarget() == TARGET_DEST_CASTER
        && spell->Effects[EFFECT_0].TargetB.GetTarget() == TARGET_UNIT_SRC_AREA_ENEMY
        && spell->Effects[EFFECT_0].CalcRadius(nullptr, SpellTargetIndex::TargetB) > 0.0f
        && !spell->Effects[EFFECT_1].IsEffect() && !spell->Effects[EFFECT_2].IsEffect();
}

bool HasEnabledKneelBinding(uint32 spellId)
{
    uint32 const scriptId = sObjectMgr->GetScriptId(KneelScriptName);
    if (!scriptId)
        return false;
    auto const bounds = sObjectMgr->GetSpellScriptsBounds(spellId);
    return std::any_of(bounds.first, bounds.second, [scriptId](auto const& row)
    {
        return row.second.first == scriptId && row.second.second;
    });
}

bool IsProtectedFromKneel(Player const* player)
{
    // CMSG_STANDSTATECHANGE carries /sit and /kneel. A text emote alone is not
    // a posture. In particular the core's IsSitState() does NOT include kneel.
    return (player->IsSitState() || player->GetStandState() == UNIT_STAND_STATE_KNEEL)
        && !player->HasUnitMovementFlag(MOVEMENTFLAG_MASK_MOVING);
}

struct npc_firelands_penitent_druid : public AggressorAI
{
    explicit npc_firelands_penitent_druid(Creature* creature) : AggressorAI(creature) { }

    void Reset() override
    {
        _lastCycle = GameTime::GetGameTimeMS() / KneelCycleMs;
        _checked = false;
        _ready = false;
    }

    void JustEngagedWith(Unit* who) override
    {
        // Never finish an approach cast over the start of the melee encounter.
        // Leave other spells, DB auras, aggro and the normal evade path alone.
        me->InterruptNonMeleeSpells(false, KneelSpell);
        me->InterruptNonMeleeSpells(false, KneelSpell25);
        AggressorAI::JustEngagedWith(who);
    }

    void UpdateAI(uint32 diff) override
    {
        AggressorAI::UpdateAI(diff);
        uint32 const cycle = GameTime::GetGameTimeMS() / KneelCycleMs;
        // Azimov : pas d'incantation tant que Baleroc n'est pas vaincu (pont fermé, personne
        // ne peut approcher ; évite qu'un rayon de 150 m touche la salle de Baleroc).
        InstanceScript const* instance = me->GetInstanceScript();
        if (!me->IsAlive() || me->IsEngaged() || me->HasUnitState(UNIT_STATE_EVADE)
            || me->GetEntry() != ApproachDruid || me->HasAura(ApproachCatForm)
            || !instance || instance->GetBossState(DATA_BALEROC) != DONE)
        {
            _lastCycle = cycle;
            return;
        }

        if (!_checked || cycle != _lastCycle)
        {
            bool const wasReady = _ready;
            uint32 const resolved = sSpellMgr->GetSpellIdForDifficulty(KneelSpell, me);
            _ready = HasSupportedKneelLayout(sSpellMgr->GetSpellInfo(resolved))
                && HasEnabledKneelBinding(resolved);
            if (!_ready && (!_checked || wasReady))
                TC_LOG_ERROR("scripts", "[CHAMBELLAN APPROCHE RC1] Druid %u spawn %u: unsupported/missing Kneel DBC or enabled spell binding (%u); approach auto-casts disabled, melee preserved.",
                    me->GetEntry(), me->GetSpawnId(), resolved);
            _checked = true;
        }

        // Both humanoids in 25-player mode use the same clock. No backlog of
        // casts after a lag spike, an interruption, a grid load or an evade.
        if (cycle == _lastCycle)
            return;
        _lastCycle = cycle;
        if (_ready && !me->HasUnitState(UNIT_STATE_CASTING))
            me->CastSpell(nullptr, KneelSpell, false);
    }

private:
    uint32 _lastCycle = 0;
    bool _checked = false;
    bool _ready = false;
};

class spell_firelands_kneel_to_the_flame : public SpellScript
{
    bool Validate(SpellInfo const* spell) override
    {
        return HasSupportedKneelLayout(spell);
    }

    bool Load() override
    {
        Creature* caster = GetCaster()->ToCreature();
        return caster && caster->GetMapId() == 720 && caster->GetEntry() == ApproachDruid
            && !caster->HasAura(ApproachCatForm);
    }

    void FilterTargets(std::list<WorldObject*>& targets)
    {
        // Target selection runs at cast completion, BEFORE hostile hit code
        // can stand the victim up. Speed=0 is validated, so no missile delay.
        // Pets cannot kneel: this approach mechanic targets living players only.
        targets.remove_if([](WorldObject* target)
        {
            Player const* player = target->ToPlayer();
            return !player || !player->IsAlive() || player->IsGameMaster() || IsProtectedFromKneel(player);
        });
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_firelands_kneel_to_the_flame::FilterTargets,
            EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
    }
};

bool AreApproachDruidsDefeated(Creature const* boss)
{
    Map const* map = boss->GetMap();
    SpawnGroupTemplateData const* group = map->GetSpawnGroupData(ApproachGroup);
    if (!group || group->mapId != 720)
        return false;
    // Disabling a group need not despawn its existing creatures. Their actual
    // corpses still prove deaths; missing members of an inactive group do not.
    // Never force this manually managed group active.
    bool const groupActive = map->IsSpawnGroupActive(ApproachGroup);

    uint32 count = 0;
    uint32 const modeMask = 1u << map->GetSpawnMode();
    for (auto const& member : sObjectMgr->GetSpawnMetadataForGroup(ApproachGroup))
    {
        SpawnMetadata const* metadata = member.second;
        if (metadata->type != SPAWN_TYPE_CREATURE)
            return false;
        CreatureData const* data = sObjectMgr->GetCreatureData(metadata->spawnId);
        if (!data || data->id != ApproachDruid || data->mapId != 720)
            return false;
        if (!(data->spawnMask & modeMask))
            continue;
        ++count;

        // The store is a multimap: ANY live copy prevents unlock, even if a
        // second (dead) object shares its spawn ID. Unloaded is not dead.
        bool corpseObserved = false;
        auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(data->spawnId);
        for (auto it = bounds.first; it != bounds.second; ++it)
        {
            if (it->second->IsAlive())
                return false;
            corpseObserved = true;
        }
        if (!corpseObserved && (!groupActive || map->GetCreatureRespawnTime(data->spawnId) <= GameTime::GetGameTime()))
            return false;
    }
    return count == (map->Is25ManRaid() ? 6u : 3u);
}

struct boss_majordomo_staghelm : public BossAI
{
    boss_majordomo_staghelm(Creature* creature) : BossAI(creature, DATA_MAJORDOMO_STAGHELM),
        _firstTransformation(true), _splitPlayersTicks(0), _clusteredPlayersTicks(0), _currentForm(Forms::Druid), _appliedSeeds(0), _formSwitchCount(0)
    {
        // Grid unloading causes Majordomo to despawn when being out of cell range for too long
        // Since his respawn position differs from his initial position and we don't have a way to manipulate spawn points anymore, there is no other way (yet).
        me->setActive(true);
    }

    void InitializeAI() override
    {
        if (instance->GetBossState(DATA_MAJORDOMO_STAGHELM) == FAIL)
        {
            _trashIntroStarted = true;
            _introArrived = true;
            me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
        }
        me->SetPowerType(POWER_ENERGY);
        DoCastSelf(SPELL_ZERO_ENERGY_ZERO_REGEN);
    }

    void Reset() override
    {
        // Close the damage gate before the native reset can remove anything.
        // Keep the native reset semantics; do not invoke/reset the raid here.
        _seedExplosionsEnabled = false;
        _firstTransformation = true;
        _splitPlayersTicks = 0;
        _clusteredPlayersTicks = 0;
        _currentForm = Forms::Druid;
        _appliedSeeds = 0;
        _formSwitchCount = 0;
        BossAI::Reset();
    }

    void JustEngagedWith(Unit* who) override
    {
        BossAI::JustEngagedWith(who);
        _seedExplosionsEnabled = instance->GetBossState(DATA_MAJORDOMO_STAGHELM) == IN_PROGRESS;
        if (!_seedExplosionsEnabled)
            return; // Preserve a sequence-break evade refused by the native AI.

        DoCastSelf(SPELL_ZERO_ENERGY_ZERO_REGEN);
        DoCastSelf(SPELL_FORM_CONTROLLER);
        if (IsHeroic())
            DoCastSelf(SPELL_CONCENTRATION);

        instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me);
        events.SetPhase(PHASE_COMBAT);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        _seedExplosionsEnabled = false;
        BossAI::EnterEvadeMode(why);
        summons.DespawnAll();
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        instance->SetBossState(DATA_MAJORDOMO_STAGHELM, FAIL);
        instance->DoRemoveAurasDueToSpellOnPlayers(SPELL_SEARING_SEEDS);
        me->RemoveAllDynObjects();
        me->DespawnOrUnsummon();
    }

    void JustDied(Unit* killer) override
    {
        _seedExplosionsEnabled = false;
        BossAI::JustDied(killer);
        me->RemoveAllDynObjects();
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        instance->DoRemoveAurasDueToSpellOnPlayers(SPELL_SEARING_SEEDS);
        Talk(SAY_DEATH);
    }

    uint32 GetData(uint32 type) const override
    {
        return type == DATA_SEED_EXPLOSIONS_ENABLED && _seedExplosionsEnabled ? 1u : 0u;
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->IsPlayer())
            Talk(SAY_SLAY, victim);
    }

    void MovementInform(uint32 motionType, uint32 pointId) override
    {
        if (motionType != POINT_MOTION_TYPE)
            return;

        if (pointId == POINT_INTRO && _trashIntroStarted && !_introArrived)
        {
            _introArrived = true;
            events.RescheduleEvent(EVENT_ALLOW_COMBAT, 1s);
        }
    }

    void JustSummoned(Creature* summon) override
    {
        summons.Summon(summon);

        switch (summon->GetEntry())
        {
            case NPC_SPIRIT_OF_THE_FLAME:
                summon->CastSpell(summon, SPELL_STUN_AND_HATE);
                summon->SetCorpseDelay(0);
                summon->m_Events.AddEventAtOffset([summon]()
                {
                    if (summon->IsAIEnabled())
                        summon->AI()->DoZoneInCombat();
                }, 1s);
                break;
            case NPC_BURNING_ORB:
                summon->SetCorpseDelay(0);
                break;
            default:
                break;
        }
    }

    void DoAction(int32 action) override
    {
        switch (action)
        {
            case ACTION_PLAYERS_CLUSTERED:
                ++_clusteredPlayersTicks;
                _splitPlayersTicks = 0;
                break;
            case ACTION_PLAYERS_SPLIT:
                ++_splitPlayersTicks;
                _clusteredPlayersTicks = 0;
                break;
            case ACTION_BALEROC_DIED:
                me->setActive(true);
                events.SetPhase(PHASE_INTRO);
                events.ScheduleEvent(EVENT_BALEROC_DIED_1, 10s);
                break;
            case ACTION_DRUID_OF_THE_FLAME_DIED:
                // OnUnitDeath can run before the core has stored the respawn
                // time. Inspect actual group members on the next AI update.
                _trashCheckTimer = 1;
                break;
            default:
                break;
        }

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        if (action != ACTION_PLAYERS_CLUSTERED && action != ACTION_PLAYERS_SPLIT)
            return;

        if ((_clusteredPlayersTicks >= 3 && _currentForm != Forms::Scorpion)
            || (_splitPlayersTicks >= 3 && _currentForm != Forms::Cat))
        {
            if (_formSwitchCount >= 2)
            {
                me->RemoveAurasDueToSpell(SPELL_SCORPION_FORM);
                me->RemoveAurasDueToSpell(SPELL_CAT_FORM);
                me->RemoveAurasDueToSpell(SPELL_ADRENALINE);
                DoCastAOE(SPELL_FIERY_CYCLONE);

                if (_currentForm == Forms::Cat)
                {
                    _appliedSeeds = 0;
                    DoCastAOE(SPELL_SEARING_SEEDS);
                    Talk(SAY_SEARING_SEEDS);
                    Talk(SAY_ANNOUNCE_SEARING_SEEDS);
                }
                else
                {
                    DoCastAOE(SPELL_BURNING_ORBS);
                    Talk(SAY_BURNING_ORBS);
                    Talk(SAY_ANNOUNCE_BURNING_ORBS);
                }

                _currentForm = Forms::Druid;
                _formSwitchCount = 0;
                return;
            }

            // The animal form entered after the human cast completes belongs
            // to that intermission. Counting it again advances specials to
            // forms3,5,7... instead of forms3,6,9... . The opening form still counts.
            bool const resumingAfterIntermission = !_firstTransformation && _currentForm == Forms::Druid;
            bool useScorpionForm = _clusteredPlayersTicks > _splitPlayersTicks;
            Talk(useScorpionForm ? SAY_SCORPION_FORM : SAY_CAT_FORM);
            Talk(useScorpionForm ? SAY_ANNOUNCE_SCORPION_FORM : SAY_ANNOUNCE_CAT_FORM);
            DoCastSelf(useScorpionForm ? SPELL_SCORPION_FORM : SPELL_CAT_FORM);

            if (!_firstTransformation)
                DoCastSelf(SPELL_FURY);
            else
                _firstTransformation = false;

            me->RemoveAurasDueToSpell(SPELL_ADRENALINE);
            events.RescheduleEvent(EVENT_FORM_ABILITY, 400ms, 0, PHASE_COMBAT);
            _currentForm = useScorpionForm ? Forms::Scorpion : Forms::Cat;
            if (!resumingAfterIntermission)
                ++_formSwitchCount;
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (!_trashIntroStarted && !me->IsEngaged())
        {
            if (_trashCheckTimer <= diff)
            {
                _trashCheckTimer = 1000;
                TryStartTrashIntro();
            }
            else
                _trashCheckTimer -= diff;
        }

        if (!UpdateVictim() && !events.IsInPhase(PHASE_INTRO))
            return;

        events.Update(diff);

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_ALLOW_COMBAT:
                    DoCastSelf(SPELL_ZERO_ENERGY_ZERO_REGEN);
                    me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
                    break;
                case EVENT_FORM_ABILITY:
                    if (me->GetPower(POWER_ENERGY) == me->GetMaxPower(POWER_ENERGY))
                    {
                        if (_currentForm == Forms::Scorpion)
                            DoCastVictim(SPELL_FLAME_SCYTHE);
                        else if (_currentForm == Forms::Cat)
                            DoCastAOE(SPELL_LEAPING_FLAMES_TARGETING, CastSpellExtraArgs().AddSpellMod(SPELLVALUE_MAX_TARGETS, 1));
                    }
                    events.Repeat(400ms);
                    break;
                case EVENT_BALEROC_DIED_1:
                    Talk(SAY_BALEROC_DIED_1);
                    events.ScheduleEvent(EVENT_BALEROC_DIED_2, 11s);
                    break;
                case EVENT_BALEROC_DIED_2:
                    Talk(SAY_BALEROC_DIED_2);
                    events.ScheduleEvent(EVENT_BALEROC_DIED_3, 11s);
                    break;
                case EVENT_BALEROC_DIED_3:
                    Talk(SAY_BALEROC_DIED_3);
                    // Keep this TempSummon active, as its constructor intends.
                    // Unloading it here could lose both the boss and the trash
                    // handoff; no DB spawn exists to recreate it on grid load.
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
    void TryStartTrashIntro()
    {
        if (_trashIntroStarted || instance->GetBossState(DATA_BALEROC) != DONE
            || instance->GetBossState(DATA_MAJORDOMO_STAGHELM) == DONE
            || !AreApproachDruidsDefeated(me))
            return;

        // Also recovers a recreated boss from persisted future respawn times,
        // without writing a new instance-save format or counting an unloaded
        // / conditionally inactive druid as a kill. No achievement requirement.
        _trashIntroStarted = true;
        me->setActive(true);
        events.SetPhase(PHASE_INTRO);
        Talk(SAY_INTRO);
        me->GetMotionMaster()->MovePoint(POINT_INTRO, MajordomoStaghelmMovePosition, true, 5.f);
    }

    bool _firstTransformation;
    uint32 _splitPlayersTicks;
    uint32 _clusteredPlayersTicks;
    Forms _currentForm;
    uint8 _appliedSeeds;
    uint8 _formSwitchCount;
    bool _seedExplosionsEnabled = false;
    bool _trashIntroStarted = false;
    bool _introArrived = false;
    uint32 _trashCheckTimer = 1000;
};

class spell_majordomo_staghelm_form_controller : public AuraScript
{
    bool Validate(SpellInfo const* /*spell*/) override
    {
        return ValidateSpellInfo({ SPELL_CLUMP_CHECK });
    }

    void HandlePeriodicDummy(AuraEffect const* /*aurEff*/)
    {
        GetTarget()->CastSpell(nullptr, SPELL_CLUMP_CHECK, true);
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_majordomo_staghelm_form_controller::HandlePeriodicDummy, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
    }
};

class spell_majordomo_staghelm_clump_check : public SpellScript
{
    bool Load() override
    {
        _targetThreshold = GetCaster()->GetMap()->Is25ManRaid() ? 18 : 7;
        _radius = GetSpellInfo()->Effects[EFFECT_0].CalcRadius();
        return GetCaster()->IsCreature();
    }

    void CountClumpedTargets(std::list<WorldObject*>& targets)
    {
        bool hasClumpedPlayers = false;
        for (WorldObject const* target : targets)
        {
            std::vector<Player*> nearbyTargetsList;
            target->GetPlayerListInGrid(nearbyTargetsList, _radius);
            if (nearbyTargetsList.size() >= _targetThreshold)
            {
                hasClumpedPlayers = true;
                break;
            }
        }

        Creature* caster = GetCaster()->ToCreature();
        if (caster->IsAIEnabled())
            caster->AI()->DoAction(hasClumpedPlayers ? ACTION_PLAYERS_CLUSTERED : ACTION_PLAYERS_SPLIT);
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_majordomo_staghelm_clump_check::CountClumpedTargets, EFFECT_0, TARGET_UNIT_AREA_ENEMY);
    }
private:
    uint8 _targetThreshold = 0;
    float _radius = 0.f;
};

class spell_majordomo_staghelm_leaping_flames_targeting : public SpellScript
{
    bool Validate(SpellInfo const* /*spell*/) override
    {
        return ValidateSpellInfo({ SPELL_LEAPING_FLAMES_SUMMON });
    }

    void FilterTargets(std::list<WorldObject*>& targets)
    {
        if (targets.empty())
            return;

        std::list<WorldObject*> targetsCopy = targets;
        targets.remove_if([&](WorldObject const* target)
        {
            if (target == GetCaster()->GetVictim())
                return true;

            Player const* player = target->ToPlayer();
            if (!player)
                return true;

            // Leaping Flames will prioritize ranged classes and specs
            switch (player->getClass())
            {
                case CLASS_HUNTER:
                case CLASS_MAGE:
                case CLASS_WARLOCK:
                case CLASS_PRIEST:
                    return false;
                case CLASS_SHAMAN:
                    return player->GetPrimaryTalentTree(player->GetActiveSpec()) == TALENT_TREE_SHAMAN_ENHANCEMENT;
                case CLASS_PALADIN:
                    return player->GetPrimaryTalentTree(player->GetActiveSpec()) != TALENT_TREE_PALADIN_HOLY;
                case CLASS_DRUID:
                    return player->GetPrimaryTalentTree(player->GetActiveSpec()) == TALENT_TREE_DRUID_FERAL_COMBAT;
                default:
                    return true;
            }

            return false;
        });

        // We have no available targets. Fall back to any random target
        if (targets.empty())
            targets = targetsCopy;
    }

    void HandleDummyEffect(SpellEffIndex /*effIndex*/)
    {
        if (Unit* caster = GetCaster())
        {
            caster->CastSpell(nullptr, SPELL_LEAPING_FLAMES_SUMMON);
            caster->CastSpell(GetHitUnit(), GetEffectValue());
        }
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_majordomo_staghelm_leaping_flames_targeting::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        OnEffectHitTarget.Register(&spell_majordomo_staghelm_leaping_flames_targeting::HandleDummyEffect, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

class spell_majordomo_staghelm_leaping_flames : public SpellScript
{
    void HandleJumpEffect(SpellEffIndex effIndex)
    {
        if (Unit* caster = GetCaster())
            if (caster->IsAlive())
                caster->CastSpell(caster->GetPosition(), GetSpellInfo()->Effects[effIndex].TriggerSpell, true);
    }

    void Register() override
    {
        OnEffectHit.Register(&spell_majordomo_staghelm_leaping_flames::HandleJumpEffect, EFFECT_0, SPELL_EFFECT_JUMP_DEST);
    }
};

class spell_majordomo_staghelm_searing_seeds : public SpellScript
{
    void CalculateDuration(std::list<WorldObject*>& targets)
    {
        uint32 baseValue = 10 * IN_MILLISECONDS;
        uint32 offsetValue = (GetCaster()->GetMap()->Is25ManRaid() ? 2 : 5) * IN_MILLISECONDS;
        uint8 targetCount = 0;

        for (WorldObject* target : targets)
        {
            ++targetCount;
            _durationForTarget[target->GetGUID()] = baseValue + offsetValue * targetCount;
        }
    }

    void HandleAuraDuration(SpellEffIndex /*effIndex*/)
    {
        if (Aura* aura = GetHitAura())
        {
            aura->SetMaxDuration(_durationForTarget[GetHitUnit()->GetGUID()]);
            aura->SetDuration(_durationForTarget[GetHitUnit()->GetGUID()]);
        }
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_majordomo_staghelm_searing_seeds::CalculateDuration, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        OnEffectHitTarget.Register(&spell_majordomo_staghelm_searing_seeds::HandleAuraDuration, EFFECT_0, SPELL_EFFECT_APPLY_AURA);
    }

private:
    std::unordered_map<ObjectGuid, uint32> _durationForTarget;
};

class spell_majordomo_staghelm_searing_seeds_AuraScript : public AuraScript
{
    bool Validate(SpellInfo const* /*spell*/) override
    {
        return ValidateSpellInfo({ SPELL_SEARING_SEED });
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (_exploded)
            return;

        Unit* target = GetTarget();
        Unit* caster = GetCaster();
        Creature* boss = caster ? caster->ToCreature() : nullptr;
        if (!target->IsPlayer() || !target->IsInWorld() || target->IsDuringRemoveFromWorld()
            || !boss || boss->GetEntry() != BOSS_MAJORDOMO_STAGHELM || boss->GetMapId() != 720
            || !boss->IsInWorld() || boss->IsDuringRemoveFromWorld() || !boss->IsAlive()
            || boss->GetMap() != target->GetMap() || boss->HasUnitState(UNIT_STATE_EVADE)
            || !boss->IsAIEnabled() || !boss->AI()->GetData(DATA_SEED_EXPLOSIONS_ENABLED))
            return;

        InstanceScript* instance = boss->GetInstanceScript();
        if (!instance || instance->GetBossState(DATA_MAJORDOMO_STAGHELM) != IN_PROGRESS)
            return;

        auto const removeMode = GetTargetApplication()->GetRemoveMode();
        bool const detonate = removeMode.HasFlag(AuraRemoveFlags::Expired)
            || removeMode.HasFlag(AuraRemoveFlags::ByDeath)
            || removeMode.HasFlag(AuraRemoveFlags::ByEnemySpell)
            || removeMode.HasFlag(AuraRemoveFlags::ByCancel)
            || (removeMode.HasFlag(AuraRemoveFlags::ByDefault)
                && target->IsImmunedToSpell(GetSpellInfo(), boss, true));
        // Default removal is also used for cleanup/replacement. Accept it only
        // with a matching purge-capable immunity, installed before the native
        // immunity handler removes the aura. Never explode on arbitrary cleanup.
        if (!detonate)
            return;

        _exploded = true;
        // Deliberately use triggered=true WITHOUT an AuraEffect argument.
        // This core allows a dead caster only for a triggered spell without
        // m_triggeredByAuraSpell. Keep the seeded player's location/faction and
        // native damage/difficulty data; do not resurrect or move the player.
        target->CastSpell(nullptr, SPELL_SEARING_SEED, true);
    }

    void Register() override
    {
        AfterEffectRemove.Register(&spell_majordomo_staghelm_searing_seeds_AuraScript::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }

private:
    bool _exploded = false;
};

class spell_majordomo_staghelm_concentration : public AuraScript
{
    bool Validate(SpellInfo const* /*spell*/) override
    {
        return ValidateSpellInfo(
            {
                SPELL_UNCOMMON_CONCENTRTATION,
                SPELL_RARE_CONCENTRTATION,
                SPELL_EPIC_CONCENTRTATION,
                SPELL_LEGENDARY_CONCENTRATION
            });
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        RemoveConcentration(GetTarget());
    }

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        Unit* target = GetTarget();
        uint8 power = GetTarget()->GetPower(POWER_ALTERNATE_POWER);

        if (_oldPower != power)
        {
            uint32 oldConcentration = _currentConcentrationSpellId;
            if (power == 100)
                _currentConcentrationSpellId = SPELL_LEGENDARY_CONCENTRATION;
            else if (power >= 75)
                _currentConcentrationSpellId = SPELL_EPIC_CONCENTRTATION;
            else if (power >= 50)
                _currentConcentrationSpellId = SPELL_RARE_CONCENTRTATION;
            else if (power >= 25)
                _currentConcentrationSpellId = SPELL_UNCOMMON_CONCENTRTATION;

            if (oldConcentration != _currentConcentrationSpellId)
            {
                target->RemoveAurasDueToSpell(oldConcentration);
                target->CastSpell(target, _currentConcentrationSpellId, true);
            }

            _oldPower = power;
        }
    }

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        RemoveConcentration(GetTarget());
        GetTarget()->SetPower(POWER_ALTERNATE_POWER, 0);
    }

    void Register() override
    {
        AfterEffectRemove.Register(&spell_majordomo_staghelm_concentration::HandleRemove, EFFECT_0, SPELL_AURA_ENABLE_ALT_POWER, AURA_EFFECT_HANDLE_REAL);
        OnEffectPeriodic.Register(&spell_majordomo_staghelm_concentration::HandlePeriodic, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY);
        OnEffectProc.Register(&spell_majordomo_staghelm_concentration::HandleProc, EFFECT_0, SPELL_AURA_ENABLE_ALT_POWER);
    }
private:
    void RemoveConcentration(Unit* target)
    {
        target->RemoveAurasDueToSpell(SPELL_UNCOMMON_CONCENTRTATION);
        target->RemoveAurasDueToSpell(SPELL_RARE_CONCENTRTATION);
        target->RemoveAurasDueToSpell(SPELL_EPIC_CONCENTRTATION);
        target->RemoveAurasDueToSpell(SPELL_LEGENDARY_CONCENTRATION);
        _currentConcentrationSpellId = 0;
        _oldPower = 0;
    }

    uint8 _oldPower = 0;
    uint32 _currentConcentrationSpellId = 0;
};

class spell_majordomo_staghelm_burning_orbs : public SpellScript
{
    bool Validate(SpellInfo const* /*spell*/) override
    {
        return ValidateSpellInfo({ SPELL_BURNING_ORBS_SUMMON });
    }

    void HandleDummyEffect(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        uint8 const orbCount = caster->GetMap()->Is25ManRaid() ? 5 : 2;
        for (uint8 i = 0; i < orbCount; ++i)
            caster->CastSpell(nullptr, SPELL_BURNING_ORBS_SUMMON);
    }

    void Register() override
    {
        OnEffectHitTarget.Register(&spell_majordomo_staghelm_burning_orbs::HandleDummyEffect, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};
}

void AddSC_boss_majordomo_staghelm()
{
    using namespace Firelands;
    using namespace Firelands::MajordomoStaghelm;
    RegisterFirelandsCreatureAI(boss_majordomo_staghelm);
    RegisterFirelandsCreatureAI(npc_firelands_penitent_druid);
    RegisterSpellScript(spell_firelands_kneel_to_the_flame);
    RegisterSpellScript(spell_majordomo_staghelm_form_controller);
    RegisterSpellScript(spell_majordomo_staghelm_clump_check);
    RegisterSpellScript(spell_majordomo_staghelm_leaping_flames_targeting);
    RegisterSpellScript(spell_majordomo_staghelm_leaping_flames);
    RegisterSpellAndAuraScriptPair(spell_majordomo_staghelm_searing_seeds, spell_majordomo_staghelm_searing_seeds_AuraScript);
    RegisterSpellScript(spell_majordomo_staghelm_concentration);
    RegisterSpellScript(spell_majordomo_staghelm_burning_orbs);
}
