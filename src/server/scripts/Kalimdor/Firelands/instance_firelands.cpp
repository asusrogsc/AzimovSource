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

DoorData const doorData[] =
{
    // Azimov : le pont 209255 n'est pas une porte, il reste dans son etat de spawn (sniff : 1 = present)
    //{ GO_LORD_RHYOLITH_BRIDGE,  DATA_LORD_RHYOLITH,         DOOR_TYPE_ROOM      },
    { GO_BETH_TILAC_DOOR,       DATA_BETHTILAC,             DOOR_TYPE_ROOM      },
    //{GO_BALEROC_FIREWALL,      DATA_BALEROC,               DOOR_TYPE_ROOM      },
    { GO_MAJORDOMO_FIREWALL,    DATA_MAJORDOMO_STAGHELM,    DOOR_TYPE_PASSAGE   },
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
    EVENT_SHANNOX_INTRO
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
            }

            void OnPlayerEnter(Player* /*player*/) override
            {
                _events.RescheduleEvent(EVENT_SHANNOX_PROGRESS, 500);
            }

            void ReadSaveDataMore(std::istringstream& data) override
            {
                _shannox.Read(data);
            }

            void WriteSaveDataMore(std::ostringstream& data) override
            {
                _shannox.Write(data);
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
                    if (!_shannox.IntroPlayed && shannox->IsAlive())
                        _events.RescheduleEvent(EVENT_SHANNOX_INTRO, 1500);
                    return;
                }

                if (Creature* shannox = instance->SummonCreature(BOSS_SHANNOX, ShannoxSpawnPosition))
                {
                    _shannoxGUID = shannox->GetGUID();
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

                switch (type)
                {
                    case DATA_BALEROC:
                        if (state == DONE)
                            if (Creature* majordomo = GetCreature(DATA_MAJORDOMO_STAGHELM))
                                if (majordomo->IsAIEnabled())
                                    majordomo->AI()->DoAction(ACTION_BALEROC_DIED);
                        break;
                    case DATA_MAJORDOMO_STAGHELM:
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
                    case DATA_RANDOM_SPLITTING_BLOW_GUID:
                        return Trinity::Containers::SelectRandomContainerElement(_splittingBlowGUIDs);
                    default:
                        return InstanceScript::GetGuidData(type);
                }
            }

        private:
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
