/*
 * Azimov - Heure du Crépuscule (940) : Gardiens de vie (Life Warden 55415 / 55549)
 *
 * Dans le jeu d'origine, après Asira Dawnslayer, des Gardiens de vie emmènent le groupe de Galakrond's Rest
 * au chemin des Titans, où Thrall attend. Le fork n'a aucun script pour ce vol (cliquer ne faisait rien).
 *
 * Ici : dialogue sur le drake ; une fois Asira vaincue, « Emmenez-moi au chemin des Titans » téléporte le joueur
 * près de Thrall (54634). Téléportation sur la même carte : les sujets suivent grâce au rappel OnUpdateZone
 * d'azimov_sujets.cpp.
 */

#include "ScriptMgr.h"
#include "InstanceScript.h"
#include "Map.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "WorldSession.h"

namespace AzHotGardiens
{
    constexpr uint32 MAP_HEURE_CREPUSCULE = 940;
    constexpr uint32 BOSS_ASIRA = 1;            // HourOfTwilight::DATA_ASIRA_DAWNSLAYER
    constexpr uint32 ACTION_VOL = 1;
    // Chemin des Titans, à côté de Thrall (spawn TDB de 54634 : 3943.19, 288.462, 13.4979), face au temple
    constexpr float DEST_X = 3940.0f, DEST_Y = 286.0f, DEST_Z = 14.0f, DEST_O = 3.22f;
}

struct npc_azimov_hot_gardien_vie : public ScriptedAI
{
    npc_azimov_hot_gardien_vie(Creature* creature) : ScriptedAI(creature) { }

    void UpdateAI(uint32 /*diff*/) override { }   // drake passif : ni combat ni déplacement

    bool AsiraVaincue() const
    {
        InstanceScript* instance = me->GetInstanceScript();
        return instance && instance->GetBossState(AzHotGardiens::BOSS_ASIRA) == DONE;
    }

    bool GossipHello(Player* player) override
    {
        using namespace AzHotGardiens;
        ClearGossipMenuFor(player);
        if (me->GetMapId() == MAP_HEURE_CREPUSCULE && AsiraVaincue())
            AddGossipItemFor(player, GOSSIP_ICON_TAXI, "Emmenez-moi au chemin des Titans, auprès de Thrall.", GOSSIP_SENDER_MAIN, ACTION_VOL);
        else
            player->GetSession()->SendNotification("Le Gardien de vie attend que la voie soit libre (Asira Dawnslayer).");
        SendGossipMenuFor(player, player->GetGossipTextId(me), me->GetGUID());
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        using namespace AzHotGardiens;
        uint32 const action = GetGossipActionFor(player, gossipListId);
        CloseGossipMenuFor(player);
        if (action != ACTION_VOL || me->GetMapId() != MAP_HEURE_CREPUSCULE || !AsiraVaincue())
            return true;
        if (player->IsInCombat())
        {
            player->GetSession()->SendNotification("Impossible de partir en combat.");
            return true;
        }
        player->TeleportTo(MAP_HEURE_CREPUSCULE, DEST_X, DEST_Y, DEST_Z, DEST_O);
        return true;
    }
};

void AddSC_azimov_hot_gardiens()
{
    RegisterCreatureAI(npc_azimov_hot_gardien_vie);
}
