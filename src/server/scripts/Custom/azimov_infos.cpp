/*
 * Azimov - Classements « Infos serveur » (fenêtre AzimovInfos.lua du client, bouton à droite de Collections)
 *
 * Compteurs par personnage, au total (semaine = 0) et pour la semaine en cours (change le lundi 00:00 UTC),
 * dans la base characters : `azimov_classement`. Premiers du royaume : `azimov_premiers`.
 * Le site pourra lire ces deux tables directement.
 *
 *   JcJ : victoires honorables (contre de vrais joueurs seulement), champs de bataille joués / gagnés,
 *         drapeaux capturés / rendus (Goulet, Pics-Jumeaux), meilleure série de victoires honorables sans mourir.
 *         Un champ de bataille dont l'équipe adverse est au moins pour moitié faite de bots ne compte pas.
 *   JcE : score (par boss tué : 1 normal, 2 héroïque, 3 prestige ou tourment ; raids : 1 normal, 2 héroïque ;
 *         boss du monde : 1), boss tués, donjons terminés, boss du monde tués, premiers du royaume.
 *   Les bots et les MJ en mode MJ ne comptent jamais.
 *
 * Messages d'addon (préfixe AZINFO), chuchotés du joueur à lui-même :
 *   "AZINFO:C:<classement>:<période>"  -> "R:<classement>:<période>:<heures avant la remise à zéro>",
 *                                          "L:rang~nom~classe~race~faction~valeur~valeur2" (25 au plus),
 *                                          "M:rang~valeur~valeur2" (le joueur), "E"
 *   "AZINFO:F"                         -> "FR", "F:date~boss~difficulté~lieu~joueurs" (50 au plus), "FE"
 *
 * worldserver.conf (facultatif) :
 *   Azimov.Infos.Enable   = 1
 *   Azimov.Infos.Boss     = "1045218,1045227,1045230,1045233"   boss custom comptés en plus des boss Blizzard
 *   Azimov.Infos.BossFin  = "1045230"                           boss custom qui terminent un donjon
 *   Azimov.Infos.Annonce  = 1                                   annonce des premiers du royaume à tout le serveur
 *
 * Commandes MJ (administrateur) : .premiers liste, .premiers supprimer <boss> [difficulté]
 */

#include "ScriptMgr.h"
#include "Battleground.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "RBAC.h"
#include "Group.h"
#include "Log.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "StringFormat.h"
#include "Util.h"
#include "World.h"
#include "WorldSession.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
    constexpr uint32 WEEK_SECONDS = 7 * 24 * 3600;
    constexpr uint32 WEEK_OFFSET = 3 * 24 * 3600;   // le 01/01/1970 était un jeudi : la semaine change le lundi (UTC)
    constexpr int64 REQUEST_DELAY_MS = 250;
    constexpr uint32 CACHE_SECONDS = 30;
    constexpr uint32 BOARD_SIZE = 25;
    constexpr uint32 FIRSTS_SHOWN = 50;
    constexpr float WORLD_BOSS_RANGE = 150.0f;

    std::string const ADDON_PREFIX = "AZINFO";
    std::string const COMMAND_PREFIX = "AZINFO:";

    bool Enabled = false;
    bool Announce = true;
    std::set<uint32> ExtraBosses;
    std::set<uint32> FinalBosses;

    struct Board
    {
        char Key;
        char const* Column;
        char const* Second;     // deuxième valeur affichée, nullptr = aucune
    };

    Board const Boards[] =
    {
        { 'k', "victoires_honorables", nullptr },
        { 'b', "bg_gagnes", "bg_joues" },
        { 'f', "drapeaux_pris", "drapeaux_rendus" },
        { 's', "meilleure_serie", nullptr },
        { 'p', "score_jce", "boss_tues" },
        { 'd', "donjons", nullptr },
        { 'w', "boss_mondiaux", nullptr },
    };

    Board const* FindBoard(char key)
    {
        for (Board const& board : Boards)
            if (board.Key == key)
                return &board;
        return nullptr;
    }

    // Compteurs ajoutés en une fois (total + semaine)
    struct Gains
    {
        uint32 HonorableKills = 0;
        uint32 BgPlayed = 0;
        uint32 BgWon = 0;
        uint32 FlagCaptures = 0;
        uint32 FlagReturns = 0;
        uint32 Score = 0;
        uint32 Bosses = 0;
        uint32 Dungeons = 0;
        uint32 WorldBosses = 0;
        uint32 BestStreak = 0;  // valeur, pas un ajout
    };

    std::mutex Lock;                                           // tout ce qui suit est touché depuis les fils des cartes
    std::unordered_map<uint32, uint32> Streaks;                // guid -> série en cours
    std::set<std::pair<uint32, uint32>> FirstsKnown;           // (boss, difficulté)
    std::map<std::pair<uint32, uint32>, time_t> DungeonsDone;  // (instance, guid) -> heure, évite de compter deux fois
    std::vector<std::string> PendingAnnounces;

    std::map<std::pair<char, uint32>, std::pair<time_t, std::vector<std::string>>> BoardCache;
    std::pair<time_t, std::vector<std::string>> FirstsCache;
    std::map<std::pair<uint32, char>, int64> LastRequest;

    uint32 CurrentWeek(time_t now) { return uint32((uint64(now) + WEEK_OFFSET) / WEEK_SECONDS); }
    uint32 HoursLeft(time_t now) { return (WEEK_SECONDS - uint32((uint64(now) + WEEK_OFFSET) % WEEK_SECONDS)) / 3600; }

    std::string Clean(std::string text, size_t maxBytes)
    {
        for (char& c : text)
            if (c == '~' || c == '\n' || c == '\r' || c == '|')
                c = ' ';
        if (text.size() > maxBytes)
        {
            size_t end = maxBytes;
            while (end > 0 && (uint8(text[end]) & 0xC0) == 0x80)   // ne pas couper un caractère accentué
                --end;
            text.resize(end);
        }
        return text;
    }

    std::set<uint32> ParseIds(std::string const& text)
    {
        std::set<uint32> ids;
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
                ids.insert(value);
                value = 0;
                digits = false;
            }
        }
        return ids;
    }

    bool Counts(Player* player)
    {
        return player && player->IsInWorld() && !player->GetSession()->IsBot() && !player->IsGameMaster();
    }

    void Save(uint32 guid, Gains const& g)
    {
        uint32 const weeks[2] = { 0, CurrentWeek(GameTime::GetGameTime()) };
        for (uint32 week : weeks)
            CharacterDatabase.PExecute(
                "INSERT INTO azimov_classement (guid, semaine, victoires_honorables, bg_joues, bg_gagnes, drapeaux_pris, drapeaux_rendus, "
                "meilleure_serie, score_jce, boss_tues, donjons, boss_mondiaux) VALUES (%u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u) "
                "ON DUPLICATE KEY UPDATE victoires_honorables = victoires_honorables + VALUES(victoires_honorables), "
                "bg_joues = bg_joues + VALUES(bg_joues), bg_gagnes = bg_gagnes + VALUES(bg_gagnes), "
                "drapeaux_pris = drapeaux_pris + VALUES(drapeaux_pris), drapeaux_rendus = drapeaux_rendus + VALUES(drapeaux_rendus), "
                "meilleure_serie = GREATEST(meilleure_serie, VALUES(meilleure_serie)), score_jce = score_jce + VALUES(score_jce), "
                "boss_tues = boss_tues + VALUES(boss_tues), donjons = donjons + VALUES(donjons), boss_mondiaux = boss_mondiaux + VALUES(boss_mondiaux)",
                guid, week, g.HonorableKills, g.BgPlayed, g.BgWon, g.FlagCaptures, g.FlagReturns, g.BestStreak, g.Score, g.Bosses, g.Dungeons, g.WorldBosses);
    }

    // Une table absente arrêterait le worldserver : on vérifie avant de s'en servir
    bool TablesExist()
    {
        QueryResult result = CharacterDatabase.Query("SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() "
            "AND TABLE_NAME IN ('azimov_classement', 'azimov_premiers')");
        return result && (*result)[0].GetUInt64() == 2;
    }

    void LoadConfig()
    {
        Announce = sConfigMgr->GetBoolDefault("Azimov.Infos.Annonce", true);
        ExtraBosses = ParseIds(sConfigMgr->GetStringDefault("Azimov.Infos.Boss", "1045218,1045227,1045230,1045233"));
        FinalBosses = ParseIds(sConfigMgr->GetStringDefault("Azimov.Infos.BossFin", "1045230"));
    }

    void Load()
    {
        Enabled = false;
        LoadConfig();
        if (!sConfigMgr->GetBoolDefault("Azimov.Infos.Enable", true))
            return;
        if (!TablesExist())
        {
            TC_LOG_ERROR("server.loading", ">> Infos serveur Azimov désactivées : tables azimov_classement / azimov_premiers absentes de la base characters.");
            return;
        }

        std::lock_guard<std::mutex> guard(Lock);
        FirstsKnown.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT boss, difficulte FROM azimov_premiers"))
        {
            do
                FirstsKnown.emplace((*result)[0].GetUInt32(), (*result)[1].GetUInt8());
            while (result->NextRow());
        }
        Enabled = true;
    }

    // --- Difficulté et points ----------------------------------------------------------------------------
    struct Difficulty
    {
        uint32 Key;             // 0-3 donjon, 10-13 raid, 20 monde
        uint32 Points;
        char const* Label;
    };

    Difficulty DifficultyOf(Map const* map)
    {
        uint32 const d = map->GetDifficulty();
        if (!map->Instanceable())
            return { 20, 1, "Monde" };
        if (map->IsRaid())
        {
            static char const* const raid[4] = { "10 normal", "25 normal", "10 héroïque", "25 héroïque" };
            return { 10 + std::min<uint32>(d, 3), d >= 2 ? 2u : 1u, raid[std::min<uint32>(d, 3)] };
        }
        static char const* const dungeon[4] = { "Normal", "Héroïque", "Prestige", "Tourment" };
        static uint32 const points[4] = { 1, 2, 3, 3 };
        return { std::min<uint32>(d, 3), points[std::min<uint32>(d, 3)], dungeon[std::min<uint32>(d, 3)] };
    }

    std::string CreatureName(uint32 entry)
    {
        CreatureTemplate const* info = sObjectMgr->GetCreatureTemplate(entry);
        std::string name = info ? info->Name : "?";
        if (CreatureLocale const* locale = sObjectMgr->GetCreatureLocale(entry))
            ObjectMgr::GetLocaleString(locale->Name, LOCALE_frFR, name);
        return name;
    }

    // Joueurs crédités : toute l'instance, ou dans le monde le groupe (ou le joueur) qui a pris le boss
    std::vector<Player*> Credited(Creature* creature)
    {
        std::vector<Player*> players;
        Map* map = creature->GetMap();
        if (map->Instanceable())
        {
            for (MapReference const& ref : map->GetPlayers())
                if (Player* player = ref.GetSource())
                    if (Counts(player))
                        players.push_back(player);
            return players;
        }

        if (Group* group = creature->GetLootRecipientGroup())
        {
            for (GroupReference* itr = group->GetFirstMember(); itr; itr = itr->next())
                if (Player* member = itr->GetSource())
                    if (Counts(member) && member->GetMap() == map && member->IsWithinDistInMap(creature, WORLD_BOSS_RANGE))
                        players.push_back(member);
        }
        else if (Player* player = creature->GetLootRecipient())
        {
            if (Counts(player) && player->GetMap() == map)
                players.push_back(player);
        }
        return players;
    }

    void DungeonDone(Map* map, std::vector<Player*> const& players)
    {
        time_t const now = GameTime::GetGameTime();
        std::vector<uint32> counted;
        {
            std::lock_guard<std::mutex> guard(Lock);
            for (Player* player : players)
                if (DungeonsDone.emplace(std::make_pair(map->GetInstanceId(), player->GetGUID().GetCounter()), now).second)
                    counted.push_back(player->GetGUID().GetCounter());
        }
        Gains g;
        g.Dungeons = 1;
        for (uint32 guid : counted)
            Save(guid, g);
    }

    void ServerFirst(Creature* creature, Difficulty const& difficulty, std::vector<Player*> const& players)
    {
        uint32 const boss = creature->GetEntry();
        {
            std::lock_guard<std::mutex> guard(Lock);
            if (!FirstsKnown.emplace(boss, difficulty.Key).second)
                return;
        }

        std::string names;
        for (Player* player : players)
        {
            if (names.size() > 200)
            {
                names += "...";
                break;
            }
            names += (names.empty() ? "" : ", ") + player->GetName();
        }
        std::string const bossName = CreatureName(boss);
        std::string const place = creature->GetMap()->GetMapName();

        std::string const safeBoss = Clean(bossName, 95), safePlace = Clean(place, 95), safeNames = Clean(names, 250);
        std::string eBoss = safeBoss, ePlace = safePlace, eNames = safeNames;
        CharacterDatabase.EscapeString(eBoss);
        CharacterDatabase.EscapeString(ePlace);
        CharacterDatabase.EscapeString(eNames);
        CharacterDatabase.PExecute("INSERT IGNORE INTO azimov_premiers (boss, difficulte, nom, difficulte_nom, lieu, date, joueurs) "
            "VALUES (%u, %u, '%s', '%s', '%s', %u, '%s')", boss, difficulty.Key, eBoss.c_str(), difficulty.Label, ePlace.c_str(),
            uint32(GameTime::GetGameTime()), eNames.c_str());

        if (Announce)
        {
            std::lock_guard<std::mutex> guard(Lock);
            PendingAnnounces.push_back(Trinity::StringFormat("|cffffd100[Premier du royaume]|r %s (%s) vaincu par %s !",
                safeBoss.c_str(), difficulty.Label, safeNames.c_str()));
        }
    }

    // --- Crochets du cœur (appelés depuis les fils des cartes) --------------------------------------------
    void OnHonorableKill(Player* killer, Player* victim)
    {
        if (!Enabled || !Counts(killer) || !victim || victim->GetSession()->IsBot())
            return;

        Gains g;
        g.HonorableKills = 1;
        {
            std::lock_guard<std::mutex> guard(Lock);
            g.BestStreak = ++Streaks[killer->GetGUID().GetCounter()];
        }
        Save(killer->GetGUID().GetCounter(), g);
    }

    void OnBattlegroundResult(Player* player, Battleground* /*bg*/, bool won, bool againstBots, uint32 flagCaptures, uint32 flagReturns)
    {
        if (!Enabled || againstBots || !player || player->GetSession()->IsBot() || player->IsGameMaster())
            return;
        Gains g;
        g.BgPlayed = 1;
        g.BgWon = won ? 1 : 0;
        g.FlagCaptures = flagCaptures;
        g.FlagReturns = flagReturns;
        Save(player->GetGUID().GetCounter(), g);
    }

    void OnCreatureDied(Creature* creature)
    {
        if (!Enabled || !creature->IsInWorld() || creature->IsPet())
            return;
        bool const listed = ExtraBosses.count(creature->GetEntry()) || ExtraBosses.count(creature->GetOriginalEntry());
        if (!listed && !creature->IsDungeonBoss() && !creature->isWorldBoss())
            return;
        Map* map = creature->GetMap();
        if (map->IsBattlegroundOrArena())
            return;

        std::vector<Player*> const players = Credited(creature);
        if (players.empty())
            return;

        Difficulty const difficulty = DifficultyOf(map);
        Gains g;
        g.Score = difficulty.Points;
        g.Bosses = 1;
        g.WorldBosses = map->Instanceable() ? 0 : 1;
        for (Player* player : players)
            Save(player->GetGUID().GetCounter(), g);

        // boss final d'un donjon custom (les donjons Blizzard passent par OnDungeonCompleted)
        if (map->IsDungeon() && (FinalBosses.count(creature->GetEntry()) || FinalBosses.count(creature->GetOriginalEntry())))
            DungeonDone(map, players);

        ServerFirst(creature, difficulty, players);
    }

    void OnDungeonCompleted(Map* instance)
    {
        if (!Enabled || !instance)
            return;
        std::vector<Player*> players;
        for (MapReference const& ref : instance->GetPlayers())
            if (Player* player = ref.GetSource())
                if (Counts(player))
                    players.push_back(player);
        DungeonDone(instance, players);
    }

    void ResetStreak(Player* player)
    {
        if (!player)
            return;
        std::lock_guard<std::mutex> guard(Lock);
        Streaks.erase(player->GetGUID().GetCounter());
    }

    // --- Réponses à la fenêtre ----------------------------------------------------------------------------
    void Send(Player* player, std::string const& text)
    {
        player->WhisperAddon(text, ADDON_PREFIX, player);
    }

    char FactionOf(uint8 race)
    {
        return Player::TeamForRace(race) == HORDE ? 'H' : 'A';
    }

    std::vector<std::string> const& BoardLines(Board const& board, uint32 week)
    {
        time_t const now = GameTime::GetGameTime();
        auto& cached = BoardCache[{ board.Key, week }];
        if (cached.first && now - cached.first < CACHE_SECONDS)
            return cached.second;

        cached.first = now;
        cached.second.clear();
        // ex aequo : la deuxième valeur départage (champs de bataille : le moins de parties jouées), puis le plus ancien personnage
        std::string const second = board.Second ? Trinity::StringFormat("s.%s", board.Second) : "0";
        std::string const order = board.Second ? Trinity::StringFormat("s.%s %s, ", board.Second, board.Key == 'b' ? "ASC" : "DESC") : "";
        QueryResult result = CharacterDatabase.PQuery("SELECT c.name, c.class, c.race, s.%s, %s FROM azimov_classement s "
            "JOIN characters c ON c.guid = s.guid WHERE s.semaine = %u AND s.%s > 0 AND c.deleteDate IS NULL "
            "ORDER BY s.%s DESC, %ss.guid LIMIT %u",
            board.Column, second.c_str(), week, board.Column, board.Column, order.c_str(), BOARD_SIZE);
        if (!result)
            return cached.second;

        uint32 rank = 0, previous = 0, shown = 0;
        do
        {
            Field* fields = result->Fetch();
            uint32 const value = fields[3].GetUInt32();
            ++shown;
            if (!rank || value != previous)        // ex aequo : même rang
                rank = shown;
            previous = value;
            cached.second.push_back(Trinity::StringFormat("L:%u~%s~%u~%u~%c~%u~%u", rank, Clean(fields[0].GetString(), 24).c_str(),
                fields[1].GetUInt8(), fields[2].GetUInt8(), FactionOf(fields[2].GetUInt8()), value, uint32(fields[4].GetUInt64())));
        } while (result->NextRow());
        return cached.second;
    }

    void SendBoard(Player* player, Board const& board, uint32 period)
    {
        time_t const now = GameTime::GetGameTime();
        uint32 const week = period ? CurrentWeek(now) : 0;
        Send(player, Trinity::StringFormat("R:%c:%u:%u", board.Key, period, HoursLeft(now)));
        for (std::string const& line : BoardLines(board, week))
            Send(player, line);

        uint32 const guid = player->GetGUID().GetCounter();
        std::string const second = board.Second ? board.Second : "0";
        uint32 value = 0, value2 = 0, rank = 0;
        if (QueryResult mine = CharacterDatabase.PQuery("SELECT %s, %s FROM azimov_classement WHERE guid = %u AND semaine = %u",
            board.Column, second.c_str(), guid, week))
        {
            value = (*mine)[0].GetUInt32();
            value2 = uint32((*mine)[1].GetUInt64());
        }
        if (value)
            if (QueryResult above = CharacterDatabase.PQuery("SELECT COUNT(*) FROM azimov_classement s JOIN characters c ON c.guid = s.guid "
                "WHERE s.semaine = %u AND s.%s > %u AND c.deleteDate IS NULL", week, board.Column, value))
                rank = uint32((*above)[0].GetUInt64()) + 1;
        Send(player, Trinity::StringFormat("M:%u~%u~%u", rank, value, value2));
        Send(player, "E");
    }

    void SendFirsts(Player* player)
    {
        time_t const now = GameTime::GetGameTime();
        if (!FirstsCache.first || now - FirstsCache.first >= CACHE_SECONDS)
        {
            FirstsCache.first = now;
            FirstsCache.second.clear();
            if (QueryResult result = CharacterDatabase.PQuery("SELECT date, nom, difficulte_nom, lieu, joueurs FROM azimov_premiers "
                "ORDER BY date DESC LIMIT %u", FIRSTS_SHOWN))
            {
                struct Row { uint32 date; std::string boss, difficulty, place; std::vector<std::string> names; };
                std::vector<Row> rows;
                std::set<std::string> allNames;
                do
                {
                    Field* f = result->Fetch();
                    Row row{ f[0].GetUInt32(), f[1].GetString(), f[2].GetString(), f[3].GetString(), {} };
                    std::string const list = f[4].GetString();
                    size_t start = 0;
                    while (start < list.size())
                    {
                        size_t end = list.find(", ", start);
                        std::string name = list.substr(start, end == std::string::npos ? std::string::npos : end - start);
                        if (!name.empty() && name != "...")
                        {
                            row.names.push_back(name);
                            allNames.insert(name);
                        }
                        if (end == std::string::npos)
                            break;
                        start = end + 2;
                    }
                    rows.push_back(std::move(row));
                } while (result->NextRow());

                // classe de chaque joueur, pour la couleur dans la fenêtre (une seule requête)
                std::map<std::string, uint32> classes;
                std::string in;
                for (std::string name : allNames)
                {
                    CharacterDatabase.EscapeString(name);
                    in += (in.empty() ? "'" : ",'") + name + "'";
                }
                if (!in.empty())
                    if (QueryResult found = CharacterDatabase.PQuery("SELECT name, class FROM characters WHERE name IN (%s)", in.c_str()))
                    {
                        do
                            classes[(*found)[0].GetString()] = (*found)[1].GetUInt8();
                        while (found->NextRow());
                    }

                // les champs sont nettoyés un par un : la ligne garde ses séparateurs « ~ » ; joueurs : « Nom#classe, Nom#classe »
                for (Row const& row : rows)
                {
                    std::string who;
                    for (std::string const& name : row.names)
                    {
                        auto itr = classes.find(name);
                        std::string const part = Clean(name, 24) + (itr != classes.end() ? Trinity::StringFormat("#%u", itr->second) : "");
                        if (who.size() + part.size() + 2 > 150)
                        {
                            who += ", ...";
                            break;
                        }
                        who += (who.empty() ? "" : ", ") + part;
                    }
                    FirstsCache.second.push_back(Trinity::StringFormat("F:%u~%s~%s~%s~%s", row.date, Clean(row.boss, 36).c_str(),
                        Clean(row.difficulty, 12).c_str(), Clean(row.place, 36).c_str(), who.c_str()));
                }
            }
        }
        Send(player, "FR");
        for (std::string const& line : FirstsCache.second)
            Send(player, line);
        Send(player, "FE");
    }

    bool Throttled(uint32 accountId, char command)
    {
        int64 const now = int64(GameTime::GetGameTimeMS());
        std::pair<uint32, char> key(accountId, command);
        auto itr = LastRequest.find(key);
        if (itr != LastRequest.end() && now >= itr->second && now - itr->second < REQUEST_DELAY_MS)
            return true;
        LastRequest[key] = now;
        return false;
    }
}

// --- Commandes MJ : corriger la liste des premiers du royaume ---------------------------------------------
//   .premiers liste                         les 50 derniers, avec le n° du boss et de la difficulté
//   .premiers supprimer <boss> [difficulté] retire une entrée (toutes les difficultés du boss sans le 2e nombre) ;
//                                           le prochain groupe qui tue ce boss redevient premier du royaume
class azimov_infos_commands : public CommandScript
{
public:
    azimov_infos_commands() : CommandScript("azimov_infos_commands") { }

    std::vector<ChatCommand> GetCommands() const override
    {
        static std::vector<ChatCommand> premiersTable =
        {
            { "liste",     rbac::RBAC_PERM_COMMAND_RELOAD, true, &HandleListe,     "" },
            { "supprimer", rbac::RBAC_PERM_COMMAND_RELOAD, true, &HandleSupprimer, "" },
        };
        static std::vector<ChatCommand> commandTable =
        {
            { "premiers", rbac::RBAC_PERM_COMMAND_RELOAD, true, nullptr, "", premiersTable },
        };
        return commandTable;
    }

    static bool HandleListe(ChatHandler* handler, char const* /*args*/)
    {
        if (!Enabled)
        {
            handler->SendSysMessage("Infos serveur désactivées (tables absentes).");
            return true;
        }
        QueryResult result = CharacterDatabase.PQuery("SELECT boss, difficulte, nom, difficulte_nom, date, joueurs FROM azimov_premiers "
            "ORDER BY date DESC LIMIT %u", FIRSTS_SHOWN);
        if (!result)
        {
            handler->SendSysMessage("Aucun premier du royaume.");
            return true;
        }
        handler->SendSysMessage("Boss / difficulté : nom (difficulté) - date - joueurs");
        do
        {
            Field* f = result->Fetch();
            handler->PSendSysMessage("%u %u : %s (%s) - %s - %s", f[0].GetUInt32(), uint32(f[1].GetUInt8()), f[2].GetString().c_str(),
                f[3].GetString().c_str(), TimeToTimestampStr(time_t(f[4].GetUInt32())).c_str(), f[5].GetString().c_str());
        } while (result->NextRow());
        handler->SendSysMessage("Pour en retirer un : .premiers supprimer <boss> [difficulté]");
        return true;
    }

    static bool HandleSupprimer(ChatHandler* handler, char const* args)
    {
        if (!Enabled)
        {
            handler->SendSysMessage("Infos serveur désactivées (tables absentes).");
            return true;
        }
        if (!args || !*args)
        {
            handler->SendSysMessage("Utilisation : .premiers supprimer <boss> [difficulté] (voir .premiers liste)");
            handler->SetSentErrorMessage(true);
            return false;
        }
        std::string const text(args);
        char* end = nullptr;
        unsigned long const boss = std::strtoul(text.c_str(), &end, 10);
        if (end == text.c_str() || !boss)
        {
            handler->SendSysMessage("Le n° du boss est un nombre (voir .premiers liste).");
            handler->SetSentErrorMessage(true);
            return false;
        }
        while (*end == ' ')
            ++end;
        bool const oneDifficulty = *end != '\0';
        char* end2 = nullptr;
        unsigned long const difficulty = oneDifficulty ? std::strtoul(end, &end2, 10) : 0;
        if (oneDifficulty && (end2 == end || difficulty > 255))
        {
            handler->SendSysMessage("La difficulté est un nombre : 0-3 donjon, 10-13 raid, 20 monde.");
            handler->SetSentErrorMessage(true);
            return false;
        }

        std::string const where = oneDifficulty ? Trinity::StringFormat("boss = %u AND difficulte = %u", uint32(boss), uint32(difficulty))
                                                : Trinity::StringFormat("boss = %u", uint32(boss));
        QueryResult found = CharacterDatabase.PQuery("SELECT COUNT(*) FROM azimov_premiers WHERE %s", where.c_str());
        uint64 const count = found ? (*found)[0].GetUInt64() : 0;
        if (!count)
        {
            handler->SendSysMessage("Aucune entrée pour ce boss (voir .premiers liste).");
            return true;
        }
        CharacterDatabase.DirectPExecute("DELETE FROM azimov_premiers WHERE %s", where.c_str());

        {
            std::lock_guard<std::mutex> guard(Lock);
            for (auto itr = FirstsKnown.begin(); itr != FirstsKnown.end();)
            {
                if (itr->first == boss && (!oneDifficulty || itr->second == difficulty))
                    itr = FirstsKnown.erase(itr);
                else
                    ++itr;
            }
            FirstsCache.first = 0;      // la fenêtre se met à jour tout de suite
        }
        handler->PSendSysMessage("%u entrée(s) retirée(s) des premiers du royaume.", uint32(count));
        return true;
    }
};

class azimov_infos_world : public WorldScript
{
public:
    azimov_infos_world() : WorldScript("azimov_infos_world") { }

    // .reload config : seule l'annonce change à chaud (les listes de boss sont lues par les fils des cartes)
    void OnConfigLoad(bool reload) override
    {
        if (reload)
            Announce = sConfigMgr->GetBoolDefault("Azimov.Infos.Annonce", true);
    }

    void OnStartup() override
    {
        Load();
        AzimovHonorableKill = OnHonorableKill;
        AzimovBattlegroundResult = OnBattlegroundResult;
        AzimovCreatureDied = OnCreatureDied;
        AzimovDungeonCompleted = OnDungeonCompleted;
        TC_LOG_INFO("server.loading", ">> Infos serveur Azimov : %s", Enabled ? "classements actifs" : "désactivées");
    }

    void OnUpdate(uint32 diff) override
    {
        _timer += diff;
        if (_timer < 1000)
            return;
        _timer = 0;

        std::vector<std::string> announces;
        {
            std::lock_guard<std::mutex> guard(Lock);
            announces.swap(PendingAnnounces);

            // les donjons terminés depuis plus de 12 h peuvent être oubliés (instance fermée)
            time_t const old = GameTime::GetGameTime() - 12 * 3600;
            for (auto itr = DungeonsDone.begin(); itr != DungeonsDone.end();)
                itr = itr->second < old ? DungeonsDone.erase(itr) : std::next(itr);
        }
        for (std::string const& text : announces)
            sWorld->SendGlobalText(text.c_str(), nullptr);
    }

private:
    uint32 _timer = 0;
};

class azimov_infos_player : public PlayerScript
{
public:
    azimov_infos_player() : PlayerScript("azimov_infos_player") { }

    void OnPVPKill(Player* /*killer*/, Player* killed) override { ResetStreak(killed); }
    void OnPlayerKilledByCreature(Creature* /*killer*/, Player* killed) override { ResetStreak(killed); }

    void OnLogout(Player* player) override
    {
        if (!player)
            return;
        ResetStreak(player);
        uint32 const accountId = player->GetSession()->GetAccountId();
        for (char command : { 'C', 'F' })
            LastRequest.erase({ accountId, command });
    }

    void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg, Player* receiver) override
    {
        if (!player || player != receiver || type != CHAT_MSG_WHISPER || lang != LANG_ADDON)
            return;
        if (msg.compare(0, COMMAND_PREFIX.size(), COMMAND_PREFIX) != 0)
            return;
        std::string const command = msg.substr(COMMAND_PREFIX.size());
        if (command.empty())
            return;
        if (!Enabled)
        {
            Send(player, "X:Les classements ne sont pas disponibles pour le moment.");
            return;
        }
        if (Throttled(player->GetSession()->GetAccountId(), command[0]))
            return;

        // "C:<classement>:<période>"
        if (command.size() == 5 && command[0] == 'C' && command[1] == ':' && command[3] == ':')
        {
            if (Board const* board = FindBoard(command[2]))
                SendBoard(player, *board, command[4] == '1' ? 1 : 0);
        }
        else if (command == "F")
            SendFirsts(player);
    }
};

void AddSC_azimov_infos()
{
    new azimov_infos_world();
    new azimov_infos_player();
    new azimov_infos_commands();
}
