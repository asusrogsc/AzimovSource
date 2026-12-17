/*
 * Azimov - Légendaires en butin du monde : voir AzimovWorldLoot.h.
 * worldserver.conf :
 *   Azimov.WorldLoot.Enable = 1
 *   Azimov.WorldLoot.Chance = 0.01   (chance de loot en pourcent par monstre, pour chaque légendaire)
 *   Azimov.WorldLoot.Chance.Qualite8 = 0   (chance propre aux objets de qualité 8 ; absent ou -1 = Azimov.WorldLoot.Chance)
 *   (même principe pour n'importe quelle qualité : Azimov.WorldLoot.Chance.Qualite5, .Qualite9...)
 *   Azimov.WorldLoot.Chance.Avant85 = -1   (chance des versions de niveau 10 à 80 ; absent ou -1 = Azimov.WorldLoot.Chance)
 *   Azimov.WorldLoot.Chance.Niveau85 = -1  (chance des versions de niveau 85 ; absent ou -1 = Azimov.WorldLoot.Chance)
 *   Azimov.WorldLoot.Exclure = "48629"  (entrées de créatures sans butin du monde, séparées par des virgules ;
 *                                        défaut 48629 = Fantassins de Schnottz, Uldum, quête « Le feu du ciel »)
 *   Azimov.DonjonsAzimov = "1402"     (maps des donjons customs Azimov, séparées par des virgules)
 *   Azimov.WorldLoot.DonjonsAzimov.Multiplicateur = 3   (chance finale multipliée dans ces donjons, 1 = normal)
 * Priorité : colonne chance de la table > Chance.Qualite<N> > Chance.Avant85 / Chance.Niveau85 > Chance.
 * La colonne chance de la table remplace cette valeur pour un légendaire si elle est > 0 (0 = valeur du .conf).
 * Lu à chaque monstre : « .reload config » suffit après un changement du .conf.
 *
 * Règles :
 *   - un seul tirage par légendaire et par monstre, quelle que soit la taille du groupe ;
 *   - le joueur visé est tiré au hasard parmi les membres du groupe proches qui ont une version
 *     pour leur classe et leur niveau (seul : le joueur lui-même) ;
 *   - rien sur les monstres gris pour ce joueur, les bestioles, les créatures des joueurs
 *     (familiers, invocations) ni en champ de bataille / arène ;
 *   - au plus un légendaire par monstre.
 */

#include "AzimovWorldLoot.h"
#include "Config.h"
#include "Containers.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Formulas.h"
#include "Group.h"
#include "Log.h"
#include "Loot.h"
#include "LootMgr.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "Util.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace
{
    struct Version
    {
        uint32 classMask;
        uint8 minLevel;
        uint32 item;
        float chance;
        uint32 quality;
    };

    std::map<uint32, std::vector<Version>> sLegendaries; // légendaire -> versions actives
    std::once_flag sLoaded;

    void Load()
    {
        // Table absente = erreur MySQL 1146, que TrinityCore traite en arrêtant le serveur : on vérifie d'abord.
        if (!WorldDatabase.Query("SHOW TABLES LIKE 'azimov_world_loot'"))
        {
            TC_LOG_ERROR("server.loading", ">> Azimov WorldLoot : table azimov_world_loot absente de la base world (exécuter gant_dompteur_niveaux_world.sql), butin du monde désactivé.");
            return;
        }

        QueryResult result = WorldDatabase.Query("SELECT legendary, class_mask, min_level, item, chance FROM azimov_world_loot WHERE enabled = 1");
        if (!result)
        {
            TC_LOG_INFO("server.loading", ">> Azimov WorldLoot : table azimov_world_loot vide ou absente, butin du monde désactivé.");
            return;
        }

        uint32 count = 0;
        do
        {
            Field* fields = result->Fetch();
            uint32 item = fields[3].GetUInt32();
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item);
            if (!proto)
            {
                TC_LOG_ERROR("sql.sql", "Azimov WorldLoot : objet %u inconnu (azimov_world_loot), ignoré.", item);
                continue;
            }
            sLegendaries[fields[0].GetUInt16()].push_back({ fields[1].GetUInt32(), fields[2].GetUInt8(), item, fields[4].GetFloat(), proto->GetQuality() });
            ++count;
        } while (result->NextRow());

        TC_LOG_INFO("server.loading", ">> Azimov WorldLoot : %u versions chargées pour %u légendaires.", count, uint32(sLegendaries.size()));
    }

    // Version d'un légendaire pour ce joueur : sa classe, et la tranche la plus haute qu'il a atteinte.
    Version const* FindVersion(std::vector<Version> const& versions, Player const* player)
    {
        Version const* best = nullptr;
        for (Version const& v : versions)
        {
            if (!(v.classMask & player->getClassMask()) || v.minLevel > player->getLevel())
                continue;
            if (!best || v.minLevel > best->minLevel)
                best = &v;
        }
        return best;
    }
}

// Azimov : créatures exclues du butin du monde (monstres en masse des quêtes de véhicule, etc.)
static bool IsExcludedFromWorldLoot(uint32 entry)
{
    std::string const list = sConfigMgr->GetStringDefault("Azimov.WorldLoot.Exclure", "48629");
    for (std::string_view token : Trinity::Tokenize(list, ',', false))
    {
        std::string const value(token);
        if (std::strtoul(value.c_str(), nullptr, 10) == entry)
            return true;
    }
    return false;
}

// Azimov : donjons customs (chance de butin du monde multipliée)
static bool IsAzimovDungeon(uint32 mapId)
{
    std::string const list = sConfigMgr->GetStringDefault("Azimov.DonjonsAzimov", "1402");
    for (std::string_view token : Trinity::Tokenize(list, ',', false))
    {
        std::string const value(token);
        if (std::strtoul(value.c_str(), nullptr, 10) == mapId)
            return true;
    }
    return false;
}

void AzimovWorldLoot::OnLootGenerated(Creature* creature, Player* looter)
{
    if (!creature || !looter || !sConfigMgr->GetBoolDefault("Azimov.WorldLoot.Enable", true))
        return;

    std::call_once(sLoaded, Load);
    if (sLegendaries.empty())
        return;

    // sans table de butin, le butin n'a pas de propriétaire (Loot::AddItem en a besoin)
    if (!creature->GetCreatureTemplate()->lootid || creature->loot.lootOwnerGUID.IsEmpty())
        return;
    if (creature->IsCritter() || creature->IsPet() || creature->GetCharmerOrOwnerGUID().IsPlayer())
        return;
    if (creature->GetMap()->IsBattlegroundOrArena())
        return;
    if (IsExcludedFromWorldLoot(creature->GetEntry()))
        return;

    float const confChance = sConfigMgr->GetFloatDefault("Azimov.WorldLoot.Chance", 0.01f);

    // joueurs qui peuvent être visés
    std::vector<Player*> players;
    if (Group* group = looter->GetGroup())
    {
        for (GroupReference* itr = group->GetFirstMember(); itr != nullptr; itr = itr->next())
            if (Player* member = itr->GetSource())
                if (member->IsInMap(creature) && member->IsAtGroupRewardDistance(creature))
                    players.push_back(member);
    }
    else
        players.push_back(looter);

    for (auto const& legendary : sLegendaries)
    {
        std::vector<std::pair<Player*, Version const*>> candidates;
        for (Player* player : players)
        {
            if (creature->getLevel() <= Trinity::XP::GetGrayLevel(player->getLevel())) // monstre gris pour lui
                continue;
            if (Version const* v = FindVersion(legendary.second, player))
                candidates.emplace_back(player, v);
        }

        if (candidates.empty())
            continue;

        auto const& target = Trinity::Containers::SelectRandomContainerElement(candidates);
        float chance = target.second->chance;
        if (chance <= 0.0f)
        {
            // taux propre à la qualité de l'objet, sinon à la tranche (avant 85 / 85), sinon taux général
            float const qualityChance = sConfigMgr->GetFloatDefault("Azimov.WorldLoot.Chance.Qualite" + std::to_string(target.second->quality), -1.0f);
            float const levelChance = sConfigMgr->GetFloatDefault(target.second->minLevel >= 85 ? "Azimov.WorldLoot.Chance.Niveau85" : "Azimov.WorldLoot.Chance.Avant85", -1.0f);
            chance = qualityChance >= 0.0f ? qualityChance : (levelChance >= 0.0f ? levelChance : confChance);
        }
        if (chance > 0.0f && IsAzimovDungeon(creature->GetMapId()))
            chance = std::min(100.0f, chance * std::max(0.0f, sConfigMgr->GetFloatDefault("Azimov.WorldLoot.DonjonsAzimov.Multiplicateur", 3.0f)));
        if (chance <= 0.0f || !roll_chance_f(chance))
            continue;

        LootStoreItem storeItem(target.second->item, 0, 100.0f, false, false, LOOT_MODE_DEFAULT, 0, 1, 1);
        creature->loot.AddItem(storeItem); // LootItem : tirage de la Forge pour la version 85

        TC_LOG_INFO("server.worldserver", "Azimov WorldLoot : légendaire %u (objet %u) sur %s (entrée %u), pour %s (niveau %u).",
            legendary.first, target.second->item, creature->GetName().c_str(), creature->GetEntry(), target.first->GetName().c_str(), uint32(target.first->getLevel()));
        return; // au plus un légendaire par monstre
    }
}
