/*
 * Azimov - Forge : voir AzimovForge.h.
 * Chances (worldserver.conf, en pourcentage) :
 *   Azimov.Forge.Enable = 1
 *   Azimov.Forge.Chance.Guerre = 20     (+5)
 *   Azimov.Forge.Chance.Titans15 = 10   (+15)
 *   Azimov.Forge.Chance.Titans20 = 5    (+20)
 *   Azimov.Forge.Chance.Azimov = 2      (+30)
 * Un seul tirage par objet : du palier le plus rare au plus courant.
 */

#include "AzimovForge.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Player.h"
#include "Random.h"
#include "World.h"
#include "WorldSession.h"
#include <array>
#include <mutex>
#include <sstream>
#include <unordered_map>

namespace
{
    std::unordered_map<uint32, std::array<uint32, 4>> sVariants; // objet de base -> variantes (palier 1 à 4)
    std::unordered_map<uint32, uint8> sTiers;                     // variante -> palier
    std::once_flag sLoaded;

    void Load()
    {
        QueryResult result = WorldDatabase.Query("SELECT item, tier, variant FROM azimov_forge");
        if (!result)
        {
            TC_LOG_INFO("server.loading", ">> Azimov Forge : table azimov_forge vide ou absente, forge désactivée.");
            return;
        }

        uint32 count = 0;
        do
        {
            Field* fields = result->Fetch();
            uint32 item = fields[0].GetUInt32();
            uint8 tier = fields[1].GetUInt8();
            uint32 variant = fields[2].GetUInt32();
            if (tier < 1 || tier > 4)
                continue;

            auto itr = sVariants.find(item);
            if (itr == sVariants.end())
                itr = sVariants.emplace(item, std::array<uint32, 4>{ { 0, 0, 0, 0 } }).first;
            itr->second[tier - 1] = variant;
            sTiers[variant] = tier;
            ++count;
        } while (result->NextRow());

        TC_LOG_INFO("server.loading", ">> Azimov Forge : %u variantes chargées pour %u objets.", count, uint32(sVariants.size()));
    }

    void EnsureLoaded()
    {
        std::call_once(sLoaded, Load);
    }

    char const* TierName(uint8 tier)
    {
        switch (tier)
        {
            case 1: return "De guerre";
            case 2:
            case 3: return "Forgé par les Titans";
            case 4: return "Béni par Azimov";
            default: return "";
        }
    }

    uint32 TierBonus(uint8 tier)
    {
        static uint32 const bonus[5] = { 0, 5, 15, 20, 30 };
        return tier <= 4 ? bonus[tier] : 0;
    }

    // Nom de l'objet pour un lien : les objets chargés depuis azhotfixes n'ont souvent le nom que dans une seule
    // langue (pas toujours celle du client ni celle par défaut du serveur) -> GetName renvoyait "" et le lien
    // s'affichait « [] ». On prend la langue du joueur, sinon la première langue non vide.
    std::string NomObjet(ItemTemplate const* proto, LocaleConstant locale)
    {
        if (char const* nom = proto->GetName(locale); nom && *nom)
            return nom;
        if (proto->ExtendedData && proto->ExtendedData->Display)
            for (uint8 i = 0; i < TOTAL_LOCALES; ++i)
                if (char const* nom = proto->ExtendedData->Display->Str[i]; nom && *nom)
                    return nom;
        return "Objet " + std::to_string(proto->GetId());
    }

    char const* QualityColor(uint32 quality)
    {
        switch (quality)
        {
            case 2: return "ff1eff00";
            case 3: return "ff0070dd";
            case 4: return "ffa335ee";
            case 5: return "ffff8000";
            case 6: return "ffe6cc80";
            case 7: return "ff00ccff";
            default: return quality > 7 ? "ffff8000" : "ffffffff";
        }
    }
}

uint32 AzimovForge::Roll(uint32 itemId)
{
    if (!sConfigMgr->GetBoolDefault("Azimov.Forge.Enable", true))
        return itemId;

    EnsureLoaded();
    auto itr = sVariants.find(itemId);
    if (itr == sVariants.end())
        return itemId;

    // centièmes de pourcent, du palier le plus rare au plus courant
    int32 const chances[4] =
    {
        sConfigMgr->GetIntDefault("Azimov.Forge.Chance.Guerre", 20) * 100,
        sConfigMgr->GetIntDefault("Azimov.Forge.Chance.Titans15", 10) * 100,
        sConfigMgr->GetIntDefault("Azimov.Forge.Chance.Titans20", 5) * 100,
        sConfigMgr->GetIntDefault("Azimov.Forge.Chance.Azimov", 2) * 100,
    };

    int32 roll = int32(urand(0, 9999));
    for (int8 tier = 4; tier >= 1; --tier)
    {
        if (roll < chances[tier - 1])
            return itr->second[tier - 1] ? itr->second[tier - 1] : itemId;
        roll -= chances[tier - 1];
    }
    return itemId;
}

bool AzimovForge::HasVariants(uint32 itemId)
{
    if (!sConfigMgr->GetBoolDefault("Azimov.Forge.Enable", true))
        return false;
    EnsureLoaded();
    return sVariants.find(itemId) != sVariants.end();
}

uint8 AzimovForge::GetTier(uint32 itemId)
{
    EnsureLoaded();
    auto itr = sTiers.find(itemId);
    return itr != sTiers.end() ? itr->second : 0;
}

void AzimovForge::OnItemReceived(Player* player, Item* item, bool received, bool created)
{
    // seulement le butin ici (l'achat et la fabrication appellent Announce eux-mêmes)
    if (!player || !item || received || created)
        return;

    Announce(player, item);
}

void AzimovForge::Announce(Player* player, Item* item)
{
    if (!player || !item)
        return;

    uint8 tier = GetTier(item->GetEntry());
    if (!tier)
        return;

    ItemTemplate const* proto = item->GetTemplate();
    LocaleConstant locale = player->GetSession()->GetSessionDbLocaleIndex();
    std::ostringstream link;
    link << "|c" << QualityColor(proto->GetQuality()) << "|Hitem:" << item->GetEntry() << ":0:0:0:0:0:0:0:0:0|h["
         << NomObjet(proto, locale) << "]|h|r";

    std::ostringstream msg;
    msg << "|cffffd100" << TierName(tier) << " !|r " << link.str() << " (+" << TierBonus(tier) << " niveaux d'objet)";
    ChatHandler(player->GetSession()).SendSysMessage(msg.str().c_str());

    if (tier == 4)
    {
        std::ostringstream world;
        world << "|cffffd100[Forge Azimov]|r " << player->GetName() << " a obtenu " << link.str()
              << ", |cffffd100Béni par Azimov|r (+30 niveaux d'objet) !";
        sWorld->SendServerMessage(SERVER_MSG_STRING, world.str().c_str());
    }
}
