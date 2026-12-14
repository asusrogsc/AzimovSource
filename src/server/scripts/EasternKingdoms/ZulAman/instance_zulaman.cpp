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
#include "GameObject.h"
#include "InstanceScript.h"
#include "Map.h"
#include "ScriptedCreature.h"
#include "MotionMaster.h"
#include "zulaman.h"
#include "zulaman_rc1_logic.h"
#include "GameTime.h"
#include "Player.h"
#include "Log.h"
#include <array>
#include <limits>

namespace ZulAman
{
ObjectData const creatureData[] =
{
    { BOSS_AKILZON,                     DATA_ALKILZON                   },
    { BOSS_NALORAKK,                    DATA_NALORAKK                   },
    { BOSS_JANALAI,                     DATA_JANALAI                    },
    { BOSS_HALAZZI,                     DATA_HALAZZI                    },
    { BOSS_HEXLORD_MALACRASS,           DATA_HEXLORD_MALACRASS          },
    { BOSS_DAAKARA,                     DATA_DAAKARA                    },
    { NPC_VOLJIN,                       DATA_VOLJIN                     },
    { NPC_HEXLORD_MALACRASS_TRIGGER,    DATA_HEXLORD_MALACRASS_TRIGGER  },
    { 52941, DATA_PRISONER_BASE + 0 },
    { 52939, DATA_PRISONER_BASE + 1 },
    { 52943, DATA_PRISONER_BASE + 2 },
    { 52945, DATA_PRISONER_BASE + 3 },
    { 0, 0 } // END
};

ObjectData const gameobjectData[] =
{
    { GO_STRANGE_GONG,                  DATA_STRANGE_GONG               },
    { GO_MASSIVE_GATE,                  DATA_MASSIVE_GATE               },
    { 187378, DATA_CAGE_BASE + 0 },
    { 187377, DATA_CAGE_BASE + 1 },
    { 187379, DATA_CAGE_BASE + 2 },
    { 187380, DATA_CAGE_BASE + 3 },
    { 187021, DATA_REWARD_BASE + 0 },
    { 186648, DATA_REWARD_BASE + 1 },
    { 186667, DATA_REWARD_BASE + 2 },
    { 186672, DATA_REWARD_BASE + 3 },
    { 0, 0 } // END
};

DoorData const doorData[] =
{
    { GO_DOODAD_ZULAMAN_WIND_DOOR,      DATA_ALKILZON,      DOOR_TYPE_ROOM  },
    { 186859, DATA_JANALAI, DOOR_TYPE_ROOM },
    { 186304, DATA_HALAZZI, DOOR_TYPE_ROOM },
    { 186303, DATA_HALAZZI, DOOR_TYPE_PASSAGE },
    { 186305, DATA_ALKILZON, DOOR_TYPE_PASSAGE },
    { 186305, DATA_NALORAKK, DOOR_TYPE_PASSAGE },
    { 186305, DATA_JANALAI, DOOR_TYPE_PASSAGE },
    { 186305, DATA_HALAZZI, DOOR_TYPE_PASSAGE },
    { 186305, DATA_HEXLORD_MALACRASS, DOOR_TYPE_ROOM },
    { 186306, DATA_HEXLORD_MALACRASS, DOOR_TYPE_PASSAGE },
    { 0, 0, DOOR_TYPE_ROOM } // END
};

enum HexlordMalacrassTriggerTexts
{
    SAY_SPEEDRUN_STARTED = 0
};

Position const AmanishiGuardianDistanceCheckPos = { 120.223f, 1585.766f, 43.43f  };
Position const AmanishiSavageDistanceCheckPos   = { 122.176f, 1528.203f, 21.233f };

class instance_zulaman : public InstanceMapScript
{
public:
    instance_zulaman() : InstanceMapScript(ZulAmanScriptName, 568) { }

    struct instance_zulaman_InstanceScript : public InstanceScript
    {
        instance_zulaman_InstanceScript(InstanceMap* map) : InstanceScript(map)
        {
            SetHeaders(DataHeader);
            SetBossNumber(EncounterCount);
            LoadObjectData(creatureData, gameobjectData);
            LoadDoorData(doorData);
            _savagesAtGateTriggered = false;
        }

        static uint64 Now() { return uint64(GameTime::GetGameTime()); }

        uint32 CompletedMask() const
        {
            uint32 mask = 0;
            for (uint32 i = 0; i < EncounterCount; ++i)
                if (GetBossState(i) == DONE)
                    mask |= 1u << i;
            return mask;
        }

        // Validate the WHOLE save before calling the PIN base parser, whose
        // integer extraction assumes well-formed input. No partial state load.
        void Load(char const* data) override
        {
            if (!data)
                return;
            std::istringstream probe(data);
            char z = 0, a = 0;
            bool valid = bool(probe >> z >> a) && z == 'Z' && a == 'A';
            uint32 doneMask = 0;
            for (uint32 i = 0; valid && i < EncounterCount; ++i)
            {
                uint64 state = 0;
                valid = RC1::UnsignedToken(probe, state) && state <= SPECIAL;
                if (valid && state == DONE)
                    doneMask |= 1u << i;
            }
            RC1::SpeedRun parsed;
            valid = valid && parsed.Read(probe, doneMask, Now());
            if (!valid)
            {
                _run = RC1::SpeedRun{};
                _run.state = RC1::RunFailed;
                TC_LOG_ERROR("scripts", "ZUL_AMAN_RC1: invalid save rejected for instance %u; no rescue or reward inferred.", instance->GetInstanceId());
                return;
            }
            _loading = true;
            InstanceScript::Load(data);
            _loading = false;
            RefreshRun(false);
            RefreshScene();
        }

        void OnPlayerEnter(Player* player) override
        {
            RefreshRun(true);
            player->SendUpdateWorldState(WORLD_STATE_ZULAMAN_TIMER_ENABLED, _run.state == IN_PROGRESS);
            player->SendUpdateWorldState(WORLD_STATE_ZULAMAN_TIMER, _run.Minutes(Now()));
        }

        bool CheckRequiredBosses(uint32 bossId, Player const* player = nullptr) const override
        {
            return _SkipCheckRequiredBosses(player) || RC1::Prerequisites(bossId, CompletedMask());
        }

        void RefreshScene()
        {
            for (uint32 i = 0; i < 4; ++i)
            {
                bool saved = (_run.rescued & (1u << i)) != 0;
                bool freed = (_run.freed & (1u << i)) != 0;
                if (Creature* prisoner = GetCreature(DATA_PRISONER_BASE + i))
                {
                    prisoner->SetReactState(REACT_PASSIVE);
                    prisoner->SetImmuneToPC(true);
                    prisoner->SetImmuneToNPC(true);
                    if (_run.state == FAIL && !saved)
                    {
                        prisoner->RemoveFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
                        prisoner->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);
                        prisoner->SetStandState(UNIT_STAND_STATE_DEAD);
                        if (!prisoner->HasAura(42726))
                            prisoner->CastSpell(prisoner, 42726, true);
                    }
                    else
                    {
                        prisoner->RemoveAurasDueToSpell(42726);
                        prisoner->SetStandState(freed ? UNIT_STAND_STATE_STAND : UNIT_STAND_STATE_KNEEL);
                        prisoner->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);
                        if (saved && !freed)
                            prisoner->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
                        else
                            prisoner->RemoveFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
                    }
                }
                if (GameObject* cage = GetGameObject(DATA_CAGE_BASE + i))
                    cage->SetGoState(freed ? GO_STATE_ACTIVE : GO_STATE_READY);
                if (GameObject* reward = GetGameObject(DATA_REWARD_BASE + i))
                {
                    bool accessible = _run.RewardAvailable(i) || (_liveRewards & (1u << i));
                    reward->SetLootMode(accessible ? 1 : 0);
                    if (accessible)
                        reward->RemoveFlag(GAMEOBJECT_FLAGS, GO_FLAG_NOT_SELECTABLE | GO_FLAG_LOCKED);
                    else
                        reward->SetFlag(GAMEOBJECT_FLAGS, GO_FLAG_NOT_SELECTABLE);
                    // Never set GO_READY/respawn a consumed chest: native loot owns it.
                }
            }
        }

        void RefreshRun(bool saveExpiry)
        {
            uint64 now = Now();
            if (_run.Tick(now))
            {
                RefreshScene();
                if (saveExpiry)
                    SaveToDB();
            }
            uint32 minutes = _run.Minutes(now);
            if (_lastMinutes != minutes || _lastState != _run.state)
            {
                DoUpdateWorldState(WORLD_STATE_ZULAMAN_TIMER_ENABLED, _run.state == IN_PROGRESS);
                DoUpdateWorldState(WORLD_STATE_ZULAMAN_TIMER, minutes);
                _lastMinutes = minutes;
                _lastState = _run.state;
            }
        }

        void OnCreatureCreate(Creature* creature) override
        {
            InstanceScript::OnCreatureCreate(creature);
            RefreshScene();

            switch (creature->GetEntry())
            {
                case NPC_AMANISHI_GUARDIAN:
                    if (creature->GetExactDist2d(AmanishiGuardianDistanceCheckPos) < 30.0f)
                        _amanishiGuardianGUIDs.push_back(creature->GetGUID());
                    break;
                case NPC_AMANISHI_SAVAGE:
                    if (creature->GetExactDist2d(AmanishiSavageDistanceCheckPos) < 100.0f)
                        _amanishiSavageGUIDs.push_back(creature->GetGUID());
                    break;
                case 24338:
                case 52827:
                    if (Creature* boss = GetCreature(DATA_HEXLORD_MALACRASS))
                        if (boss->IsAIEnabled())
                            boss->AI()->JustSummoned(creature);
                    break;
                case NPC_AMANI_DRAGONHAWK_HATCHLING:
                    if (Creature* janalai = GetCreature(DATA_JANALAI))
                        if (janalai->IsAIEnabled())
                            janalai->AI()->JustSummoned(creature);
                    break;
                default:
                    break;
            }
        }

        void OnGameObjectCreate(GameObject* go) override
        {
            InstanceScript::OnGameObjectCreate(go);
            RefreshScene();

            switch (go->GetEntry())
            {
                case 186668:
                case 186669:
                case 186670:
                    // SUMMON_OBJECT_WILD does not register an owner in this PIN.
                    // Associate only the three dynamic Malacrass trap spells, never a DB GO.
                    if (!go->GetSpawnId() && GetBossState(DATA_HEXLORD_MALACRASS) == IN_PROGRESS
                        && (go->GetSpellId() == 43444 || go->GetSpellId() == 43447 || go->GetSpellId() == 43449))
                        if (Creature* boss = GetCreature(DATA_HEXLORD_MALACRASS))
                        {
                            boss->AddGameObject(go);
                            go->SetFaction(boss->GetFaction());
                        }
                    break;
                case GO_MASSIVE_GATE:
                    if (_run.state != NOT_STARTED)
                        go->SetGoState(GO_STATE_ACTIVE);
                    break;
                default:
                    break;
            }
        }

        void SetData(uint32 type, uint32 data) override
        {
            switch (type)
            {
                case DATA_ZULAMAN_SPEEDRUN_STATE:
                    if (data == IN_PROGRESS && _run.Start(Now(), CompletedMask()))
                    {
                        if (Creature* trigger = GetCreature(DATA_HEXLORD_MALACRASS_TRIGGER))
                            if (trigger->IsAIEnabled())
                                trigger->AI()->Talk(SAY_SPEEDRUN_STARTED);
                        RefreshRun(false);
                        RefreshScene();
                        SaveToDB();
                    }
                    break;
                case DATA_FREE_PRISONER:
                    RefreshRun(true);
                    if (_run.Free(data))
                    {
                        RefreshScene();
                        SaveToDB();
                    }
                    break;
                case DATA_BEGIN_REWARD:
                    if (_run.ConsumeReward(data))
                    {
                        _liveRewards |= 1u << data;
                        RefreshScene();
                        SaveToDB(); // native group loot remains usable during this load
                    }
                    break;
                case DATA_END_REWARD:
                    if (data < 4)
                    {
                        _liveRewards &= ~(1u << data);
                        RefreshScene();
                    }
                    break;
                case DATA_SYNC_RESCUE_SCENE:
                    RefreshRun(true);
                    RefreshScene();
                    break;
                case DATA_TRIGGER_AMANISHI_GUARDIANS:
                    for (ObjectGuid guid : _amanishiGuardianGUIDs)
                    {
                        if (Creature* guardian = instance->GetCreature(guid))
                            if (guardian->IsAIEnabled())
                                guardian->AI()->DoAction(ACTION_ALERT_AMANISHI_GUARDIANS);
                    }
                    break;
                case DATA_TRIGGER_AMANISHI_SAVAGES:
                    if (_savagesAtGateTriggered)
                        return;
                    for (ObjectGuid guid : _amanishiSavageGUIDs)
                    {
                        if (Creature* savage = instance->GetCreature(guid))
                            savage->GetMotionMaster()->MovePath(savage->GetSpawnId() * 10, false);
                    }
                    _savagesAtGateTriggered = true;
                    break;
                default:
                    break;
            }
        }

        uint32 GetData(uint32 type) const override
        {
            switch (type)
            {
                case DATA_ZULAMAN_SPEEDRUN_STATE:
                    return _run.state;
                case DATA_RESCUED_MASK:
                    return _run.rescued;
                case DATA_FREED_MASK:
                    return _run.freed;
                case DATA_BEAR_REWARD_AVAILABLE:
                    return _run.RewardAvailable();
                case DATA_BEAR_REWARD_CONSUMED:
                    return (_run.consumed & 8u) != 0;
                case DATA_REWARD_OPENED_MASK:
                    return _run.consumed;
                default:
                    break;
            }

            return 0;
        }

        bool SetBossState(uint32 type, EncounterState state) override
        {
            RC1::SpeedRun previous = _run;
            bool transition = !_loading && type < EncounterCount && state == DONE
                && GetBossState(type) != DONE && GetBossState(type) != TO_BE_DECIDED;
            if (transition)
                _run.AvatarDone(type, Now());
            // Base SaveToDB must already see the updated rescue/bonus state.
            if (!InstanceScript::SetBossState(type, state))
            {
                _run = previous;
                return false;
            }
            if (transition)
            {
                RefreshRun(false);
                RefreshScene();
                SaveToDB(); // Save extras AFTER the base saves its boss transition.
            }
            return true;
        }

        void ProcessEvent(WorldObject* /*obj*/, uint32 eventId, WorldObject* /*invoker*/) override
        {
            switch (eventId)
            {
                case EVENT_RIUAL_OF_POWER:
                    if (Creature* voljin = GetCreature(DATA_VOLJIN))
                        if (voljin->IsAIEnabled())
                            voljin->AI()->DoAction(ACTION_OPEN_MASSIVE_GATES);
                    break;
                default:
                    break;
            }
        }

        void Update(uint32 diff) override
        {
            if (diff < _refreshTimer)
            {
                _refreshTimer -= diff;
                return;
            }
            _refreshTimer = 1000;
            RefreshRun(true); // wall-clock deadline; large diffs cannot lose ticks
        }

        void WriteSaveDataMore(std::ostringstream& data) override
        {
            _run.Write(data, Now());
        }

        void ReadSaveDataMore(std::istringstream& data) override
        {
            if (!_run.Read(data, CompletedMask(), Now()))
            {
                _run = RC1::SpeedRun{};
                _run.state = FAIL; // already prevalidated by Load; defensive fallback
            }
        }

    protected:
        RC1::SpeedRun _run;
        GuidVector _amanishiGuardianGUIDs;
        GuidVector _amanishiSavageGUIDs;
        uint32 _refreshTimer = 1000;
        uint32 _lastMinutes = std::numeric_limits<uint32>::max();
        uint32 _lastState = std::numeric_limits<uint32>::max();
        bool _savagesAtGateTriggered;
        bool _loading = false;
        uint32 _liveRewards = 0; // never persisted: reopening after reload fails closed
    };

    InstanceScript* GetInstanceScript(InstanceMap* map) const override
    {
        return new instance_zulaman_InstanceScript(map);
    }
};
}

void AddSC_instance_zulaman()
{
    using namespace ZulAman;
    new instance_zulaman();
}
