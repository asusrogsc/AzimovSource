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
#include "AreaBoundary.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "CreatureTextMgr.h"
#include "Log.h"
#include "TemporarySummon.h"
#include "shannox_mechanics.h"
#include "firelands_progression.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GameObjectModel.h"
#include "Player.h"
#include "SpellMgr.h"
#include "SpellInfo.h"
#include <cctype>
#include "Containers.h"
#include "EventProcessor.h"
#include "firelands.h"
#include "InstanceScript.h"
#include "Map.h"
#include <algorithm>
#include <sstream>

namespace Firelands
{
ObjectData const creatureData[] =
{
    { BOSS_BETHTILAC,                           DATA_BETHTILAC                          },
    { BOSS_SHANNOX,                             DATA_SHANNOX,                           },
    { BOSS_LORD_RHYOLITH,                       DATA_LORD_RHYOLITH                      },
    { BOSS_ALYSRAZOR,                           DATA_ALYSRAZOR                          },
    { BOSS_BALEROC,                             DATA_BALEROC                            },
    { BOSS_MAJORDOMO_STAGHELM,                  DATA_MAJORDOMO_STAGHELM                 },
    { BOSS_RAGNAROS,                            DATA_RAGNAROS                           },
    { NPC_MOVEMENT_CONTROLLER_LORD_RHYOLITH,    DATA_LORD_RHYOLITH_MOVEMENT_CONTROLLER  },
    { NPC_LEFT_FOOT,                            DATA_LEFT_FOOT                          },
    { NPC_RIGHT_FOOT,                           DATA_RIGHT_FOOT                         },
    { NPC_SULFURAS_SMASH_2,                     DATA_SULFURAS_SMASH                     },
    { NPC_SULFURAS_HAND_OF_RAGNAROS,            DATA_SULFURAS_HAND_OF_RAGNAROS          },
    { NPC_ARCHDRUID_HAMUUL_RUNETOTEM,           DATA_ARCHDRUID_HAMUUL_RUNETOTEM         },
    { NPC_DREADFLAME,                           DATA_DREADFLAME_CONTROLLER              },
    { NPC_CENARIUS,                             DATA_CENARIUS                           },
    { 0,                                        0,                                      } // END
};

ObjectData const gameObjectData[] =
{
    { GO_RAGNAROS_PLATFORM,     DATA_RAGNAROS_PLATFORM },
    { 0,                        0                       } // END
};

// Confirmed by the user's two Sulfuron Keep screenshots. Do NOT control every
// 208873: only these existing DB spawns may join Majordomo's passage doors.
uint32 constexpr RagnarosAccessFirewallEntry = 208873;

bool IsRagnarosAccessFirewall(GameObject const* go)
{
    if (go->GetEntry() != RagnarosAccessFirewallEntry)
        return false;
    uint32 const spawn = go->GetSpawnId();
    if (spawn != 200163 && spawn != 200169)
        return false;

    float const dx = go->GetPositionX() - (spawn == 200163 ? 690.820007f : 791.586975f);
    float const dy = go->GetPositionY() - (spawn == 200163 ? -60.050400f : -59.375000f);
    float const dz = go->GetPositionZ() - 86.310997f;
    bool const valid = go->GetMapId() == 720 && dx * dx + dy * dy + dz * dz <= 4.0f
        && go->GetGoType() == GAMEOBJECT_TYPE_DOOR && go->GetAIName().empty() && go->GetScriptId() == 0;
    if (!valid)
        TC_LOG_ERROR("scripts", "[RAGNAROS ACCES RC1] Fire wall spawn %u not registered: unexpected map/position/type/AI (map=%u type=%u AI=%s script=%u). Object left untouched.",
            spawn, go->GetMapId(), uint32(go->GetGoType()), go->GetAIName().c_str(), go->GetScriptId());
    return valid;
}

DoorData const doorData[] =
{
    // Azimov : le pont 209255 n'est pas une porte, il reste dans son etat de spawn (sniff : 1 = present)
    //{ GO_LORD_RHYOLITH_BRIDGE,  DATA_LORD_RHYOLITH,         DOOR_TYPE_ROOM      },
    { GO_BETH_TILAC_DOOR,       DATA_BETHTILAC,             DOOR_TYPE_ROOM      },
    //{GO_BALEROC_FIREWALL,      DATA_BALEROC,               DOOR_TYPE_ROOM      },
    { GO_MAJORDOMO_FIREWALL,    DATA_MAJORDOMO_STAGHELM,    DOOR_TYPE_PASSAGE   },
    { RagnarosAccessFirewallEntry, DATA_MAJORDOMO_STAGHELM, DOOR_TYPE_PASSAGE   }, // GUID-filtered in OnGameObjectCreate
    { GO_RAGNAROS_DOOR,         DATA_RAGNAROS,              DOOR_TYPE_ROOM      },
    { 0,                        0,                          DOOR_TYPE_ROOM      }, //END
};

enum Spells
{
    SPELL_MAGMA = 108773
};

BossBoundaryData const boundaries =
{
    { DATA_LORD_RHYOLITH,  new CircleBoundary(Position(-371.577393f, -318.680725f), 60.f) }
};

class DelayedAttackStartEvent : public BasicEvent
{
public:
    DelayedAttackStartEvent(Creature* owner) : _owner(owner) {}

    bool Execute(uint64 /*e_time*/, uint32 /*p_time*/) override
    {
        _owner->AI()->DoZoneInCombat(_owner);
        return true;
    }

private:
    Creature* _owner;
};

enum MajordomoStaghelmActions
{
    ACTION_BALEROC_DIED             = 2, // Action 0 and 1 used by encounter
    ACTION_DRUID_OF_THE_FLAME_DIED  = 3
};

enum Events
{
    EVENT_RESPAWN_MAJORDOMO_STAGHELM = 1,
    EVENT_SHANNOX_PROGRESS,
    EVENT_SHANNOX_INTRO,
    EVENT_PROGRESSION_SYNC,
    EVENT_BRIDGE_VISUAL,
    EVENT_BRIDGE_SOUND,
    EVENT_BRIDGE_COMPLETE
};

Position const MajordomoStaghelmSpawnPosition   = { 570.2274f, -61.82986f,  90.42272f, 3.1415927f };
Position const MajordomoStaghelmRespawnPosition = { 523.4965f, -61.987846f, 83.94701f, 3.1415927f };

// Azimov: persistent unlock, three horns, then map-wide introduction.
Position const ShannoxSpawnPosition = { -174.85141f, -301.9227f, 57.909206f, 1.536032f };
uint32 const ShannoxAreas[] = { 5764, 5765, 5766, 5771, 5791, 5821 };
uint32 const NPC_SHANNOX_RIPLIMB  = 53694;
uint32 const NPC_SHANNOX_RAGEFACE = 53695;

class instance_firelands : public InstanceMapScript
{
    public:
        instance_firelands() : InstanceMapScript(FirelandsScriptName, 720) { }

        struct instance_firelands_InstanceScript : public InstanceScript
        {
            instance_firelands_InstanceScript(InstanceMap* map) : InstanceScript(map), _firstRagnarosSpawn(true)
            {
                SetHeaders(DataHeader);
                SetBossNumber(EncounterCount);
                LoadObjectData(creatureData, gameObjectData);
                LoadDoorData(doorData);
                LoadBossBoundaries(boundaries);
            }

            void Create() override
            {
                InstanceScript::Create();
                instance->SummonCreature(BOSS_MAJORDOMO_STAGHELM, MajordomoStaghelmSpawnPosition);
            }

            void Load(char const* data) override
            {
                InstanceScript::Load(data);
                if (GetBossState(DATA_MAJORDOMO_STAGHELM) != DONE)
                    instance->SummonCreature(BOSS_MAJORDOMO_STAGHELM, MajordomoStaghelmSpawnPosition);
                _events.RescheduleEvent(EVENT_SHANNOX_PROGRESS, 500);
                _events.RescheduleEvent(EVENT_PROGRESSION_SYNC, 1);
            }

            void OnPlayerEnter(Player* /*player*/) override
            {
                _events.RescheduleEvent(EVENT_SHANNOX_PROGRESS, 500);
                _events.RescheduleEvent(EVENT_PROGRESSION_SYNC, 1);
            }

            void ReadSaveDataMore(std::istringstream& data) override
            {
                // Old SHX2 intro flags may themselves come from a migrated
                // bare kill counter. Neither is proof of a successful spawn.
                // Preserve Shannox's own format/intro behavior, but migrate the
                // gate only from DONE; otherwise observe a real summon. FLP1
                // retains the reliable appearance latch for subsequent loads.
                _shannox.Read(data);
                _progression.Read(data,
                    GetBossState(DATA_SHANNOX) == DONE,
                    FirstFiveBossesDone(),
                    GetBossState(DATA_MAJORDOMO_STAGHELM) == DONE || GetBossState(DATA_RAGNAROS) == DONE);
            }

            void WriteSaveDataMore(std::ostringstream& data) override
            {
                _shannox.Write(data);
                _progression.Write(data);
            }

            Creature* GetShannoxHornSpeaker()
            {
                if (Creature* controller = instance->GetCreature(_shannoxControllerGUID))
                    return controller;
                if (Creature* controller = instance->SummonCreature(Shannox::ControllerEntry, ShannoxSpawnPosition))
                {
                    _shannoxControllerGUID = controller->GetGUID();
                    controller->SetReactState(REACT_PASSIVE);
                    controller->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE);
                    controller->SetDisplayId(11686);
                    return controller;
                }
                return nullptr;
            }

            void TrySummonShannox()
            {
                if (GetBossState(DATA_SHANNOX) == DONE)
                    return;
                // Wait for an audience; rejoining an unlocked instance must
                // recreate its patrol, not leave a permanently empty raid.
                if (instance->GetPlayers().isEmpty())
                {
                    _events.RescheduleEvent(EVENT_SHANNOX_PROGRESS, 5000);
                    return;
                }
                if (_shannox.HornsPlayed < Shannox::HornStageForKills(_shannox.Kills))
                {
                    if (Creature* controller = GetShannoxHornSpeaker())
                    {
                        if (sCreatureTextMgr->TextExist(Shannox::ControllerEntry, 0))
                            sCreatureTextMgr->SendChat(controller, 0, nullptr, CHAT_MSG_RAID_BOSS_EMOTE,
                                LANG_UNIVERSAL, TEXT_RANGE_MAP, Shannox::HornSound);
                        else
                        {
                            sCreatureTextMgr->SendSound(controller, Shannox::HornSound,
                                CreatureTextSoundType::DirectSound, CHAT_MSG_RAID_BOSS_EMOTE,
                                nullptr, TEXT_RANGE_MAP, TEAM_OTHER, false);
                            TC_LOG_ERROR("scripts", "Shannox: creature_text 53910/0 missing; apply RC1 world SQL.");
                        }
                        ++_shannox.HornsPlayed;
                        SaveToDB();
                    }
                    else
                        TC_LOG_ERROR("scripts", "Shannox: cannot summon horn controller 53910; retrying.");
                    // Space warnings even when AoE kills cross multiple stages.
                    _events.RescheduleEvent(EVENT_SHANNOX_PROGRESS, 3500);
                    return;
                }
                if (_shannox.Kills < Shannox::TrashRequired)
                    return;
                if (Creature* shannox = instance->GetCreature(_shannoxGUID))
                {
                    if (shannox->IsAlive())
                    {
                        UnlockBalerocGate();
                        if (!_shannox.IntroPlayed)
                            _events.RescheduleEvent(EVENT_SHANNOX_INTRO, 1500);
                    }
                    return;
                }

                if (Creature* shannox = instance->SummonCreature(BOSS_SHANNOX, ShannoxSpawnPosition))
                {
                    _shannoxGUID = shannox->GetGUID();
                    UnlockBalerocGate();
                    if (!_shannox.IntroPlayed)
                        _events.RescheduleEvent(EVENT_SHANNOX_INTRO, 1500);
                }
                else
                {
                    // No premature "summoned" latch: a failed spawn is retryable.
                    TC_LOG_ERROR("scripts", "Shannox: summon failed after unlock; retrying in 5 seconds.");
                    _events.RescheduleEvent(EVENT_SHANNOX_PROGRESS, 5000);
                }
            }

            void CountShannoxTrash(Creature* creature)
            {
                if (_shannox.Kills >= Shannox::TrashRequired || GetBossState(DATA_SHANNOX) == DONE)
                    return;
                if (creature->IsSummon() || !creature->GetSpawnId() || creature->GetCreatureType() == CREATURE_TYPE_CRITTER)
                    return;
                switch (creature->GetEntry())
                {
                    case BOSS_BETHTILAC:
                    case BOSS_LORD_RHYOLITH:
                    case BOSS_ALYSRAZOR:
                    case BOSS_BALEROC:
                    case BOSS_MAJORDOMO_STAGHELM:
                    case BOSS_RAGNAROS:
                    case BOSS_SHANNOX:
                    case NPC_LEFT_FOOT:
                    case NPC_RIGHT_FOOT:
                    case NPC_SHANNOX_RIPLIMB:
                    case NPC_SHANNOX_RAGEFACE:
                    case Shannox::ControllerEntry:
                        return;
                    default:
                        break;
                }
                if (std::find(std::begin(ShannoxAreas), std::end(ShannoxAreas), creature->GetAreaId()) == std::end(ShannoxAreas))
                    return;

                _shannox.RecordKill();
                SaveToDB();
                // Do not call SummonCreature in the trash death callback.
                if (_shannox.HornsPlayed < Shannox::HornStageForKills(_shannox.Kills))
                    _events.RescheduleEvent(EVENT_SHANNOX_PROGRESS, 250);
            }

            void OnCreatureRemove(Creature* creature) override
            {
                if (creature->GetGUID() == _orbGUID)
                    _orbGUID.Clear();
                if (creature->GetGUID() == _bridgeStalkerGUID)
                    _bridgeStalkerGUID.Clear();
                if (creature->GetEntry() == BOSS_SHANNOX)
                {
                    // A rejected duplicate must not erase the real boss GUID.
                    if (creature->GetGUID() != _shannoxGUID)
                        return;
                    _shannoxGUID.Clear();
                    if (GetBossState(DATA_SHANNOX) != DONE && _shannox.Kills >= Shannox::TrashRequired)
                        _events.RescheduleEvent(EVENT_SHANNOX_PROGRESS, 5000);
                }
                if (creature->GetGUID() == _shannoxControllerGUID)
                    _shannoxControllerGUID.Clear();
                InstanceScript::OnCreatureRemove(creature);
            }

            void OnCreatureCreate(Creature* creature) override
            {
                if (creature->GetEntry() == BOSS_SHANNOX)
                {
                    Creature* existing = instance->GetCreature(_shannoxGUID);
                    if (GetBossState(DATA_SHANNOX) == DONE || !creature->IsSummon() ||
                        (existing && existing != creature))
                    {
                        creature->DespawnOrUnsummon(1);
                        return;
                    }
                    _shannoxGUID = creature->GetGUID();
                }
                // The boss owns its dogs; DB-spawned dogs would create doubles.
                if (!creature->IsSummon() && (creature->GetEntry() == NPC_SHANNOX_RIPLIMB ||
                    creature->GetEntry() == NPC_SHANNOX_RAGEFACE))
                {
                    creature->DespawnOrUnsummon(1);
                    return;
                }
                if (creature->GetEntry() == Shannox::ControllerEntry)
                    _shannoxControllerGUID = creature->GetGUID();
                InstanceScript::OnCreatureCreate(creature);
                if (creature->GetEntry() == Progression::OrbEntry && creature->GetSpawnId() == Progression::OrbSpawn &&
                    (_orbGUID.IsEmpty() || !instance->GetCreature(_orbGUID)))
                    _orbGUID = creature->GetGUID();
                if (creature->GetEntry() == Progression::StalkerEntry && creature->GetSpawnId() == Progression::StalkerSpawn &&
                    Progression::Near(creature->GetPositionX(), creature->GetPositionY(), creature->GetPositionZ(),
                        Progression::StalkerX, Progression::StalkerY, Progression::StalkerZ) &&
                    (_bridgeStalkerGUID.IsEmpty() || !instance->GetCreature(_bridgeStalkerGUID)))
                    _bridgeStalkerGUID = creature->GetGUID();
                _events.RescheduleEvent(EVENT_PROGRESSION_SYNC, 1);

                switch (creature->GetEntry())
                {
                    case NPC_SMOULDERING_HATCHLING:
                        // Cannot directly start attacking here as the creature is not yet on map
                        creature->m_Events.AddEvent(new DelayedAttackStartEvent(creature), creature->m_Events.CalculateTime(500));
                        break;
                    case NPC_SULFURAS_SMASH_1:
                    case NPC_LAVA_WAVE:
                    case NPC_SULFURAS_HAND_OF_RAGNAROS:
                    case NPC_MOLTEN_ELEMENTAL:
                    case NPC_BLAZING_HEAT:
                    case NPC_ENTRAPPING_ROOTS:
                    case NPC_CLOUDBURST:
                    case NPC_BREADTH_OF_FROST:
                        if (Creature* ragnaros = GetCreature(DATA_RAGNAROS))
                            if (CreatureAI* ai = ragnaros->AI())
                                ai->JustSummoned(creature);
                        break;
                    case NPC_SPLITTING_BLOW:
                        _splittingBlowGUIDs.push_back(creature->GetGUID());
                        break;
                    case NPC_MAGMA:
                        _magmaGUIDs.push_back(creature->GetGUID());
                        break;
                    default:
                        break;
                }
            }

            bool FirstFiveBossesDone() const
            {
                static_assert(DONE == 3, "Progression save contract requires DONE == 3");
                return Progression::FirstFiveDone({ uint32(GetBossState(DATA_BETHTILAC)),
                    uint32(GetBossState(DATA_LORD_RHYOLITH)), uint32(GetBossState(DATA_SHANNOX)),
                    uint32(GetBossState(DATA_ALYSRAZOR)), uint32(GetBossState(DATA_BALEROC)) });
            }

            void UnlockBalerocGate()
            {
                if (_progression.UnlockGate())
                {
                    SaveToDB();
                    _events.RescheduleEvent(EVENT_PROGRESSION_SYNC, 1);
                }
            }

            void OnGameObjectCreate(GameObject* go) override
            {
                if (go->GetEntry() == RagnarosAccessFirewallEntry)
                {
                    // Keep native object bookkeeping, but register passage-door
                    // behavior only for the two confirmed Sulfuron spawn IDs.
                    AddObject(go, true);
                    if (IsRagnarosAccessFirewall(go))
                    {
                        AddDoor(go, true);
                        TC_LOG_INFO("scripts", "[RAGNAROS ACCES RC1] Instance %u fire wall spawn %u registered: Majordomo=%u, GO state=%u.",
                            instance->GetInstanceId(), go->GetSpawnId(), uint32(GetBossState(DATA_MAJORDOMO_STAGHELM)), uint32(go->GetGoState()));
                    }
                }
                else
                    InstanceScript::OnGameObjectCreate(go);
                if (go->GetEntry() == Progression::GateEntry && go->GetSpawnId() == Progression::GateSpawn &&
                    (_gateGUID.IsEmpty() || !instance->GetGameObject(_gateGUID)))
                {
                    _gateGUID = go->GetGUID();
                    go->SetGoState(_progression.GateOpen ? GO_STATE_ACTIVE : GO_STATE_READY);
                }
                if (go->GetEntry() == Progression::BridgeEntry && go->GetSpawnId() == Progression::BridgeSpawn &&
                    (_bridgeGUID.IsEmpty() || !instance->GetGameObject(_bridgeGUID)))
                    _bridgeGUID = go->GetGUID();
                if (go->GetEntry() == Progression::BarrierEntry && go->GetSpawnId() == Progression::BarrierSpawn &&
                    Progression::Near(go->GetPositionX(), go->GetPositionY(), go->GetPositionZ(),
                        Progression::BarrierX, Progression::BarrierY, Progression::BarrierZ) &&
                    (_barrierGUID.IsEmpty() || !instance->GetGameObject(_barrierGUID)))
                {
                    _barrierGUID = go->GetGUID();
                    // Fail closed until the complete bridge model is installed.
                    go->SetGoState(GO_STATE_READY);
                }
                // AddToWorld calls this BEFORE insertion and then sets collision.
                // Rebuild the model only once the GO really is in world.
                _events.RescheduleEvent(EVENT_PROGRESSION_SYNC, 1);
            }

            void OnGameObjectRemove(GameObject* go) override
            {
                if (go->GetGUID() == _gateGUID)
                    _gateGUID.Clear();
                if (go->GetGUID() == _bridgeGUID)
                    _bridgeGUID.Clear();
                if (go->GetGUID() == _barrierGUID)
                    _barrierGUID.Clear();
                InstanceScript::OnGameObjectRemove(go);
            }

            bool BridgeClientDataValid() const
            {
                // This fork's DBCfmt uses i (not n) for the ID and skips the
                // actual WMO columns: LookupEntry(118)->State2WMO is unsafe.
                // Find the stored ID, then validate the explicit display/model
                // pairs used ONLY by this bridge. Do not change the global DBC
                // decoder and all other destructible objects in this pack.
                bool hasDestructibleRow = false;
                for (uint32 index = 0; index < sDestructibleModelDataStore.GetNumRows(); ++index)
                    if (DestructibleModelDataEntry const* row = sDestructibleModelDataStore.LookupEntry(index))
                        if (row->ID == Progression::DestructibleData)
                        {
                            hasDestructibleRow = true;
                            break;
                        }
                auto modelMatches = [](uint32 display, char const* expected)
                {
                    GameObjectDisplayInfoEntry const* info = sGameObjectDisplayInfoStore.LookupEntry(display);
                    if (!info || !info->ModelName)
                        return false;
                    std::string name(info->ModelName);
                    std::transform(name.begin(), name.end(), name.begin(),
                        [](unsigned char c) { return char(std::tolower(c)); });
                    std::size_t separator = name.find_last_of("/\\");
                    if (separator != std::string::npos)
                        name.erase(0, separator + 1);
                    return name == expected;
                };
                // Raw DestructibleModelData state columns can additionally be
                // checked offline with tools/check_bridge_dbc.py. The server's
                // lossy DBC store cannot prove those columns at runtime.
                return hasDestructibleRow &&
                    modelMatches(Progression::AnimatedDisplay, "firelands_mainbridge.wmo") &&
                    modelMatches(Progression::EmptyDisplay, "firelands_mainbridge_empty.wmo") &&
                    modelMatches(Progression::CompleteDisplay, "firelands_mainbridge_complete.wmo");
            }

            bool BridgeReady() const
            {
                if (_progression.Bridge != Progression::BridgeState::Waiting || !FirstFiveBossesDone() || IsEncounterInProgress() ||
                    !BridgeClientDataValid() || !sCinematicSequencesStore.LookupEntry(Progression::Cinematic) ||
                    !sSoundEntriesStore.LookupEntry(Progression::FirstSound) || !sSoundEntriesStore.LookupEntry(Progression::SecondSound) ||
                    !sSpellMgr->GetSpellInfo(Progression::VisualSpell) || !sSpellMgr->GetSpellInfo(Progression::VisualSpell2))
                    return false;

                Creature* orb = instance->GetCreature(_orbGUID);
                Creature* stalker = instance->GetCreature(_bridgeStalkerGUID);
                GameObject* bridge = instance->GetGameObject(_bridgeGUID);
                GameObject* barrier = instance->GetGameObject(_barrierGUID);
                return orb && stalker && bridge && barrier && orb->IsInWorld() && stalker->IsInWorld() &&
                    bridge->IsInWorld() && barrier->IsInWorld() && orb->IsAlive() && stalker->IsAlive() &&
                    orb->IsAIEnabled() && orb->AI()->GetData(Progression::DataRevision) == Progression::Revision &&
                    bridge->GetGoType() == GAMEOBJECT_TYPE_DESTRUCTIBLE_BUILDING &&
                    bridge->GetGOInfo()->building.destructibleData == Progression::DestructibleData &&
                    bridge->GetAIName().empty() && !bridge->GetScriptId() && bridge->m_model && barrier->m_model &&
                    orb->IsInPhase(stalker) && orb->IsInPhase(bridge) && orb->IsInPhase(barrier);
            }

            bool ApplyBridgeModel(bool complete)
            {
                GameObject* bridge = instance->GetGameObject(_bridgeGUID);
                if (!bridge || !bridge->IsInWorld() || !BridgeClientDataValid() ||
                    bridge->GetGoType() != GAMEOBJECT_TYPE_DESTRUCTIBLE_BUILDING ||
                    bridge->GetGOInfo()->building.destructibleData != Progression::DestructibleData ||
                    !bridge->GetAIName().empty() || bridge->GetScriptId())
                    return false;

                uint32 display = complete ? Progression::CompleteDisplay : Progression::EmptyDisplay;
                if (bridge->GetGoState() != GO_STATE_READY)
                    bridge->SetGoState(GO_STATE_READY);
                if (bridge->GetDisplayId() != display || !bridge->m_model)
                    bridge->SetDisplayId(display); // Also replaces the server's WMO collision model.
                uint32 flags = bridge->GetUInt32Value(GAMEOBJECT_FLAGS) &
                    ~(uint32(GO_FLAG_DAMAGED) | uint32(GO_FLAG_DESTROYED) | Progression::BridgeFinalFlag);
                flags |= complete ? uint32(GO_FLAG_DESTROYED) | Progression::BridgeFinalFlag : uint32(GO_FLAG_DAMAGED);
                bridge->SetUInt32Value(GAMEOBJECT_FLAGS, flags);
                bridge->SetGoAnimProgress(255);
                // A completed bridge is a WALKABLE object, even though the native
                // cinematic calls its final destructible state "destroyed".
                // Generic SetDestructibleState(DESTROYED) selects the empty WMO
                // in this core and disables collision: do not use it here.
                bridge->EnableCollision(complete);
                return bridge->m_model && (!complete || bridge->m_model->isCollisionEnabled());
            }

            void SyncProgression()
            {
                // OnCreatureCreate precedes insertion. This also covers an
                // accepted summon created outside TrySummonShannox, never a
                // failed/rejected duplicate or a mere trash threshold.
                if (!_progression.GateOpen)
                    if (Creature* shannox = instance->GetCreature(_shannoxGUID))
                        if (shannox->IsInWorld() && shannox->IsAlive() && shannox->IsSummon())
                            UnlockBalerocGate();
                if (GameObject* gate = instance->GetGameObject(_gateGUID))
                    gate->SetGoState(_progression.GateOpen ? GO_STATE_ACTIVE : GO_STATE_READY);

                bool complete = _progression.Bridge == Progression::BridgeState::Complete && FirstFiveBossesDone();
                // Azimov : pendant les 22 s de formation, laisser le pont a la cinematique
                // (ne pas le remettre de force en modele vide chaque seconde).
                bool forming = _progression.Bridge == Progression::BridgeState::Forming;
                bool modelReady = !forming && ApplyBridgeModel(complete);
                if (GameObject* barrier = instance->GetGameObject(_barrierGUID))
                    barrier->SetGoState(complete && modelReady ? GO_STATE_ACTIVE : GO_STATE_READY);
                if (complete && !modelReady && !_bridgeFaultLogged && instance->GetGameObject(_bridgeGUID))
                {
                    TC_LOG_ERROR("scripts", "[FL PROG RC1] Bridge restore blocked: verify DBC 118 / displays 10628,10630,10734 and extracted WMO/vmaps. Barrier kept closed.");
                    _bridgeFaultLogged = true;
                }
                if (modelReady)
                    _bridgeFaultLogged = false;
                if (Creature* orb = instance->GetCreature(_orbGUID))
                {
                    orb->SetReactState(REACT_PASSIVE);
                    orb->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE);
                    if (_progression.Bridge == Progression::BridgeState::Waiting)
                    {
                        orb->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);
                        // Gossip availability must also clear the separate client-targeting lock.
                        // WORLD template 54299 carries this bit; preserve every other flags2 bit.
                        orb->RemoveFlag(UNIT_FIELD_FLAGS_2, UNIT_FLAG2_UNTARGETABLE_BY_CLIENT);
                        orb->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
                    }
                    else
                    {
                        orb->RemoveFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
                        orb->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);
                    }
                }
            }

            void ReleaseBridgeActivity()
            {
                if (!_bridgeActivityPinned)
                    return;
                if (GameObject* bridge = instance->GetGameObject(_bridgeGUID))
                    bridge->setActive(_bridgeWasActive);
                if (Creature* stalker = instance->GetCreature(_bridgeStalkerGUID))
                {
                    stalker->RemoveAurasDueToSpell(Progression::VisualSpell);
                    stalker->setActive(_stalkerWasActive);
                }
                _bridgeActivityPinned = false;
            }

            void CancelBridge()
            {
                _events.CancelEvent(EVENT_BRIDGE_VISUAL);
                _events.CancelEvent(EVENT_BRIDGE_SOUND);
                _events.CancelEvent(EVENT_BRIDGE_COMPLETE);
                ReleaseBridgeActivity();
                _progression.Cancel();
                SaveToDB();
                SyncProgression();
            }

            void BeginBridge()
            {
                if (!BridgeReady())
                {
                    TC_LOG_ERROR("scripts", "[FL PROG RC1] PRECHECK FAIL: five bosses DONE, no encounter, idle state, loaded same-phase orb/stalker/bridge/barrier, orb binding, DBC/spells/sounds and SQL bridge AI are required. Nothing activated.");
                    return;
                }
                Creature* orb = instance->GetCreature(_orbGUID);
                Creature* stalker = instance->GetCreature(_bridgeStalkerGUID);
                GameObject* bridge = instance->GetGameObject(_bridgeGUID);
                if (!_progression.Begin(FirstFiveBossesDone()))
                    return;
                // Latch and save before any client effects: a second click cannot
                // restart the timer, and disconnecting the clicker cannot strand it.
                SaveToDB();
                _bridgeWasActive = bridge->isActiveObject();
                _stalkerWasActive = stalker->isActiveObject();
                _bridgeActivityPinned = true;
                bridge->setActive(true);
                stalker->setActive(true);
                SyncProgression();
                for (auto const& ref : instance->GetPlayers())
                    if (Player* player = ref.GetSource())
                        if (player->IsAlive() && player->IsInPhase(orb) && player->IsWithinDistInMap(orb, 50.f))
                            player->SendCinematicStart(Progression::Cinematic);
                _events.ScheduleEvent(EVENT_BRIDGE_VISUAL, Progression::VisualTime);
                _events.ScheduleEvent(EVENT_BRIDGE_SOUND, Progression::SecondSoundTime);
                _events.ScheduleEvent(EVENT_BRIDGE_COMPLETE, Progression::FormingTime);
                TC_LOG_INFO("scripts", "[FL PROG RC1] PRECHECK OK: bridge cinematic started; crossing remains blocked until completion.");
            }

            void CompleteBridge()
            {
                if (_progression.Bridge != Progression::BridgeState::Forming)
                    return;
                if (!FirstFiveBossesDone() || !ApplyBridgeModel(true))
                {
                    TC_LOG_ERROR("scripts", "[FL PROG RC1] Bridge completion failed: bosses or complete WMO/collision model unavailable. Activation cancelled, barrier closed; orb can be retried.");
                    CancelBridge();
                    return;
                }
                _progression.Finish();
                SaveToDB();
                ReleaseBridgeActivity();
                SyncProgression();
                TC_LOG_INFO("scripts", "[FL PROG RC1] Bridge complete: display 10734, server model/collision enabled, only the Sulfuron barrier opened; state saved.");
            }

            void OnUnitDeath(Unit* unit) override
            {
                if (!unit->IsCreature())
                    return;

                CountShannoxTrash(unit->ToCreature());

                switch (unit->GetEntry())
                {
                    case NPC_DRUID_OF_THE_FLAME:
                        if (Creature* majordomo = GetCreature(DATA_MAJORDOMO_STAGHELM))
                            if (majordomo->IsAIEnabled())
                                majordomo->AI()->DoAction(ACTION_DRUID_OF_THE_FLAME_DIED);
                        break;
                    default:
                        break;
                }
            }

            bool SetBossState(uint32 type, EncounterState state) override
            {
                if (!InstanceScript::SetBossState(type, state))
                    return false;

                if (type == DATA_SHANNOX && state == DONE)
                    UnlockBalerocGate();
                if (!FirstFiveBossesDone() && _progression.Bridge != Progression::BridgeState::Waiting)
                    CancelBridge();
                _events.RescheduleEvent(EVENT_PROGRESSION_SYNC, 1);

                switch (type)
                {
                    case DATA_BALEROC:
                        if (state == DONE)
                            if (Creature* majordomo = GetCreature(DATA_MAJORDOMO_STAGHELM))
                                if (majordomo->IsAIEnabled())
                                    majordomo->AI()->DoAction(ACTION_BALEROC_DIED);
                        break;
                    case DATA_MAJORDOMO_STAGHELM:
                        if (state == DONE)
                            TC_LOG_INFO("scripts", "[RAGNAROS ACCES RC1] Instance %u: Majordomo DONE recorded; registered access walls follow this state, including future grid loads.", instance->GetInstanceId());
                        if (state == FAIL)
                            _events.ScheduleEvent(EVENT_RESPAWN_MAJORDOMO_STAGHELM, 30s);
                        break;
                    case DATA_RAGNAROS:
                        if (state == FAIL)
                        {
                            _splittingBlowGUIDs.clear();
                            _magmaGUIDs.clear();
                        }
                        break;
                    default:
                        break;
                }

                return true;
            }

            void Update(uint32 diff) override
            {
                _events.Update(diff);

                while (uint32 eventId = _events.ExecuteEvent())
                {
                    switch (eventId)
                    {
                        case EVENT_SHANNOX_PROGRESS:
                            TrySummonShannox();
                            break;
                        case EVENT_SHANNOX_INTRO:
                            if (!_shannox.IntroPlayed && GetBossState(DATA_SHANNOX) != DONE)
                            {
                                if (Creature* shannox = instance->GetCreature(_shannoxGUID))
                                {
                                    if (shannox->IsAIEnabled())
                                    {
                                        shannox->AI()->DoAction(Shannox::AnnounceSpawnAction);
                                        _shannox.IntroPlayed = true;
                                        SaveToDB();
                                    }
                                }
                                if (!_shannox.IntroPlayed)
                                    _events.RescheduleEvent(EVENT_SHANNOX_PROGRESS, 5000);
                            }
                            break;
                        case EVENT_PROGRESSION_SYNC:
                            SyncProgression();
                            _events.RescheduleEvent(EVENT_PROGRESSION_SYNC, 1000);
                            break;
                        case EVENT_BRIDGE_VISUAL:
                            if (_progression.Bridge == Progression::BridgeState::Forming)
                                if (Creature* stalker = instance->GetCreature(_bridgeStalkerGUID))
                                {
                                    stalker->PlayDistanceSound(Progression::FirstSound);
                                    // Do not cast 101034: its legacy DB script would duplicate
                                    // these sounds and the visual spell.
                                    stalker->CastSpell(stalker, Progression::VisualSpell, true);
                                }
                            break;
                        case EVENT_BRIDGE_SOUND:
                            if (_progression.Bridge == Progression::BridgeState::Forming)
                                if (Creature* stalker = instance->GetCreature(_bridgeStalkerGUID))
                                    stalker->PlayDistanceSound(Progression::SecondSound);
                            break;
                        case EVENT_BRIDGE_COMPLETE:
                            CompleteBridge();
                            break;
                        case EVENT_RESPAWN_MAJORDOMO_STAGHELM:
                            instance->SummonCreature(BOSS_MAJORDOMO_STAGHELM, MajordomoStaghelmRespawnPosition);
                            break;
                        default:
                            break;
                    }
                }
            }

            uint32 GetData(uint32 type) const override
            {
                switch (type)
                {
                    case Progression::DataRevision:
                        return Progression::Revision;
                    case Progression::DataReady:
                        return BridgeReady();
                    case Progression::DataBridgeState:
                        return uint32(_progression.Bridge);
                    case Progression::DataGateOpen:
                        return _progression.GateOpen;
                    case DATA_FIRST_RAGNAROS_SPAWN:
                        return uint8(_firstRagnarosSpawn);
                    case DATA_SHANNOX_TRASH_KILLED:
                        return _shannox.Kills;
                }

                return 0;
            }

            void SetData(uint32 type, uint32 value) override
            {
                switch (type)
                {
                    case Progression::DataPrepare:
                        if (value == 1 && FirstFiveBossesDone())
                        {
                            instance->LoadGrid(Progression::BridgeX, Progression::BridgeY);
                            instance->LoadGrid(Progression::BarrierX, Progression::BarrierY);
                            SyncProgression();
                            if (_progression.Bridge == Progression::BridgeState::Waiting && !IsEncounterInProgress() && !BridgeReady())
                                TC_LOG_ERROR("scripts", "[FL PROG RC1] PRECHECK FAIL after grid load: inspect orb binding, bridge AI (must be empty), same-phase stalker/barrier, DBC 118 and displays 10628/10630/10734, cinematic 197, spells 101035/101036, sounds 25338/25339 and vmaps. No activation.");
                        }
                        break;
                    case Progression::DataBegin:
                        if (value == 1)
                            BeginBridge();
                        break;
                    case DATA_FIRST_RAGNAROS_SPAWN:
                        _firstRagnarosSpawn = value != 0;
                        break;
                    case DATA_MAGMA_KNOCKBACK:
                        for (ObjectGuid const& guid : _magmaGUIDs)
                        {
                            if (Creature* magma = instance->GetCreature(guid))
                            {
                                magma->CastSpell(magma, SPELL_MAGMA);
                                magma->DespawnOrUnsummon(100ms);
                            }
                        }
                        break;
                    default:
                        break;
                }
            }


            ObjectGuid GetGuidData(uint32 type) const override
            {
                switch (type)
                {
                    case Progression::DataOrbGuid:
                        return _orbGUID;
                    case DATA_RANDOM_SPLITTING_BLOW_GUID:
                        return _splittingBlowGUIDs.empty() ? ObjectGuid::Empty : Trinity::Containers::SelectRandomContainerElement(_splittingBlowGUIDs);
                    default:
                        return InstanceScript::GetGuidData(type);
                }
            }

        private:
            Progression::State _progression;
            ObjectGuid _gateGUID;
            ObjectGuid _bridgeGUID;
            ObjectGuid _barrierGUID;
            ObjectGuid _orbGUID;
            ObjectGuid _bridgeStalkerGUID;
            bool _bridgeActivityPinned = false;
            bool _bridgeWasActive = false;
            bool _stalkerWasActive = false;
            bool _bridgeFaultLogged = false;
            bool _firstRagnarosSpawn;
            Shannox::UnlockState _shannox;
            ObjectGuid _shannoxGUID;
            ObjectGuid _shannoxControllerGUID;
            EventMap _events;
            GuidVector _splittingBlowGUIDs;
            GuidVector _magmaGUIDs;
        };

        InstanceScript* GetInstanceScript(InstanceMap* map) const override
        {
            return new instance_firelands_InstanceScript(map);
        }
};
}

void AddSC_instance_firelands()
{
    using namespace Firelands;
    new instance_firelands();
}
