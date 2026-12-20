/*
 * Azimov - Bots joueurs, étape 1 : un compte, un bot, Goulet des Chanteguerres.
 *
 * - Le bot est un vrai personnage (Player) dont la session n'a pas de client (WorldSession::SetBot).
 * - Un compte AZBOT1, deux guerriers : un Horde, un Alliance. Un seul est connecté à la fois.
 * - Hors champ de bataille, il est déconnecté. Il n'arrive que si un Goulet est lancé, qu'un vrai joueur
 *   s'y trouve et qu'un camp a moins de joueurs que l'autre. Il repart quand le camp est plein,
 *   quand il ne reste plus de vrai joueur ou quand la partie est finie.
 * - Il joue les objectifs tout seul : drapeau, retour à la base, drapeaux au sol, porteur ennemi.
 *
 * worldserver.conf (facultatif) :
 *   Azimov.Bots.Actif = 1     arrivée automatique (0 = jamais)
 *   Azimov.Bots.Delai = 20    secondes laissées aux vrais joueurs avant l'arrivée du bot
 *
 * Commandes MJ : .azbot creer | etat | auto | retirer
 *
 * Itinéraires du Goulet : coordonnées relevées par le projet mod-playerbots (GPL v2).
 */

#include "ScriptMgr.h"
#include "AccountMgr.h"
#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "BattlegroundWS.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "RBAC.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "World.h"
#include "WorldSession.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <queue>
#include <string>
#include <vector>

namespace AzimovBots
{
char const* const ACCOUNT_NAME = "AZBOT1";
uint32 const THINK_INTERVAL  = 200;     // ms
uint8 const  BOT_LEVEL       = 85;
uint32 const GEAR_ILVL_MIN   = 318;
uint32 const GEAR_ILVL_MAX   = 358;     // équipement JcJ de début Cataclysm
uint32 const GEAR_ENTRY_MAX  = 80000;   // au-delà : objets custom
uint32 const SPELL_DESERTER  = 26013;

enum WarriorSpells : uint32
{
    SPELL_BATTLE_STANCE  = 2457,
    SPELL_BATTLE_SHOUT   = 6673,
    SPELL_CHARGE         = 100,
    SPELL_MORTAL_STRIKE  = 12294,
    SPELL_COLOSSUS_SMASH = 86346,
    SPELL_OVERPOWER      = 7384,
    SPELL_EXECUTE        = 5308,
    SPELL_VICTORY_RUSH   = 34428,
    SPELL_HAMSTRING      = 1715,
    SPELL_REND           = 772,
    SPELL_HEROIC_STRIKE  = 78,
    SPELL_PUMMEL         = 6552
};

struct NavNode { float x, y, z; };

NavNode const NavNodes[] =
{
    { 933.33f, 1433.72f, 345.54f }, // 0
    { 944.86f, 1423.05f, 345.44f }, // 1
    { 966.69f, 1422.53f, 345.22f }, // 2
    { 979.59f, 1422.84f, 345.46f }, // 3
    { 997.81f, 1422.52f, 344.62f }, // 4
    { 1008.53f, 1417.02f, 343.21f }, // 5
    { 1016.42f, 1402.33f, 341.35f }, // 6
    { 1029.14f, 1387.49f, 340.84f }, // 7
    { 1034.95f, 1392.62f, 340.86f }, // 8
    { 1038.21f, 1406.43f, 341.56f }, // 9
    { 1043.87f, 1426.90f, 339.20f }, // 10
    { 1054.53f, 1441.47f, 339.73f }, // 11
    { 1056.33f, 1456.03f, 341.46f }, // 12
    { 1057.39f, 1469.98f, 342.15f }, // 13
    { 1057.67f, 1487.55f, 342.54f }, // 14
    { 1048.70f, 1505.37f, 341.12f }, // 15
    { 1042.19f, 1521.69f, 338.00f }, // 16
    { 1050.01f, 1538.22f, 332.43f }, // 17
    { 1068.15f, 1548.10f, 321.45f }, // 18
    { 1088.14f, 1538.45f, 316.40f }, // 19
    { 1101.26f, 1522.79f, 314.92f }, // 20
    { 1114.67f, 1503.18f, 312.95f }, // 21
    { 1126.45f, 1487.40f, 314.14f }, // 22
    { 1124.37f, 1462.28f, 315.85f }, // 23
    { 1106.87f, 1462.13f, 316.56f }, // 24
    { 1089.44f, 1461.04f, 316.33f }, // 25
    { 1072.07f, 1459.46f, 317.45f }, // 26
    { 1051.09f, 1459.89f, 323.13f }, // 27
    { 1030.10f, 1459.58f, 330.20f }, // 28
    { 1010.76f, 1457.49f, 334.90f }, // 29
    { 1005.47f, 1448.19f, 335.86f }, // 30
    { 999.97f, 1458.49f, 335.63f }, // 31
    { 982.63f, 1459.18f, 336.13f }, // 32
    { 965.05f, 1459.15f, 338.08f }, // 33
    { 944.53f, 1459.00f, 344.21f }, // 34
    { 937.48f, 1451.12f, 345.55f }, // 35
    { 1519.53f, 1481.87f, 352.02f }, // 36
    { 1508.27f, 1493.17f, 352.00f }, // 37
    { 1490.78f, 1493.51f, 352.14f }, // 38
    { 1469.79f, 1494.13f, 351.77f }, // 39
    { 1453.65f, 1494.39f, 350.61f }, // 40
    { 1443.51f, 1501.75f, 348.32f }, // 41
    { 1443.33f, 1517.78f, 345.53f }, // 42
    { 1443.55f, 1533.40f, 343.15f }, // 43
    { 1441.47f, 1548.12f, 342.75f }, // 44
    { 1433.79f, 1552.67f, 342.76f }, // 45
    { 1422.88f, 1552.37f, 342.75f }, // 46
    { 1415.33f, 1554.79f, 343.16f }, // 47
    { 1428.29f, 1551.79f, 342.75f }, // 48
    { 1441.51f, 1545.79f, 342.76f }, // 49
    { 1441.15f, 1530.35f, 343.71f }, // 50
    { 1435.53f, 1517.29f, 346.70f }, // 51
    { 1424.81f, 1499.24f, 349.49f }, // 52
    { 1416.31f, 1483.94f, 348.54f }, // 53
    { 1408.83f, 1468.40f, 347.65f }, // 54
    { 1404.64f, 1449.79f, 347.28f }, // 55
    { 1405.34f, 1432.33f, 345.79f }, // 56
    { 1406.38f, 1416.18f, 344.75f }, // 57
    { 1400.22f, 1401.87f, 340.50f }, // 58
    { 1385.96f, 1394.15f, 333.83f }, // 59
    { 1372.38f, 1390.75f, 328.72f }, // 60
    { 1362.93f, 1390.02f, 327.03f }, // 61
    { 1357.91f, 1398.07f, 325.67f }, // 62
    { 1354.17f, 1411.56f, 324.33f }, // 63
    { 1351.44f, 1430.38f, 323.51f }, // 64
    { 1350.36f, 1444.43f, 323.39f }, // 65
    { 1348.02f, 1461.06f, 323.17f }, // 66
    { 1359.80f, 1461.49f, 324.53f }, // 67
    { 1372.47f, 1461.61f, 324.35f }, // 68
    { 1389.08f, 1461.12f, 325.91f }, // 69
    { 1406.57f, 1460.48f, 330.62f }, // 70
    { 1424.04f, 1459.57f, 336.03f }, // 71
    { 1442.50f, 1459.70f, 342.02f }, // 72
    { 1449.59f, 1469.14f, 342.65f }, // 73
    { 1458.03f, 1458.43f, 342.75f }, // 74
    { 1469.40f, 1458.14f, 342.79f }, // 75
    { 1489.06f, 1457.86f, 342.79f }, // 76
    { 1502.27f, 1457.52f, 347.59f }, // 77
    { 1512.87f, 1457.81f, 352.04f }, // 78
    { 1517.53f, 1468.79f, 352.03f }, // 79
    { 1129.30f, 1461.03f, 315.21f }, // 80
    { 1149.55f, 1466.57f, 311.03f }, // 81
    { 1196.39f, 1477.25f, 305.70f }, // 82
    { 1227.73f, 1478.38f, 307.42f }, // 83
    { 1267.06f, 1463.40f, 312.23f }, // 84
    { 1303.42f, 1460.18f, 317.26f }, // 85
    { 1316.07f, 1533.53f, 315.70f }, // 86
    { 1276.17f, 1533.72f, 311.72f }, // 87
    { 1246.25f, 1533.86f, 307.07f }, // 88
    { 1206.84f, 1528.22f, 307.68f }, // 89
    { 1172.28f, 1523.28f, 301.96f }, // 90
    { 1135.93f, 1505.27f, 308.08f }, // 91
    { 1103.54f, 1521.89f, 314.58f }, // 92
    { 1073.49f, 1551.19f, 319.42f }, // 93
    { 1042.92f, 1530.49f, 336.67f }, // 94
    { 1052.11f, 1493.52f, 342.18f }, // 95
    { 1057.42f, 1452.75f, 341.13f }, // 96
    { 1037.96f, 1422.27f, 339.92f }, // 97
    { 966.01f, 1422.84f, 345.22f }, // 98
    { 942.74f, 1423.10f, 345.47f }, // 99
    { 929.39f, 1434.75f, 345.54f }, // 100
    { 1164.96f, 1356.91f, 313.88f }, // 101
    { 1208.32f, 1346.27f, 313.82f }, // 102
    { 1245.06f, 1346.12f, 312.11f }, // 103
    { 1291.43f, 1394.60f, 314.36f }, // 104
    { 1329.33f, 1411.13f, 318.40f }, // 105
    { 1361.57f, 1391.21f, 326.76f }, // 106
    { 1382.19f, 1381.03f, 332.31f }, // 107
    { 1408.06f, 1412.93f, 344.56f }, // 108
    { 1407.88f, 1458.76f, 347.35f }, // 109
    { 1430.40f, 1489.34f, 348.66f }, // 110
    { 1466.64f, 1493.50f, 351.87f }, // 111
    { 1511.51f, 1493.75f, 352.01f }, // 112
    { 1531.44f, 1481.79f, 351.96f }, // 113
    { 1155.38f, 1378.91f, 311.36f }, // 114
    { 1148.72f, 1397.70f, 311.16f }, // 115
    { 1144.07f, 1417.15f, 311.14f }, // 116
    { 1139.53f, 1432.42f, 311.06f }, // 117
    { 1132.54f, 1446.81f, 313.04f }, // 118
    { 1322.52f, 1518.89f, 315.80f }, // 119
    { 1328.98f, 1504.25f, 316.63f }, // 120
    { 1335.43f, 1489.61f, 322.55f }, // 121
    { 1341.89f, 1474.97f, 324.01f }, // 122
};

uint8 const NavEdges[][2] =
{
    { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 4 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 8 },
    { 8, 9 }, { 9, 10 }, { 10, 11 }, { 11, 12 }, { 12, 13 }, { 13, 14 }, { 14, 15 }, { 15, 16 },
    { 16, 17 }, { 17, 18 }, { 18, 19 }, { 19, 20 }, { 20, 21 }, { 21, 22 }, { 22, 23 }, { 23, 24 },
    { 24, 25 }, { 25, 26 }, { 26, 27 }, { 27, 28 }, { 28, 29 }, { 29, 30 }, { 30, 31 }, { 31, 32 },
    { 32, 33 }, { 33, 34 }, { 34, 35 }, { 35, 0 }, { 36, 37 }, { 37, 38 }, { 38, 39 }, { 39, 40 },
    { 40, 41 }, { 41, 42 }, { 42, 43 }, { 43, 44 }, { 44, 45 }, { 45, 46 }, { 46, 47 }, { 47, 48 },
    { 48, 49 }, { 49, 50 }, { 50, 51 }, { 51, 52 }, { 52, 53 }, { 53, 54 }, { 54, 55 }, { 55, 56 },
    { 56, 57 }, { 57, 58 }, { 58, 59 }, { 59, 60 }, { 60, 61 }, { 61, 62 }, { 62, 63 }, { 63, 64 },
    { 64, 65 }, { 65, 66 }, { 66, 67 }, { 67, 68 }, { 68, 69 }, { 69, 70 }, { 70, 71 }, { 71, 72 },
    { 72, 73 }, { 73, 74 }, { 74, 75 }, { 75, 76 }, { 76, 77 }, { 77, 78 }, { 78, 79 }, { 79, 36 },
    { 80, 81 }, { 81, 82 }, { 82, 83 }, { 83, 84 }, { 84, 85 }, { 86, 87 }, { 87, 88 }, { 88, 89 },
    { 89, 90 }, { 90, 91 }, { 91, 92 }, { 92, 93 }, { 93, 94 }, { 94, 95 }, { 95, 96 }, { 96, 97 },
    { 97, 98 }, { 98, 99 }, { 99, 100 }, { 101, 102 }, { 102, 103 }, { 103, 104 }, { 104, 105 }, { 105, 106 },
    { 106, 107 }, { 107, 108 }, { 108, 109 }, { 109, 110 }, { 110, 111 }, { 111, 112 }, { 112, 113 }, { 101, 114 },
    { 114, 115 }, { 115, 116 }, { 116, 117 }, { 117, 118 }, { 118, 23 }, { 86, 119 }, { 119, 120 }, { 120, 121 },
    { 121, 122 }, { 122, 66 }, { 29, 31 }, { 44, 48 }, { 45, 48 }, { 46, 48 }, { 43, 49 }, { 44, 49 },
    { 45, 49 }, { 42, 50 }, { 43, 50 }, { 42, 51 }, { 23, 80 }, { 20, 92 }, { 18, 93 }, { 16, 94 },
    { 14, 95 }, { 15, 95 }, { 11, 96 }, { 12, 96 }, { 10, 97 }, { 2, 98 }, { 3, 98 }, { 1, 99 },
    { 0, 100 }, { 60, 106 }, { 61, 106 }, { 62, 106 }, { 59, 107 }, { 57, 108 }, { 54, 109 }, { 55, 109 },
    { 52, 110 }, { 39, 111 }, { 40, 111 }, { 37, 112 }, { 36, 113 }, { 85, 66 },
};

size_t const NavCount = std::size(NavNodes);

NavNode const FlagStand[2] =
{
    { 1540.42f, 1481.33f, 351.83f },    // Alliance
    {  916.02f, 1434.41f, 345.41f }     // Horde
};

uint32 const FlagTrigger[2] = { 3646, 3647 };
uint32 const TeamId[2]      = { ALLIANCE, HORDE };

static float Dist(NavNode const& a, NavNode const& b)
{
    float const dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static NavNode ToNode(Position const& p) { return { p.GetPositionX(), p.GetPositionY(), p.GetPositionZ() }; }

static size_t NearestNode(NavNode const& p)
{
    size_t best = 0;
    float bestDist = std::numeric_limits<float>::max();
    for (size_t i = 0; i < NavCount; ++i)
    {
        // la hauteur compte triple : ne pas choisir un point d'un autre étage
        float const dx = NavNodes[i].x - p.x, dy = NavNodes[i].y - p.y, dz = (NavNodes[i].z - p.z) * 3.0f;
        float const d = dx * dx + dy * dy + dz * dz;
        if (d < bestDist)
        {
            bestDist = d;
            best = i;
        }
    }
    return best;
}

// Dijkstra ; "seed" fait varier l'itinéraire d'une vie à l'autre
static std::vector<NavNode> BuildRoute(NavNode const& from, NavNode const& to, uint32 seed)
{
    size_t const start = NearestNode(from), goal = NearestNode(to);

    std::vector<std::vector<std::pair<size_t, float>>> links(NavCount);
    for (auto const& edge : NavEdges)
    {
        uint32 const h = (uint32(edge[0]) * 73856093u) ^ (uint32(edge[1]) * 19349663u) ^ (seed * 83492791u);
        float const cost = Dist(NavNodes[edge[0]], NavNodes[edge[1]]) * (0.8f + float((h >> 8) % 100) / 125.0f);
        links[edge[0]].emplace_back(edge[1], cost);
        links[edge[1]].emplace_back(edge[0], cost);
    }

    std::vector<float> dist(NavCount, std::numeric_limits<float>::max());
    std::vector<size_t> prev(NavCount, NavCount);
    typedef std::pair<float, size_t> Entry;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    dist[start] = 0.0f;
    open.emplace(0.0f, start);
    while (!open.empty())
    {
        Entry const top = open.top();
        open.pop();
        if (top.first > dist[top.second])
            continue;
        if (top.second == goal)
            break;
        for (auto const& link : links[top.second])
        {
            float const d = top.first + link.second;
            if (d < dist[link.first])
            {
                dist[link.first] = d;
                prev[link.first] = top.second;
                open.emplace(d, link.first);
            }
        }
    }

    std::vector<NavNode> route;
    for (size_t n = goal; n != NavCount; n = prev[n])
        route.push_back(NavNodes[n]);
    std::reverse(route.begin(), route.end());

    // ne pas revenir en arrière pour rejoindre le premier point
    if (route.size() >= 2 && Dist(from, route[1]) < Dist(route[0], route[1]))
        route.erase(route.begin());

    route.push_back(to);
    return route;
}

// ---------------------------------------------------------------------------------------------------------
// Préparation du personnage : niveau 85, sorts, talents Armes, équipement résilience
// ---------------------------------------------------------------------------------------------------------
namespace Setup
{
    static bool IsNeeded(Player* player)
    {
        return player->getLevel() < BOT_LEVEL || !player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND)
            || !player->GetPrimaryTalentTree(player->GetActiveSpec());
    }

    static void LearnClassSpells(Player* player)
    {
        ChrClassesEntry const* classEntry = sChrClassesStore.LookupEntry(player->getClass());
        if (!classEntry)
            return;

        for (SkillLineAbilityEntry const* entry : sSkillLineAbilityStore)
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(entry->Spell);
            if (!spellInfo || !spellInfo->SpellLevel || spellInfo->SpellLevel > BOT_LEVEL || spellInfo->SpellFamilyName != classEntry->SpellClassSet)
                continue;
            if (!player->IsSpellFitByClassAndRace(spellInfo->Id) || player->HasSpell(spellInfo->Id))
                continue;
            if (sDBCManager.GetTalentSpellCost(spellInfo->GetFirstRankSpell()->Id) > 0)
                continue;
            if (!SpellMgr::IsSpellValid(spellInfo, player, false))
                continue;
            player->LearnSpell(spellInfo->Id, false);
        }
    }

    static void LearnTalents(Player* player)
    {
        if (!player->GetPrimaryTalentTree(player->GetActiveSpec()))
            player->LearnPrimaryTalentSpecialization(0);            // Armes

        uint32 const tree = player->GetPrimaryTalentTree(player->GetActiveSpec());
        std::vector<TalentEntry const*> talents;
        for (TalentEntry const* talent : sTalentStore)
            if (talent->TabID == tree)
                talents.push_back(talent);

        std::sort(talents.begin(), talents.end(), [](TalentEntry const* a, TalentEntry const* b)
        {
            return a->TierID != b->TierID ? a->TierID < b->TierID : a->ColumnIndex < b->ColumnIndex;
        });

        // D'abord descendre : au plus 5 points par palier. Ensuite, le reste des points dans l'arbre.
        uint32 const total = player->GetFreeTalentPoints();
        for (uint8 pass = 0; pass < 3; ++pass)
        {
            for (TalentEntry const* talent : talents)
            {
                for (uint32 rank = 0; rank < MAX_TALENT_RANK; ++rank)
                {
                    if (!player->GetFreeTalentPoints())
                        return;
                    uint32 const spent = total - player->GetFreeTalentPoints();
                    if (pass == 0 && spent >= (talent->TierID + 1) * 5)
                        break;
                    if (!talent->SpellRank[rank])
                        break;
                    if (!player->HasSpell(talent->SpellRank[rank]))
                        player->LearnTalent(talent->ID, rank);      // faux si prérequis manquant : repris à la passe suivante
                }
            }
        }
    }

    static std::vector<uint8> SlotsFor(uint32 inventoryType)
    {
        switch (inventoryType)
        {
            case INVTYPE_HEAD:      return { EQUIPMENT_SLOT_HEAD };
            case INVTYPE_NECK:      return { EQUIPMENT_SLOT_NECK };
            case INVTYPE_SHOULDERS: return { EQUIPMENT_SLOT_SHOULDERS };
            case INVTYPE_CHEST:     return { EQUIPMENT_SLOT_CHEST };
            case INVTYPE_WAIST:     return { EQUIPMENT_SLOT_WAIST };
            case INVTYPE_LEGS:      return { EQUIPMENT_SLOT_LEGS };
            case INVTYPE_FEET:      return { EQUIPMENT_SLOT_FEET };
            case INVTYPE_WRISTS:    return { EQUIPMENT_SLOT_WRISTS };
            case INVTYPE_HANDS:     return { EQUIPMENT_SLOT_HANDS };
            case INVTYPE_CLOAK:     return { EQUIPMENT_SLOT_BACK };
            case INVTYPE_FINGER:    return { EQUIPMENT_SLOT_FINGER1, EQUIPMENT_SLOT_FINGER2 };
            case INVTYPE_TRINKET:   return { EQUIPMENT_SLOT_TRINKET1, EQUIPMENT_SLOT_TRINKET2 };
            case INVTYPE_2HWEAPON:  return { EQUIPMENT_SLOT_MAINHAND };
            default:                return { };
        }
    }

    // 0 = ne convient pas
    static uint32 Score(Player* player, ItemTemplate const& item)
    {
        if (item.GetId() > GEAR_ENTRY_MAX || item.GetQuality() < ITEM_QUALITY_RARE || item.GetQuality() > ITEM_QUALITY_EPIC)
            return 0;
        if (item.GetBaseItemLevel() < GEAR_ILVL_MIN || item.GetBaseItemLevel() > GEAR_ILVL_MAX || item.GetRequiredLevel() > BOT_LEVEL)
            return 0;
        if (!(uint32(item.GetAllowableClass()) & player->getClassMask()))
            return 0;

        uint32 const type = item.GetInventoryType();
        bool const jewel = type == INVTYPE_NECK || type == INVTYPE_FINGER || type == INVTYPE_TRINKET || type == INVTYPE_CLOAK;
        if (type == INVTYPE_2HWEAPON)
        {
            if (item.GetClass() != ITEM_CLASS_WEAPON)
                return 0;
        }
        else if (item.GetClass() != ITEM_CLASS_ARMOR || (!jewel && item.GetSubClass() != ITEM_SUBCLASS_ARMOR_PLATE))
            return 0;

        bool strength = false, resilience = false;
        for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
        {
            switch (item.GetItemStatType(i))
            {
                case ITEM_MOD_STRENGTH:          strength = true; break;
                case ITEM_MOD_RESILIENCE_RATING: resilience = true; break;
                case ITEM_MOD_AGILITY:
                case ITEM_MOD_INTELLECT:
                case ITEM_MOD_SPIRIT:            return 0;
                default: break;
            }
        }

        if (!strength && !(type == INVTYPE_TRINKET && resilience))
            return 0;

        return (resilience ? 10000 : 0) + item.GetBaseItemLevel() * 10 + item.GetQuality();
    }

    static void EquipGear(Player* player)
    {
        std::vector<std::pair<uint32, uint32>> candidates[EQUIPMENT_SLOT_END];
        for (auto const& itr : *sObjectMgr->GetItemTemplateStore())
        {
            std::vector<uint8> const slots = SlotsFor(itr.second.GetInventoryType());
            if (slots.empty())
                continue;
            if (uint32 const score = Score(player, itr.second))
                for (uint8 slot : slots)
                    candidates[slot].emplace_back(score, itr.second.GetId());
        }

        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            if (candidates[slot].empty())
                continue;

            std::sort(candidates[slot].begin(), candidates[slot].end(), std::greater<std::pair<uint32, uint32>>());

            if (player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                player->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
            if (slot == EQUIPMENT_SLOT_MAINHAND && player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                player->DestroyItem(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND, true);

            bool equipped = false;
            for (auto const& candidate : candidates[slot])
            {
                uint16 dest = 0;
                if (player->CanEquipNewItem(slot, dest, candidate.second, false) != EQUIP_ERR_OK)
                    continue;
                if (player->EquipNewItem(dest, candidate.second, true))
                {
                    equipped = true;
                    break;
                }
            }
            if (!equipped)
                TC_LOG_ERROR("scripts", "Azimov Bots : aucun objet équipable pour l'emplacement %u de %s.", uint32(slot), player->GetName().c_str());
        }
    }

    static void Run(Player* player)
    {
        if (player->getLevel() < BOT_LEVEL)
            player->GiveLevel(BOT_LEVEL);
        player->LearnDefaultSkills();
        LearnClassSpells(player);
        LearnTalents(player);
        EquipGear(player);
        player->SetFullHealth();
        player->SaveToDB();
        TC_LOG_INFO("server.loading", "Azimov Bots : %s est prêt (niveau %u, objets niveau %.0f).",
            player->GetName().c_str(), uint32(player->getLevel()), player->GetAverageItemLevel());
    }
}

// ---------------------------------------------------------------------------------------------------------
// Intelligence du bot dans le Goulet
// ---------------------------------------------------------------------------------------------------------
class WarsongBrain
{
public:
    void Reset()
    {
        _move = MOVE_NONE;
        _route.clear();
        _routeIndex = 0;
        _seed = urand(1, 100000);
        _deadSince = _chaseSince = _ignoreUntil = _waitSince = 0;
        _ignored.Clear();
        _stuckCheck = 0;
        _stuckCount = 0;
        _goal = "attend";
    }

    char const* Goal() const { return _goal; }

    void Think(Player* me, BattlegroundWS* bg)
    {
        _now = GameTime::GetGameTimeMS();

        if (me->IsBeingTeleported() || !me->IsInWorld())
        {
            StopAll(me);
            return;
        }

        if (!me->IsAlive())
        {
            HandleDeath(me, bg);
            return;
        }
        _deadSince = 0;

        if (me->IsNonMeleeSpellCast(false))
            return;

        Prepare(me);

        if (bg->GetStatus() != STATUS_IN_PROGRESS)
        {
            _goal = "attend l'ouverture des portes";
            return;
        }

        if (me->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_FLEEING | UNIT_STATE_CONFUSED))
        {
            _move = MOVE_NONE;          // déplacement subi : repartir de zéro ensuite
            return;
        }

        uint8 const mine = me->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE;
        uint8 const theirs = mine == TEAM_HORDE ? TEAM_ALLIANCE : TEAM_HORDE;

        UseFlags(me, bg, mine, theirs);
        bool const carrying = bg->GetFlagPickerGUID(theirs) == me->GetGUID();

        Objective const objective = ChooseObjective(me, bg, mine, theirs, carrying);
        _goal = objective.Name;

        Unit* enemy = ChooseEnemy(me, bg, mine, theirs);
        float const toGoal = Dist(ToNode(*me), objective.Dest);

        // Le porteur ne s'arrête pas en route. Un drapeau à portée passe avant le combat.
        bool const fight = enemy && (carrying ? toGoal < 20.0f : !(objective.IsFlag && toGoal < 20.0f));

        if (enemy)
            Attack(me, enemy, fight);
        else if (me->GetVictim())
            me->AttackStop();

        if (fight)
            Chase(me, enemy);
        else
            MoveTo(me, objective.Dest, objective.Stop);
    }

private:
    enum MoveMode { MOVE_NONE, MOVE_ROUTE, MOVE_CHASE };

    struct Objective
    {
        char const* Name;
        NavNode Dest;
        float Stop;         // distance d'arrêt
        bool IsFlag;        // drapeau à ramasser ou à rendre
    };

    void StopAll(Player* me)
    {
        _move = MOVE_NONE;
        _route.clear();
        if (me->IsInWorld() && me->GetVictim())
            me->AttackStop();
    }

    // --- mort ---------------------------------------------------------------------------------------------
    void HandleDeath(Player* me, BattlegroundWS* bg)
    {
        _goal = "mort, attend l'ange";
        _move = MOVE_NONE;
        _route.clear();

        if (!_deadSince)
        {
            _deadSince = _now;
            _seed = urand(1, 100000);   // autre itinéraire à la prochaine vie
        }

        if (!me->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST))
        {
            // laisse 2 s au sol, comme un joueur
            if (_now - _deadSince < 2000 || me->HasAuraType(SPELL_AURA_PREVENT_RESURRECTION))
                return;
            if (me->getDeathState() == JUST_DIED)
                me->KillPlayer();
            me->RemovePet(nullptr, PET_SAVE_DISMISS, true);
            me->BuildPlayerRepop();
            me->RepopAtGraveyard();
            return;
        }

        if (me->HasAura(SPELL_WAITING_FOR_RESURRECT))
            return;

        Creature* guide = bg->GetBGCreature(me->GetBGTeam() == HORDE ? WS_SPIRIT_MAIN_HORDE : WS_SPIRIT_MAIN_ALLIANCE, false);
        if (!guide)
            return;
        if (me->IsWithinDistInMap(guide, 20.0f))
            bg->AddPlayerToResurrectQueue(guide->GetGUID(), me->GetGUID());
        else if (_now - _deadSince > 10000)
        {
            _deadSince = _now;
            me->RepopAtGraveyard();
        }
    }

    // --- préparation --------------------------------------------------------------------------------------
    void Prepare(Player* me)
    {
        if (!me->HasAura(SPELL_BATTLE_STANCE))
            TryCast(me, me, SPELL_BATTLE_STANCE);
        if (!me->HasAura(SPELL_BATTLE_SHOUT))
            TryCast(me, me, SPELL_BATTLE_SHOUT);
    }

    static bool TryCast(Player* me, Unit* target, uint32 spellId)
    {
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        if (!spellInfo || !me->HasSpell(spellId))
            return false;
        if (!me->GetSpellHistory()->IsReady(spellInfo) || me->GetSpellHistory()->HasGlobalCooldown(spellInfo))
            return false;
        return me->CastSpell(target, spellId, false) == SPELL_CAST_OK;
    }

    // --- drapeaux -----------------------------------------------------------------------------------------
    static GameObject* DroppedFlag(Player* me, BattlegroundWS* bg, uint8 team)
    {
        if (bg->GetFlagState(TeamId[team]) != BG_WS_FLAG_STATE_ON_GROUND)
            return nullptr;
        return me->GetMap()->GetGameObject(bg->GetDroppedFlagGUID(TeamId[team]));
    }

    static void Click(Player* me, ObjectGuid guid)
    {
        if (GameObject* flag = me->GetGameObjectIfCanInteractWith(guid))
            flag->Use(me);
    }

    static void UseFlags(Player* me, BattlegroundWS* bg, uint8 mine, uint8 theirs)
    {
        NavNode const pos = ToNode(*me);

        if (bg->GetFlagPickerGUID(theirs) == me->GetGUID())
        {
            // le client d'un joueur signale lui-même l'entrée dans la zone du drapeau
            if (Dist(pos, FlagStand[mine]) < 6.0f)
                bg->HandleAreaTrigger(me, FlagTrigger[mine]);
        }
        else if (bg->GetFlagState(TeamId[theirs]) == BG_WS_FLAG_STATE_ON_BASE)
        {
            if (Dist(pos, FlagStand[theirs]) < 5.0f)
                Click(me, bg->BgObjects[theirs == TEAM_ALLIANCE ? BG_WS_OBJECT_A_FLAG : BG_WS_OBJECT_H_FLAG]);
        }
        else if (GameObject* flag = DroppedFlag(me, bg, theirs))
        {
            if (me->IsWithinDistInMap(flag, 5.0f))
                Click(me, flag->GetGUID());
        }

        if (GameObject* flag = DroppedFlag(me, bg, mine))
            if (me->IsWithinDistInMap(flag, 5.0f))
                Click(me, flag->GetGUID());
    }

    Objective ChooseObjective(Player* me, BattlegroundWS* bg, uint8 mine, uint8 theirs, bool carrying)
    {
        NavNode const pos = ToNode(*me);
        uint8 const myFlag = bg->GetFlagState(TeamId[mine]);
        uint8 const theirFlag = bg->GetFlagState(TeamId[theirs]);

        Player* enemyCarrier = nullptr;
        if (myFlag == BG_WS_FLAG_STATE_ON_PLAYER)
            enemyCarrier = ObjectAccessor::FindPlayer(bg->GetFlagPickerGUID(mine));
        if (enemyCarrier && (!enemyCarrier->IsInWorld() || enemyCarrier->GetMap() != me->GetMap()))
            enemyCarrier = nullptr;

        if (carrying)
        {
            // les deux drapeaux sont pris : attendre 30 s à la base, puis aller chercher le porteur ennemi
            if (enemyCarrier && Dist(pos, FlagStand[mine]) < 20.0f && !_waitSince)
                _waitSince = _now;
            if (!enemyCarrier)
                _waitSince = 0;
            if (enemyCarrier && _waitSince && _now - _waitSince > 30000)
                return { "porte le drapeau, chasse le porteur ennemi", ToNode(*enemyCarrier), 2.0f, false };
            if (GameObject* flag = DroppedFlag(me, bg, mine))
                if (Dist(pos, ToNode(*flag)) < 40.0f)
                    return { "porte le drapeau, rend le sien", ToNode(*flag), 1.0f, true };
            return { "ramène le drapeau", FlagStand[mine], 1.0f, false };
        }
        _waitSince = 0;

        GameObject* const myDropped = DroppedFlag(me, bg, mine);
        GameObject* const theirDropped = DroppedFlag(me, bg, theirs);
        if (myDropped && (!theirDropped || Dist(pos, ToNode(*myDropped)) < Dist(pos, ToNode(*theirDropped))))
            return { "rend son drapeau", ToNode(*myDropped), 1.0f, true };
        if (theirDropped)
            return { "ramasse le drapeau au sol", ToNode(*theirDropped), 1.0f, true };

        if (theirFlag == BG_WS_FLAG_STATE_ON_PLAYER)
        {
            if (enemyCarrier)
                return { "chasse le porteur ennemi", ToNode(*enemyCarrier), 2.0f, false };
            Player* ally = ObjectAccessor::FindPlayer(bg->GetFlagPickerGUID(theirs));
            if (ally && ally->IsInWorld() && ally->GetMap() == me->GetMap())
                return { "escorte le porteur allié", ToNode(*ally), 12.0f, false };
            return { "défend sa base", FlagStand[mine], 10.0f, false };
        }

        return { "va prendre le drapeau", FlagStand[theirs], 1.0f, theirFlag == BG_WS_FLAG_STATE_ON_BASE };
    }

    // --- combat -------------------------------------------------------------------------------------------
    bool CanFight(Player* me, Player* enemy, float range) const
    {
        return enemy && enemy->IsInWorld() && enemy->IsAlive() && enemy->GetMap() == me->GetMap()
            && me->IsWithinDistInMap(enemy, range) && me->IsValidAttackTarget(enemy) && me->CanSeeOrDetect(enemy)
            && me->IsWithinLOSInMap(enemy);
    }

    Unit* ChooseEnemy(Player* me, BattlegroundWS* bg, uint8 mine, uint8 theirs)
    {
        if (_now > _ignoreUntil)
            _ignored.Clear();

        Player* best = nullptr;
        float bestScore = 1000.0f;
        for (auto const& itr : bg->GetPlayers())
        {
            if (itr.second.Team != TeamId[theirs] || itr.first == _ignored)
                continue;
            Player* enemy = ObjectAccessor::FindPlayer(itr.first);
            bool const carrier = bg->GetFlagPickerGUID(mine) == itr.first;
            bool const current = enemy && me->GetVictim() == enemy;
            if (!CanFight(me, enemy, carrier || current ? 40.0f : 25.0f))
                continue;
            float const score = me->GetDistance(enemy) - (carrier ? 30.0f : 0.0f) - (current ? 8.0f : 0.0f);
            if (score < bestScore)
            {
                bestScore = score;
                best = enemy;
            }
        }
        return best;
    }

    void Attack(Player* me, Unit* enemy, bool fight)
    {
        // en fuite avec le drapeau : ne frapper que ce qui est au contact
        if (!fight && !me->IsWithinMeleeRange(enemy))
        {
            if (me->GetVictim())
                me->AttackStop();
            return;
        }

        if (me->GetVictim() != enemy)
        {
            me->SetSelection(enemy->GetGUID());
            me->Attack(enemy, true);
        }

        if (!me->IsWithinMeleeRange(enemy))
        {
            if (fight)
                TryCast(me, enemy, SPELL_CHARGE);
            return;
        }

        if (!me->HasInArc(float(M_PI), enemy))
        {
            if (!fight)
                return;
            if (me->movespline->Finalized())
                me->SetFacingToObject(enemy);
        }

        if (enemy->IsNonMeleeSpellCast(false))
            TryCast(me, enemy, SPELL_PUMMEL);
        if (me->GetPower(POWER_RAGE) >= 700)
            TryCast(me, enemy, SPELL_HEROIC_STRIKE);

        if (me->HealthBelowPct(80) && TryCast(me, enemy, SPELL_VICTORY_RUSH))
            return;
        if (!enemy->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED) && TryCast(me, enemy, SPELL_HAMSTRING))
            return;
        if (enemy->HealthBelowPct(20) && TryCast(me, enemy, SPELL_EXECUTE))
            return;
        if (!enemy->HasAura(SPELL_REND, me->GetGUID()) && TryCast(me, enemy, SPELL_REND))
            return;
        if (TryCast(me, enemy, SPELL_COLOSSUS_SMASH))
            return;
        if (TryCast(me, enemy, SPELL_MORTAL_STRIKE))
            return;
        TryCast(me, enemy, SPELL_OVERPOWER);
    }

    void Chase(Player* me, Unit* enemy)
    {
        if (_move != MOVE_CHASE || _chased != enemy->GetGUID()
            || me->GetMotionMaster()->GetCurrentMovementGeneratorType() != CHASE_MOTION_TYPE)
        {
            // la charge est un déplacement à part : la laisser finir
            if (me->HasUnitState(UNIT_STATE_CHARGING))
                return;
            if (_move != MOVE_CHASE || _chased != enemy->GetGUID())
                _chaseSince = _now;
            _move = MOVE_CHASE;
            _chased = enemy->GetGUID();
            _route.clear();
            me->GetMotionMaster()->MoveChase(enemy);
        }

        // poursuite sans fin : retour à l'objectif
        if (me->IsWithinMeleeRange(enemy))
            _chaseSince = _now;
        else if (_now - _chaseSince > 12000)
        {
            _ignored = enemy->GetGUID();
            _ignoreUntil = _now + 8000;
            me->AttackStop();
        }
    }

    // --- déplacement --------------------------------------------------------------------------------------
    void MoveTo(Player* me, NavNode const& dest, float stop)
    {
        NavNode const pos = ToNode(*me);

        if (me->HasUnitState(UNIT_STATE_CHARGING))
            return;

        if (Dist(pos, dest) <= stop)
        {
            if (_move != MOVE_NONE)
            {
                me->GetMotionMaster()->Clear();
                me->StopMoving();
                _move = MOVE_NONE;
                _route.clear();
            }
            return;
        }

        bool issue = false;
        if (_move != MOVE_ROUTE || _route.empty() || Dist(_routeDest, dest) > 10.0f)
        {
            _routeDest = dest;
            if (Dist(pos, dest) < 30.0f && std::fabs(pos.z - dest.z) < 6.0f)
                _route.assign(1, dest);
            else
                _route = BuildRoute(pos, dest, _seed);
            _routeIndex = 0;
            _move = MOVE_ROUTE;
            _stuckPos = pos;
            _stuckCheck = _now;
            _stuckCount = 0;
            issue = true;
        }

        while (_routeIndex + 1 < _route.size())
        {
            NavNode const& next = _route[_routeIndex];
            float const dx = next.x - pos.x, dy = next.y - pos.y;
            if (dx * dx + dy * dy > 6.0f * 6.0f || std::fabs(next.z - pos.z) > 6.0f)
                break;
            ++_routeIndex;
            issue = true;
        }

        if (me->HasUnitState(UNIT_STATE_ROOT) || me->GetSpeed(MOVE_RUN) < 0.1f)
        {
            _stuckCheck = _now;
            return;
        }

        bool generatePath = true;
        if (_now - _stuckCheck > 2500)
        {
            if (Dist(pos, _stuckPos) < 2.0f)
            {
                ++_stuckCount;
                issue = true;
            }
            else
                _stuckCount = 0;
            _stuckPos = pos;
            _stuckCheck = _now;
        }
        generatePath = (_stuckCount % 2) == 0;

        NavNode const& target = _route[_routeIndex];
        if (_stuckCount >= 4)
        {
            TC_LOG_INFO("scripts", "Azimov Bots : %s coincé en %.1f %.1f %.1f, replacé en %.1f %.1f %.1f.",
                me->GetName().c_str(), pos.x, pos.y, pos.z, target.x, target.y, target.z);
            me->GetMotionMaster()->Clear();
            me->NearTeleportTo(target.x, target.y, target.z + 0.5f, me->GetOrientation());
            _move = MOVE_NONE;
            _stuckCount = 0;
            return;
        }

        if (issue || me->movespline->Finalized())
            me->GetMotionMaster()->MovePoint(0, target.x, target.y, target.z, generatePath);
    }

    MoveMode _move = MOVE_NONE;
    std::vector<NavNode> _route;
    size_t _routeIndex = 0;
    NavNode _routeDest = { 0.0f, 0.0f, 0.0f };
    NavNode _stuckPos = { 0.0f, 0.0f, 0.0f };
    uint32 _stuckCheck = 0;
    uint32 _stuckCount = 0;
    uint32 _seed = 1;
    uint32 _now = 0;
    uint32 _deadSince = 0;
    uint32 _waitSince = 0;
    uint32 _chaseSince = 0;
    uint32 _ignoreUntil = 0;
    ObjectGuid _chased;
    ObjectGuid _ignored;
    char const* _goal = "attend";
};

// ---------------------------------------------------------------------------------------------------------
// Création des personnages
// ---------------------------------------------------------------------------------------------------------
struct BotCreateInfo : public CharacterCreateInfo
{
    BotCreateInfo(std::string const& name, uint8 race)
    {
        Name = name;
        Race = race;
        Class = CLASS_WARRIOR;
        Gender = GENDER_MALE;
    }
};

struct BotCharacter
{
    ObjectGuid Guid;
    std::string Name;
    uint32 Level = 0;
};

// ---------------------------------------------------------------------------------------------------------
// Gestionnaire : connexion, entrée et sortie du champ de bataille
// ---------------------------------------------------------------------------------------------------------
class Manager
{
public:
    static Manager* instance()
    {
        static Manager instance;
        return &instance;
    }

    void LoadConfig()
    {
        _auto = sConfigMgr->GetBoolDefault("Azimov.Bots.Actif", true);
        _delay = uint32(std::max(0, sConfigMgr->GetIntDefault("Azimov.Bots.Delai", 20))) * IN_MILLISECONDS;
    }

    bool ToggleAuto() { return _auto = !_auto; }

    void LoadCharacters()
    {
        _characters[TEAM_ALLIANCE] = BotCharacter();
        _characters[TEAM_HORDE] = BotCharacter();
        _account = AccountMgr::GetId(ACCOUNT_NAME);
        if (!_account)
            return;

        QueryResult result = CharacterDatabase.PQuery("SELECT guid, name, race, level FROM characters WHERE account = %u AND deleteDate IS NULL", _account);
        if (!result)
            return;

        do
        {
            Field* fields = result->Fetch();
            BotCharacter& character = _characters[Player::TeamForRace(fields[2].GetUInt8()) == HORDE ? TEAM_HORDE : TEAM_ALLIANCE];
            character.Guid = ObjectGuid::Create<HighGuid::Player>(fields[0].GetUInt32());
            character.Name = fields[1].GetString();
            character.Level = fields[3].GetUInt8();
        } while (result->NextRow());
    }

    void Create(ChatHandler* handler)
    {
        if (_state != STATE_OFFLINE || (_account && sWorld->FindSession(_account)))
        {
            handler->SendSysMessage("Le compte du bot est connecté : réessayez quand il sera parti.");
            return;
        }

        if (!_account)
        {
            std::string password;
            for (uint8 i = 0; i < 16; ++i)
                password += "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"[urand(0, 31)];
            if (AccountMgr::instance()->CreateAccount(ACCOUNT_NAME, password) != AccountOpResult::AOR_OK)
            {
                handler->SendSysMessage("Impossible de créer le compte AZBOT1.");
                return;
            }
            LoadCharacters();
        }

        static char const* const names[2][4] =
        {
            { "Botalric", "Bothadrien", "Botgaranth", "Botlucian" },
            { "Botgrum", "Botkarg", "Botrokmar", "Botzugor" }
        };
        uint8 const races[2] = { RACE_HUMAN, RACE_ORC };

        for (uint8 team = TEAM_ALLIANCE; team <= TEAM_HORDE; ++team)
        {
            if (_characters[team].Guid)
            {
                handler->PSendSysMessage("Déjà créé : %s.", _characters[team].Name.c_str());
                continue;
            }

            char const* name = nullptr;
            for (char const* candidate : names[team])
                if (!sCharacterCache->GetCharacterCacheByName(candidate))
                {
                    name = candidate;
                    break;
                }

            if (name && CreateCharacter(name, races[team]))
                handler->PSendSysMessage("Créé : %s.", name);
            else
                handler->SendSysMessage("Échec de la création d'un personnage (voir le journal du serveur).");
        }

        handler->SendSysMessage("Niveau 85, talents et équipement seront donnés à la première connexion du bot.");
    }

    void Remove(ChatHandler* handler)
    {
        if (_state == STATE_OFFLINE)
        {
            handler->SendSysMessage("Le bot n'est pas connecté.");
            return;
        }
        _mustQuit = true;
        _auto = false;
        handler->SendSysMessage("Le bot se retire. Arrivée automatique coupée (.azbot auto pour la remettre).");
    }

    void Status(ChatHandler* handler)
    {
        static char const* const states[] = { "déconnecté", "connexion en cours", "entre dans le Goulet", "dans le Goulet", "repart" };
        handler->PSendSysMessage("Arrivée automatique : %s. Bot : %s.", _auto ? "oui" : "non", states[_state]);

        for (BotCharacter const& character : _characters)
            if (character.Guid)
                handler->PSendSysMessage("- %s, niveau %u", character.Name.c_str(), character.Level);
        if (!_characters[TEAM_ALLIANCE].Guid && !_characters[TEAM_HORDE].Guid)
            handler->SendSysMessage("Aucun personnage : .azbot creer");

        if (Player* bot = GetBot())
            if (bot->IsInWorld())
                handler->PSendSysMessage("%s : %s, vie %u %%, objets niveau %.0f, position %.0f %.0f %.0f (carte %u)", bot->GetName().c_str(),
                    _brain.Goal(), uint32(bot->GetHealthPct()), bot->GetAverageItemLevel(),
                    bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId());
    }

    void Update(uint32 diff)
    {
        _timer += diff;
        if (_timer < THINK_INTERVAL)
            return;
        _elapsed = _timer;
        _timer = 0;
        _stateTime += _elapsed;

        switch (_state)
        {
            case STATE_OFFLINE:    UpdateOffline();    break;
            case STATE_CONNECTING: UpdateConnecting(); break;
            case STATE_ENTERING:   UpdateEntering();   break;
            case STATE_PLAYING:    UpdatePlaying();    break;
            case STATE_LEAVING:    UpdateLeaving();    break;
        }
    }

private:
    enum State { STATE_OFFLINE, STATE_CONNECTING, STATE_ENTERING, STATE_PLAYING, STATE_LEAVING };

    void SetState(State state)
    {
        _state = state;
        _stateTime = 0;
    }

    WorldSession* GetSession() const
    {
        WorldSession* session = _account ? sWorld->FindSession(_account) : nullptr;
        return session && session->IsBot() ? session : nullptr;
    }

    Player* GetBot() const
    {
        WorldSession* session = GetSession();
        return session ? session->GetPlayer() : nullptr;
    }

    static WorldSession* NewSession(uint32 account)
    {
        WorldSession* session = new WorldSession(account, std::string(ACCOUNT_NAME), nullptr, SEC_PLAYER, uint8(sWorld->getIntConfig(CONFIG_EXPANSION)), 0,
            sWorld->GetDefaultDbcLocale(), 0, false);
        session->SetBot();
        return session;
    }

    bool CreateCharacter(std::string const& name, uint8 race)
    {
        std::unique_ptr<WorldSession> session(NewSession(_account));
        BotCreateInfo info(name, race);

        std::unique_ptr<Player, void(*)(Player*)> player(new Player(session.get()), [](Player* ptr)
        {
            ptr->CleanupsBeforeDelete();
            delete ptr;
        });
        player->GetMotionMaster()->Initialize();
        if (!player->Create(sObjectMgr->GetGenerator<HighGuid::Player>().Generate(), &info))
            return false;

        player->setCinematic(1);
        player->SetAtLoginFlag(AT_LOGIN_FIRST);

        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        player->SaveToDB(trans, true);
        // les requêtes de sauvegarde n'existent que sur la connexion asynchrone : jamais DirectCommitTransaction ici
        CharacterDatabase.CommitTransaction(trans);

        sCharacterCache->AddCharacterCacheEntry(player->GetGUID(), _account, player->GetName(), GENDER_MALE, player->getRace(), player->getClass(), player->getLevel());

        // sauvegarde encore en cours : ne pas relire la base
        BotCharacter& character = _characters[Player::TeamForRace(race) == HORDE ? TEAM_HORDE : TEAM_ALLIANCE];
        character.Guid = player->GetGUID();
        character.Name = player->GetName();
        character.Level = player->getLevel();
        return true;
    }

    // --- besoin d'un bot ? --------------------------------------------------------------------------------
    static bool IsWarsong(Battleground const* bg)
    {
        return bg && !bg->isArena() && !bg->isRated() && bg->GetMapId() == 489
            && bg->GetMinLevel() <= BOT_LEVEL && bg->GetMaxLevel() >= BOT_LEVEL;
    }

    static uint32 RealPlayers(Battleground const* bg)
    {
        uint32 count = 0;
        for (auto const& itr : bg->GetPlayers())
            if (Player* player = ObjectAccessor::FindConnectedPlayer(itr.first))
                if (!player->GetSession()->IsBot())
                    ++count;
        return count;
    }

    // Goulet lancé, avec un vrai joueur, où un camp est en infériorité. team = camp à compléter.
    Battleground* FindNeed(uint8& team) const
    {
        for (auto const& itr : sWorld->GetAllSessions())
        {
            WorldSession* session = itr.second;
            if (!session || session->IsBot())
                continue;
            Player* player = session->GetPlayer();
            if (!player || !player->IsInWorld())
                continue;
            Battleground* bg = player->GetBattleground();
            if (!IsWarsong(bg) || !bg->IsPlayerInBattleground(player->GetGUID()))
                continue;
            if (bg->GetStatus() != STATUS_WAIT_JOIN && bg->GetStatus() != STATUS_IN_PROGRESS)
                continue;

            uint32 const alliance = bg->GetInvitedCount(ALLIANCE), horde = bg->GetInvitedCount(HORDE);
            if (alliance == horde)
                continue;
            team = alliance < horde ? TEAM_ALLIANCE : TEAM_HORDE;
            if (!_characters[team].Guid)
                continue;
            return bg;
        }
        return nullptr;
    }

    // --- états --------------------------------------------------------------------------------------------
    void UpdateOffline()
    {
        uint8 team = TEAM_ALLIANCE;
        if (!_auto || !_account || _stateTime < _retryDelay || sWorld->FindSession(_account) || !FindNeed(team))
        {
            _needTime = 0;
            return;
        }

        _needTime += _elapsed;
        if (_needTime < _delay)
            return;

        _needTime = 0;
        _retryDelay = 5 * IN_MILLISECONDS;
        _team = team;
        _mustQuit = false;
        _prepared = false;
        _instance = 0;
        sWorld->AddSession(NewSession(_account));
        SetState(STATE_CONNECTING);
    }

    void Fail(char const* reason)
    {
        TC_LOG_ERROR("scripts", "Azimov Bots : %s. Nouvel essai dans 1 minute.", reason);
        _retryDelay = MINUTE * IN_MILLISECONDS;
        if (WorldSession* session = GetSession())
            session->KickPlayer();
        LoadCharacters();                                   // personnage supprimé ou jamais enregistré ?
        SetState(STATE_OFFLINE);
    }

    void UpdateConnecting()
    {
        WorldSession* session = GetSession();
        if (!session)
        {
            if (_stateTime > 5 * IN_MILLISECONDS)
                Fail("session du bot refusée ou fermée");
            return;
        }

        Player* bot = session->GetPlayer();
        if (!bot)
        {
            if (!session->PlayerLoading())
                session->LoginBot(_characters[_team].Guid);
            else if (_stateTime > 60 * IN_MILLISECONDS)
                Fail("connexion du personnage trop longue");
            return;
        }

        if (session->PlayerLoading() || !bot->IsInWorld() || bot->IsBeingTeleported())
            return;

        if (!_prepared && Setup::IsNeeded(bot))
        {
            _prepared = true;                               // une seule fois par connexion, même incomplet
            Setup::Run(bot);
            _characters[_team].Level = bot->getLevel();
            return;                                         // entrée au tour suivant
        }

        // encore dans un ancien champ de bataille (arrêt brutal du serveur)
        if (bot->InBattleground())
        {
            SetState(STATE_LEAVING);
            return;
        }

        uint8 team = TEAM_ALLIANCE;
        Battleground* bg = FindNeed(team);
        if (_mustQuit || !bg || team != _team)
        {
            SetState(STATE_LEAVING);
            return;
        }

        Enter(bot, bg);
    }

    void Enter(Player* bot, Battleground* bg)
    {
        uint32 const team = TeamId[_team];
        BattlegroundTypeId const type = bg->GetTypeID();
        BattlegroundQueueTypeId const queue = BattlegroundMgr::BGQueueTypeId(type, bg->GetArenaType());

        if (!bot->IsAlive())
        {
            bot->ResurrectPlayer(1.0f);
            bot->SpawnCorpseBones();
        }
        bot->RemoveAurasDueToSpell(SPELL_DESERTER);
        bot->DurabilityRepairAll(false, 0.0f, false);
        bot->SetFullHealth();

        // Même chemin qu'un joueur qui accepte l'invitation, sans passer par la file
        bot->SetBattlegroundEntryPoint();
        bot->AddBattlegroundQueueId(queue);
        bot->AddBattlegroundQueueJoinTime(type, GameTime::GetGameTimeMS());
        bot->SetInviteForBattlegroundQueueType(queue, bg->GetInstanceID());
        bg->IncreaseInvitedCount(team);
        bot->SetBattlegroundId(bg->GetInstanceID(), type);
        bot->SetBGTeam(team);
        _instance = bg->GetInstanceID();
        sBattlegroundMgr->SendToBattleground(bot, bg->GetInstanceID(), type);

        _brain.Reset();
        SetState(STATE_ENTERING);
    }

    void UpdateEntering()
    {
        Player* bot = GetBot();
        if (!bot)
        {
            SetState(STATE_OFFLINE);
            return;
        }

        Battleground* bg = bot->GetBattleground();
        if (bg && bot->IsInWorld() && !bot->IsBeingTeleported() && bg->IsPlayerInBattleground(bot->GetGUID()))
        {
            SetState(STATE_PLAYING);
            return;
        }

        if (!bg || _stateTime > 30 * IN_MILLISECONDS)
            SetState(STATE_LEAVING);
    }

    void UpdatePlaying()
    {
        Player* bot = GetBot();
        if (!bot)
        {
            SetState(STATE_OFFLINE);
            return;
        }

        Battleground* bg = bot->GetBattleground();
        if (_mustQuit || !bg || bg->GetInstanceID() != _instance || bg->GetStatus() == STATUS_WAIT_LEAVE || ShouldGiveUpSlot(bg))
        {
            SetState(STATE_LEAVING);
            return;
        }

        _brain.Think(bot, static_cast<BattlegroundWS*>(bg));
    }

    bool ShouldGiveUpSlot(Battleground const* bg) const
    {
        if (!RealPlayers(bg))
            return true;
        uint32 const mine = bg->GetInvitedCount(TeamId[_team]);
        uint32 const other = bg->GetInvitedCount(TeamId[_team == TEAM_HORDE ? TEAM_ALLIANCE : TEAM_HORDE]);
        return mine >= bg->GetMaxPlayersPerTeam() || mine > other + 1;
    }

    void UpdateLeaving()
    {
        WorldSession* session = GetSession();
        Player* bot = session ? session->GetPlayer() : nullptr;
        if (!bot)
        {
            if (session)
                session->KickPlayer();
            SetState(STATE_OFFLINE);
            return;
        }

        if (bot->IsBeingTeleported() && _stateTime < 30 * IN_MILLISECONDS)
            return;

        if (Battleground* bg = bot->GetBattleground())
        {
            // laisse le tableau des scores quelques secondes en fin de partie
            if (bg->GetStatus() == STATUS_WAIT_LEAVE && !_mustQuit && _stateTime < 10 * IN_MILLISECONDS)
                return;
            // invité mais jamais entré : rendre la place
            if (!bg->IsPlayerInBattleground(bot->GetGUID()) && bg->GetInstanceID() == _instance)
                bg->DecreaseInvitedCount(TeamId[_team]);
            _instance = 0;
            bg->RemovePlayerAtLeave(bot->GetGUID(), true, true);
            return;
        }

        session->KickPlayer();
        SetState(STATE_OFFLINE);
    }

    bool _auto = true;
    bool _mustQuit = false;
    bool _prepared = false;
    uint32 _delay = 20 * IN_MILLISECONDS;
    uint32 _retryDelay = 5 * IN_MILLISECONDS;
    uint32 _timer = 0;
    uint32 _elapsed = 0;
    uint32 _stateTime = 0;
    uint32 _needTime = 0;
    uint32 _account = 0;
    uint32 _instance = 0;
    uint8 _team = TEAM_ALLIANCE;
    State _state = STATE_OFFLINE;
    BotCharacter _characters[2];
    WarsongBrain _brain;
};
} // namespace AzimovBots

class azimov_bots_world : public WorldScript
{
public:
    azimov_bots_world() : WorldScript("azimov_bots_world") { }

    void OnConfigLoad(bool /*reload*/) override { AzimovBots::Manager::instance()->LoadConfig(); }
    void OnStartup() override { AzimovBots::Manager::instance()->LoadCharacters(); }
    void OnUpdate(uint32 diff) override { AzimovBots::Manager::instance()->Update(diff); }
};

class azimov_bots_command : public CommandScript
{
public:
    azimov_bots_command() : CommandScript("azimov_bots_command") { }

    std::vector<ChatCommand> GetCommands() const override
    {
        static std::vector<ChatCommand> azbotTable =
        {
            { "creer",   rbac::RBAC_PERM_COMMAND_RELOAD, true, &HandleCreate, "" },
            { "etat",    rbac::RBAC_PERM_COMMAND_RELOAD, true, &HandleStatus, "" },
            { "auto",    rbac::RBAC_PERM_COMMAND_RELOAD, true, &HandleAuto,   "" },
            { "retirer", rbac::RBAC_PERM_COMMAND_RELOAD, true, &HandleRemove, "" }
        };
        static std::vector<ChatCommand> commandTable =
        {
            { "azbot", rbac::RBAC_PERM_COMMAND_RELOAD, true, nullptr, "", azbotTable }
        };
        return commandTable;
    }

    static bool HandleCreate(ChatHandler* handler, char const* /*args*/)
    {
        AzimovBots::Manager::instance()->Create(handler);
        return true;
    }

    static bool HandleStatus(ChatHandler* handler, char const* /*args*/)
    {
        AzimovBots::Manager::instance()->Status(handler);
        return true;
    }

    static bool HandleAuto(ChatHandler* handler, char const* /*args*/)
    {
        handler->PSendSysMessage("Arrivée automatique du bot : %s.", AzimovBots::Manager::instance()->ToggleAuto() ? "oui" : "non");
        return true;
    }

    static bool HandleRemove(ChatHandler* handler, char const* /*args*/)
    {
        AzimovBots::Manager::instance()->Remove(handler);
        return true;
    }
};

void AddSC_azimov_bots()
{
    new azimov_bots_world();
    new azimov_bots_command();
}
