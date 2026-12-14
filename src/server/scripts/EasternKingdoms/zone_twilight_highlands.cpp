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
#include "Containers.h"
#include "ScriptedCreature.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Group.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"

namespace TwilightHighlands
{
enum Points
{
    POINT_NONE                      = 0,
    POINT_ID_TORG_DRAKEFLAYER_INTRO = 1,
    POINT_ID_SULLY_KNEECAPPER_INTRO = 1,
    POINT_ID_EMBERSCAR_INTRO        = 1,
};

enum TwilightHightlandsArena
{
    // Quests
    QUEST_ID_COC_THE_BLOODEYE_BRUISER     = 27863,
    QUEST_ID_COC_THE_DEADLY_DRAGONMAW     = 27864,
    QUEST_ID_COC_THE_WAYWARD_WILDHAMMER   = 27865,
    QUEST_ID_COC_CALDERS_CREATION         = 27866,
    QUEST_ID_COC_THE_EARL_OF_EVISCERATION = 27867,
    QUEST_ID_COC_THE_TWILIGHT_TERROR      = 27868,

    // Events
    EVENT_SAY_REMEMBER = 1,
    EVENT_ANNOUNCE_BATTLE_1,
    EVENT_SUMMON_HURP_DERP,

    EVENT_ANNOUNCE_BATTLE_2_ALLIANCE,
    EVENT_SUMMON_TORG_DRAKEFLAYER,

    EVENT_ANNOUNCE_BATTLE_2_HORDE,
    EVENT_SUMMON_SULLY_KNEECAPPER,

    EVENT_ANNOUNCE_BATTLE_3,
    EVENT_SUMMON_CADAVER_COLLAGE,

    EVENT_ANNOUNCE_BATTLE_4,
    EVENT_SUMMON_LORD_GEOFFERY_TULVAN,
    EVENT_TULVAN_OUTRO,

    EVENT_ANNOUNCE_BATTLE_5,
    EVENT_SUMMON_EMBERSCAR_THE_DEVOURER,

    EVENT_ENCOUNTER_TIMEOUT,

    // Texts
    SAY_REMEMBER                    = 0,
    // Hurp'Derp
    SAY_INTRO_BATTLE_1              = 1,
    SAY_START_BATTLE_1              = 2,
    SAY_HURP_DERP_DEFEATED          = 3,
    // Torg Drakeflayer
    SAY_INTRO_BATTLE_2_ALLIANCE     = 4,
    SAY_TORG_DRAKEFLAYER_DEFEATED   = 5,
    // Sully Kneedcapper
    SAY_INTRO_BATTLE_2_HORDE        = 6,
    SAY_START_BATTLE_2_HORDE        = 7,
    SAY_SULLY_KNEECAPPER_DEFEATED   = 8,
    // Cadaver Collage
    SAY_INTRO_BATTLE_3              = 9,
    SAY_START_BATTLE_3              = 10,
    SAY_CADAVER_COLLAGE_DEFEATED    = 11,
    // Lord Geoffery Tulvan
    SAY_INTRO_BATTLE_4              = 13,
    SAY_TULVAN_DEFEATED_1           = 14,
    SAY_TULVAN_DEFEATED_2           = 15,
    // Emberscar the Devourer
    SAY_INTRO_BATTLE_5              = 16,
    SAY_START_BATTLE_5              = 17,
    SAY_EMBERSCAR_DEFEATED          = 18,

    // Creatures
    NPC_HURP_DERP                   = 46944,
    NPC_TORG_DRAKEFLAYER            = 46945,
    NPC_SULLY_KNEECAPPER            = 46946,
    NPC_CADAVER_COLLAGE             = 46947,
    NPC_LORD_GEOFFERY_TULVAN        = 46948,
    NPC_EMBERSCAR_THE_DEVOURER      = 46949,
};

Position const HurpDerpSpawnPosition        = { -4133.8647f, -5192.587f,    -9.481462f, 2.447715520858764648f };
Position const HurpDerpMovePosition         = { -4182.394f,  -5148.4478f,   -7.7360706f };
Position const TorgDrakeflayerSpawnPosition = { -4136.02f,   -5137.94f,     40.58253f, 3.379617214202880859 };
Position const TorgDrakeflayerJumpPosition  = { -4168.87f,   -5145.91f,     -7.73344f };
Position const SullyKneecapperSpawnPosition = { -4235.0522f, -5133.8877f,   -4.938032f, 5.69227f };
Position const CadaverCollageSpawnPosition  = { -4165.78f,   -5095.76f,     -11.078667f, 3.8550262451171875f };
Position const TulvanSpawnPosition          = { -4235.0522f, -5133.8877f,   -4.938032f, 5.69227f };
Position const EmberscarSpawnPosition       = { -4136.02f,   -5137.94f,     40.58253f, 3.379617214202880859f };
Position const EmberscarJumpPosition        = { -4182.394f,  -5148.4478f,   -7.7360706f };

// 46935 - Gurgthock
struct npc_th_gurgthock : public ScriptedAI
{
    npc_th_gurgthock(Creature* creature) : ScriptedAI(creature), _activeQuestId(0) { }

    void Reset() override
    {
        _events.Reset();
        ResetEncounter();
    }

    void QuestAccept(Player* player, Quest const* quest) override
    {
        if (!_playerGUID.IsEmpty())
            return;

        uint32 announceEvent = 0;
        Milliseconds announceDelay = 0ms;

        switch (quest->GetQuestId())
        {
            case QUEST_ID_COC_THE_BLOODEYE_BRUISER:
                announceEvent = EVENT_ANNOUNCE_BATTLE_1;
                announceDelay = 8s + 500ms;
                break;
            case QUEST_ID_COC_THE_DEADLY_DRAGONMAW:
                announceEvent = EVENT_ANNOUNCE_BATTLE_2_ALLIANCE;
                announceDelay = 8s + 500ms;
                break;
            case QUEST_ID_COC_THE_WAYWARD_WILDHAMMER:
                announceEvent = EVENT_ANNOUNCE_BATTLE_2_HORDE;
                announceDelay = 6s;
                break;
            case QUEST_ID_COC_CALDERS_CREATION:
                announceEvent = EVENT_ANNOUNCE_BATTLE_3;
                announceDelay = 10s;
                break;
            case QUEST_ID_COC_THE_EARL_OF_EVISCERATION:
                announceEvent = EVENT_ANNOUNCE_BATTLE_4;
                announceDelay = 8s;
                break;
            case QUEST_ID_COC_THE_TWILIGHT_TERROR:
                announceEvent = EVENT_ANNOUNCE_BATTLE_5;
                announceDelay = 8s;
                break;
            default:
                return;
        }

        _events.Reset();
        _playerGUID = player->GetGUID();
        _activeQuestId = quest->GetQuestId();
        me->setActive(true);
        me->RemoveFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_QUESTGIVER);
        _events.ScheduleEvent(EVENT_SAY_REMEMBER, 1ms);
        _events.ScheduleEvent(announceEvent, announceDelay);
        _events.ScheduleEvent(EVENT_ENCOUNTER_TIMEOUT, 15min);
    }

    void SummonedCreatureDies(Creature* summon, Unit* killer) override
    {
        // Ignore a boss left over from an aborted encounter
        if (summon->GetGUID() != _bossGUID)
            return;

        // Summon has been defeated. Enable Questgiver and complete quest for killer's group
        summon->DespawnOrUnsummon(3s);

        switch (summon->GetEntry())
        {
            case NPC_HURP_DERP:
                Talk(SAY_HURP_DERP_DEFEATED, killer);
                CompleteQuest(summon, QUEST_ID_COC_THE_BLOODEYE_BRUISER);
                break;
            case NPC_TORG_DRAKEFLAYER:
                Talk(SAY_TORG_DRAKEFLAYER_DEFEATED, killer);
                CompleteQuest(summon, QUEST_ID_COC_THE_DEADLY_DRAGONMAW);
                break;
            case NPC_SULLY_KNEECAPPER:
                Talk(SAY_SULLY_KNEECAPPER_DEFEATED, killer);
                CompleteQuest(summon, QUEST_ID_COC_THE_WAYWARD_WILDHAMMER);
                break;
            case NPC_CADAVER_COLLAGE:
                Talk(SAY_CADAVER_COLLAGE_DEFEATED, killer);
                CompleteQuest(summon, QUEST_ID_COC_CALDERS_CREATION);
                break;
            case NPC_LORD_GEOFFERY_TULVAN:
                Talk(SAY_TULVAN_DEFEATED_1, killer);
                CompleteQuest(summon, QUEST_ID_COC_THE_EARL_OF_EVISCERATION);
                _events.ScheduleEvent(EVENT_TULVAN_OUTRO, 5s);
                break;
            case NPC_EMBERSCAR_THE_DEVOURER:
                Talk(SAY_EMBERSCAR_DEFEATED, killer);
                CompleteQuest(summon, QUEST_ID_COC_THE_TWILIGHT_TERROR);
                break;
            default:
                break;
        }

        _events.CancelEvent(EVENT_ENCOUNTER_TIMEOUT);
        ResetEncounter();
    }

    void SummonedCreatureDespawn(Creature* summon) override
    {
        // Summon has entered evade mode. Fail quest and reset quest giver
        if (summon->GetGUID() != _bossGUID)
            return;

        if (summon->IsAlive())
        {
            switch (summon->GetEntry())
            {
                case NPC_HURP_DERP:
                    FailQuest(summon, QUEST_ID_COC_THE_BLOODEYE_BRUISER);
                    break;
                case NPC_TORG_DRAKEFLAYER:
                    FailQuest(summon, QUEST_ID_COC_THE_DEADLY_DRAGONMAW);
                    break;
                case NPC_SULLY_KNEECAPPER:
                    FailQuest(summon, QUEST_ID_COC_THE_WAYWARD_WILDHAMMER);
                    break;
                case NPC_CADAVER_COLLAGE:
                    if (summon->IsHovering())
                    {
                        CompleteQuest(summon, QUEST_ID_COC_CALDERS_CREATION);
                        Talk(SAY_CADAVER_COLLAGE_DEFEATED, ObjectAccessor::GetUnit(*me, _playerGUID));
                    }
                    else
                        FailQuest(summon, QUEST_ID_COC_CALDERS_CREATION);
                    break;
                case NPC_LORD_GEOFFERY_TULVAN:
                    FailQuest(summon, QUEST_ID_COC_THE_EARL_OF_EVISCERATION);
                    break;
                case NPC_EMBERSCAR_THE_DEVOURER:
                    FailQuest(summon, QUEST_ID_COC_THE_TWILIGHT_TERROR);
                    break;
                default:
                    break;
            }

            _events.CancelEvent(EVENT_ENCOUNTER_TIMEOUT);
            ResetEncounter();
        }
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_SAY_REMEMBER:
                    if (Unit const* player = ObjectAccessor::GetUnit(*me, _playerGUID))
                        Talk(SAY_REMEMBER, player);
                    break;
                case EVENT_ANNOUNCE_BATTLE_1:
                    if (Unit const* player = ObjectAccessor::GetUnit(*me, _playerGUID))
                        Talk(SAY_INTRO_BATTLE_1, player);
                    _events.ScheduleEvent(EVENT_SUMMON_HURP_DERP, 8s);
                    break;
                case EVENT_SUMMON_HURP_DERP:
                    Talk(SAY_START_BATTLE_1);
                    if (Creature* hurpDerp = DoSummon(NPC_HURP_DERP, HurpDerpSpawnPosition))
                    {
                        _bossGUID = hurpDerp->GetGUID();
                        hurpDerp->SetHomePosition(HurpDerpMovePosition);
                        hurpDerp->GetMotionMaster()->MovePoint(POINT_NONE, HurpDerpMovePosition);
                    }
                    else
                        AbortEncounter();
                    break;
                case EVENT_ANNOUNCE_BATTLE_2_ALLIANCE:
                    if (Unit const* player = ObjectAccessor::GetUnit(*me, _playerGUID))
                        Talk(SAY_INTRO_BATTLE_2_ALLIANCE, player);
                    _events.ScheduleEvent(EVENT_SUMMON_TORG_DRAKEFLAYER, 6s);
                    break;
                case EVENT_SUMMON_TORG_DRAKEFLAYER:
                    if (Creature* torg = DoSummon(NPC_TORG_DRAKEFLAYER, TorgDrakeflayerSpawnPosition))
                    {
                        _bossGUID = torg->GetGUID();
                        torg->SetHomePosition(TorgDrakeflayerJumpPosition);
                        torg->GetMotionMaster()->MoveJump(TorgDrakeflayerJumpPosition, 11.5f, 16.f, POINT_ID_TORG_DRAKEFLAYER_INTRO);
                    }
                    else
                        AbortEncounter();
                    break;
                case EVENT_ANNOUNCE_BATTLE_2_HORDE:
                    if (Unit const* player = ObjectAccessor::GetUnit(*me, _playerGUID))
                        Talk(SAY_INTRO_BATTLE_2_HORDE, player);
                    _events.ScheduleEvent(EVENT_SUMMON_SULLY_KNEECAPPER, 6s);
                    break;
                case EVENT_SUMMON_SULLY_KNEECAPPER:
                    Talk(SAY_START_BATTLE_2_HORDE);
                    if (Creature* sully = DoSummon(NPC_SULLY_KNEECAPPER, SullyKneecapperSpawnPosition))
                        _bossGUID = sully->GetGUID();
                    else
                        AbortEncounter();
                    break;
                case EVENT_ANNOUNCE_BATTLE_3:
                    if (Unit const* player = ObjectAccessor::GetUnit(*me, _playerGUID))
                        Talk(SAY_INTRO_BATTLE_3, player);
                    _events.ScheduleEvent(EVENT_SUMMON_CADAVER_COLLAGE, 8s + 500ms);
                    break;
                case EVENT_SUMMON_CADAVER_COLLAGE:
                    Talk(SAY_START_BATTLE_3);
                    if (Creature* collage = DoSummon(NPC_CADAVER_COLLAGE, CadaverCollageSpawnPosition))
                        _bossGUID = collage->GetGUID();
                    else
                        AbortEncounter();
                    break;
                case EVENT_ANNOUNCE_BATTLE_4:
                    if (Unit const* player = ObjectAccessor::GetUnit(*me, _playerGUID))
                        Talk(SAY_INTRO_BATTLE_4, player);
                    _events.ScheduleEvent(EVENT_SUMMON_LORD_GEOFFERY_TULVAN, 8s);
                    break;
                case EVENT_SUMMON_LORD_GEOFFERY_TULVAN:
                    if (Creature* tulvan = DoSummon(NPC_LORD_GEOFFERY_TULVAN, TulvanSpawnPosition))
                    {
                        _bossGUID = tulvan->GetGUID();
                        tulvan->SetHomePosition(HurpDerpMovePosition);
                    }
                    else
                        AbortEncounter();
                    break;
                case EVENT_TULVAN_OUTRO:
                    Talk(SAY_TULVAN_DEFEATED_2);
                    break;
                case EVENT_ANNOUNCE_BATTLE_5:
                    if (Unit const* player = ObjectAccessor::GetUnit(*me, _playerGUID))
                        Talk(SAY_INTRO_BATTLE_5, player);
                    _events.ScheduleEvent(EVENT_SUMMON_EMBERSCAR_THE_DEVOURER, 8s);
                    break;
                case EVENT_SUMMON_EMBERSCAR_THE_DEVOURER:
                    Talk(SAY_START_BATTLE_5);
                    if (Creature* emberscar = DoSummon(NPC_EMBERSCAR_THE_DEVOURER, EmberscarSpawnPosition))
                    {
                        _bossGUID = emberscar->GetGUID();
                        emberscar->SetHomePosition(EmberscarJumpPosition);
                        emberscar->GetMotionMaster()->MoveJump(EmberscarJumpPosition, 11.5f, 16.f, POINT_ID_EMBERSCAR_INTRO);
                    }
                    else
                        AbortEncounter();
                    break;
                case EVENT_ENCOUNTER_TIMEOUT:
                    AbortEncounter();
                    break;
                default:
                    break;
            }
        }
    }

private:
    EventMap _events;
    ObjectGuid _playerGUID;
    uint32 _activeQuestId;
    ObjectGuid _bossGUID;

    void ResetEncounter()
    {
        me->setActive(false);
        me->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_QUESTGIVER);
        _playerGUID.Clear();
        _bossGUID.Clear();
        _activeQuestId = 0;
    }

    void AbortEncounter()
    {
        if (_activeQuestId)
            FailQuest(me, _activeQuestId);

        // Remove the boss still standing in the arena (timeout): its despawn is ignored once _bossGUID is cleared
        ObjectGuid bossGUID = _bossGUID;
        _events.Reset();
        ResetEncounter();
        if (Creature* boss = ObjectAccessor::GetCreature(*me, bossGUID))
            boss->DespawnOrUnsummon();
    }

    void CompleteQuest(Creature const* defeatedBoss, uint32 questId)
    {
        Player* player = ObjectAccessor::GetPlayer(*me, _playerGUID);
        if (!player)
            return;

        player->GroupEventHappens(questId, defeatedBoss);
    }

    void FailQuest(Creature* const boss, uint32 questId)
    {
        Player* player = ObjectAccessor::GetPlayer(*me, _playerGUID);
        if (!player)
            return;

        if (Group* group = player->GetGroup())
        {
            for (GroupReference* itr = group->GetFirstMember(); itr != nullptr; itr = itr->next())
            {
                Player* member = itr->GetSource();
                if (member && member->IsAtGroupRewardDistance(boss) && !member->GetCorpse())
                    member->FailQuest(questId);
            }
        }
        else
            player->FailQuest(questId);
    }
};

// 94999 - Grab Targetting
class spell_th_grab_targeting : public SpellScript
{
    void FilterTargets(std::list<WorldObject*>& targets)
    {
        targets.remove_if([this](WorldObject const* target)
        {
            Unit const* unit = target->ToUnit();
            return (!unit || !unit->IsInCombatWith(GetCaster()));
        });

        if (targets.size() > 1)
            Trinity::Containers::RandomResize(targets, 1);
    }

    void HandleDummyEffect(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        caster->CastSpell(GetHitUnit(), GetEffectValue(), true);
    }

    void Register() override
    {
        OnObjectAreaTargetSelect.Register(&spell_th_grab_targeting::FilterTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        OnEffectHitTarget.Register(&spell_th_grab_targeting::HandleDummyEffect, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

std::array<Position, 2> ChargeDestinations =
{
    Position(-4204.6f, -5180.2f, -8.61639f),
    Position(-4194.45f, -5104.34f, -7.22446f)
};

// 88540 - Charge
class spell_th_charge : public SpellScript
{
    void SetDest(SpellDestination& dest)
    {
        // While the target type indicates a nearby entry target, there is no sniffable unit target at given coordinates.
        dest.Relocate(Trinity::Containers::SelectRandomContainerElement(ChargeDestinations));
    }

    void Register() override
    {
        OnDestinationTargetSelect.Register(&spell_th_charge::SetDest, EFFECT_0, TARGET_DEST_NEARBY_ENTRY);
    }
};

enum BrawlerExplosion
{
    SPELL_PLAGUE_EXPLOSION  = 88614,
    SPELL_BRAWLER_PARTS_00  = 87706,
    SPELL_BRAWLER_PARTS_01  = 87708,
    SPELL_BRAWLER_PARTS_02  = 87711
};

std::array<uint32, 3> BrawlerPartsSpells
{
    SPELL_BRAWLER_PARTS_00,
    SPELL_BRAWLER_PARTS_01,
    SPELL_BRAWLER_PARTS_02
};

// 87705 - Brawler Explosion
class spell_th_brawler_explosion : public SpellScript
{
    bool Validate(SpellInfo const* /*spell*/) override
    {
        return ValidateSpellInfo(
            {
                SPELL_PLAGUE_EXPLOSION,
                SPELL_BRAWLER_PARTS_00,
                SPELL_BRAWLER_PARTS_01,
                SPELL_BRAWLER_PARTS_02
            });
    }

    void HandleScriptEffect(SpellEffIndex /*effIndex*/)
    {
        Unit* target = GetHitUnit();
        for (uint8 i = 0; i < BrawlerPartsSpells.size(); ++i)
            for (uint8 j = 0; j < 2; j++)
                target->CastSpell(target, BrawlerPartsSpells[i], true);

        target->CastSpell(target, SPELL_PLAGUE_EXPLOSION);
    }

    void Register() override
    {
        OnEffectHitTarget.Register(&spell_th_brawler_explosion::HandleScriptEffect, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// 90449 - Poison
class spell_th_poison : public AuraScript
{
    void HandlePeriodic(AuraEffect const* aurEff)
    {
        PreventDefaultAction();
        if (Unit* target = GetTarget())
        {
            uint32 triggerSpell = GetSpellInfo()->Effects[EFFECT_0].TriggerSpell;
            int32 radius = int32(166.66f * aurEff->GetTickNumber());
            target->CastSpell(nullptr, triggerSpell, CastSpellExtraArgs(aurEff).SetOriginalCaster(target->GetGUID()).AddSpellMod(SPELLVALUE_RADIUS_MOD, radius));
        }
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_th_poison::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
    }
};
}

void AddSC_twilight_highlands()
{
    using namespace TwilightHighlands;
    RegisterCreatureAI(npc_th_gurgthock);
    RegisterSpellScript(spell_th_grab_targeting);
    RegisterSpellScript(spell_th_charge);
    RegisterSpellScript(spell_th_brawler_explosion);
    RegisterSpellScript(spell_th_poison);
}
