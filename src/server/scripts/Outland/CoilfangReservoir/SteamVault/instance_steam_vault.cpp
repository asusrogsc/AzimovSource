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
#include "Creature.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "InstanceScript.h"
#include "Log.h"
#include "steam_vault.h"

namespace SteamVault
{
class go_main_chambers_access_panel : public GameObjectScript
{
    public:
        go_main_chambers_access_panel() : GameObjectScript("go_main_chambers_access_panel") { }

        struct go_main_chambers_access_panelAI : public GameObjectAI
        {
            go_main_chambers_access_panelAI(GameObject* go) : GameObjectAI(go), instance(go->GetInstanceScript()) { }

            InstanceScript* instance;

            // Azimov : l'ancien code passait le boss de DONE à SPECIAL, ce que InstanceScript::SetBossState refuse
            // (« back to SPECIAL ... Blocked! ») : la porte ne s'ouvrait jamais. On note l'usage du panneau à part.
            bool GossipHello(Player* /*player*/) override
            {
                if (!instance)
                    return true;

                uint32 const boss = me->GetEntry() == GO_ACCESS_PANEL_HYDRO ? DATA_HYDROMANCER_THESPIA : DATA_MEKGINEER_STEAMRIGGER;
                if (instance->GetBossState(boss) != DONE)
                    return true;   // boss encore en vie : panneau sans effet

                instance->SetData(me->GetEntry() == GO_ACCESS_PANEL_HYDRO ? DATA_ACCESS_PANEL_HYDRO : DATA_ACCESS_PANEL_MEK, DONE);

                me->SetFlag(GAMEOBJECT_FLAGS, GO_FLAG_NOT_SELECTABLE);
                me->SetGoState(GO_STATE_ACTIVE);
                return true;
            }
        };

        GameObjectAI* GetAI(GameObject* go) const override
        {
            return GetSteamVaultAI<go_main_chambers_access_panelAI>(go);
        }
};

ObjectData const gameObjectData[] =
{
    { GO_ACCESS_PANEL_HYDRO, DATA_ACCESS_PANEL_HYDRO },
    { GO_ACCESS_PANEL_MEK,   DATA_ACCESS_PANEL_MEK   },
    { 0,                     0                       } // END
};

class instance_steam_vault : public InstanceMapScript
{
    public:
        instance_steam_vault() : InstanceMapScript(SteamVaultScriptName, 545) { }

        struct instance_steam_vault_InstanceMapScript : public InstanceScript
        {
            instance_steam_vault_InstanceMapScript(InstanceMap* map) : InstanceScript(map)
            {
                SetHeaders(DataHeader);
                SetBossNumber(EncounterCount);
                LoadObjectData(nullptr, gameObjectData);

                DistillerState       = 0;
                _panelHydroUsed      = false;
                _panelMekUsed        = false;
            }

            void OnCreatureCreate(Creature* creature) override
            {
                switch (creature->GetEntry())
                {
                    case NPC_HYDROMANCER_THESPIA:
                        ThespiaGUID = creature->GetGUID();
                        break;
                    case NPC_MEKGINEER_STEAMRIGGER:
                        MekgineerGUID = creature->GetGUID();
                        break;
                    case NPC_WARLORD_KALITHRESH:
                        KalithreshGUID = creature->GetGUID();
                        break;
                    default:
                        break;
                }
            }

            void OnGameObjectCreate(GameObject* go) override
            {
                switch (go->GetEntry())
                {
                    case GO_MAIN_CHAMBERS_DOOR:
                        MainChambersDoorGUID = go->GetGUID();
                        if (_panelHydroUsed && _panelMekUsed)
                            go->SetGoState(GO_STATE_ACTIVE);
                        break;
                    case GO_ACCESS_PANEL_HYDRO:
                    case GO_ACCESS_PANEL_MEK:
                    {
                        // panneau (re)créé après la mort de son boss : cliquable s'il n'a pas encore servi
                        bool const hydro = go->GetEntry() == GO_ACCESS_PANEL_HYDRO;
                        if (GetBossState(hydro ? DATA_HYDROMANCER_THESPIA : DATA_MEKGINEER_STEAMRIGGER) == DONE)
                        {
                            if (hydro ? _panelHydroUsed : _panelMekUsed)
                            {
                                go->SetFlag(GAMEOBJECT_FLAGS, GO_FLAG_NOT_SELECTABLE);
                                go->SetGoState(GO_STATE_ACTIVE);
                            }
                            else
                                go->RemoveFlag(GAMEOBJECT_FLAGS, GO_FLAG_NOT_SELECTABLE);
                        }
                        break;
                    }
                    default:
                        break;
                }

                InstanceScript::OnGameObjectCreate(go);
            }

            ObjectGuid GetGuidData(uint32 type) const override
            {
                switch (type)
                {
                    case DATA_HYDROMANCER_THESPIA:
                        return ThespiaGUID;
                    case DATA_MEKGINEER_STEAMRIGGER:
                        return MekgineerGUID;
                    case DATA_WARLORD_KALITHRESH:
                        return KalithreshGUID;
                    default:
                        break;
                }
                return ObjectGuid::Empty;
            }

            void SetData(uint32 type, uint32 data) override
            {
                if (type == DATA_DISTILLER)
                    DistillerState = data;
                else if (type == DATA_ACCESS_PANEL_HYDRO || type == DATA_ACCESS_PANEL_MEK)
                {
                    if (type == DATA_ACCESS_PANEL_HYDRO)
                        _panelHydroUsed = true;
                    else
                        _panelMekUsed = true;

                    TC_LOG_DEBUG("scripts", "Instance Steamvault: Access panel used.");

                    if (_panelHydroUsed && _panelMekUsed)
                        HandleGameObject(MainChambersDoorGUID, true);
                }
            }

            uint32 GetData(uint32 type) const override
            {
                if (type == DATA_DISTILLER)
                    return DistillerState;
                return 0;
            }

            bool SetBossState(uint32 type, EncounterState state) override
            {
                if (!InstanceScript::SetBossState(type, state))
                    return false;

                switch (type)
                {
                    case DATA_HYDROMANCER_THESPIA:
                        if (state == DONE)
                            if (GameObject* panel = GetGameObject(DATA_ACCESS_PANEL_HYDRO))
                                panel->RemoveFlag(GAMEOBJECT_FLAGS, GO_FLAG_NOT_SELECTABLE);
                        if (state == SPECIAL)
                        {
                            if (GetBossState(DATA_MEKGINEER_STEAMRIGGER) == SPECIAL)
                                HandleGameObject(MainChambersDoorGUID, true);

                            TC_LOG_DEBUG("scripts", "Instance Steamvault: Access panel used.");
                        }
                        break;
                    case DATA_MEKGINEER_STEAMRIGGER:
                        if (state == DONE)
                            if (GameObject* panel = GetGameObject(DATA_ACCESS_PANEL_MEK))
                                panel->RemoveFlag(GAMEOBJECT_FLAGS, GO_FLAG_NOT_SELECTABLE);
                        if (state == SPECIAL)
                        {
                            if (GetBossState(DATA_HYDROMANCER_THESPIA) == SPECIAL)
                                HandleGameObject(MainChambersDoorGUID, true);

                            TC_LOG_DEBUG("scripts", "Instance Steamvault: Access panel used.");
                        }
                        break;
                    default:
                        break;
                }

                return true;
            }

        protected:
            ObjectGuid ThespiaGUID;
            ObjectGuid MekgineerGUID;
            ObjectGuid KalithreshGUID;

            ObjectGuid MainChambersDoorGUID;
            uint8 DistillerState;
            bool _panelHydroUsed;
            bool _panelMekUsed;
        };

        InstanceScript* GetInstanceScript(InstanceMap* map) const override
        {
            return new instance_steam_vault_InstanceMapScript(map);
        }
};
}

void AddSC_instance_steam_vault()
{
    using namespace SteamVault;
    new go_main_chambers_access_panel();
    new instance_steam_vault();
}
