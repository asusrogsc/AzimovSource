/*
 * Azimov - Cube d'Azimov (cube de Kanai) : scripts. La logique est dans src/server/game/Azimov/AzimovCube.cpp.
 * Gameobject 1000100 (ScriptName go_azimov_cube).
 */

#include "ScriptMgr.h"
#include "AzimovCube.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "GossipDef.h"
#include "Player.h"
#include "SharedDefines.h"
#include <string>

class azimov_cube_world : public WorldScript
{
public:
    azimov_cube_world() : WorldScript("azimov_cube_world") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        AzimovCube::LoadConfig();
    }

    void OnStartup() override
    {
        AzimovCube::LoadConfig();
        AzimovCube::LoadPowers();
    }
};

class azimov_cube_player : public PlayerScript
{
public:
    azimov_cube_player() : PlayerScript("azimov_cube_player") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        AzimovCube::OnLogin(player);
    }

    void OnLogout(Player* player) override
    {
        AzimovCube::OnLogout(player);
    }

    void OnDelete(ObjectGuid guid, uint32 /*accountId*/) override
    {
        AzimovCube::OnDelete(guid.GetCounter());
    }

    void OnMapChanged(Player* player) override
    {
        AzimovCube::Refresh(player);
    }

    void OnUpdateZone(Player* player, uint32 /*newZone*/, uint32 /*newArea*/) override
    {
        AzimovCube::Refresh(player);
    }

    void OnChat(Player* player, uint32 /*type*/, uint32 lang, std::string& msg, Player* receiver) override
    {
        if (lang != LANG_ADDON || receiver != player || msg.compare(0, 7, "AZCUBE_") != 0)
            return;
        AzimovCube::HandleAddon(player, msg);
    }
};

class go_azimov_cube : public GameObjectScript
{
public:
    go_azimov_cube() : GameObjectScript("go_azimov_cube") { }

    struct go_azimov_cubeAI : public GameObjectAI
    {
        go_azimov_cubeAI(GameObject* go) : GameObjectAI(go) { }

        bool GossipHello(Player* player) override
        {
            player->PlayerTalkClass->SendCloseGossip();
            AzimovCube::Open(player, me);
            return true;
        }
    };

    GameObjectAI* GetAI(GameObject* go) const override
    {
        return new go_azimov_cubeAI(go);
    }
};

void AddSC_azimov_cube()
{
    new azimov_cube_world();
    new azimov_cube_player();
    new go_azimov_cube();
}
