/*
 * Azimov - Désenchantement des légendaires et du butin du monde : voir AzimovDisenchant.h.
 */

#include "AzimovDisenchant.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace
{
    std::unordered_set<uint32> sEligible;       // objets désenchantables en Puissance Azimov
    std::unordered_map<uint32, uint8> sTiers;   // variante de la Forge -> palier (4 = Béni par Azimov)
    std::once_flag sLoaded;

    uint32 const QUALITE_AZIMOV = 8;   // qualité custom 8 (rouge)

    bool IsEquipment(ItemTemplate const* proto)
    {
        return proto->GetClass() == ITEM_CLASS_WEAPON || proto->GetClass() == ITEM_CLASS_ARMOR;
    }

    void Load()
    {
        // 1. butin du monde (table absente = erreur 1146 qui arrête le serveur : on vérifie d'abord)
        if (WorldDatabase.Query("SHOW TABLES LIKE 'azimov_world_loot'"))
        {
            if (QueryResult result = WorldDatabase.Query("SELECT DISTINCT item FROM azimov_world_loot"))
            {
                do
                {
                    uint32 item = result->Fetch()[0].GetUInt32();
                    if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item))
                        if (IsEquipment(proto))
                            sEligible.insert(item);
                } while (result->NextRow());
            }
        }

        // 2. légendaires custom (qualité 5) et objets de qualité 8, ID >= 1 000 000
        for (auto const& itr : *sObjectMgr->GetItemTemplateStore())
        {
            ItemTemplate const& proto = itr.second;
            if (itr.first >= 1000000 && (proto.GetQuality() == ITEM_QUALITY_LEGENDARY || proto.GetQuality() == QUALITE_AZIMOV) && IsEquipment(&proto))
                sEligible.insert(itr.first);
        }

        // 3. variantes de la Forge des objets ci-dessus
        if (WorldDatabase.Query("SHOW TABLES LIKE 'azimov_forge'"))
        {
            if (QueryResult result = WorldDatabase.Query("SELECT item, tier, variant FROM azimov_forge"))
            {
                do
                {
                    Field* fields = result->Fetch();
                    uint32 base = fields[0].GetUInt32();
                    uint8 tier = fields[1].GetUInt8();
                    uint32 variant = fields[2].GetUInt32();
                    sTiers[variant] = tier;
                    if (sEligible.count(base))
                        if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(variant))
                            if (IsEquipment(proto))
                                sEligible.insert(variant);
                } while (result->NextRow());
            }
        }

        TC_LOG_INFO("server.loading", ">> Azimov Désenchantement : %u objets désenchantables en Puissance Azimov.", uint32(sEligible.size()));
    }
}

bool AzimovDisenchant::IsEligible(uint32 itemId)
{
    if (!sConfigMgr->GetBoolDefault("Azimov.Desenchantement.Enable", true))
        return false;

    std::call_once(sLoaded, Load);
    if (!sEligible.count(itemId))
        return false;

    // qualité 8 : option séparée
    if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId))
        if (proto->GetQuality() == QUALITE_AZIMOV && !sConfigMgr->GetBoolDefault("Azimov.Desenchantement.Qualite8.Enable", true))
            return false;
    return true;
}

uint32 AzimovDisenchant::Disenchant(Player* player, Item* item)
{
    if (!player || !item || !IsEligible(item->GetEntry()))
        return 0;

    // qualité 8 : valeurs Qualite8.* ; sinon valeurs de base
    bool q8 = item->GetTemplate()->GetQuality() == QUALITE_AZIMOV;
    std::string const prefix = q8 ? "Azimov.Desenchantement.Qualite8." : "Azimov.Desenchantement.";

    uint32 amount;
    auto tier = sTiers.find(item->GetEntry());
    if (tier != sTiers.end() && tier->second == 4)
        amount = uint32(std::max(0, sConfigMgr->GetIntDefault(prefix + "Beni", q8 ? 100 : 50)));
    else
    {
        int32 mini = std::max(0, sConfigMgr->GetIntDefault(prefix + "Min", q8 ? 25 : 10));
        int32 maxi = std::max(mini, sConfigMgr->GetIntDefault(prefix + "Max", q8 ? 50 : 25));
        amount = urand(uint32(mini), uint32(maxi));
    }

    uint32 entry = item->GetEntry();
    uint32 count = 1;
    player->DestroyItemCount(item, count, true);

    uint32 currency = uint32(sConfigMgr->GetIntDefault("Azimov.Puissance.MonnaieId", 900));
    if (amount)
        player->ModifyCurrency(currency, int32(amount));

    TC_LOG_DEBUG("entities.player", "Azimov Désenchantement : %s désenchante %u -> %u Puissance Azimov.", player->GetName().c_str(), entry, amount);
    return amount ? amount : 1;
}
