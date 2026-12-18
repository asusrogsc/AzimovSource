/*
 * Azimov - Boutique en points de vote (fenêtre AzimovBoutique.lua du client)
 *
 * Les points viennent du site (base auth, `azimov_vote`). Le catalogue est dans la base world
 * (`azimov_boutique`), les achats dans la base auth (`azimov_boutique_achat`).
 *
 * Le client n'envoie que le numéro de l'article et le prix affiché : le serveur vérifie tout
 * (article, prix, solde, place), débite les points, puis donne l'article.
 * Un achat payé mais pas encore remis (`livre` = 0) est remis à la connexion suivante.
 *
 * Messages d'addon (préfixe AZSHOP), chuchotés du joueur à lui-même :
 *   "AZSHOP:L"              catalogue     -> "R:<points>:<heures>:<remise>", "U:<adresse>", "A:...", "D:...", "E"
 *   "AZSHOP:P"              solde         -> "P:<points>"
 *   "AZSHOP:H"              historique    -> "HR", "H:...", "HE"
 *   "AZSHOP:B:<id>:<prix>"  achat         -> "K:<id>:<points>" ou "X:<raison>"
 */

#include "ScriptMgr.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "RBAC.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "World.h"
#include "WorldSession.h"
#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
    enum ArticleType : uint8
    {
        ARTICLE_MOUNT       = 1, // valeur = sort de la monture
        ARTICLE_PET         = 2, // valeur = sort de la mascotte
        ARTICLE_APPEARANCE  = 3, // valeur = objets séparés par des virgules (apparences débloquées, objets non donnés)
        ARTICLE_ITEM        = 4  // valeur = objet, donné en `nombre` exemplaires
    };

    struct Article
    {
        uint32 Id = 0;
        uint8 Category = 0;
        uint8 Type = 0;
        std::vector<uint32> Values;
        std::string RawValues;
        uint32 Count = 1;
        uint32 Price = 0;
        bool Weekly = false;
        uint32 Creature = 0;
        std::string Name;
        std::string Description;
    };

    constexpr uint32 WEEK_SECONDS = 7 * 24 * 3600;
    constexpr uint32 WEEK_OFFSET = 3 * 24 * 3600; // le 01/01/1970 était un jeudi : la semaine change le lundi (UTC)
    constexpr int64 REQUEST_DELAY_MS = 400;
    constexpr int64 BUY_DELAY_MS = 1500;

    std::string const ADDON_PREFIX = "AZSHOP";
    std::string const COMMAND_PREFIX = "AZSHOP:";

    bool Enabled = false;
    uint32 WeeklyDiscount = 30;
    std::string VoteUrl;
    std::vector<Article> Catalogue;          // trié par catégorie puis ordre
    std::map<std::pair<uint32, char>, int64> LastRequest; // (compte, commande) -> ms
    uint32 PurchaseCounter = 0;

    // Apparences débloquées des comptes connectés (OnItemObtained peut venir d'un fil de carte)
    std::mutex AppearanceLock;
    std::unordered_map<uint32, std::set<uint32>> Appearances;

    int64 NowMs() { return int64(GameTime::GetGameTimeMS()); }

    void Send(Player* player, std::string const& text)
    {
        player->WhisperAddon(text, ADDON_PREFIX, player);
    }

    void Refuse(Player* player, std::string const& reason)
    {
        Send(player, "X:" + reason);
    }

    // Les champs sont séparés par ~ et un message d'addon ne dépasse pas 255 octets
    std::string Clean(std::string text, size_t maxBytes)
    {
        for (char& c : text)
            if (c == '~' || c == '\n' || c == '\r')
                c = ' ';
        if (text.size() > maxBytes)
        {
            size_t end = maxBytes;
            while (end > 0 && (uint8(text[end]) & 0xC0) == 0x80) // ne pas couper un caractère accentué
                --end;
            text.resize(end);
        }
        return text;
    }

    std::vector<uint32> ParseIds(std::string const& text)
    {
        std::vector<uint32> ids;
        uint32 value = 0;
        bool digits = false;
        for (char c : text + ",")
        {
            if (c >= '0' && c <= '9')
            {
                value = value * 10 + uint32(c - '0');
                digits = true;
            }
            else if (digits)
            {
                ids.push_back(value);
                value = 0;
                digits = false;
            }
        }
        return ids;
    }

    // PNJ montré dans l'aperçu 3D
    uint32 PreviewCreature(uint8 type, uint32 spellId)
    {
        SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
        if (!info)
            return 0;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            if (type == ARTICLE_MOUNT && info->Effects[i].ApplyAuraName == SPELL_AURA_MOUNTED)
                return uint32(info->Effects[i].MiscValue);
            if (type == ARTICLE_PET && info->Effects[i].Effect == SPELL_EFFECT_SUMMON)
                return uint32(info->Effects[i].MiscValue);
        }
        return 0;
    }

    bool IsValid(uint8 type, std::vector<uint32> const& values)
    {
        if (values.empty())
            return false;
        switch (type)
        {
            case ARTICLE_MOUNT:
            case ARTICLE_PET:
                return values.size() == 1 && sSpellMgr->GetSpellInfo(values[0]) != nullptr;
            case ARTICLE_ITEM:
                return values.size() == 1 && sObjectMgr->GetItemTemplate(values[0]) != nullptr;
            case ARTICLE_APPEARANCE:
                return std::all_of(values.begin(), values.end(), [](uint32 id) { return sObjectMgr->GetItemTemplate(id) != nullptr; });
            default:
                return false;
        }
    }

    // Une table absente arrêterait le worldserver : on vérifie avant de la lire
    template <class Pool>
    bool TablesExist(Pool& database, char const* names, uint64 expected)
    {
        QueryResult result = database.PQuery("SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME IN (%s)", names);
        return result && (*result)[0].GetUInt64() == expected;
    }

    uint32 LoadCatalogue()
    {
        Catalogue.clear();
        Enabled = false;

        if (!sConfigMgr->GetBoolDefault("Azimov.Boutique.Enable", true))
            return 0;

        WeeklyDiscount = uint32(std::min(90, std::max(0, sConfigMgr->GetIntDefault("Azimov.Boutique.Remise", 30))));
        VoteUrl = Clean(sConfigMgr->GetStringDefault("Azimov.Boutique.AdresseVote", "http://163.172.102.172/voter.php"), 200);

        if (!TablesExist(WorldDatabase, "'azimov_boutique'", 1))
        {
            TC_LOG_ERROR("server.loading", ">> Boutique Azimov désactivée : table azimov_boutique absente de la base world.");
            return 0;
        }
        if (!TablesExist(LoginDatabase, "'azimov_vote', 'azimov_boutique_achat'", 2))
        {
            TC_LOG_ERROR("server.loading", ">> Boutique Azimov désactivée : table azimov_vote ou azimov_boutique_achat absente de la base auth.");
            return 0;
        }

        Enabled = true;
        QueryResult result = WorldDatabase.Query("SELECT id, categorie, type, valeur, nombre, prix, semaine, nom, description FROM azimov_boutique WHERE actif = 1 ORDER BY categorie, ordre, id");
        if (!result)
            return 0;

        do
        {
            Field* fields = result->Fetch();
            Article article;
            article.Id = fields[0].GetUInt32();
            article.Category = fields[1].GetUInt8();
            article.Type = fields[2].GetUInt8();
            article.RawValues = fields[3].GetString();
            article.Values = ParseIds(article.RawValues);
            article.Count = std::max<uint32>(1, fields[4].GetUInt32());
            article.Price = fields[5].GetUInt32();
            article.Weekly = fields[6].GetUInt8() != 0;
            article.Name = Clean(fields[7].GetString(), 80);
            article.Description = Clean(fields[8].GetString(), 220);

            if (!article.Price || article.RawValues.size() > 100 || !IsValid(article.Type, article.Values))
            {
                TC_LOG_ERROR("sql.sql", "Boutique Azimov : article %u ignoré (prix nul, type, sort ou objet inconnu).", article.Id);
                continue;
            }

            article.Creature = PreviewCreature(article.Type, article.Values[0]);
            Catalogue.push_back(std::move(article));
        } while (result->NextRow());

        return uint32(Catalogue.size());
    }

    // Offre de la semaine : un article marqué `semaine`, à tour de rôle
    uint32 WeeklyArticleId()
    {
        if (!WeeklyDiscount)
            return 0;
        std::vector<uint32> candidates;
        for (Article const& article : Catalogue)
            if (article.Weekly)
                candidates.push_back(article.Id);
        if (candidates.empty())
            return 0;
        std::sort(candidates.begin(), candidates.end());
        uint32 week = uint32((uint64(GameTime::GetGameTime()) + WEEK_OFFSET) / WEEK_SECONDS);
        return candidates[week % candidates.size()];
    }

    uint32 HoursLeftThisWeek()
    {
        uint32 elapsed = uint32((uint64(GameTime::GetGameTime()) + WEEK_OFFSET) % WEEK_SECONDS);
        return (WEEK_SECONDS - elapsed + 3599) / 3600;
    }

    uint32 CurrentPrice(Article const& article, uint32 weeklyId)
    {
        if (article.Id != weeklyId)
            return article.Price;
        return std::max<uint32>(1, (article.Price * (100 - WeeklyDiscount) + 50) / 100);
    }

    uint32 ReadPoints(uint32 accountId)
    {
        QueryResult result = LoginDatabase.PQuery("SELECT CAST(GREATEST(points, 0) AS UNSIGNED) FROM azimov_vote WHERE account_id = %u", accountId);
        return result ? uint32((*result)[0].GetUInt64()) : 0;
    }

    bool HasAllAppearances(uint32 accountId, std::vector<uint32> const& items)
    {
        std::lock_guard<std::mutex> guard(AppearanceLock);
        std::set<uint32> const& known = Appearances[accountId];
        return std::all_of(items.begin(), items.end(), [&known](uint32 item) { return known.count(item) != 0; });
    }

    bool IsOwned(Player* player, uint8 type, std::vector<uint32> const& values)
    {
        switch (type)
        {
            case ARTICLE_MOUNT:
            case ARTICLE_PET:
                return player->HasSpell(values[0]);
            case ARTICLE_APPEARANCE:
                return HasAllAppearances(player->GetSession()->GetAccountId(), values);
            default:
                return false;
        }
    }

    bool HasRoom(Player* player, uint8 type, std::vector<uint32> const& values, uint32 count)
    {
        if (type != ARTICLE_ITEM)
            return true;
        ItemPosCountVec dest;
        return player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, values[0], count) == EQUIP_ERR_OK;
    }

    // Donne l'article ; la place dans les sacs est vérifiée avant
    bool Deliver(Player* player, uint8 type, std::vector<uint32> const& values, uint32 count)
    {
        uint32 accountId = player->GetSession()->GetAccountId();
        switch (type)
        {
            case ARTICLE_MOUNT:
            case ARTICLE_PET:
                if (!player->HasSpell(values[0]))
                    player->LearnSpell(values[0], false);
                CharacterDatabase.PExecute("INSERT IGNORE INTO %s (account, spell) VALUES (%u, %u)",
                    type == ARTICLE_MOUNT ? "account_mounts" : "account_pets", accountId, values[0]);
                return true;
            case ARTICLE_APPEARANCE:
                // même chemin qu'un objet ramassé : azimov_account_appearances l'ajoute à la collection
                for (uint32 item : values)
                    sScriptMgr->OnPlayerItemObtained(player, item);
                return true;
            case ARTICLE_ITEM:
                return player->AddItem(values[0], count);
            default:
                return false;
        }
    }

    void MarkDelivered(uint32 purchaseId)
    {
        LoginDatabase.PExecute("UPDATE azimov_boutique_achat SET livre = 1 WHERE id = %u", purchaseId);
    }

    // Achats payés mais pas remis (arrêt du serveur au mauvais moment, sacs pleins)
    void DeliverPending(Player* player)
    {
        QueryResult result = LoginDatabase.PQuery("SELECT id, type, valeur, nombre, nom FROM azimov_boutique_achat WHERE account_id = %u AND guid = %u AND livre = 0 ORDER BY id",
            player->GetSession()->GetAccountId(), player->GetGUID().GetCounter());
        if (!result)
            return;

        do
        {
            Field* fields = result->Fetch();
            uint32 purchaseId = fields[0].GetUInt32();
            uint8 type = fields[1].GetUInt8();
            std::vector<uint32> values = ParseIds(fields[2].GetString());
            uint32 count = fields[3].GetUInt32();
            std::string name = fields[4].GetString();

            if (!IsValid(type, values))
                continue;

            if (!HasRoom(player, type, values, count) || !Deliver(player, type, values, count))
            {
                ChatHandler(player->GetSession()).SendSysMessage(("|cffffd100[Boutique]|r " + name + " vous attend : libérez de la place dans vos sacs puis reconnectez-vous.").c_str());
                continue;
            }
            MarkDelivered(purchaseId);
            ChatHandler(player->GetSession()).SendSysMessage(("|cffffd100[Boutique]|r Achat remis : " + name + ".").c_str());
        } while (result->NextRow());
    }

    void SendCatalogue(Player* player)
    {
        uint32 weeklyId = WeeklyArticleId();
        Send(player, Trinity::StringFormat("R:%u:%u:%u", ReadPoints(player->GetSession()->GetAccountId()), HoursLeftThisWeek(), WeeklyDiscount));
        Send(player, "U:" + VoteUrl);
        for (Article const& article : Catalogue)
        {
            Send(player, Trinity::StringFormat("A:%u~%u~%u~%u~%u~%u~%u~%u~%s~%s", article.Id, uint32(article.Category), uint32(article.Type),
                article.Count, CurrentPrice(article, weeklyId), article.Price, article.Creature,
                IsOwned(player, article.Type, article.Values) ? 1 : 0, article.RawValues.c_str(), article.Name.c_str()));
            if (!article.Description.empty())
                Send(player, Trinity::StringFormat("D:%u~%s", article.Id, article.Description.c_str()));
        }
        Send(player, "E");
    }

    void SendHistory(Player* player)
    {
        Send(player, "HR");
        if (QueryResult result = LoginDatabase.PQuery("SELECT DATE_FORMAT(achete_le, '%%d/%%m/%%Y %%H:%%i'), nom, prix, personnage, livre FROM azimov_boutique_achat WHERE account_id = %u ORDER BY id DESC LIMIT 30",
            player->GetSession()->GetAccountId()))
        {
            do
            {
                Field* fields = result->Fetch();
                Send(player, Trinity::StringFormat("H:%s~%s~%u~%s~%u", fields[0].GetString().c_str(), Clean(fields[1].GetString(), 80).c_str(),
                    fields[2].GetUInt32(), fields[3].GetString().c_str(), uint32(fields[4].GetUInt8())));
            } while (result->NextRow());
        }
        Send(player, "HE");
    }

    void Buy(Player* player, uint32 articleId, uint32 shownPrice)
    {
        uint32 accountId = player->GetSession()->GetAccountId();

        auto itr = std::find_if(Catalogue.begin(), Catalogue.end(), [articleId](Article const& a) { return a.Id == articleId; });
        if (itr == Catalogue.end())
            return Refuse(player, "Cet article n'est plus en vente.");

        Article const article = *itr;
        uint32 price = CurrentPrice(article, WeeklyArticleId());
        if (price != shownPrice)
        {
            Refuse(player, "Le prix vient de changer : vérifiez-le avant d'acheter.");
            return SendCatalogue(player);
        }
        if (player->IsBeingTeleported() || !player->IsInWorld())
            return Refuse(player, "Impossible pendant un déplacement.");
        if (IsOwned(player, article.Type, article.Values))
            return Refuse(player, "Vous possédez déjà cet article.");
        if (!HasRoom(player, article.Type, article.Values, article.Count))
            return Refuse(player, "Pas assez de place dans vos sacs.");
        if (ReadPoints(accountId) < price)
            return Refuse(player, "Vous n'avez pas assez de points de vote.");

        // Débit et reçu dans la même transaction : le reçu n'est écrit que si le solde suffit,
        // et les points ne sont retirés que si le reçu existe. On relit ensuite le reçu.
        std::string receipt = Trinity::StringFormat("%u-%u-%u", accountId, uint32(GameTime::GetGameTime()), ++PurchaseCounter);
        std::string name = article.Name;
        std::string character = player->GetName();
        LoginDatabase.EscapeString(name);
        LoginDatabase.EscapeString(character);

        LoginDatabaseTransaction trans = LoginDatabase.BeginTransaction();
        trans->PAppend("INSERT INTO azimov_boutique_achat (recu, account_id, guid, personnage, article, type, valeur, nombre, nom, prix) "
            "SELECT '%s', account_id, %u, '%s', %u, %u, '%s', %u, '%s', %u FROM azimov_vote WHERE account_id = %u AND points >= %u",
            receipt.c_str(), player->GetGUID().GetCounter(), character.c_str(), article.Id, uint32(article.Type), article.RawValues.c_str(),
            article.Count, name.c_str(), price, accountId, price);
        trans->PAppend("UPDATE azimov_vote SET points = points - %u WHERE account_id = %u AND EXISTS (SELECT 1 FROM azimov_boutique_achat WHERE recu = '%s')",
            price, accountId, receipt.c_str());
        LoginDatabase.DirectCommitTransaction(trans);

        QueryResult paid = LoginDatabase.PQuery("SELECT id FROM azimov_boutique_achat WHERE recu = '%s'", receipt.c_str());
        if (!paid)
            return Refuse(player, "Achat refusé : aucun point n'a été retiré.");

        if (!Deliver(player, article.Type, article.Values, article.Count))
        {
            TC_LOG_ERROR("scripts", "Boutique Azimov : achat %s payé mais non remis, il le sera à la prochaine connexion.", receipt.c_str());
            return Refuse(player, "Achat payé : il vous sera remis à votre prochaine connexion.");
        }

        MarkDelivered((*paid)[0].GetUInt32());
        player->SaveToDB();
        Send(player, Trinity::StringFormat("K:%u:%u", article.Id, ReadPoints(accountId)));
    }

    // Délai propre à chaque commande : ouvrir la boutique juste après Collections reste possible
    bool Throttled(uint32 accountId, char command, int64 delay)
    {
        int64 now = NowMs();
        std::pair<uint32, char> key(accountId, command);
        auto itr = LastRequest.find(key);
        if (itr != LastRequest.end() && now >= itr->second && now - itr->second < delay)
            return true;
        LastRequest[key] = now;
        return false;
    }
}

class azimov_boutique_world : public WorldScript
{
public:
    azimov_boutique_world() : WorldScript("azimov_boutique_world") { }

    void OnStartup() override
    {
        uint32 count = LoadCatalogue();
        TC_LOG_INFO("server.loading", ">> Boutique Azimov : %u articles%s", count, Enabled ? "" : " (désactivée)");
    }
};

class azimov_boutique_player : public PlayerScript
{
public:
    azimov_boutique_player() : PlayerScript("azimov_boutique_player") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (!player || !Enabled)
            return;

        uint32 accountId = player->GetSession()->GetAccountId();
        std::set<uint32> known;
        if (QueryResult result = CharacterDatabase.PQuery("SELECT item FROM account_appearances WHERE account = %u", accountId))
        {
            do
                known.insert((*result)[0].GetUInt32());
            while (result->NextRow());
        }
        {
            std::lock_guard<std::mutex> guard(AppearanceLock);
            Appearances[accountId] = std::move(known);
        }

        DeliverPending(player);

        uint32 points = ReadPoints(accountId);
        uint32 cheapest = 0;
        for (Article const& article : Catalogue)
            if (!cheapest || article.Price < cheapest)
                cheapest = article.Price;
        if (cheapest && points >= cheapest)
            ChatHandler(player->GetSession()).SendSysMessage(Trinity::StringFormat("|cffffd100[Boutique]|r Vous avez %u points de vote à dépenser : bouton Collections, puis Boutique (ou /boutique).", points).c_str());
    }

    void OnLogout(Player* player) override
    {
        if (!player)
            return;
        uint32 accountId = player->GetSession()->GetAccountId();
        for (char command : { 'L', 'P', 'H' })
            LastRequest.erase({ accountId, command });
        std::lock_guard<std::mutex> guard(AppearanceLock);
        Appearances.erase(accountId);
    }

    void OnItemObtained(Player* player, uint32 itemEntry) override
    {
        if (!player || !player->IsInWorld())
            return;
        std::lock_guard<std::mutex> guard(AppearanceLock);
        auto itr = Appearances.find(player->GetSession()->GetAccountId());
        if (itr != Appearances.end())
            itr->second.insert(itemEntry);
    }

    void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg, Player* receiver) override
    {
        if (!player || player != receiver || type != CHAT_MSG_WHISPER || lang != LANG_ADDON)
            return;
        if (msg.compare(0, COMMAND_PREFIX.size(), COMMAND_PREFIX) != 0)
            return;

        if (!Enabled)
            return Refuse(player, "La boutique est fermée pour le moment.");

        uint32 accountId = player->GetSession()->GetAccountId();
        std::string command = msg.substr(COMMAND_PREFIX.size());

        if (command.compare(0, 2, "B:") == 0)
        {
            std::vector<uint32> args = ParseIds(command);
            if (args.size() != 2)
                return;
            if (Throttled(accountId, 'B', BUY_DELAY_MS))
                return Refuse(player, "Patientez un instant avant le prochain achat.");
            return Buy(player, args[0], args[1]);
        }

        if (command != "L" && command != "P" && command != "H")
            return;
        if (Throttled(accountId, command[0], REQUEST_DELAY_MS))
            return;

        if (command == "L")
            SendCatalogue(player);
        else if (command == "P")
            Send(player, Trinity::StringFormat("P:%u", ReadPoints(accountId)));
        else
            SendHistory(player);
    }
};

// .azboutique : relit le catalogue sans redémarrer
class azimov_boutique_command : public CommandScript
{
public:
    azimov_boutique_command() : CommandScript("azimov_boutique_command") { }

    std::vector<ChatCommand> GetCommands() const override
    {
        static std::vector<ChatCommand> commandTable =
        {
            { "azboutique", rbac::RBAC_PERM_COMMAND_RELOAD, true, &HandleReload, "" },
        };
        return commandTable;
    }

    static bool HandleReload(ChatHandler* handler, char const* /*args*/)
    {
        uint32 count = LoadCatalogue();
        handler->SendSysMessage(Trinity::StringFormat("Boutique : %u articles chargés%s.", count, Enabled ? "" : " (désactivée, voir le journal du serveur)").c_str());
        return true;
    }
};

void AddSC_azimov_boutique()
{
    new azimov_boutique_world();
    new azimov_boutique_player();
    new azimov_boutique_command();
}
