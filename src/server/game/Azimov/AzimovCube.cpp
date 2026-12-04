/*
 * Azimov - Cube d'Azimov : voir AzimovCube.h.
 * worldserver.conf :
 *   Azimov.Cube.Enable     = 1
 *   Azimov.Cube.Gameobject = 1000100   (entrée du gameobject du cube)
 *   Azimov.Cube.HautFait   = 0         (haut fait qui fait apparaître le cube, 0 = toujours visible)
 *   Azimov.Cube.Distance   = 10        (distance max au cube pour extraire / changer un pouvoir, en mètres)
 *   Azimov.Cube.Cout       = 500       (Puissance Azimov payée par pouvoir extrait, monnaie Azimov.Puissance.MonnaieId)
 *
 * Protocole d'addon (préfixe AZCUBE) :
 *   client -> serveur : AZCUBE_Q (état), AZCUBE_X:<sac>:<case> (extraire), AZCUBE_S:<emplacement 1-3>:<sort|0>
 *   serveur -> client : O (ouvrir), R (début), L:<sort>:<emplacement>:<objet>, B:<sac>:<case>:<objet>:<sort>,
 *                       S:<arme>:<armure>:<bijou>, C:<coût>:<possédé>, E (fin), X:<objet>:<sort>:<coût> (extraction réussie)
 */

#include "AzimovCube.h"
#include "Bag.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Player.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "WorldSession.h"
#include <array>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    constexpr uint8 MAX_CUBE_SLOTS = 3;   // 1 = Arme, 2 = Armure, 3 = Bijou
    char const* const ADDON_PREFIX = "AZCUBE";

    std::atomic<bool>   sEnabled{ true };
    std::atomic<uint32> sEntry{ 1000100 };
    std::atomic<uint32> sAchievement{ 0 };
    std::atomic<uint32> sDistance{ 10 };
    std::atomic<uint32> sCost{ 500 };
    std::atomic<uint32> sCurrency{ 900 };

    struct CubeData
    {
        std::map<uint32, uint32> learned;                  // sort -> objet d'origine
        std::array<uint32, MAX_CUBE_SLOTS> slots{};        // sort choisi par emplacement
        std::set<uint32> applied;                          // sorts appliqués par le cube
    };

    std::mutex sLock;                                      // protège sPowers et sPlayers
    std::unordered_map<uint32, uint8> sPowers;             // sort -> emplacement (1-3)
    std::unordered_map<uint32, CubeData> sPlayers;         // guid bas -> données

    void Send(Player* player, std::string const& text)
    {
        player->WhisperAddon(text, ADDON_PREFIX, player);
    }

    void Say(Player* player, char const* text)
    {
        std::string line = "|cffff8000[Cube d'Azimov]|r ";
        line += text;
        ChatHandler(player->GetSession()).SendSysMessage(line.c_str());
    }

    bool CanUse(Player const* player)
    {
        if (!sEnabled.load())
            return false;
        if (player->IsGameMaster())
            return true;
        uint32 achievement = sAchievement.load();
        return !achievement || player->HasAchieved(achievement);
    }

    bool NearCube(Player* player)
    {
        if (player->IsGameMaster())
            return true;
        return player->FindNearestGameObject(sEntry.load(), float(sDistance.load())) != nullptr;
    }

    // Sort de pouvoir porté par cet objet (0 = aucun). Appeler avec sLock tenu.
    uint32 PowerOfItemLocked(ItemTemplate const* proto)
    {
        if (!proto)
            return 0;
        for (ItemEffect const& effect : proto->Effects)
            if (effect.SpellID && effect.Trigger == ITEM_SPELLTRIGGER_ON_EQUIP && sPowers.count(effect.SpellID))
                return effect.SpellID;
        return 0;
    }

    // Un objet équipé (autre que ignore) donne-t-il déjà ce sort ?
    bool ProvidedByEquipment(Player* player, uint32 spellId, Item const* ignore, uint32 forced)
    {
        if (forced && forced == spellId)
            return true;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item || item == ignore || item->IsBroken())
                continue;
            for (ItemEffect const& effect : item->GetTemplate()->Effects)
                if (effect.SpellID == spellId && effect.Trigger == ITEM_SPELLTRIGGER_ON_EQUIP)
                    return true;
        }
        return false;
    }

    // Aura du sort lancée par le joueur ; cubeOnly = seulement la copie du cube (sans objet lanceur).
    bool HasOwnAura(Player* player, uint32 spellId, bool cubeOnly)
    {
        auto range = player->GetOwnedAuras().equal_range(spellId);
        for (auto itr = range.first; itr != range.second; ++itr)
        {
            Aura const* aura = itr->second;
            if (aura->GetCasterGUID() != player->GetGUID())
                continue;
            if (!cubeOnly || aura->GetCastItemGUID().IsEmpty())
                return true;
        }
        return false;
    }

    void RemoveCubeCopy(Player* player, uint32 spellId)
    {
        ObjectGuid guid = player->GetGUID();
        player->RemoveOwnedAuras(spellId, [guid](Aura const* aura)
        {
            return aura->GetCasterGUID() == guid && aura->GetCastItemGUID().IsEmpty();
        });
    }

    void DoRefresh(Player* player, Item const* ignore, uint32 forced)
    {
        uint32 guid = player->GetGUID().GetCounter();
        std::array<uint32, MAX_CUBE_SLOTS> slots{};
        std::set<uint32> previous;
        {
            std::lock_guard<std::mutex> guard(sLock);
            auto itr = sPlayers.find(guid);
            if (itr == sPlayers.end())
                return;
            for (uint8 i = 0; i < MAX_CUBE_SLOTS; ++i)
            {
                uint32 spell = itr->second.slots[i];
                auto power = sPowers.find(spell);
                // pouvoir retiré de la table ou mis dans le mauvais emplacement : ignoré
                if (spell && power != sPowers.end() && power->second == i + 1 && itr->second.learned.count(spell))
                    slots[i] = spell;
            }
            previous = itr->second.applied;
        }

        std::set<uint32> want;
        if (sEnabled.load() && player->IsAlive())
        {
            for (uint32 spell : slots)
            {
                if (!spell)
                    continue;
                SpellInfo const* info = sSpellMgr->GetSpellInfo(spell);
                if (!info)
                    continue;
                // sort passif (plusieurs auras possibles) déjà donné par un objet porté : pas de cumul
                if (info->IsMultiSlotAura() && ProvidedByEquipment(player, spell, ignore, forced))
                    continue;
                want.insert(spell);
            }
        }
        else if (!sEnabled.load())
            want.clear();
        else
            want = previous;   // mort : on ne touche à rien (les auras passives restent)

        for (uint32 spell : previous)
            if (!want.count(spell))
                RemoveCubeCopy(player, spell);

        for (uint32 spell : want)
        {
            SpellInfo const* info = sSpellMgr->GetSpellInfo(spell);
            bool multi = info && info->IsMultiSlotAura();
            if (!HasOwnAura(player, spell, multi))
                player->CastSpell(player, spell, true);
        }

        std::lock_guard<std::mutex> guard(sLock);
        auto itr = sPlayers.find(guid);
        if (itr != sPlayers.end())
            itr->second.applied = want;
    }

    void SendState(Player* player, bool open)
    {
        uint32 guid = player->GetGUID().GetCounter();
        std::vector<std::string> lines;
        {
            std::lock_guard<std::mutex> guard(sLock);
            CubeData& data = sPlayers[guid];

            for (auto const& pair : data.learned)
            {
                auto power = sPowers.find(pair.first);
                if (power == sPowers.end())
                    continue;
                lines.push_back("L:" + std::to_string(pair.first) + ":" + std::to_string(power->second) + ":" + std::to_string(pair.second));
            }

            auto addItem = [&](Item* item, uint8 bag, uint8 slot)
            {
                if (!item || item->IsInTrade())
                    return;
                uint32 spell = PowerOfItemLocked(item->GetTemplate());
                if (!spell || data.learned.count(spell))
                    return;
                lines.push_back("B:" + std::to_string(bag) + ":" + std::to_string(slot) + ":" + std::to_string(item->GetEntry()) + ":" + std::to_string(spell));
            };

            for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
                addItem(player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot), INVENTORY_SLOT_BAG_0, slot);
            for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
                if (Bag* bag = player->GetBagByPos(bagSlot))
                    for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
                        addItem(bag->GetItemByPos(uint8(slot)), bagSlot, uint8(slot));

            lines.push_back("S:" + std::to_string(data.slots[0]) + ":" + std::to_string(data.slots[1]) + ":" + std::to_string(data.slots[2]));
        }
        lines.push_back("C:" + std::to_string(sCost.load()) + ":" + std::to_string(player->GetCurrency(sCurrency.load(), false)));

        if (open)
            Send(player, "O");
        Send(player, "R");
        for (std::string const& line : lines)
            Send(player, line);
        Send(player, "E");
    }

    bool IsBagPosition(Player* player, uint8 bag, uint8 slot)
    {
        if (bag == INVENTORY_SLOT_BAG_0)
            return slot >= INVENTORY_SLOT_ITEM_START && slot < INVENTORY_SLOT_ITEM_END;
        if (bag >= INVENTORY_SLOT_BAG_START && bag < INVENTORY_SLOT_BAG_END)
            if (Bag* container = player->GetBagByPos(bag))
                return slot < container->GetBagSize();
        return false;
    }

    void Extract(Player* player, uint8 bag, uint8 slot)
    {
        if (!CanUse(player) || !NearCube(player))
        {
            Say(player, "Approchez-vous du cube pour extraire un pouvoir.");
            return;
        }
        if (!IsBagPosition(player, bag, slot))
            return;

        Item* item = player->GetItemByPos(bag, slot);
        if (!item || item->IsInTrade())
            return;

        uint32 guid = player->GetGUID().GetCounter();
        uint32 entry = item->GetEntry();
        uint32 spell = 0;
        {
            std::lock_guard<std::mutex> guard(sLock);
            spell = PowerOfItemLocked(item->GetTemplate());
            if (spell && sPlayers[guid].learned.count(spell))
            {
                Say(player, "Ce pouvoir est déjà extrait.");
                return;
            }
        }
        if (!spell)
        {
            Say(player, "Cet objet n'a aucun pouvoir à extraire.");
            return;
        }

        uint32 const cost = sCost.load();
        uint32 const currency = sCurrency.load();
        if (cost && !player->HasCurrency(currency, cost))
        {
            std::string text = "Il faut " + std::to_string(cost) + " Puissance Azimov pour extraire ce pouvoir.";
            Say(player, text.c_str());
            return;
        }

        player->DestroyItem(bag, slot, true);
        if (cost)
            player->ModifyCurrency(currency, -int32(cost));
        {
            std::lock_guard<std::mutex> guard(sLock);
            sPlayers[guid].learned[spell] = entry;
        }
        CharacterDatabase.PExecute("REPLACE INTO character_azimov_cube (guid, spell, item) VALUES (%u, %u, %u)", guid, spell, entry);
        TC_LOG_INFO("server.azimov", "Cube d'Azimov : %s extrait le pouvoir %u (objet %u détruit, %u Puissance)", player->GetName().c_str(), spell, entry, cost);

        Send(player, "X:" + std::to_string(entry) + ":" + std::to_string(spell) + ":" + std::to_string(cost));
        SendState(player, false);
    }

    void SetSlot(Player* player, uint8 slot, uint32 spell)
    {
        if (slot < 1 || slot > MAX_CUBE_SLOTS)
            return;
        if (!CanUse(player) || !NearCube(player))
        {
            Say(player, "Approchez-vous du cube pour changer de pouvoir.");
            return;
        }

        uint32 guid = player->GetGUID().GetCounter();
        {
            std::lock_guard<std::mutex> guard(sLock);
            CubeData& data = sPlayers[guid];
            if (spell)
            {
                auto power = sPowers.find(spell);
                if (!data.learned.count(spell) || power == sPowers.end() || power->second != slot)
                    return;
            }
            data.slots[slot - 1] = spell;
        }

        if (spell)
            CharacterDatabase.PExecute("REPLACE INTO character_azimov_cube_slots (guid, slot, spell) VALUES (%u, %u, %u)", guid, uint32(slot), spell);
        else
            CharacterDatabase.PExecute("DELETE FROM character_azimov_cube_slots WHERE guid = %u AND slot = %u", guid, uint32(slot));

        DoRefresh(player, nullptr, 0);
        SendState(player, false);
    }
}

namespace AzimovCube
{
    void LoadConfig()
    {
        sEnabled = sConfigMgr->GetBoolDefault("Azimov.Cube.Enable", true);
        sEntry = uint32(sConfigMgr->GetIntDefault("Azimov.Cube.Gameobject", 1000100));
        sAchievement = uint32(sConfigMgr->GetIntDefault("Azimov.Cube.HautFait", 0));
        sDistance = uint32(sConfigMgr->GetIntDefault("Azimov.Cube.Distance", 10));
        sCost = uint32(std::max(0, sConfigMgr->GetIntDefault("Azimov.Cube.Cout", 500)));
        sCurrency = uint32(sConfigMgr->GetIntDefault("Azimov.Puissance.MonnaieId", 900));
    }

    void LoadPowers()
    {
        std::unordered_map<uint32, uint8> powers;
        if (QueryResult result = WorldDatabase.Query("SELECT spell, slot FROM azimov_cube_powers"))
        {
            do
            {
                Field* fields = result->Fetch();
                uint32 spell = fields[0].GetUInt32();
                uint8 slot = fields[1].GetUInt8();
                if (!sSpellMgr->GetSpellInfo(spell) || slot < 1 || slot > MAX_CUBE_SLOTS)
                {
                    TC_LOG_ERROR("sql.sql", "azimov_cube_powers : sort %u inconnu ou emplacement %u invalide (1-3), ignoré.", spell, uint32(slot));
                    continue;
                }
                powers[spell] = slot;
            } while (result->NextRow());
        }

        std::lock_guard<std::mutex> guard(sLock);
        sPowers.swap(powers);
        TC_LOG_INFO("server.loading", ">> Cube d'Azimov : %u pouvoirs chargés", uint32(sPowers.size()));
    }

    bool IsHiddenFor(WorldObject const* seer, WorldObject const* obj)
    {
        uint32 achievement = sAchievement.load(std::memory_order_relaxed);
        if (!achievement || obj->GetTypeId() != TYPEID_GAMEOBJECT || obj->GetEntry() != sEntry.load(std::memory_order_relaxed))
            return false;
        Player const* player = seer->ToPlayer();
        if (!player || player->IsGameMaster())
            return false;
        return !player->HasAchieved(achievement);
    }

    void OnAchievementCompleted(Player* player, uint32 achievementId)
    {
        uint32 achievement = sAchievement.load();
        if (achievement && achievement == achievementId && player->IsInWorld())
            player->UpdateObjectVisibility();
    }

    void OnEquipSpell(Player* player, uint32 spellId, Item* item, bool apply)
    {
        {
            std::lock_guard<std::mutex> guard(sLock);
            auto itr = sPlayers.find(player->GetGUID().GetCounter());
            if (itr == sPlayers.end())
                return;
            CubeData const& data = itr->second;
            if (std::find(data.slots.begin(), data.slots.end(), spellId) == data.slots.end())
                return;
        }
        if (apply)
            DoRefresh(player, nullptr, spellId);            // l'objet vient d'être équipé : il donne ce sort
        else
            DoRefresh(player, item, 0);                     // l'objet est retiré : il ne compte plus
    }

    void OnLogin(Player* player)
    {
        uint32 guid = player->GetGUID().GetCounter();
        CubeData data;
        if (QueryResult result = CharacterDatabase.PQuery("SELECT spell, item FROM character_azimov_cube WHERE guid = %u", guid))
        {
            do
            {
                Field* fields = result->Fetch();
                data.learned[fields[0].GetUInt32()] = fields[1].GetUInt32();
            } while (result->NextRow());
        }
        if (QueryResult result = CharacterDatabase.PQuery("SELECT slot, spell FROM character_azimov_cube_slots WHERE guid = %u", guid))
        {
            do
            {
                Field* fields = result->Fetch();
                uint8 slot = fields[0].GetUInt8();
                if (slot >= 1 && slot <= MAX_CUBE_SLOTS)
                    data.slots[slot - 1] = fields[1].GetUInt32();
            } while (result->NextRow());
        }
        {
            std::lock_guard<std::mutex> guard(sLock);
            sPlayers[guid] = data;
        }
        DoRefresh(player, nullptr, 0);
    }

    void OnLogout(Player* player)
    {
        std::lock_guard<std::mutex> guard(sLock);
        sPlayers.erase(player->GetGUID().GetCounter());
    }

    void OnDelete(uint32 guidLow)
    {
        CharacterDatabase.PExecute("DELETE FROM character_azimov_cube WHERE guid = %u", guidLow);
        CharacterDatabase.PExecute("DELETE FROM character_azimov_cube_slots WHERE guid = %u", guidLow);
    }

    void Refresh(Player* player)
    {
        DoRefresh(player, nullptr, 0);
    }

    void HandleAddon(Player* player, std::string const& msg)
    {
        if (!sEnabled.load())
            return;

        if (msg == "AZCUBE_Q")
            SendState(player, false);
        else if (msg.compare(0, 9, "AZCUBE_X:") == 0)
        {
            char* end = nullptr;
            unsigned long bag = strtoul(msg.c_str() + 9, &end, 10);
            unsigned long slot = (end && *end == ':') ? strtoul(end + 1, nullptr, 10) : 999;
            if (bag <= 255 && slot <= 255)
                Extract(player, uint8(bag), uint8(slot));
        }
        else if (msg.compare(0, 9, "AZCUBE_S:") == 0)
        {
            char* end = nullptr;
            unsigned long slot = strtoul(msg.c_str() + 9, &end, 10);
            unsigned long spell = (end && *end == ':') ? strtoul(end + 1, nullptr, 10) : 0;
            if (slot >= 1 && slot <= MAX_CUBE_SLOTS)
                SetSlot(player, uint8(slot), uint32(spell));
        }
    }

    void Open(Player* player, GameObject* /*cube*/)
    {
        if (!CanUse(player))
        {
            Say(player, "Le cube reste scellé.");
            return;
        }
        SendState(player, true);
    }
}
