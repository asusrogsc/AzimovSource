/*
 * Azimov - Terrasse des Magistères (Midnight, map 1402), mode Héroïque
 *   Haut fait 10014 « Dévoreur d'Astre » + titre 299 : avoir vaincu Azop, Gunzou, Nasmus et Biloutte en Héroïque,
 *   en une ou plusieurs visites. Appelé par le script de chaque boss (Gunzou s'enfuit, il ne « meurt » jamais).
 *   Progression : characters.azimov_terrasse_hm (guid, masque).
 */

#include "ScriptMgr.h"
#include "Chat.h"
#include "Creature.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "Map.h"
#include "Player.h"
#include "WorldSession.h"

namespace
{
    constexpr uint32 HAUT_FAIT = 10014;
    constexpr uint32 TITRE     = 299;
    constexpr uint8 NB_BOSS    = 4;
    constexpr uint8 TOUS       = (1 << NB_BOSS) - 1;
    char const* const NOMS[NB_BOSS] = { "Azop", "Gunzou", "Nasmus", "Biloutte" };

    void Recompense(Player* player)
    {
        if (AchievementEntry const* hautFait = sAchievementStore.LookupEntry(HAUT_FAIT))
            if (!player->HasAchieved(HAUT_FAIT))
                player->CompletedAchievement(hautFait);
        if (CharTitlesEntry const* titre = sCharTitlesStore.LookupEntry(TITRE))
            if (!player->HasTitle(titre))
                player->SetTitle(titre);
    }
}

void AzimovTerrasseBossVaincu(Creature* boss, uint8 numero)
{
    Map* map = boss->GetMap();
    if (numero >= NB_BOSS || !map->IsDungeon() || map->GetDifficulty() != DUNGEON_DIFFICULTY_HEROIC)
        return;

    Map::PlayerList const& joueurs = map->GetPlayers();
    for (Map::PlayerList::const_iterator itr = joueurs.begin(); itr != joueurs.end(); ++itr)
    {
        Player* player = itr->GetSource();
        if (!player || !player->GetSession())
            continue;

        uint32 const guid = player->GetGUID().GetCounter();
        uint8 avant = 0;
        if (QueryResult result = CharacterDatabase.PQuery("SELECT masque FROM azimov_terrasse_hm WHERE guid = %u", guid))
            avant = (*result)[0].GetUInt8();

        uint8 const masque = avant | uint8(1 << numero);
        if (masque != avant)
        {
            CharacterDatabase.PExecute("INSERT INTO azimov_terrasse_hm (guid, masque) VALUES (%u, %u) "
                "ON DUPLICATE KEY UPDATE masque = masque | VALUES(masque)", guid, uint32(masque));

            uint32 nombre = 0;
            std::string reste;
            for (uint8 i = 0; i < NB_BOSS; ++i)
            {
                if (masque & (1 << i))
                    ++nombre;
                else
                    reste += (reste.empty() ? "" : ", ") + std::string(NOMS[i]);
            }
            if (nombre < NB_BOSS)
                ChatHandler(player->GetSession()).PSendSysMessage("|cffffd100Dévoreur d'Astre|r : %u/4 boss héroïques vaincus. Il reste : %s.", nombre, reste.c_str());
        }

        // Toujours vérifié : rattrape un haut fait ou un titre pas encore donné (DBC installés après coup)
        if (masque == TOUS)
            Recompense(player);
    }
}
