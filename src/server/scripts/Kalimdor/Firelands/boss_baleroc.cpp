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
#include "firelands.h"
#include "baleroc_mechanics.h"
#include "Chat.h"
#include "Containers.h"
#include "CreatureTextMgr.h"
#include "GridNotifiers.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include <array>
#include <list>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace Firelands::Baleroc
{
namespace M = Mechanics;

enum Spells : uint32
{
    SPELL_INFERNO_BLADE = 99350, SPELL_INFERNO_STRIKE = 99351,
    SPELL_DECIMATION_BLADE = 99352, SPELL_DECIMATION_BLADE_2 = 99405,
    SPELL_DECIMATING_STRIKE = 99353, SPELL_BLAZE_OF_GLORY = 99252,
    SPELL_INCENDIARY_SOUL = 99369, SPELL_SHARDS_OF_TORMENT = 99259,
    SPELL_SHARD_SUMMON = 99260, SPELL_SHARD_VISUAL = 99258,
    SPELL_SHARD_ACTIVE = 99254, SPELL_SHARD_SEARCH = 99253,
    SPELL_TORMENT_CHANNEL = 99255, SPELL_TORMENT = 99256,
    SPELL_WAVE_OF_TORMENT = 99261, SPELL_TORMENTED = 99257,
    SPELL_TORMENTED_25N = 99402, SPELL_TORMENTED_10H = 99403,
    SPELL_TORMENTED_25H = 99404, SPELL_TORMENTED_SPREAD = 99489,
    SPELL_COUNTDOWN = 99515, SPELL_COUNTDOWN_AURA = 99516,
    SPELL_COUNTDOWN_CHECK = 99517, SPELL_COUNTDOWN_EXPLOSION = 99518,
    SPELL_COUNTDOWN_LINK = 99519, SPELL_VITAL_SPARK = 99262,
    SPELL_VITAL_FLAME = 99263, SPELL_SMOULDERING = 101093,
    SPELL_BERSERK = 26662
};
enum Events : uint32
{
    EVENT_BLADE = 1, EVENT_BLAZE, EVENT_SHARDS, EVENT_COUNTDOWN, EVENT_BERSERK,
    EVENT_SHARD_ACTIVATE
};
enum Texts : uint8
{
    SAY_AGGRO = 240, SAY_SHARDS = 241, SAY_INFERNO = 242, SAY_DECIMATION = 243,
    SAY_KILL = 244, SAY_ENRAGE = 245, EMOTE_ENRAGE = 246, SAY_DEATH = 247,
    EMOTE_INFERNO = 248, EMOTE_DECIMATION = 249
};
enum Data : uint32
{
    GUID_TORMENTED = 1, DATA_RUNNING = 100, DATA_SCRIPT_REVISION = 101,
    DATA_SHARE_THE_PAIN = 5830, SCRIPT_REVISION = 0xBA1E0001,
    SHARD_ENTRY = 53495, EQUIP_DECIMATION = 71082, EQUIP_INFERNO = 71138
};

uint32 DifficultySpell(WorldObject const* source, uint32 id)
{
    return sSpellMgr->GetSpellIdForDifficulty(id, source ? source->GetMap()->GetDifficulty() : REGULAR_DIFFICULTY);
}
Creature* FindBoss(WorldObject const* source)
{
    InstanceScript* instance = source ? source->GetInstanceScript() : nullptr;
    Creature* boss = instance ? instance->GetCreature(DATA_BALEROC) : nullptr;
    return boss && boss->IsAIEnabled() && boss->AI()->GetData(DATA_SCRIPT_REVISION) == SCRIPT_REVISION ? boss : nullptr;
}
bool EncounterActive(WorldObject const* source)
{
    Creature* boss = FindBoss(source);
    return boss && boss->IsAlive() && boss->AI()->GetData(DATA_RUNNING) &&
        boss->GetInstanceScript()->GetBossState(DATA_BALEROC) == IN_PROGRESS;
}
bool Eligible(WorldObject const* source, WorldObject* object)
{
    Player* player = object ? object->ToPlayer() : nullptr;
    return source && source->IsInWorld() && player && player->IsInWorld() && player->IsAlive() && !player->IsGameMaster() &&
        player->GetMap() == source->GetMap() && source->IsInPhase(player);
}
bool HasTormented(Unit const* player)
{
    return player && (player->HasAura(SPELL_TORMENTED) || player->HasAura(SPELL_TORMENTED_25N) ||
        player->HasAura(SPELL_TORMENTED_10H) || player->HasAura(SPELL_TORMENTED_25H));
}
uint32 TormentedSpell(WorldObject const* source)
{
    // Select the family explicitly, then let SpellMgr resolve its loaded variant.
    // Do not apply the 10-player duration manually in a 25-player raid.
    return DifficultySpell(source, source->GetMap()->IsHeroic() ? SPELL_TORMENTED_10H : SPELL_TORMENTED);
}
void CleanupPlayer(Player* player)
{
    if (!player)
        return;
    // ByCancel is deliberately not Expired: neither Flame restoration nor
    // Countdown explosions are allowed while cleaning a player on logout/map exit.
    constexpr uint32 auras[] = { SPELL_COUNTDOWN_AURA, SPELL_COUNTDOWN_LINK,
        SPELL_TORMENT_CHANNEL, SPELL_TORMENT, 100230, 100231, 100232,
        SPELL_TORMENTED, SPELL_TORMENTED_25N, SPELL_TORMENTED_10H, SPELL_TORMENTED_25H,
        SPELL_VITAL_FLAME, SPELL_VITAL_SPARK, SPELL_BLAZE_OF_GLORY };
    for (uint32 id : auras)
        player->RemoveAurasDueToSpell(id, ObjectGuid::Empty, 0, AuraRemoveFlags::ByCancel);
}
uint32 VisibleShardModel(CreatureTemplate const* ct)
{
    if (!ct)
        return 0;
    // Preserve the historical preferred model when valid; do not silently
    // substitute the core's fallback bear if a technical template has one model.
    if (CreatureModel const* model = ct->GetModelByIdx(1))
        if (CreatureModelInfo const* info = sObjectMgr->GetCreatureModelInfo(model->CreatureDisplayID))
            if (!info->is_trigger)
                return model->CreatureDisplayID;
    for (CreatureModel const& model : ct->Models)
        if (CreatureModelInfo const* info = sObjectMgr->GetCreatureModelInfo(model.CreatureDisplayID))
            if (!info->is_trigger)
                return model.CreatureDisplayID;
    return 0;
}

struct Binding { uint32 id; char const* name; };
Binding const RequiredBindings[] = {
    { SPELL_SHARD_SEARCH, "spell_baleroc_torment" },
    { SPELL_TORMENT, "spell_baleroc_tormented" },
    { SPELL_SHARDS_OF_TORMENT, "spell_shards_of_torment" },
    { SPELL_DECIMATING_STRIKE, "spell_decimating_strike" },
    { SPELL_VITAL_SPARK, "spell_baleroc_vital_spark" },
    { SPELL_VITAL_FLAME, "spell_baleroc_vital_flame" },
    { SPELL_TORMENTED, "spell_baleroc_tormented_debuff" },
    { SPELL_TORMENTED_10H, "spell_baleroc_tormented_debuff" },
    { SPELL_TORMENTED_SPREAD, "spell_baleroc_tormented_heroic" },
    { SPELL_COUNTDOWN, "spell_countdown_p1" },
    { SPELL_COUNTDOWN_AURA, "spell_countdown_p2" },
    { SPELL_COUNTDOWN_CHECK, "spell_countdown_p3" }
};
bool BindingReady(WorldObject const* source, Binding const& binding)
{
    uint32 scriptId = sObjectMgr->GetScriptId(binding.name);
    auto range = sObjectMgr->GetSpellScriptsBounds(DifficultySpell(source, binding.id));
    for (auto itr = range.first; itr != range.second; ++itr)
        if (scriptId && itr->second.first == scriptId && itr->second.second)
            return true;
    return false;
}
bool HealingProcReady(uint32 id, bool taken)
{
    SpellProcEntry const* proc = sSpellMgr->GetSpellProcEntry(id);
    return proc && proc->ProcFlags == (taken ? (PROC_FLAG_TAKE_HELPFUL_ABILITY | PROC_FLAG_TAKE_HELPFUL_SPELL)
        : (PROC_FLAG_DEAL_HELPFUL_ABILITY | PROC_FLAG_DEAL_HELPFUL_SPELL)) &&
        proc->SpellTypeMask == PROC_SPELL_TYPE_HEAL && proc->SpellPhaseMask == (taken ? PROC_SPELL_PHASE_NONE : PROC_SPELL_PHASE_HIT) &&
        proc->HitMask == (PROC_HIT_NORMAL | PROC_HIT_CRITICAL) &&
        proc->AttributesMask == (PROC_ATTR_TRIGGERED_CAN_PROC | PROC_ATTR_CANT_PROC_FROM_ITEM_CAST) &&
        proc->SchoolMask == 0 && proc->SpellFamilyName == 0 && !proc->SpellFamilyMask &&
        proc->DisableEffectsMask == 0 && proc->ProcsPerMinute == 0.0f && proc->Chance == 100.0f &&
        proc->Cooldown == Milliseconds(0) && proc->Charges == 0;
}

struct boss_balerocAI final : public BossAI
{
    explicit boss_balerocAI(Creature* creature) : BossAI(creature, DATA_BALEROC) { }

    bool running = false, firstBlade = true, participated = false, painFailed = false;
    uint8 equippedBlade = 0;
    uint32 noPlayers = 0, killSpeechCooldown = 0;
    std::array<ObjectGuid, 2> countdown {};
    std::unordered_map<ObjectGuid, uint32> painApplications;
    std::unordered_map<ObjectGuid, uint32> sparkStacks; // full count; uint8 icon is only a display limit

    void RestoreWeapons()
    {
        // Creature::InitEntry loads set 1 for equipment_id=0, but leaves
        // GetOriginalEquipmentId() at zero. SetEquipmentSlots(true) would then
        // unequip both hands. Restore the actual default, not that zero.
        int8 id = me->GetOriginalEquipmentId();
        me->LoadEquipment(id > 0 ? id : 1, true);
        me->SetCanDualWield(true);
    }
    void Cleanup()
    {
        // Callers first close the encounter gate, before despawning summons or
        // removing auras: their remove hooks must not recreate hostile effects.
        countdown = {};
        summons.DespawnAll();
        for (auto const& ref : me->GetMap()->GetPlayers())
            CleanupPlayer(ref.GetSource());
        sparkStacks.clear();
        for (uint32 id : { SPELL_INFERNO_BLADE, SPELL_DECIMATION_BLADE, SPELL_DECIMATION_BLADE_2,
            SPELL_INCENDIARY_SOUL, SPELL_BERSERK })
            me->RemoveAurasDueToSpell(id);
        RestoreWeapons();
        equippedBlade = 0;
    }
    void Reset() override
    {
        running = false;
        _Reset();
        Cleanup();
        me->SetMaxPower(POWER_RAGE, 0);
        firstBlade = true;
        participated = painFailed = false;
        painApplications.clear();
        noPlayers = killSpeechCooldown = 0;
    }
    std::vector<std::string> CheckSetup() const
    {
        std::vector<std::string> problems;
        for (Binding const& binding : RequiredBindings)
            if (!BindingReady(me, binding))
                problems.push_back(std::to_string(DifficultySpell(me, binding.id)) + ":" + binding.name);
        if (!HealingProcReady(DifficultySpell(me, SPELL_TORMENT), true))
            problems.emplace_back("spell_proc Torment");
        if (!HealingProcReady(SPELL_VITAL_SPARK, false))
            problems.emplace_back("spell_proc Vital Spark");
        constexpr uint32 spells[] = { SPELL_INFERNO_BLADE, SPELL_INFERNO_STRIKE,
            SPELL_DECIMATION_BLADE, SPELL_DECIMATING_STRIKE, SPELL_BLAZE_OF_GLORY,
            SPELL_INCENDIARY_SOUL, SPELL_SHARD_SUMMON, SPELL_SHARD_VISUAL, SPELL_SHARD_ACTIVE,
            SPELL_TORMENT_CHANNEL, SPELL_WAVE_OF_TORMENT, SPELL_COUNTDOWN_EXPLOSION,
            SPELL_COUNTDOWN_LINK, SPELL_BERSERK, SPELL_SMOULDERING };
        for (uint32 id : spells)
            if (!sSpellMgr->GetSpellInfo(DifficultySpell(me, id)))
                problems.push_back("DBC " + std::to_string(id));
        SpellInfo const* blaze = sSpellMgr->GetSpellInfo(SPELL_BLAZE_OF_GLORY);
        if (!blaze || blaze->GetAuraState() != AURA_STATE_UNKNOWN22)
            problems.emplace_back("core Blaze aura-state 22 (rebuild game)");
        SpellInfo const* flame = sSpellMgr->GetSpellInfo(SPELL_VITAL_FLAME);
        if (!flame || flame->Effects[EFFECT_0].ApplyAuraName != SPELL_AURA_359 || flame->Effects[EFFECT_0].MiscValue != 22)
            problems.emplace_back("DBC Vital Flame 359/22");
        SpellInfo const* summon = sSpellMgr->GetSpellInfo(SPELL_SHARD_SUMMON);
        if (!summon || summon->GetDuration() <= 5000)
            problems.emplace_back("DBC shard duration");
        CreatureTemplate const* shard = sObjectMgr->GetCreatureTemplate(SHARD_ENTRY);
        if (!shard || shard->ScriptID != sObjectMgr->GetScriptId("npc_shard_of_torment") || !VisibleShardModel(shard))
            problems.emplace_back("fragment AI/model");
        if (!me->haveOffhandWeapon())
            problems.emplace_back("default offhand equipment");
        for (uint8 text = SAY_AGGRO; text <= EMOTE_DECIMATION; ++text)
            if (!sCreatureTextMgr->TextExist(BOSS_BALEROC, text))
                problems.push_back("creature_text group " + std::to_string(text));
        return problems;
    }
    void ReportSetup(std::vector<std::string> const& problems, Unit* who) const
    {
        std::ostringstream out;
        out << "[BAL RC1] PRECHECK " << (problems.empty() ? "OK " : "ECHEC ")
            << (me->GetMap()->Is25ManRaid() ? "25" : "10") << (me->GetMap()->IsHeroic() ? "H" : "N");
        for (std::string const& problem : problems)
            out << " | " << problem;
        Player* player = who ? who->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
        if (player && player->GetSession())
            ChatHandler(player->GetSession()).SendSysMessage(out.str().c_str(), true);
        if (!problems.empty())
            TC_LOG_ERROR("scripts", "%s", out.str().c_str());
    }
    void JustEngagedWith(Unit* who) override
    {
        if (running || !instance || !who || instance->GetBossState(DATA_BALEROC) == DONE)
            return;
        std::vector<std::string> problems = CheckSetup();
        ReportSetup(problems, who);
        if (!problems.empty())
        {
            EnterEvadeMode(EVADE_REASON_OTHER);
            return;
        }
        BossAI::JustEngagedWith(who);
        // BossAI may have rejected progression and called EnterEvadeMode.
        if (instance->GetBossState(DATA_BALEROC) != IN_PROGRESS || me->IsInEvadeMode())
            return;
        running = participated = true;
        painFailed = false;
        painApplications.clear();
        firstBlade = true;
        noPlayers = 0;
        Talk(SAY_AGGRO);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me);
        events.ScheduleEvent(EVENT_BLAZE, 8500);
        events.ScheduleEvent(EVENT_SHARDS, 5000);
        events.ScheduleEvent(EVENT_BLADE, 30500);
        if (me->GetMap()->IsHeroic())
            events.ScheduleEvent(EVENT_COUNTDOWN, 26000);
        events.ScheduleEvent(EVENT_BERSERK, 360000);
    }
    void EnterEvadeMode(EvadeReason /*why*/) override
    {
        if (!me->IsAlive() || (instance && instance->GetBossState(DATA_BALEROC) == DONE))
            return;
        running = false;
        participated = false;
        events.Reset();
        if (instance && instance->GetBossState(DATA_BALEROC) != DONE)
        {
            instance->SetBossState(DATA_BALEROC, FAIL);
            instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        }
        Cleanup();
        _DespawnAtEvade();
    }
    void JustDied(Unit* /*killer*/) override
    {
        running = false;
        // Achievement state is intentionally retained through the native kill.
        _JustDied();
        Cleanup();
        Talk(SAY_DEATH);
        if (instance)
            instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        // Preserve the native corpse/loot and legendary quest path, including
        // a dead quest holder. Do not replace the corpse with a second creature.
        for (auto const& ref : me->GetMap()->GetPlayers())
            if (Player* player = ref.GetSource())
                if (player->HasQuestForItem(69848))
                {
                    DoCastAOE(SPELL_SMOULDERING, true);
                    break;
                }
    }
    void KilledUnit(Unit* victim) override
    {
        if (running && victim && victim->IsPlayer() && !killSpeechCooldown)
        {
            Talk(SAY_KILL);
            killSpeechCooldown = 8000;
        }
    }
    uint8 CurrentBlade() const
    {
        if (me->HasAura(DifficultySpell(me, SPELL_INFERNO_BLADE)))
            return 1;
        if (me->HasAura(DifficultySpell(me, SPELL_DECIMATION_BLADE)) || me->HasAura(SPELL_DECIMATION_BLADE_2))
            return 2;
        return 0;
    }
    void SyncEquipment()
    {
        uint8 blade = CurrentBlade();
        if (blade == equippedBlade)
            return;
        equippedBlade = blade;
        if (blade)
            SetEquipmentSlots(false, blade == 1 ? EQUIP_INFERNO : EQUIP_DECIMATION, EQUIP_UNEQUIP);
        else
            RestoreWeapons();
        me->SetCanDualWield(blade == 0);
    }
    void DoBalerocAttackIfReady()
    {
        Unit* victim = me->GetVictim();
        if (!victim || me->HasUnitState(UNIT_STATE_CASTING) || !me->IsWithinMeleeRange(victim))
            return;
        uint8 blade = CurrentBlade();
        if (me->isAttackReady(BASE_ATTACK))
        {
            // Exactly ONE attack path. Do not combine an explicit strike and
            // AttackerStateUpdate, which also understands aura 361 on this core.
            if (blade)
                me->CastSpell(victim, blade == 1 ? SPELL_INFERNO_STRIKE : SPELL_DECIMATING_STRIKE, true);
            else
                me->AttackerStateUpdate(victim, BASE_ATTACK);
            me->resetAttackTimer(BASE_ATTACK);
        }
        if (!blade && me->haveOffhandWeapon() && me->isAttackReady(OFF_ATTACK))
        {
            me->AttackerStateUpdate(victim, OFF_ATTACK);
            me->resetAttackTimer(OFF_ATTACK);
        }
    }
    void UpdateAI(uint32 diff) override
    {
        SyncEquipment(); // also restores weapons when an aura expires during another cast
        killSpeechCooldown = diff >= killSpeechCooldown ? 0 : killSpeechCooldown - diff;
        if (!running)
            return;
        bool audience = false;
        for (auto const& ref : me->GetMap()->GetPlayers())
            if (Player* player = ref.GetSource())
                if (Eligible(me, player) && player->GetExactDist(&me->GetHomePosition()) <= 150.0f)
                {
                    audience = true;
                    break;
                }
        noPlayers = audience ? 0 : std::min<uint32>(3000, noPlayers + std::min(diff, 3000u));
        // Generous anti-kite safety, not a fabricated retail wall/boundary.
        if (noPlayers >= 3000 || me->GetExactDist(&me->GetHomePosition()) > 150.0f)
        {
            EnterEvadeMode(EVADE_REASON_NO_HOSTILES);
            return;
        }
        if (!UpdateVictim() || !running)
            return;
        events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;
        while (uint32 eventId = events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_BLADE:
                {
                    bool inferno = M::UseInferno(firstBlade, urand(0, 1) == 0);
                    if (DoCastSelf(inferno ? SPELL_INFERNO_BLADE : SPELL_DECIMATION_BLADE) == SPELL_CAST_OK)
                    {
                        firstBlade = false;
                        Talk(inferno ? SAY_INFERNO : SAY_DECIMATION);
                        Talk(inferno ? EMOTE_INFERNO : EMOTE_DECIMATION);
                        SyncEquipment();
                        events.ScheduleEvent(EVENT_BLADE, 47000);
                    }
                    else
                        events.ScheduleEvent(EVENT_BLADE, 1000);
                    break;
                }
                case EVENT_BLAZE:
                    if (DoCastVictim(SPELL_BLAZE_OF_GLORY) == SPELL_CAST_OK)
                        DoCastSelf(SPELL_INCENDIARY_SOUL, true);
                    events.ScheduleEvent(EVENT_BLAZE, 11500);
                    break;
                case EVENT_SHARDS:
                    Talk(SAY_SHARDS);
                    DoCastAOE(SPELL_SHARDS_OF_TORMENT);
                    events.ScheduleEvent(EVENT_SHARDS, 34000);
                    break;
                case EVENT_COUNTDOWN:
                    DoCastAOE(SPELL_COUNTDOWN);
                    events.ScheduleEvent(EVENT_COUNTDOWN, 48000);
                    break;
                case EVENT_BERSERK:
                    DoCastSelf(SPELL_BERSERK, true);
                    Talk(SAY_ENRAGE);
                    Talk(EMOTE_ENRAGE);
                    break;
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }
        DoBalerocAttackIfReady();
    }
    void SetGUID(ObjectGuid const& guid, int32 type = 0) override
    {
        if (running && type == GUID_TORMENTED && guid.IsPlayer())
        {
            uint32& count = painApplications[guid];
            count = M::CountPain(count);
            if (count > 3)
                painFailed = true;
        }
    }
    uint32 GetData(uint32 type) const override
    {
        switch (type)
        {
            case DATA_RUNNING: return running ? 1 : 0;
            case DATA_SCRIPT_REVISION: return SCRIPT_REVISION;
            case DATA_SHARE_THE_PAIN: return participated && !painFailed ? 1 : 0;
            default: return 0;
        }
    }
    ObjectGuid BossGuid() const { return me->GetGUID(); }
    ObjectGuid CountdownPartner(ObjectGuid const& guid) const
    {
        if (guid == countdown[0] && !countdown[0].IsEmpty())
            return countdown[1];
        if (guid == countdown[1] && !countdown[1].IsEmpty())
            return countdown[0];
        return ObjectGuid::Empty;
    }
};
boss_balerocAI* BossAIFor(WorldObject const* source)
{
    Creature* boss = FindBoss(source);
    return boss ? dynamic_cast<boss_balerocAI*>(boss->AI()) : nullptr;
}
class boss_baleroc final : public CreatureScript
{
public:
    boss_baleroc() : CreatureScript("boss_baleroc") { }
    CreatureAI* GetAI(Creature* creature) const override { return GetFirelandsAI<boss_balerocAI>(creature); }
};

struct npc_shard_of_tormentAI final : public ScriptedAI
{
    explicit npc_shard_of_tormentAI(Creature* creature) : ScriptedAI(creature)
    {
        me->SetReactState(REACT_PASSIVE);
        SetCombatMovement(false);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_REMOVE_CLIENT_CONTROL | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_NON_ATTACKABLE);
        me->SetFlag(UNIT_FIELD_FLAGS_2, UNIT_FLAG2_CANNOT_TURN);
        uint32 model = VisibleShardModel(me->GetCreatureTemplate());
        if (!model)
            model = VisibleShardModel(sObjectMgr->GetCreatureTemplate(SHARD_ENTRY));
        if (model)
            me->SetDisplayId(model);
    }
    EventMap events;
    uint32 remaining = 0;
    void AttackStart(Unit* /*target*/) override { }
    void IsSummonedBy(Unit* summoner) override
    {
        Creature* boss = FindBoss(me);
        if (!boss || summoner != boss || !EncounterActive(me))
        {
            me->DespawnOrUnsummon();
            return;
        }
        SpellInfo const* summon = sSpellMgr->GetSpellInfo(SPELL_SHARD_SUMMON);
        remaining = summon ? uint32(std::max(summon->GetDuration(), 0)) : 0;
        if (remaining <= 5000)
        {
            me->DespawnOrUnsummon();
            return;
        }
        DoCastSelf(SPELL_SHARD_VISUAL, true);
        events.ScheduleEvent(EVENT_SHARD_ACTIVATE, 5000);
    }
    void KilledUnit(Unit* victim) override
    {
        if (Creature* boss = FindBoss(me))
            boss->AI()->KilledUnit(victim);
    }
    void UpdateAI(uint32 diff) override
    {
        if (!EncounterActive(me) || diff >= remaining)
        {
            me->InterruptNonMeleeSpells(false);
            me->DespawnOrUnsummon();
            return;
        }
        remaining -= diff;
        events.Update(diff);
        if (events.ExecuteEvent() == EVENT_SHARD_ACTIVATE)
        {
            me->RemoveAurasDueToSpell(SPELL_SHARD_VISUAL);
            DoCastSelf(SPELL_SHARD_ACTIVE, true);
        }
    }
};
class npc_shard_of_torment final : public CreatureScript
{
public:
    npc_shard_of_torment() : CreatureScript("npc_shard_of_torment") { }
    CreatureAI* GetAI(Creature* creature) const override { return GetFirelandsAI<npc_shard_of_tormentAI>(creature); }
};

// The native OnHeal hook is AFTER ModifyHealth and has no SpellInfo. It cannot
// implement the direct/single-target rule or a pre-heal multiplier correctly.
// Use actual post-heal procs for stacks/conversion and native aura 359 for bonus.
bool DirectSingleTargetHeal(ProcEventInfo& event)
{
    HealInfo* heal = event.GetHealInfo();
    Spell const* spell = event.GetProcSpell();
    SpellInfo const* info = event.GetSpellInfo();
    if (!heal || !spell || !info || !event.GetActor() ||
        !Eligible(event.GetActor(), event.GetActor()) || !Eligible(event.GetActor(), heal->GetTarget()) ||
        heal->GetHealer() != event.GetActor() || event.GetActionTarget() != heal->GetTarget() ||
        !EncounterActive(event.GetActor()) || (!heal->GetHeal() && !heal->GetAbsorb()) ||
        !(event.GetSpellTypeMask() & PROC_SPELL_TYPE_HEAL) || event.GetSpellPhaseMask() != PROC_SPELL_PHASE_HIT ||
        (event.GetTypeMask() & (PROC_FLAG_DEAL_PERIODIC | PROC_FLAG_TAKE_PERIODIC)) ||
        spell->m_CastItem || info->SpellFamilyName == SPELLFAMILY_POTION ||
        info->IsAffectingArea() || info->IsTargetingArea() || !info->HasEffect(SPELL_EFFECT_HEAL))
        return false;
    for (SpellEffectInfo const& effect : info->Effects)
        if (effect.ChainTarget > 1)
            return false;
    // Important child spells are still direct heals. Do not admit arbitrary
    // procs: Beacon, Atonement, Earth Shield, Living Seed, Prayer of Mending,
    // Ancestral Awakening and item heals must not farm/ignite these buffs.
    if (spell->IsTriggered())
        switch (info->GetFirstRankSpell()->Id)
        {
            case 25914: // Holy Shock's healing child
            case 47750: // Penance's direct healing pulse
            case 56160: // Glyph of Power Word: Shield direct heal
                break;
            default:
                return false;
        }
    return spell->m_targets.GetUnitTargetGUID() == heal->GetTarget()->GetGUID();
}
uint32 VitalSparkCount(Unit* healer)
{
    Aura* aura = healer->GetAura(SPELL_VITAL_SPARK, healer->GetGUID());
    boss_balerocAI* boss = BossAIFor(healer);
    if (!aura || !boss)
        return 0;
    auto stored = boss->sparkStacks.find(healer->GetGUID());
    return stored == boss->sparkStacks.end() ? aura->GetStackAmount() : stored->second;
}
void AddVitalSparks(Unit* healer, uint32 count)
{
    SpellInfo const* info = sSpellMgr->GetSpellInfo(SPELL_VITAL_SPARK);
    boss_balerocAI* boss = BossAIFor(healer);
    if (!count || !info || !boss || !EncounterActive(healer) || healer->HasAura(SPELL_VITAL_FLAME))
        return;
    uint32 stacks = M::AddSparks(VitalSparkCount(healer), count, info->StackAmount);
    healer->SetAuraStack(SPELL_VITAL_SPARK, healer, M::DisplaySparks(stacks));
    if (Aura* aura = healer->GetAura(SPELL_VITAL_SPARK, healer->GetGUID()))
    {
        boss->sparkStacks[healer->GetGUID()] = stacks;
        aura->RefreshDuration();
    }
}

class spell_decimating_strike final : public SpellScriptLoader
{
public:
    spell_decimating_strike() : SpellScriptLoader("spell_decimating_strike") { }
    class Handler final : public SpellScript
    {
        bool Validate(SpellInfo const* info) override
        {
            return info->Effects[EFFECT_0].Effect == SPELL_EFFECT_SCHOOL_DAMAGE &&
                info->Effects[EFFECT_2].Effect == SPELL_EFFECT_DUMMY;
        }
        void ChangeDamage(SpellEffIndex /*index*/)
        {
            Unit* target = GetHitUnit();
            if (!target || !EncounterActive(GetCaster()))
            {
                SetHitDamage(0);
                return;
            }
            SetHitDamage(M::DecimationDamage(target->GetMaxHealth(),
                GetSpellInfo()->Effects[EFFECT_0].CalcValue(GetCaster()),
                GetSpellInfo()->Effects[EFFECT_2].CalcValue(GetCaster())));
        }
        void Register() override
        {
            // Unlike OnHit in this fork, this hook only executes for a valid
            // hit. It cannot turn a dodge/parry/miss into positive damage.
            OnEffectHitTarget.Register(&Handler::ChangeDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
        }
    };
    SpellScript* GetSpellScript() const override { return new Handler(); }
};

class spell_shards_of_torment final : public SpellScriptLoader
{
public:
    spell_shards_of_torment() : SpellScriptLoader("spell_shards_of_torment") { }
    class Handler final : public SpellScript
    {
        bool Load() override { return GetCaster()->IsCreature() && GetCaster()->GetEntry() == BOSS_BALEROC; }
        bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ SPELL_SHARD_SUMMON }); }
        void FilterTargets(std::list<WorldObject*>& targets)
        {
            targets.remove_if([&](WorldObject* object) { return !Eligible(GetCaster(), object); });
            if (!EncounterActive(GetCaster()))
                targets.clear();
            if (targets.size() > 1)
                if (Unit* caster = GetCaster()->ToUnit())
                    targets.remove(caster->GetVictim());
            std::list<WorldObject*> melee, ranged;
            for (WorldObject* object : targets)
                if (GetCaster()->ToUnit()->IsWithinMeleeRange(object->ToUnit()))
                    melee.push_back(object);
                else
                    ranged.push_back(object);
            targets.clear();
            auto take = [&](std::list<WorldObject*>& primary, std::list<WorldObject*>& fallback)
            {
                std::list<WorldObject*>& pool = primary.empty() ? fallback : primary;
                if (pool.empty())
                    return;
                WorldObject* chosen = Trinity::Containers::SelectRandomContainerElement(pool);
                targets.push_back(chosen);
                pool.remove(chosen);
            };
            if (GetCaster()->GetMap()->Is25ManRaid())
                take(ranged, melee);
            take(melee, ranged);
        }
        void SummonShard(SpellEffIndex index)
        {
            PreventHitDefaultEffect(index);
            if (EncounterActive(GetCaster()) && Eligible(GetCaster(), GetHitUnit()))
                GetCaster()->CastSpell(GetHitUnit(), SPELL_SHARD_SUMMON, true);
        }
        void Register() override
        {
            OnObjectAreaTargetSelect.Register(&Handler::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
            OnEffectHitTarget.Register(&Handler::SummonShard, EFFECT_0, SPELL_EFFECT_DUMMY);
        }
    };
    SpellScript* GetSpellScript() const override { return new Handler(); }
};

class spell_baleroc_torment final : public SpellScriptLoader
{
public:
    spell_baleroc_torment() : SpellScriptLoader("spell_baleroc_torment") { }
    class Handler final : public SpellScript
    {
        bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ SPELL_TORMENT_CHANNEL, SPELL_WAVE_OF_TORMENT }); }
        void FilterTargets(std::list<WorldObject*>& targets)
        {
            Unit* caster = GetCaster()->ToUnit();
            if (!caster || !EncounterActive(caster))
            {
                targets.clear();
                return;
            }
            targets.remove_if([&](WorldObject* object)
            {
                return !Eligible(caster, object) || caster->GetExactDist(object) > 15.0f;
            });
            if (targets.empty())
            {
                caster->InterruptNonMeleeSpells(false, SPELL_TORMENT_CHANNEL);
                caster->CastSpell(static_cast<Unit*>(nullptr), SPELL_WAVE_OF_TORMENT, true);
                return;
            }
            targets.sort(Trinity::ObjectDistanceOrderPred(caster, true));
            targets.resize(1);
        }
        void StartChannel(SpellEffIndex index)
        {
            PreventHitDefaultEffect(index);
            Unit* caster = GetCaster()->ToUnit();
            Unit* target = GetHitUnit();
            if (!caster || !EncounterActive(caster) || !Eligible(caster, target) || caster->GetExactDist(target) > 15.0f)
                return;
            if (Spell* channel = caster->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
                if (channel->GetSpellInfo()->Id == SPELL_TORMENT_CHANNEL && channel->m_targets.GetUnitTargetGUID() == target->GetGUID())
                    return;
            caster->InterruptNonMeleeSpells(false, SPELL_TORMENT_CHANNEL);
            caster->CastSpell(target, SPELL_TORMENT_CHANNEL, false);
        }
        void Register() override
        {
            OnObjectAreaTargetSelect.Register(&Handler::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
            OnEffectHitTarget.Register(&Handler::StartChannel, EFFECT_0, SPELL_EFFECT_DUMMY);
        }
    };
    SpellScript* GetSpellScript() const override { return new Handler(); }
};

class spell_baleroc_tormented final : public SpellScriptLoader
{
public:
    spell_baleroc_tormented() : SpellScriptLoader("spell_baleroc_tormented") { }
    class DamageHandler final : public SpellScript
    {
        bool Validate(SpellInfo const* info) override
        {
            return info->Effects[EFFECT_0].Effect == SPELL_EFFECT_SCHOOL_DAMAGE &&
                info->Effects[EFFECT_1].Effect == SPELL_EFFECT_APPLY_AURA && info->Effects[EFFECT_1].ApplyAuraName == SPELL_AURA_DUMMY;
        }
        void ScaleDamage(SpellEffIndex /*index*/)
        {
            // Spell::DoSpellEffectHit has just created/incremented HitAura for
            // EFFECT_1. The engine applies damage AFTER the effect loop.
            // This avoids both the first zero tick and an off-by-one stack.
            Aura* aura = GetHitAura();
            SetHitDamage(EncounterActive(GetCaster()) && Eligible(GetCaster(), GetHitUnit()) && aura
                ? M::ScaleTorment(GetHitDamage(), aura->GetStackAmount()) : 0);
        }
        void Register() override
        {
            OnEffectHitTarget.Register(&DamageHandler::ScaleDamage, EFFECT_1, SPELL_EFFECT_APPLY_AURA);
        }
    };
    class AuraHandler final : public AuraScript
    {
        bool Validate(SpellInfo const* /*info*/) override
        {
            return ValidateSpellInfo({ SPELL_VITAL_SPARK, SPELL_VITAL_FLAME, SPELL_TORMENTED, SPELL_TORMENTED_10H });
        }
        bool CheckHeal(ProcEventInfo& event)
        {
            return event.GetActionTarget() == GetTarget() && DirectSingleTargetHeal(event) &&
                !event.GetActor()->HasAura(SPELL_VITAL_FLAME);
        }
        void GainSparks(AuraEffect const* /*effect*/, ProcEventInfo& event)
        {
            PreventDefaultAction();
            Unit* healer = event.GetActor();
            AddVitalSparks(healer, M::SparkGain(GetStackAmount(), healer->GetMap()->IsHeroic(),
                healer->GetMap()->Is25ManRaid(), event.GetSpellInfo()->GetFirstRankSpell()->Id == 47750));
        }
        void OnRemove(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
        {
            auto removal = GetTargetApplication()->GetRemoveMode();
            // Natural expiry/channel handover, not explicit cleanup or death.
            if (!removal.HasFlag(AuraRemoveFlags::ByDeath) && !removal.HasFlag(AuraRemoveFlags::ByCancel) &&
                GetTarget()->IsAlive() && GetTarget()->IsPlayer() && EncounterActive(GetTarget()))
                GetTarget()->CastSpell(GetTarget(), TormentedSpell(GetTarget()), true);
        }
        void Register() override
        {
            DoCheckProc.Register(&AuraHandler::CheckHeal);
            OnEffectProc.Register(&AuraHandler::GainSparks, EFFECT_1, SPELL_AURA_DUMMY);
            AfterEffectRemove.Register(&AuraHandler::OnRemove, EFFECT_1, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        }
    };
    SpellScript* GetSpellScript() const override { return new DamageHandler(); }
    AuraScript* GetAuraScript() const override { return new AuraHandler(); }
};

class spell_baleroc_vital_spark final : public SpellScriptLoader
{
public:
    spell_baleroc_vital_spark() : SpellScriptLoader("spell_baleroc_vital_spark") { }
    class Handler final : public AuraScript
    {
        bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ SPELL_BLAZE_OF_GLORY, SPELL_VITAL_FLAME }); }
        bool CheckHeal(ProcEventInfo& event)
        {
            return event.GetActor() == GetTarget() && DirectSingleTargetHeal(event) &&
                event.GetActionTarget()->HasAura(SPELL_BLAZE_OF_GLORY) && !GetTarget()->HasAura(SPELL_VITAL_FLAME);
        }
        void OnRemove(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
        {
            if (boss_balerocAI* boss = BossAIFor(GetTarget()))
                boss->sparkStacks.erase(GetTarget()->GetGUID());
        }
        void Ignite(AuraEffect const* /*effect*/, ProcEventInfo& /*event*/)
        {
            PreventDefaultAction();
            // Conversion is after the triggering heal. The first heal is NOT
            // retroactively amplified; subsequent eligible native heals are.
            GetTarget()->CastSpell(GetTarget(), SPELL_VITAL_FLAME, true);
        }
        void Register() override
        {
            DoCheckProc.Register(&Handler::CheckHeal);
            OnEffectProc.Register(&Handler::Ignite, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
            AfterEffectRemove.Register(&Handler::OnRemove, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
        }
    };
    AuraScript* GetAuraScript() const override { return new Handler(); }
};
class spell_baleroc_vital_flame final : public SpellScriptLoader
{
public:
    spell_baleroc_vital_flame() : SpellScriptLoader("spell_baleroc_vital_flame") { }
    class Handler final : public AuraScript
    {
        uint32 savedStacks = 0;
        bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ SPELL_VITAL_SPARK }); }
        void OnApply(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
        {
            GetEffect(EFFECT_0)->ChangeAmount(0);
            if (!EncounterActive(GetTarget()) || !GetTarget()->IsPlayer())
                return;
            Aura* sparks = GetTarget()->GetAura(SPELL_VITAL_SPARK, GetTarget()->GetGUID());
            if (!sparks)
            {
                GetEffect(EFFECT_0)->ChangeAmount(0);
                return;
            }
            savedStacks = VitalSparkCount(GetTarget());
            int32 perStack = sSpellMgr->AssertSpellInfo(SPELL_VITAL_SPARK)->Effects[EFFECT_0].CalcValue(GetTarget());
            GetEffect(EFFECT_0)->ChangeAmount(int32(savedStacks) * perStack);
            GetTarget()->RemoveAurasDueToSpell(SPELL_VITAL_SPARK);
        }
        void OnRemove(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
        {
            if (GetTargetApplication()->GetRemoveMode().HasFlag(AuraRemoveFlags::Expired) &&
                savedStacks && GetTarget()->IsAlive() && EncounterActive(GetTarget()))
                AddVitalSparks(GetTarget(), savedStacks);
        }
        void Register() override
        {
            AfterEffectApply.Register(&Handler::OnApply, EFFECT_0, SPELL_AURA_359, AURA_EFFECT_HANDLE_REAL);
            AfterEffectRemove.Register(&Handler::OnRemove, EFFECT_0, SPELL_AURA_359, AURA_EFFECT_HANDLE_REAL);
        }
    };
    AuraScript* GetAuraScript() const override { return new Handler(); }
};

class spell_baleroc_tormented_debuff final : public SpellScriptLoader
{
public:
    spell_baleroc_tormented_debuff() : SpellScriptLoader("spell_baleroc_tormented_debuff") { }
    class Handler final : public AuraScript
    {
        void OnApply(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
        {
            if (GetTarget()->IsPlayer() && EncounterActive(GetTarget()))
                if (Creature* boss = FindBoss(GetTarget()))
                    boss->AI()->SetGUID(GetTarget()->GetGUID(), GUID_TORMENTED);
        }
        void Register() override
        {
            // A new soak ending while already Tormented is also an application.
            // Proximity spread below never re-casts on already infected players.
            AfterEffectApply.Register(&Handler::OnApply, EFFECT_0, SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        }
    };
    AuraScript* GetAuraScript() const override { return new Handler(); }
};
class spell_baleroc_tormented_heroic final : public SpellScriptLoader
{
public:
    spell_baleroc_tormented_heroic() : SpellScriptLoader("spell_baleroc_tormented_heroic") { }
    class Handler final : public SpellScript
    {
        bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ SPELL_TORMENTED_10H }); }
        void Spread(SpellEffIndex index)
        {
            PreventHitDefaultEffect(index);
            Unit* source = GetCaster()->ToUnit();
            Unit* target = GetHitUnit();
            if (source && target != source && Eligible(source, source) && Eligible(source, target) &&
                source->GetMap()->IsHeroic() && EncounterActive(source) && HasTormented(source) && !HasTormented(target))
                target->CastSpell(target, TormentedSpell(target), true);
        }
        void Register() override
        {
            OnEffectHitTarget.Register(&Handler::Spread, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
        }
    };
    SpellScript* GetSpellScript() const override { return new Handler(); }
};

class spell_countdown_p1 final : public SpellScriptLoader
{
public:
    spell_countdown_p1() : SpellScriptLoader("spell_countdown_p1") { }
    class Handler final : public SpellScript
    {
        std::array<ObjectGuid, 2> targetsChosen {};
        bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ SPELL_COUNTDOWN_AURA, SPELL_COUNTDOWN_LINK }); }
        void FilterTargets(std::list<WorldObject*>& targets)
        {
            boss_balerocAI* boss = BossAIFor(GetCaster());
            targets.remove_if([&](WorldObject* object) { return !Eligible(GetCaster(), object); });
            if (Unit* caster = GetCaster()->ToUnit())
                targets.remove(caster->GetVictim());
            if (!boss || !EncounterActive(GetCaster()) || !GetCaster()->GetMap()->IsHeroic() || targets.size() < 2)
            {
                targets.clear();
                FinishCast(SPELL_FAILED_NO_VALID_TARGETS);
                return;
            }
            Trinity::Containers::RandomResize(targets, 2);
            targetsChosen = { targets.front()->GetGUID(), targets.back()->GetGUID() };
            boss->countdown = targetsChosen;
        }
        void Apply(SpellEffIndex index)
        {
            PreventHitDefaultEffect(index);
            if (EncounterActive(GetCaster()) && Eligible(GetCaster(), GetHitUnit()))
                GetCaster()->CastSpell(GetHitUnit(), SPELL_COUNTDOWN_AURA, true);
        }
        void Link()
        {
            Player* first = ObjectAccessor::GetPlayer(*GetCaster(), targetsChosen[0]);
            Player* second = ObjectAccessor::GetPlayer(*GetCaster(), targetsChosen[1]);
            if (EncounterActive(GetCaster()) && Eligible(GetCaster(), first) && Eligible(GetCaster(), second) &&
                first != second && first->HasAura(SPELL_COUNTDOWN_AURA, GetCaster()->GetGUID()) &&
                second->HasAura(SPELL_COUNTDOWN_AURA, GetCaster()->GetGUID()))
                first->CastSpell(second, SPELL_COUNTDOWN_LINK, true);
            else
            {
                if (boss_balerocAI* boss = BossAIFor(GetCaster()))
                    boss->countdown = {};
                for (Player* player : { first, second })
                    if (player)
                        player->RemoveAurasDueToSpell(SPELL_COUNTDOWN_AURA, GetCaster()->GetGUID(), 0, AuraRemoveFlags::ByCancel);
            }
        }
        void Register() override
        {
            OnObjectAreaTargetSelect.Register(&Handler::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
            OnEffectHitTarget.Register(&Handler::Apply, EFFECT_0, SPELL_EFFECT_DUMMY);
            AfterCast.Register(&Handler::Link);
        }
    };
    SpellScript* GetSpellScript() const override { return new Handler(); }
};
class spell_countdown_p2 final : public SpellScriptLoader
{
public:
    spell_countdown_p2() : SpellScriptLoader("spell_countdown_p2") { }
    class Handler final : public AuraScript
    {
        bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ SPELL_COUNTDOWN_LINK, SPELL_COUNTDOWN_EXPLOSION }); }
        void OnRemove(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
        {
            Player* player = GetTarget()->ToPlayer();
            if (!player)
                return;
            player->RemoveAurasDueToSpell(SPELL_COUNTDOWN_LINK);
            boss_balerocAI* boss = BossAIFor(player);
            if (boss)
                if (Player* partner = ObjectAccessor::GetPlayer(*player, boss->CountdownPartner(player->GetGUID())))
                    partner->RemoveAurasDueToSpell(SPELL_COUNTDOWN_LINK);
            if (boss && !boss->CountdownPartner(player->GetGUID()).IsEmpty() &&
                GetTargetApplication()->GetRemoveMode().HasFlag(AuraRemoveFlags::Expired) &&
                Eligible(player, player) && EncounterActive(player))
                player->CastSpell(static_cast<Unit*>(nullptr), SPELL_COUNTDOWN_EXPLOSION, true);
        }
        void Register() override
        {
            AfterEffectRemove.Register(&Handler::OnRemove, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
        }
    };
    AuraScript* GetAuraScript() const override { return new Handler(); }
};
class spell_countdown_p3 final : public SpellScriptLoader
{
public:
    spell_countdown_p3() : SpellScriptLoader("spell_countdown_p3") { }
    class Handler final : public SpellScript
    {
        bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ SPELL_COUNTDOWN_AURA }); }
        void FilterTargets(std::list<WorldObject*>& targets)
        {
            boss_balerocAI* boss = BossAIFor(GetCaster());
            ObjectGuid partner = boss ? boss->CountdownPartner(GetCaster()->GetGUID()) : ObjectGuid::Empty;
            targets.remove_if([&](WorldObject* object)
            {
                return !EncounterActive(GetCaster()) || !Eligible(GetCaster(), object) ||
                    object->GetGUID() != partner || GetCaster()->GetExactDist(object) > 4.0f;
            });
        }
        void Resolve(SpellEffIndex index)
        {
            PreventHitDefaultEffect(index);
            Unit* caster = GetCaster()->ToUnit();
            Unit* partner = GetHitUnit();
            boss_balerocAI* boss = BossAIFor(caster);
            if (!boss || !EncounterActive(caster) || !Eligible(caster, caster) || !Eligible(caster, partner) ||
                boss->CountdownPartner(caster->GetGUID()) != partner->GetGUID() || caster->GetExactDist(partner) > 4.0f ||
                !caster->HasAura(SPELL_COUNTDOWN_AURA, boss->BossGuid()) || !partner->HasAura(SPELL_COUNTDOWN_AURA, boss->BossGuid()))
                return;
            boss->countdown = {}; // close the pair before invoking remove hooks
            caster->RemoveAurasDueToSpell(SPELL_COUNTDOWN_AURA, boss->BossGuid(), 0, AuraRemoveFlags::ByCancel);
            partner->RemoveAurasDueToSpell(SPELL_COUNTDOWN_AURA, boss->BossGuid(), 0, AuraRemoveFlags::ByCancel);
            caster->RemoveAurasDueToSpell(SPELL_COUNTDOWN_LINK);
            partner->RemoveAurasDueToSpell(SPELL_COUNTDOWN_LINK);
        }
        void Register() override
        {
            OnObjectAreaTargetSelect.Register(&Handler::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ALLY);
            OnEffectHitTarget.Register(&Handler::Resolve, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
        }
    };
    SpellScript* GetSpellScript() const override { return new Handler(); }
};
class achievement_share_the_pain final : public AchievementCriteriaScript
{
public:
    achievement_share_the_pain() : AchievementCriteriaScript("achievement_share_the_pain") { }
    bool OnCheck(Player* /*player*/, Unit* target) override
    {
        return target && target->GetEntry() == BOSS_BALEROC && target->IsAIEnabled() &&
            target->GetAI()->GetData(DATA_SCRIPT_REVISION) == SCRIPT_REVISION && target->GetAI()->GetData(DATA_SHARE_THE_PAIN) != 0;
    }
};
class baleroc_player_cleanup final : public PlayerScript
{
public:
    baleroc_player_cleanup() : PlayerScript("baleroc_player_cleanup") { }
    void OnLogout(Player* player) override { CleanupPlayer(player); }
    void OnLogin(Player* player, bool /*firstLogin*/) override { if (!EncounterActive(player)) CleanupPlayer(player); }
    void OnMapChanged(Player* player) override { if (!EncounterActive(player)) CleanupPlayer(player); }
};
}

void AddSC_boss_baleroc()
{
    using namespace Firelands::Baleroc;
    new boss_baleroc();
    new npc_shard_of_torment();
    new spell_countdown_p1();
    new spell_countdown_p2();
    new spell_countdown_p3();
    new spell_decimating_strike();
    new spell_shards_of_torment();
    new spell_baleroc_torment();
    new spell_baleroc_tormented();
    new spell_baleroc_tormented_heroic();
    new spell_baleroc_tormented_debuff();
    new spell_baleroc_vital_spark();
    new spell_baleroc_vital_flame();
    new achievement_share_the_pain();
    new baleroc_player_cleanup();
}
