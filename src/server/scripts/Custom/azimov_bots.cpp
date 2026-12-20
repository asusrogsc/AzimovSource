/*
 * Azimov - Bots joueurs, étape 2 : équipes complètes au Goulet des Chanteguerres.
 *
 * - Un bot est un vrai personnage (Player) dont la session n'a pas de client (WorldSession::SetBot).
 * - 20 comptes AZBOT1 à AZBOT20 : guerrier Armes, prêtre Sacré, mage Givre, paladin Vindicte, chasseur
 *   Précision, quatre fois. Chaque compte a un personnage Alliance et un Horde, un seul est connecté à la fois.
 * - Hors champ de bataille, tous sont déconnectés. Un joueur qui attend le Goulet depuis 2 minutes fait
 *   lancer la partie, même seul : les bots complètent les deux équipes et cèdent leur place aux vrais joueurs.
 * - Guerriers, paladins et second chasseur attaquent, mages et premier chasseur gardent la base, les prêtres
 *   suivent et soignent (joueurs compris) : un avec le porteur du drapeau, l'autre avec le reste de l'attaque.
 *
 * worldserver.conf (facultatif) :
 *   Azimov.Bots.Actif   = 1     arrivée automatique (0 = jamais)
 *   Azimov.Bots.Equipe  = 10    taille des équipes à compléter (1 à 10)
 *   Azimov.Bots.Attente = 120   secondes d'attente dans la file avant de lancer un Goulet incomplet (0 = jamais)
 *   Azimov.Bots.Delai   = 5     secondes entre l'entrée du premier joueur et l'arrivée des bots
 *   Azimov.Bots.Honneur = 25    pourcentage d'honneur gagné contre des bots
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
#include "CreatureAI.h"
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
#include "Pet.h"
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
#include <map>
#include <memory>
#include <queue>
#include <string>
#include <vector>

namespace AzimovBots
{
uint32 const BOT_COUNT        = 20;
uint32 const WARSONG_MAP      = 489;
uint32 const THINK_INTERVAL   = 200;    // ms
uint8 const  BOT_LEVEL        = 85;
uint32 const GEAR_ILVL_MIN    = 318;
uint32 const GEAR_ILVL_MAX    = 358;    // équipement JcJ de début Cataclysm
uint32 const GEAR_ENTRY_MAX   = 80000;  // au-delà : objets custom
uint32 const HUNTER_PET_ENTRY = 299;    // jeune loup

enum BotSpells : uint32
{
    SPELL_DESERTER       = 26013,
    SPELL_PVP_TRINKET    = 42292,
    SPELL_RIDING         = 33391,
    SPELL_MOUNT_HORDE    = 23250,
    SPELL_MOUNT_ALLIANCE = 23227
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
// Classes jouées par les bots
// ---------------------------------------------------------------------------------------------------------
struct BotClass
{
    uint8 Class;
    uint8 TalentTab;            // ordre de l'arbre principal
    uint32 Stat;                // statistique principale de l'équipement
    uint32 ArmorSubClass;
    uint32 WeaponMask;          // armes à deux mains, masque de sous-classes
    uint32 RangedMask;          // arme à distance, 0 = aucune
    bool Spirit;                // esprit accepté
    float Range;                // portée de combat, 0 = mêlée
    bool Healer;
    bool Defender;              // garde la base
    uint8 Races[2];             // Alliance, Horde
    char const* Names[2][4];
    char const* Label;
};

// L'ordre est aussi celui dans lequel une équipe se complète
BotClass const Classes[] =
{
    { CLASS_WARRIOR, 0, ITEM_MOD_STRENGTH, ITEM_SUBCLASS_ARMOR_PLATE,
        (1 << ITEM_SUBCLASS_WEAPON_AXE2) | (1 << ITEM_SUBCLASS_WEAPON_MACE2) | (1 << ITEM_SUBCLASS_WEAPON_SWORD2) | (1 << ITEM_SUBCLASS_WEAPON_POLEARM), 0,
        false, 0.0f, false, false, { RACE_HUMAN, RACE_ORC },
        { { "Botalric", "Bothadrien", "Botgaranth", "Botlucian" }, { "Botgrum", "Botkarg", "Botrokmar", "Botzugor" } }, "guerrier" },
    { CLASS_PRIEST, 1, ITEM_MOD_INTELLECT, ITEM_SUBCLASS_ARMOR_CLOTH,
        (1 << ITEM_SUBCLASS_WEAPON_STAFF), (1 << ITEM_SUBCLASS_WEAPON_WAND),
        true, 28.0f, true, false, { RACE_DWARF, RACE_UNDEAD_PLAYER },
        { { "Botbrunna", "Botmagda", "Botthyra", "Bothilda" }, { "Botmortis", "Botvesper", "Botcendre", "Botlivor" } }, "prêtre" },
    { CLASS_MAGE, 2, ITEM_MOD_INTELLECT, ITEM_SUBCLASS_ARMOR_CLOTH,
        (1 << ITEM_SUBCLASS_WEAPON_STAFF), (1 << ITEM_SUBCLASS_WEAPON_WAND),
        false, 28.0f, false, true, { RACE_GNOME, RACE_TROLL },
        { { "Botfizz", "Botpixel", "Bottinka", "Botwizzel" }, { "Botzenji", "Botrakka", "Botjinzo", "Botvolka" } }, "mage" },
    { CLASS_PALADIN, 2, ITEM_MOD_STRENGTH, ITEM_SUBCLASS_ARMOR_PLATE,
        (1 << ITEM_SUBCLASS_WEAPON_AXE2) | (1 << ITEM_SUBCLASS_WEAPON_MACE2) | (1 << ITEM_SUBCLASS_WEAPON_SWORD2) | (1 << ITEM_SUBCLASS_WEAPON_POLEARM), 0,
        false, 0.0f, false, false, { RACE_HUMAN, RACE_BLOODELF },
        { { "Botgodric", "Botlothar", "Botperrin", "Bottancred" }, { "Botsolanar", "Botkaelen", "Bottheron", "Botvalen" } }, "paladin" },
    { CLASS_HUNTER, 1, ITEM_MOD_AGILITY, ITEM_SUBCLASS_ARMOR_MAIL,
        (1 << ITEM_SUBCLASS_WEAPON_AXE2) | (1 << ITEM_SUBCLASS_WEAPON_SWORD2) | (1 << ITEM_SUBCLASS_WEAPON_POLEARM) | (1 << ITEM_SUBCLASS_WEAPON_STAFF),
        (1 << ITEM_SUBCLASS_WEAPON_BOW) | (1 << ITEM_SUBCLASS_WEAPON_GUN) | (1 << ITEM_SUBCLASS_WEAPON_CROSSBOW),
        false, 30.0f, false, true, { RACE_NIGHTELF, RACE_ORC },
        { { "Botsylvan", "Botfaelar", "Botlaria", "Botnyssa" }, { "Botdrogan", "Botmokra", "Bothurak", "Botgarosh" } }, "chasseur" }
};
size_t const ClassCount = std::size(Classes);

static BotClass const& ClassInfoFor(uint8 classId)
{
    for (BotClass const& info : Classes)
        if (info.Class == classId)
            return info;
    return Classes[0];
}

// ---------------------------------------------------------------------------------------------------------
// Préparation du personnage : niveau 85, sorts, talents, monture, familier, équipement résilience
// ---------------------------------------------------------------------------------------------------------
namespace Setup
{
    static uint32 EquippedCount(Player* player)
    {
        uint32 count = 0;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                if (item->GetTemplate()->GetRequiredLevel() >= 80)
                    ++count;
        return count;
    }

    static bool IsNeeded(Player* player)
    {
        return player->getLevel() < BOT_LEVEL || EquippedCount(player) < 12 || player->GetFreeTalentPoints() > 5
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

    static void LearnTalents(Player* player, BotClass const& info)
    {
        if (!player->GetPrimaryTalentTree(player->GetActiveSpec()))
            player->LearnPrimaryTalentSpecialization(info.TalentTab);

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
            case INVTYPE_HEAD:        return { EQUIPMENT_SLOT_HEAD };
            case INVTYPE_NECK:        return { EQUIPMENT_SLOT_NECK };
            case INVTYPE_SHOULDERS:   return { EQUIPMENT_SLOT_SHOULDERS };
            case INVTYPE_CHEST:
            case INVTYPE_ROBE:        return { EQUIPMENT_SLOT_CHEST };
            case INVTYPE_WAIST:       return { EQUIPMENT_SLOT_WAIST };
            case INVTYPE_LEGS:        return { EQUIPMENT_SLOT_LEGS };
            case INVTYPE_FEET:        return { EQUIPMENT_SLOT_FEET };
            case INVTYPE_WRISTS:      return { EQUIPMENT_SLOT_WRISTS };
            case INVTYPE_HANDS:       return { EQUIPMENT_SLOT_HANDS };
            case INVTYPE_CLOAK:       return { EQUIPMENT_SLOT_BACK };
            case INVTYPE_FINGER:      return { EQUIPMENT_SLOT_FINGER1, EQUIPMENT_SLOT_FINGER2 };
            case INVTYPE_TRINKET:     return { EQUIPMENT_SLOT_TRINKET1, EQUIPMENT_SLOT_TRINKET2 };
            case INVTYPE_2HWEAPON:    return { EQUIPMENT_SLOT_MAINHAND };
            case INVTYPE_RANGED:
            case INVTYPE_RANGEDRIGHT: return { EQUIPMENT_SLOT_RANGED };
            default:                  return { };
        }
    }

    // 0 = ne convient pas
    static uint32 Score(Player* player, BotClass const& info, ItemTemplate const& item)
    {
        if (item.GetId() > GEAR_ENTRY_MAX || item.GetQuality() < ITEM_QUALITY_RARE || item.GetQuality() > ITEM_QUALITY_EPIC)
            return 0;
        if (item.GetBaseItemLevel() < GEAR_ILVL_MIN || item.GetBaseItemLevel() > GEAR_ILVL_MAX || item.GetRequiredLevel() > BOT_LEVEL)
            return 0;
        if (!(uint32(item.GetAllowableClass()) & player->getClassMask()))
            return 0;

        uint32 const type = item.GetInventoryType();
        bool const jewel = type == INVTYPE_NECK || type == INVTYPE_FINGER || type == INVTYPE_TRINKET || type == INVTYPE_CLOAK;
        bool const ranged = type == INVTYPE_RANGED || type == INVTYPE_RANGEDRIGHT;
        if (type == INVTYPE_2HWEAPON || ranged)
        {
            if (item.GetClass() != ITEM_CLASS_WEAPON || !((1u << item.GetSubClass()) & (ranged ? info.RangedMask : info.WeaponMask)))
                return 0;
        }
        else if (item.GetClass() != ITEM_CLASS_ARMOR || (!jewel && item.GetSubClass() != info.ArmorSubClass))
            return 0;

        bool primary = false, resilience = false;
        for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
        {
            uint32 const stat = uint32(item.GetItemStatType(i));
            if (stat == info.Stat)
                primary = true;
            else if (stat == ITEM_MOD_RESILIENCE_RATING)
                resilience = true;
            else if (stat == ITEM_MOD_STRENGTH || stat == ITEM_MOD_AGILITY || stat == ITEM_MOD_INTELLECT)
                return 0;
            else if (stat == ITEM_MOD_SPIRIT && !info.Spirit)
                return 0;
        }

        if (!primary && !(type == INVTYPE_TRINKET && resilience))
            return 0;

        return (resilience ? 10000 : 0) + item.GetBaseItemLevel() * 10 + item.GetQuality();
    }

    // Sans la compétence (plaque, mailles, type d'arme), le serveur refuse l'objet
    static void LearnSkillFor(Player* player, ItemTemplate const& item)
    {
        uint32 const skill = item.GetSkill();
        if (!skill || player->GetSkillValue(skill))
            return;
        uint16 const value = item.GetClass() == ITEM_CLASS_WEAPON ? uint16(BOT_LEVEL * 5) : 1;
        player->SetSkill(uint16(skill), 0, value, value);
    }

    static void EquipGear(Player* player, BotClass const& info)
    {
        std::vector<std::pair<uint32, uint32>> candidates[EQUIPMENT_SLOT_END];
        for (auto const& itr : *sObjectMgr->GetItemTemplateStore())
        {
            uint32 const score = Score(player, info, itr.second);
            if (!score)
                continue;
            for (uint8 slot : SlotsFor(itr.second.GetInventoryType()))
                candidates[slot].emplace_back(score, itr.second.GetId());
        }

        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            if (candidates[slot].empty())
            {
                if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD && slot != EQUIPMENT_SLOT_OFFHAND && (slot != EQUIPMENT_SLOT_RANGED || info.RangedMask))
                    TC_LOG_ERROR("scripts", "Azimov Bots : aucun objet trouvé pour l'emplacement %u de %s.", uint32(slot), player->GetName().c_str());
                continue;
            }

            std::sort(candidates[slot].begin(), candidates[slot].end(), std::greater<std::pair<uint32, uint32>>());

            if (Item* current = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            {
                if (current->GetTemplate()->GetRequiredLevel() >= 80)
                    continue;                               // déjà équipé
                player->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
            }
            if (slot == EQUIPMENT_SLOT_MAINHAND && player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                player->DestroyItem(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND, true);

            bool equipped = false;
            InventoryResult lastError = EQUIP_ERR_OK;
            for (auto const& candidate : candidates[slot])
            {
                ItemTemplate const* item = sObjectMgr->GetItemTemplate(candidate.second);
                if (!item)
                    continue;
                LearnSkillFor(player, *item);

                uint16 dest = 0;
                lastError = player->CanEquipNewItem(slot, dest, candidate.second, false);
                if (lastError != EQUIP_ERR_OK)
                    continue;
                if (player->EquipNewItem(dest, candidate.second, true))
                {
                    equipped = true;
                    break;
                }
            }
            if (!equipped)
                TC_LOG_ERROR("scripts", "Azimov Bots : emplacement %u de %s vide, %u objets refusés (dernier code %u).",
                    uint32(slot), player->GetName().c_str(), uint32(candidates[slot].size()), uint32(lastError));
        }
    }

    static void CreatePet(Player* player)
    {
        if (player->getClass() != CLASS_HUNTER || player->GetPetGUID())
            return;

        Pet* pet = player->CreateTamedPetFrom(HUNTER_PET_ENTRY, 0);
        if (!pet)
            return;
        pet->GetMap()->AddToMap(pet->ToCreature());
        player->SetMinion(pet, true);
        pet->InitTalentForLevel();
        pet->SavePetToDB(PET_SAVE_NEW_PET);
        player->PetSpellInitialize();
    }

    static void Run(Player* player)
    {
        BotClass const& info = ClassInfoFor(player->getClass());
        bool const firstTime = player->getLevel() < BOT_LEVEL;
        if (firstTime)
            player->GiveLevel(BOT_LEVEL);
        player->LearnDefaultSkills();
        LearnClassSpells(player);
        LearnTalents(player, info);
        player->LearnSpell(SPELL_RIDING, false);
        player->LearnSpell(player->GetTeam() == HORDE ? SPELL_MOUNT_HORDE : SPELL_MOUNT_ALLIANCE, false);
        EquipGear(player, info);
        if (firstTime)
            CreatePet(player);
        player->SetFullHealth();
        player->SetFullPower(POWER_MANA);
        player->SaveToDB();
        TC_LOG_INFO("server.loading", "Azimov Bots : %s est prêt (niveau %u, %u pièces, objets niveau %.0f, %u points de talent restants).",
            player->GetName().c_str(), uint32(player->getLevel()), EquippedCount(player), player->GetAverageItemLevel(), player->GetFreeTalentPoints());
    }
}

// ---------------------------------------------------------------------------------------------------------
// Intelligence d'un bot dans le Goulet
// ---------------------------------------------------------------------------------------------------------
class WarsongBrain
{
public:
    void Reset(Player* me)
    {
        _info = &ClassInfoFor(me->getClass());
        _now = GameTime::GetGameTimeMS();
        _move = MOVE_NONE;
        _route.clear();
        _routeIndex = 0;
        _deadSince = _chaseSince = _ignoreUntil = _waitSince = _controlledSince = 0;
        _retreatUntil = _retreatNext = _mountNext = _petNext = 0;
        _trinketReady = _now;
        _ignored.Clear();
        _chased.Clear();
        _stuckCheck = 0;
        _stuckCount = 0;
        _startDelay = 0;
        _canStop = true;
        _goal = "attend";
        NewLife();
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
        if (_deadSince)
        {
            _deadSince = 0;
            me->RemoveAurasDueToSpell(SPELL_WAITING_FOR_RESURRECT);
        }

        uint8 const mine = me->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE;
        uint8 const theirs = mine == TEAM_HORDE ? TEAM_ALLIANCE : TEAM_HORDE;
        bool const started = bg->GetStatus() == STATUS_IN_PROGRESS;

        if (me->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_FLEEING | UNIT_STATE_CONFUSED))
        {
            _move = MOVE_NONE;          // déplacement subi : repartir de zéro ensuite
            UseTrinket(me, started && bg->GetFlagPickerGUID(theirs) == me->GetGUID());
            return;
        }
        _controlledSince = 0;

        if (me->IsNonMeleeSpellCast(false, false, true))
            return;

        if (!started)
        {
            _goal = "attend l'ouverture des portes";
            _canStop = true;
            Prepare(me);
            // les bots ne sortent pas tous à la même seconde
            _startDelay = _now + (_seed % 7) * 1000;
            return;
        }

        if (_now < _startDelay)
            return;

        UseFlags(me, bg, mine, theirs);
        bool const carrying = bg->GetFlagPickerGUID(theirs) == me->GetGUID();

        Objective const objective = ChooseObjective(me, bg, mine, theirs, carrying);
        _goal = objective.Name;

        Player* enemy = ChooseEnemy(me, bg, mine, theirs);
        float const toGoal = Dist(ToNode(*me), objective.Dest);

        if (me->IsMounted() && (enemy || carrying || toGoal < 15.0f))
            me->RemoveAurasByType(SPELL_AURA_MOUNTED);

        ManagePet(me, enemy);

        // Le porteur ne s'arrête pas en route. Un drapeau à portée passe avant le combat.
        bool const fight = enemy && (carrying ? toGoal < 20.0f : !(objective.IsFlag && toGoal < 20.0f));
        bool const retreating = _now < _retreatUntil;
        _canStop = !retreating && (!carrying || toGoal < 10.0f) && !(objective.IsFlag && toGoal < 20.0f);

        if (_info->Healer)
        {
            if (!me->IsMounted() && Heal(me, bg, mine, theirs, enemy))
                return;
        }

        if (!enemy)
        {
            if (me->GetVictim())
                me->AttackStop();
            me->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
            if (!me->IsMounted())
                Prepare(me);
        }
        else if (!me->IsMounted())
        {
            if (Defend(me, enemy, carrying))
                return;

            // le soigneur suit d'abord son groupe
            if (!_info->Healer || toGoal < 25.0f)
            {
                if (Offense(me, enemy, fight))
                    return;
            }
        }

        if (me->IsNonMeleeSpellCast(false, false, true))
            return;

        if (retreating)
            return;

        if (fight && _info->Range > 0.0f && !_info->Healer)
        {
            if (StepBack(me, enemy))
                return;
            if (me->IsWithinDistInMap(enemy, _info->Range) && me->IsWithinLOSInMap(enemy))
                Hold(me);
            else
                MoveTo(me, ToNode(*enemy), 4.0f);
        }
        else if (fight && !_info->Healer)
            Chase(me, enemy);
        else if (!TryMount(me, enemy, carrying, toGoal))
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

    void NewLife()
    {
        _seed = urand(1, 100000);       // autre itinéraire à chaque vie
        for (uint32& next : _buffNext)
            next = 0;
    }

    void StopAll(Player* me)
    {
        _move = MOVE_NONE;
        _route.clear();
        if (me->IsInWorld() && me->GetVictim())
            me->AttackStop();
    }

    // Arrêt sur place
    void Hold(Player* me)
    {
        if (_move != MOVE_NONE || !me->movespline->Finalized())
        {
            me->GetMotionMaster()->Clear();
            me->StopMoving();
        }
        _move = MOVE_NONE;
        _route.clear();
    }

    // --- mort ---------------------------------------------------------------------------------------------
    void HandleDeath(Player* me, BattlegroundWS* bg)
    {
        _goal = "mort, attend l'ange";
        _move = MOVE_NONE;
        _route.clear();

        if (!_deadSince)
        {
            _deadSince = _diedAt = _now;
            _queuedAt = 0;
            NewLife();
        }

        // sécurité : l'ange passe toutes les 30 s, un bot ne reste jamais mort plus longtemps
        if (_now - _diedAt > 75000)
        {
            TC_LOG_INFO("scripts", "Azimov Bots : %s toujours mort après 75 s, ressuscité d'office.", me->GetName().c_str());
            bg->RemovePlayerFromResurrectQueue(me->GetGUID());
            me->RemoveAurasDueToSpell(SPELL_WAITING_FOR_RESURRECT);
            me->ResurrectPlayer(1.0f);
            me->SpawnCorpseBones(false);
            me->SetFullPower(POWER_MANA);
            me->RepopAtGraveyard();
            _deadSince = 0;
            return;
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

        // ne pas se fier à l'aura d'attente : elle survit à la résurrection et bloquerait la mort suivante
        if (_queuedAt && _now - _queuedAt < 35000)
            return;

        Creature* guide = bg->GetBGCreature(me->GetBGTeam() == HORDE ? WS_SPIRIT_MAIN_HORDE : WS_SPIRIT_MAIN_ALLIANCE, false);
        if (!guide)
            return;
        if (me->IsWithinDistInMap(guide, 20.0f))
        {
            bg->RemovePlayerFromResurrectQueue(me->GetGUID());
            bg->AddPlayerToResurrectQueue(guide->GetGUID(), me->GetGUID());
            _queuedAt = _now;
        }
        else if (_now - _deadSince > 10000)
        {
            _deadSince = _now;
            me->RepopAtGraveyard();
        }
    }

    // --- sorts --------------------------------------------------------------------------------------------
    // Vrai = sort lancé, ou bot en train de s'arrêter pour le lancer.
    // instant : procuré par un effet qui rend l'incantation immédiate.
    bool TryCast(Player* me, Unit* target, uint32 spellId, bool instant = false)
    {
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        if (!spellInfo || !target || !me->HasSpell(spellId))
            return false;
        if (!me->GetSpellHistory()->IsReady(spellInfo) || me->GetSpellHistory()->HasGlobalCooldown(spellInfo))
            return false;

        if (spellInfo->PowerType < MAX_POWERS && spellInfo->PowerType != POWER_HOLY_POWER
            && spellInfo->CalcPowerCost(me, spellInfo->GetSchoolMask()) > int32(me->GetPower(PowerType(spellInfo->PowerType))))
            return false;

        if (target != me)
        {
            float const maxRange = spellInfo->GetMaxRange(!me->IsValidAttackTarget(target), me);
            if (maxRange > 5.0f)
            {
                float const distance = me->GetDistance(target);
                if (distance > maxRange || distance < spellInfo->GetMinRange())
                    return false;
            }
            else if (maxRange > 0.0f && !me->IsWithinMeleeRange(target))
                return false;
            if (!me->IsWithinLOSInMap(target))
                return false;
        }

        bool const moving = !me->movespline->Finalized();
        if (!instant && (spellInfo->CalcCastTime() > 0 || spellInfo->IsChanneled()))
        {
            if (!_canStop)
                return false;
            if (moving || _move != MOVE_NONE)
            {
                Hold(me);
                return true;            // incantation au tour suivant, à l'arrêt
            }
        }

        if (target != me && !me->HasInArc(float(M_PI) * 0.9f, target))
        {
            if (moving)
                return false;
            me->SetFacingToObject(target);
            me->SetOrientation(me->GetAngle(target));
        }

        return me->CastSpell(target, spellId, false) == SPELL_CAST_OK;
    }

    void UseTrinket(Player* me, bool carrying)
    {
        if (!_controlledSince)
            _controlledSince = _now;
        if (_now - _controlledSince < 1200 || _now < _trinketReady || (!carrying && me->HealthAbovePct(75)))
            return;
        _trinketReady = _now + 2 * MINUTE * IN_MILLISECONDS;
        me->CastSpell(me, SPELL_PVP_TRINKET, true);
    }

    // Améliorations entretenues hors combat. Interval : délai avant de relancer un sort réussi.
    struct Buff
    {
        uint32 Spell;
        uint32 Interval;
    };

    void Prepare(Player* me)
    {
        static Buff const warrior[MAX_BUFFS] = { { 2457, 600 }, { 6673, 115 }, { 0, 0 }, { 0, 0 } };
        static Buff const priest[MAX_BUFFS]  = { { 588, 600 }, { 21562, 1200 }, { 27683, 1200 }, { 0, 0 } };
        static Buff const mage[MAX_BUFFS]    = { { 7302, 600 }, { 1459, 1200 }, { 11426, 60 }, { 0, 0 } };
        static Buff const paladin[MAX_BUFFS] = { { 31801, 600 }, { 7294, 600 }, { 19740, 1200 }, { 0, 0 } };
        static Buff const hunter[MAX_BUFFS]  = { { 13165, 600 }, { 19506, 600 }, { 0, 0 }, { 0, 0 } };

        Buff const* buffs = warrior;
        switch (me->getClass())
        {
            case CLASS_PRIEST:  buffs = priest;  break;
            case CLASS_MAGE:    buffs = mage;    break;
            case CLASS_PALADIN: buffs = paladin; break;
            case CLASS_HUNTER:  buffs = hunter;  break;
            default: break;
        }

        for (uint8 i = 0; i < MAX_BUFFS; ++i)
        {
            if (!buffs[i].Spell || _now < _buffNext[i])
                continue;
            if (me->HasAura(buffs[i].Spell))
            {
                _buffNext[i] = _now + 3000;
                continue;
            }
            bool const done = TryCast(me, me, buffs[i].Spell, true);
            _buffNext[i] = _now + (done ? buffs[i].Interval * IN_MILLISECONDS : 2000);
            if (done)
                return;
        }
    }

    void ManagePet(Player* me, Unit* enemy)
    {
        if (me->getClass() != CLASS_HUNTER && me->getClass() != CLASS_MAGE)
            return;

        Pet* pet = me->GetPet();
        if (pet && pet->IsAlive())
        {
            if (enemy && pet->GetVictim() != enemy && pet->AI())
                pet->AI()->AttackStart(enemy);
            return;
        }

        if (enemy || me->IsMounted() || _now < _petNext)
            return;
        _petNext = _now + 15000;
        if (me->getClass() == CLASS_MAGE)
            TryCast(me, me, 31687, true);                               // Élémentaire d'eau
        else if (!pet)
            TryCast(me, me, 883, true);                                 // Appel du familier
        else
            TryCast(me, me, 982);                                       // Ressusciter le familier
    }

    bool TryMount(Player* me, Unit* enemy, bool carrying, float toGoal)
    {
        if (me->IsMounted() || enemy || carrying || toGoal < 70.0f || me->IsInCombat() || !me->IsOutdoors() || _now < _mountNext)
            return false;

        uint32 const mount = me->GetTeam() == HORDE ? SPELL_MOUNT_HORDE : SPELL_MOUNT_ALLIANCE;
        if (_move != MOVE_NONE || !me->movespline->Finalized())
        {
            if (!me->HasSpell(mount))
                return false;
            Hold(me);
            return true;
        }
        _mountNext = _now + 8000;
        return TryCast(me, me, mount);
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
        {
            me->RemoveAurasByType(SPELL_AURA_MOUNTED);
            flag->Use(me);
        }
    }

    void UseFlags(Player* me, BattlegroundWS* bg, uint8 mine, uint8 theirs)
    {
        NavNode const pos = ToNode(*me);

        if (bg->GetFlagPickerGUID(theirs) == me->GetGUID())
        {
            // le client d'un joueur signale lui-même l'entrée dans la zone du drapeau
            if (Dist(pos, FlagStand[mine]) < 6.0f)
                bg->HandleAreaTrigger(me, FlagTrigger[mine]);
        }
        else if (_info->Healer)
        {
            // le soigneur laisse le drapeau adverse aux autres
        }
        else if (bg->GetFlagState(TeamId[theirs]) == BG_WS_FLAG_STATE_ON_BASE)
        {
            if (Dist(pos, FlagStand[theirs]) < 5.0f)
                Click(me, bg->BgObjects[theirs == TEAM_ALLIANCE ? BG_WS_OBJECT_A_FLAG : BG_WS_OBJECT_H_FLAG]);
        }
        else if (GameObject* theirFlag = DroppedFlag(me, bg, theirs))
        {
            if (me->IsWithinDistInMap(theirFlag, 5.0f))
                Click(me, theirFlag->GetGUID());
        }

        if (GameObject* myFlag = DroppedFlag(me, bg, mine))
            if (me->IsWithinDistInMap(myFlag, 5.0f))
                Click(me, myFlag->GetGUID());
    }

    static Player* FindInBattleground(Player* me, ObjectGuid guid)
    {
        Player* player = guid ? ObjectAccessor::FindPlayer(guid) : nullptr;
        return player && player->IsInWorld() && player->GetMap() == me->GetMap() ? player : nullptr;
    }

    // Rang parmi les bots alliés de la même classe (0 = premier) : sert à répartir les rôles entre eux
    static uint32 ClassRank(Player* bot, BattlegroundWS* bg, uint8 team)
    {
        uint32 rank = 0;
        for (auto const& itr : bg->GetPlayers())
        {
            if (itr.second.Team != TeamId[team] || !(itr.first < bot->GetGUID()))
                continue;
            Player* ally = FindInBattleground(bot, itr.first);
            if (ally && ally->GetSession()->IsBot() && ally->getClass() == bot->getClass())
                ++rank;
        }
        return rank;
    }

    // Les mages et le premier chasseur gardent la base, les autres chasseurs attaquent
    static bool GuardsBase(Player* bot, BattlegroundWS* bg, uint8 team)
    {
        return ClassInfoFor(bot->getClass()).Defender && (bot->getClass() != CLASS_HUNTER || ClassRank(bot, bg, team) == 0);
    }

    // Allié à accompagner pour le soigneur : le plus proche qui ne garde pas la base
    static Player* FindEscort(Player* me, BattlegroundWS* bg, uint8 mine, Player* except)
    {
        Player* best = nullptr;
        float bestDist = 1000.0f;
        for (auto const& itr : bg->GetPlayers())
        {
            if (itr.second.Team != TeamId[mine] || itr.first == me->GetGUID())
                continue;
            Player* ally = FindInBattleground(me, itr.first);
            if (!ally || !ally->IsAlive() || ally == except)
                continue;
            if (ally->GetSession()->IsBot() && (ClassInfoFor(ally->getClass()).Healer || GuardsBase(ally, bg, mine)))
                continue;
            float const distance = me->GetDistance(ally);
            if (distance < bestDist)
            {
                bestDist = distance;
                best = ally;
            }
        }
        return best;
    }

    Objective ChooseObjective(Player* me, BattlegroundWS* bg, uint8 mine, uint8 theirs, bool carrying)
    {
        NavNode const pos = ToNode(*me);
        uint8 const myFlag = bg->GetFlagState(TeamId[mine]);
        uint8 const theirFlag = bg->GetFlagState(TeamId[theirs]);
        float const spacing = 5.0f + float(_seed % 8);         // ne pas s'empiler au même endroit

        Player* enemyCarrier = myFlag == BG_WS_FLAG_STATE_ON_PLAYER ? FindInBattleground(me, bg->GetFlagPickerGUID(mine)) : nullptr;
        Player* allyCarrier = theirFlag == BG_WS_FLAG_STATE_ON_PLAYER ? FindInBattleground(me, bg->GetFlagPickerGUID(theirs)) : nullptr;

        if (carrying)
        {
            // les deux drapeaux sont pris : attendre à la base, puis aller chercher le porteur ennemi si personne ne peut le faire
            if (enemyCarrier && Dist(pos, FlagStand[mine]) < 20.0f && !_waitSince)
                _waitSince = _now;
            if (!enemyCarrier)
                _waitSince = 0;
            uint32 const patience = bg->GetPlayersCountByTeam(TeamId[mine]) > 1 ? 120000 : 30000;
            if (enemyCarrier && _waitSince && _now - _waitSince > patience)
                return { "porte le drapeau, chasse le porteur ennemi", ToNode(*enemyCarrier), 2.0f, false };
            if (GameObject* flag = DroppedFlag(me, bg, mine))
                if (Dist(pos, ToNode(*flag)) < 40.0f)
                    return { "porte le drapeau, rend le sien", ToNode(*flag), 1.0f, true };
            return { "ramène le drapeau", FlagStand[mine], 1.0f, false };
        }
        _waitSince = 0;

        GameObject* const myDropped = DroppedFlag(me, bg, mine);
        GameObject* const theirDropped = DroppedFlag(me, bg, theirs);

        if (_info->Healer)
        {
            if (myDropped && Dist(pos, ToNode(*myDropped)) < 25.0f)
                return { "rend son drapeau", ToNode(*myDropped), 1.0f, true };
            if (allyCarrier && ClassRank(me, bg, mine) == 0)
                return { "soigne le porteur allié", ToNode(*allyCarrier), 12.0f, false };
            if (Player* ally = FindEscort(me, bg, mine, allyCarrier))
                return { "accompagne un allié", ToNode(*ally), 14.0f, false };
            if (allyCarrier)
                return { "soigne le porteur allié", ToNode(*allyCarrier), 12.0f, false };
            return { "soigne à sa base", FlagStand[mine], spacing, false };
        }

        if (GuardsBase(me, bg, mine))
        {
            if (myDropped)
                return { "rend son drapeau", ToNode(*myDropped), 1.0f, true };
            if (enemyCarrier)
                return { "chasse le porteur ennemi", ToNode(*enemyCarrier), 2.0f, false };
            if (theirDropped && Dist(pos, ToNode(*theirDropped)) < 60.0f)
                return { "ramasse le drapeau au sol", ToNode(*theirDropped), 1.0f, true };
            return { "défend sa base", FlagStand[mine], spacing, false };
        }

        if (myDropped && (!theirDropped || Dist(pos, ToNode(*myDropped)) < Dist(pos, ToNode(*theirDropped))))
            return { "rend son drapeau", ToNode(*myDropped), 1.0f, true };
        if (theirDropped)
            return { "ramasse le drapeau au sol", ToNode(*theirDropped), 1.0f, true };

        if (theirFlag == BG_WS_FLAG_STATE_ON_PLAYER)
        {
            if (enemyCarrier && (!allyCarrier || me->getClass() == CLASS_WARRIOR || Dist(pos, ToNode(*enemyCarrier)) < 60.0f))
                return { "chasse le porteur ennemi", ToNode(*enemyCarrier), 2.0f, false };
            if (allyCarrier)
                return { "escorte le porteur allié", ToNode(*allyCarrier), spacing, false };
            return { "défend sa base", FlagStand[mine], spacing, false };
        }

        return { "va prendre le drapeau", FlagStand[theirs], 1.0f, theirFlag == BG_WS_FLAG_STATE_ON_BASE };
    }

    static float ManaPct(Player* me)
    {
        int32 const maximum = me->GetMaxPower(POWER_MANA);
        return maximum > 0 ? 100.0f * float(me->GetPower(POWER_MANA)) / float(maximum) : 0.0f;
    }

    // --- soins --------------------------------------------------------------------------------------------
    bool Heal(Player* me, BattlegroundWS* bg, uint8 mine, uint8 theirs, Player* enemy)
    {
        ObjectGuid const carrier = bg->GetFlagPickerGUID(theirs);
        Player* hurt = nullptr;
        float lowest = 90.0f;
        for (auto const& itr : bg->GetPlayers())
        {
            if (itr.second.Team != TeamId[mine])
                continue;
            Player* ally = FindInBattleground(me, itr.first);
            if (!ally || !ally->IsAlive() || !me->IsWithinDistInMap(ally, 38.0f) || (ally != me && !me->IsWithinLOSInMap(ally)))
                continue;
            float const health = ally->GetHealthPct() - (itr.first == carrier ? 15.0f : 0.0f);
            if (health < lowest)
            {
                lowest = health;
                hurt = ally;
            }
        }

        if (enemy && me->IsWithinDistInMap(enemy, 8.0f) && me->HealthBelowPct(60) && TryCast(me, me, 8122))     // Cri psychique
            return true;
        if (enemy && ManaPct(me) < 45.0f && TryCast(me, enemy, 34433))                          // Ombrefiel
            return true;
        if (!hurt)
            return false;

        if (lowest < 35.0f && TryCast(me, hurt, 47788))                                                         // Esprit gardien
            return true;
        if (lowest < 65.0f && !hurt->HasAura(6788) && TryCast(me, hurt, 17))                                    // Mot de pouvoir : Bouclier
            return true;
        if (!hurt->HasAura(139, me->GetGUID()) && TryCast(me, hurt, 139))                                       // Rénovation
            return true;
        if (lowest < 85.0f && TryCast(me, hurt, 33076))                                                         // Prière de guérison
            return true;
        if (lowest < 80.0f && TryCast(me, hurt, 34861))                                                         // Cercle de soins
            return true;
        if (lowest < 60.0f && TryCast(me, hurt, 2061))                                                          // Soins rapides
            return true;
        if (lowest < 75.0f && TryCast(me, hurt, 2060))                                                          // Soins supérieurs
            return true;
        return lowest < 85.0f && TryCast(me, hurt, 2050);                                                       // Soins
    }

    // --- combat -------------------------------------------------------------------------------------------
    static bool CanFight(Player* me, Player* enemy, float range)
    {
        return enemy && enemy->IsInWorld() && enemy->IsAlive() && enemy->GetMap() == me->GetMap()
            && me->IsWithinDistInMap(enemy, range) && me->IsValidAttackTarget(enemy) && me->CanSeeOrDetect(enemy)
            && me->IsWithinLOSInMap(enemy);
    }

    Player* ChooseEnemy(Player* me, BattlegroundWS* bg, uint8 mine, uint8 theirs)
    {
        if (_now > _ignoreUntil)
            _ignored.Clear();

        float const engage = _info->Range > 0.0f ? _info->Range + 5.0f : 25.0f;
        Player* best = nullptr;
        float bestScore = 1000.0f;
        for (auto const& itr : bg->GetPlayers())
        {
            if (itr.second.Team != TeamId[theirs] || itr.first == _ignored)
                continue;
            Player* enemy = ObjectAccessor::FindPlayer(itr.first);
            bool const carrier = bg->GetFlagPickerGUID(mine) == itr.first;
            bool const current = enemy && me->GetVictim() == enemy;
            if (!CanFight(me, enemy, carrier || current ? std::max(engage, 40.0f) : engage))
                continue;
            float const score = me->GetDistance(enemy) - (carrier ? 30.0f : 0.0f) - (current ? 8.0f : 0.0f)
                + enemy->GetHealthPct() * 0.1f;
            if (score < bestScore)
            {
                bestScore = score;
                best = enemy;
            }
        }
        return best;
    }

    // Survie. Les immunités font lâcher le drapeau : jamais en le portant.
    bool Defend(Player* me, Player* enemy, bool carrying)
    {
        bool const inMelee = me->IsWithinDistInMap(enemy, 8.0f);
        switch (me->getClass())
        {
            case CLASS_WARRIOR:
                return me->HealthBelowPct(40) && TryCast(me, me, 55694);            // Régénération enragée
            case CLASS_PALADIN:
                if (!carrying && me->HealthBelowPct(20) && TryCast(me, me, 642))    // Bouclier divin
                    return true;
                if (me->HealthBelowPct(45) && me->GetPower(POWER_HOLY_POWER) >= 2 && TryCast(me, me, 85673))    // Mot de gloire
                    return true;
                return (me->HasAuraType(SPELL_AURA_MOD_ROOT) || (carrying && me->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED)))
                    && TryCast(me, me, 1044);                                       // Main de liberté
            case CLASS_MAGE:
                if (!carrying && me->HealthBelowPct(20) && TryCast(me, me, 45438))  // Bloc de glace
                    return true;
                if (!me->HasAura(11426) && TryCast(me, me, 11426))                  // Barrière de glace
                    return true;
                return inMelee && !enemy->HasAuraType(SPELL_AURA_MOD_ROOT) && TryCast(me, me, 122);             // Nova de givre
            case CLASS_HUNTER:
                return me->HealthBelowPct(30) && TryCast(me, me, 19263);            // Dissuasion
            case CLASS_PRIEST:
                return me->HealthBelowPct(70) && !me->HasAura(6788) && TryCast(me, me, 17);
            default:
                return false;
        }
    }

    // Vrai = le bot incante ou s'arrête pour incanter : ne pas bouger ce tour-ci
    bool Offense(Player* me, Player* enemy, bool fight)
    {
        bool const melee = _info->Range <= 0.0f;

        // en fuite avec le drapeau, un combattant de mêlée ne frappe que ce qui est au contact
        if (melee && !fight && !me->IsWithinMeleeRange(enemy))
        {
            if (me->GetVictim())
                me->AttackStop();
            return false;
        }

        if (me->GetVictim() != enemy)
        {
            me->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);           // le tir automatique visait l'ancienne cible
            me->SetSelection(enemy->GetGUID());
            me->Attack(enemy, melee);
        }

        if (melee && me->IsWithinMeleeRange(enemy) && fight && me->movespline->Finalized() && !me->HasInArc(float(M_PI) * 0.6f, enemy))
            me->SetFacingToObject(enemy);

        switch (me->getClass())
        {
            case CLASS_WARRIOR: Warrior(me, enemy, fight); return false;
            case CLASS_PALADIN: Paladin(me, enemy);        return false;
            case CLASS_MAGE:    return Mage(me, enemy);
            case CLASS_HUNTER:  return Hunter(me, enemy);
            case CLASS_PRIEST:  return Priest(me, enemy);
            default:            return false;
        }
    }

    void Warrior(Player* me, Player* enemy, bool fight)
    {
        if (!me->IsWithinMeleeRange(enemy))
        {
            if (fight)
                TryCast(me, enemy, 100);                                            // Charge
            return;
        }

        if (enemy->IsNonMeleeSpellCast(false))
            TryCast(me, enemy, 6552);                                               // Volée de coups
        if (me->GetPower(POWER_RAGE) >= 700)
            TryCast(me, enemy, 78);                                                 // Frappe héroïque

        if (me->HealthBelowPct(80) && TryCast(me, enemy, 34428))                    // Ivresse de la victoire
            return;
        if (!enemy->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED) && TryCast(me, enemy, 1715))     // Brise-genou
            return;
        if (enemy->HealthBelowPct(20) && TryCast(me, enemy, 5308))                  // Exécution
            return;
        if (!enemy->HasAura(94009, me->GetGUID()) && TryCast(me, enemy, 772))       // Pourfendre
            return;
        if (TryCast(me, enemy, 86346))                                              // Frappe du colosse
            return;
        if (TryCast(me, enemy, 12294))                                              // Frappe mortelle
            return;
        TryCast(me, enemy, 7384);                                                   // Fulgurance
    }

    void Paladin(Player* me, Player* enemy)
    {
        if (enemy->IsNonMeleeSpellCast(false))
            TryCast(me, enemy, 96231);                                              // Réprimandes

        if (me->IsWithinMeleeRange(enemy) && enemy->HealthAbovePct(50))
            TryCast(me, me, 31884);                                                 // Courroux vengeur
        if (enemy->HealthBelowPct(70) && TryCast(me, enemy, 853))                   // Marteau de la justice
            return;
        if (me->GetPower(POWER_HOLY_POWER) >= 3 && TryCast(me, enemy, 85256))       // Verdict du templier
            return;
        if (TryCast(me, enemy, 35395))                                              // Frappe du croisé
            return;
        if (enemy->HealthBelowPct(20) && TryCast(me, enemy, 24275))                 // Marteau de courroux
            return;
        if (me->HasAura(59578) && TryCast(me, enemy, 879, true))                    // Exorcisme (Art de la guerre)
            return;
        TryCast(me, enemy, 20271);                                                  // Jugement
    }

    bool Mage(Player* me, Player* enemy)
    {
        if (enemy->IsNonMeleeSpellCast(false))
            TryCast(me, enemy, 2139);                                               // Contresort
        TryCast(me, me, 12472);                                                     // Veines glaciales

        if (me->HasAura(44544))                                                     // Doigts de givre
        {
            if (TryCast(me, enemy, 44572) || TryCast(me, enemy, 30455))             // Congélation, Javelot de glace
                return false;
        }
        if (me->HasAura(57761) && TryCast(me, enemy, 44614, true))                  // Éclair de givrefeu (Gel mental)
            return false;
        if (me->IsWithinDistInMap(enemy, 8.0f) && TryCast(me, enemy, 120))          // Cône de froid
            return false;
        if (_canStop && TryCast(me, enemy, 116))                                    // Éclair de givre
            return true;
        if (!_canStop)
            TryCast(me, enemy, 30455);
        return false;
    }

    bool Hunter(Player* me, Player* enemy)
    {
        if (me->IsWithinMeleeRange(enemy))
        {
            if (!enemy->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED))
                TryCast(me, enemy, 2974);                                           // Coupure d'ailes
            TryCast(me, enemy, 2973);                                               // Attaque du raptor
            return false;
        }

        if (!me->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL))
            TryCast(me, enemy, 75, true);                                           // Tir automatique
        if (enemy->IsNonMeleeSpellCast(false))
            TryCast(me, enemy, 34490);                                              // Flèche-bâillon

        if (!enemy->HasAura(1130) && TryCast(me, enemy, 1130))                      // Marque du chasseur
            return false;
        if (enemy->HealthBelowPct(20) && TryCast(me, enemy, 53351))                 // Tir mortel
            return false;
        if (!enemy->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED) && TryCast(me, enemy, 5116))     // Trait de choc
            return false;
        if (!enemy->HasAura(1978, me->GetGUID()) && TryCast(me, enemy, 1978))       // Morsure de serpent
            return false;
        if (TryCast(me, enemy, 53209))                                              // Tir de la chimère
            return false;
        TryCast(me, me, 3045);                                                      // Tir rapide
        if (me->GetPower(POWER_FOCUS) >= 65 && TryCast(me, enemy, 3044))            // Tir des arcanes
            return false;
        return _canStop && TryCast(me, enemy, 56641);                               // Tir assuré
    }

    bool Priest(Player* me, Player* enemy)
    {
        if (ManaPct(me) < 60.0f)
            return false;
        if (!enemy->HasAura(589, me->GetGUID()) && TryCast(me, enemy, 589))         // Mot de l'ombre : Douleur
            return false;
        return _canStop && (TryCast(me, enemy, 14914) || TryCast(me, enemy, 585));  // Flammes sacrées, Châtiment
    }

    // Mage et chasseur : prendre un peu de distance
    bool StepBack(Player* me, Player* enemy)
    {
        if (_now < _retreatNext || !me->IsWithinDistInMap(enemy, 7.0f) || me->HasUnitState(UNIT_STATE_ROOT))
            return false;
        if (!enemy->HasAuraType(SPELL_AURA_MOD_ROOT) && !enemy->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED) && !enemy->HasAuraType(SPELL_AURA_MOD_STUN))
            return false;

        Position const away = me->GetFirstCollisionPosition(13.0f, Position::NormalizeOrientation(enemy->GetAngle(me) - me->GetOrientation()));
        if (std::fabs(away.GetPositionZ() - me->GetPositionZ()) > 4.0f || me->GetExactDist(&away) < 5.0f)
        {
            _retreatNext = _now + 3000;
            return false;
        }
        _retreatUntil = _now + 1900;
        _retreatNext = _now + 7000;
        _move = MOVE_NONE;
        _route.clear();
        me->GetMotionMaster()->MovePoint(0, away.GetPositionX(), away.GetPositionY(), away.GetPositionZ(), true);
        return true;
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
            // une cible mobile change souvent la route : le contrôle de blocage continue quand même
            if (_move != MOVE_ROUTE)
            {
                _stuckPos = pos;
                _stuckCheck = _now;
                _stuckCount = 0;
            }
            _move = MOVE_ROUTE;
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

    static constexpr uint8 MAX_BUFFS = 4;

    BotClass const* _info = &Classes[0];
    MoveMode _move = MOVE_NONE;
    std::vector<NavNode> _route;
    size_t _routeIndex = 0;
    NavNode _routeDest = { 0.0f, 0.0f, 0.0f };
    NavNode _stuckPos = { 0.0f, 0.0f, 0.0f };
    uint32 _stuckCheck = 0;
    uint32 _diedAt = 0;
    uint32 _queuedAt = 0;       // inscrit auprès de l'ange
    uint32 _stuckCount = 0;
    uint32 _seed = 1;
    uint32 _now = 0;
    uint32 _deadSince = 0;
    uint32 _waitSince = 0;
    uint32 _chaseSince = 0;
    uint32 _ignoreUntil = 0;
    uint32 _controlledSince = 0;
    uint32 _trinketReady = 0;
    uint32 _retreatUntil = 0;
    uint32 _retreatNext = 0;
    uint32 _mountNext = 0;
    uint32 _petNext = 0;
    uint32 _startDelay = 0;
    uint32 _buffNext[MAX_BUFFS] = { };
    bool _canStop = true;
    ObjectGuid _chased;
    ObjectGuid _ignored;
    char const* _goal = "attend";
};

// ---------------------------------------------------------------------------------------------------------
// Un compte = un bot connecté au plus. Chaque compte a un personnage par faction, de la même classe.
// ---------------------------------------------------------------------------------------------------------
struct BotCreateInfo : public CharacterCreateInfo
{
    BotCreateInfo(std::string const& name, uint8 race, uint8 classId)
    {
        Name = name;
        Race = race;
        Class = classId;
        Gender = GENDER_MALE;
    }
};

struct BotCharacter
{
    ObjectGuid Guid;
    std::string Name;
    uint32 Level = 0;
};

enum BotState { BOT_OFFLINE, BOT_CONNECTING, BOT_ENTERING, BOT_PLAYING, BOT_LEAVING };

static bool IsWarsong(Battleground const* bg)
{
    return bg && !bg->isArena() && !bg->isRated() && bg->GetMapId() == WARSONG_MAP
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

class Bot
{
public:
    explicit Bot(uint32 index) : _accountName("AZBOT" + std::to_string(index + 1)), _info(Classes[index % ClassCount]), _nameOffset(index / ClassCount) { }

    BotClass const& Info() const { return _info; }
    BotState State() const { return _state; }
    uint8 Team() const { return _team; }
    uint32 Instance() const { return _instance; }
    BotCharacter const& Character(uint8 team) const { return _characters[team]; }
    char const* Goal() const { return _brain.Goal(); }

    // place réservée dans ce champ de bataille
    bool IsAssignedTo(uint32 instance, uint8 team) const
    {
        return (_state == BOT_CONNECTING || _state == BOT_ENTERING || _state == BOT_PLAYING) && !_mustQuit && _instance == instance && _team == team;
    }

    // compté dans les invités du champ de bataille
    bool IsInside(uint32 instance, uint8 team) const
    {
        return _counted && _instance == instance && _team == team;
    }

    bool IsAvailable(uint8 team) const
    {
        return _state == BOT_OFFLINE && _account && _stateTime >= _retryDelay && _characters[team].Guid && !sWorld->FindSession(_account);
    }

    void Quit() { _mustQuit = true; }

    void LoadCharacters()
    {
        _characters[TEAM_ALLIANCE] = BotCharacter();
        _characters[TEAM_HORDE] = BotCharacter();
        _account = AccountMgr::GetId(_accountName);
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

    // nombre de personnages créés, -1 en cas d'échec
    int32 Create()
    {
        if (_state != BOT_OFFLINE || (_account && sWorld->FindSession(_account)))
            return -1;

        if (!_account)
        {
            std::string password;
            for (uint8 i = 0; i < 16; ++i)
                password += "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"[urand(0, 31)];
            if (AccountMgr::instance()->CreateAccount(_accountName, password) != AccountOpResult::AOR_OK)
                return -1;
            LoadCharacters();
            if (!_account)
                return -1;
        }

        int32 created = 0;
        for (uint8 team = TEAM_ALLIANCE; team <= TEAM_HORDE; ++team)
        {
            if (_characters[team].Guid)
                continue;

            char const* name = nullptr;
            for (uint32 i = 0; i < 4 && !name; ++i)
            {
                char const* candidate = _info.Names[team][(i + _nameOffset) % 4];
                if (!sCharacterCache->GetCharacterCacheByName(candidate))
                    name = candidate;
            }
            if (!name || !CreateCharacter(name, team))
                return -1;
            ++created;
        }
        return created;
    }

    void Assign(uint32 instance, uint8 team)
    {
        _retryDelay = 5 * IN_MILLISECONDS;
        _team = team;
        _mustQuit = false;
        _prepared = false;
        _counted = false;
        _instance = instance;
        sWorld->AddSession(NewSession());
        SetState(BOT_CONNECTING);
    }

    Player* GetPlayer() const
    {
        WorldSession* session = GetSession();
        return session ? session->GetPlayer() : nullptr;
    }

    void Update(uint32 diff)
    {
        _stateTime += diff;
        switch (_state)
        {
            case BOT_CONNECTING: UpdateConnecting(); break;
            case BOT_ENTERING:   UpdateEntering();   break;
            case BOT_PLAYING:    UpdatePlaying();    break;
            case BOT_LEAVING:    UpdateLeaving();    break;
            default: break;
        }
    }

private:
    void SetState(BotState state)
    {
        _state = state;
        _stateTime = 0;
        if (state == BOT_OFFLINE)
        {
            _instance = 0;
            _counted = false;
        }
    }

    WorldSession* GetSession() const
    {
        WorldSession* session = _account ? sWorld->FindSession(_account) : nullptr;
        return session && session->IsBot() ? session : nullptr;
    }

    WorldSession* NewSession() const
    {
        WorldSession* session = new WorldSession(_account, std::string(_accountName), nullptr, SEC_PLAYER, uint8(sWorld->getIntConfig(CONFIG_EXPANSION)), 0,
            sWorld->GetDefaultDbcLocale(), 0, false);
        session->SetBot();
        return session;
    }

    bool CreateCharacter(std::string const& name, uint8 team)
    {
        std::unique_ptr<WorldSession> session(NewSession());
        BotCreateInfo info(name, _info.Races[team], _info.Class);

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
        _characters[team].Guid = player->GetGUID();
        _characters[team].Name = player->GetName();
        _characters[team].Level = player->getLevel();
        return true;
    }

    void Fail(char const* reason)
    {
        TC_LOG_ERROR("scripts", "Azimov Bots : %s, %s. Nouvel essai dans 1 minute.", _accountName.c_str(), reason);
        _retryDelay = MINUTE * IN_MILLISECONDS;
        if (WorldSession* session = GetSession())
            session->KickPlayer();
        LoadCharacters();                                   // personnage supprimé ou jamais enregistré ?
        SetState(BOT_OFFLINE);
    }

    void UpdateConnecting()
    {
        WorldSession* session = GetSession();
        if (!session)
        {
            if (_stateTime > 5 * IN_MILLISECONDS)
                Fail("session refusée ou fermée");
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
            SetState(BOT_LEAVING);
            return;
        }

        Battleground* bg = sBattlegroundMgr->GetBattleground(_instance, BATTLEGROUND_TYPE_NONE);
        if (_mustQuit || !IsWarsong(bg) || !RealPlayers(bg)
            || (bg->GetStatus() != STATUS_WAIT_JOIN && bg->GetStatus() != STATUS_IN_PROGRESS)
            || bg->GetInvitedCount(TeamId[_team]) >= bg->GetMaxPlayersPerTeam())
        {
            SetState(BOT_LEAVING);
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
        bot->SetFullPower(POWER_MANA);

        // Même chemin qu'un joueur qui accepte l'invitation, sans passer par la file
        bot->SetBattlegroundEntryPoint();
        bot->AddBattlegroundQueueId(queue);
        bot->AddBattlegroundQueueJoinTime(type, GameTime::GetGameTimeMS());
        bot->SetInviteForBattlegroundQueueType(queue, bg->GetInstanceID());
        bg->IncreaseInvitedCount(team);
        _counted = true;
        bot->SetBattlegroundId(bg->GetInstanceID(), type);
        bot->SetBGTeam(team);
        sBattlegroundMgr->SendToBattleground(bot, bg->GetInstanceID(), type);

        _brain.Reset(bot);
        SetState(BOT_ENTERING);
    }

    void UpdateEntering()
    {
        Player* bot = GetPlayer();
        if (!bot)
        {
            SetState(BOT_OFFLINE);
            return;
        }

        Battleground* bg = bot->GetBattleground();
        if (bg && bot->IsInWorld() && !bot->IsBeingTeleported() && bg->IsPlayerInBattleground(bot->GetGUID()))
        {
            SetState(BOT_PLAYING);
            return;
        }

        if (!bg || _stateTime > 30 * IN_MILLISECONDS)
            SetState(BOT_LEAVING);
    }

    void UpdatePlaying()
    {
        Player* bot = GetPlayer();
        if (!bot)
        {
            SetState(BOT_OFFLINE);
            return;
        }

        Battleground* bg = bot->GetBattleground();
        if (_mustQuit || !bg || bg->GetInstanceID() != _instance || !IsWarsong(bg) || bg->GetStatus() == STATUS_WAIT_LEAVE || !RealPlayers(bg))
        {
            SetState(BOT_LEAVING);
            return;
        }

        _brain.Think(bot, static_cast<BattlegroundWS*>(bg));
    }

    void UpdateLeaving()
    {
        WorldSession* session = GetSession();
        Player* bot = session ? session->GetPlayer() : nullptr;
        if (!bot)
        {
            if (session)
                session->KickPlayer();
            SetState(BOT_OFFLINE);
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
            if (_counted && !bg->IsPlayerInBattleground(bot->GetGUID()) && bg->GetInstanceID() == _instance)
                bg->DecreaseInvitedCount(TeamId[_team]);
            _counted = false;
            bg->RemovePlayerAtLeave(bot->GetGUID(), true, true);
            return;
        }

        session->KickPlayer();
        SetState(BOT_OFFLINE);
    }

    std::string const _accountName;
    BotClass const& _info;
    uint32 const _nameOffset;
    uint32 _account = 0;
    uint32 _instance = 0;
    uint32 _stateTime = 0;
    uint32 _retryDelay = 0;
    uint8 _team = TEAM_ALLIANCE;
    bool _mustQuit = false;
    bool _prepared = false;
    bool _counted = false;                                  // compté dans les invités du champ de bataille
    BotState _state = BOT_OFFLINE;
    BotCharacter _characters[2];
    WarsongBrain _brain;
};

// ---------------------------------------------------------------------------------------------------------
// Gestionnaire : lance les Goulets incomplets et répartit les bots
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
        _delay = uint32(std::max(0, sConfigMgr->GetIntDefault("Azimov.Bots.Delai", 5))) * IN_MILLISECONDS;
        _queueWait = uint32(std::max(0, sConfigMgr->GetIntDefault("Azimov.Bots.Attente", 120))) * IN_MILLISECONDS;
        _teamSize = uint32(std::clamp(sConfigMgr->GetIntDefault("Azimov.Bots.Equipe", 10), 1, 10));
    }

    bool ToggleAuto() { return _auto = !_auto; }

    void LoadCharacters()
    {
        for (auto const& bot : _bots)
            bot->LoadCharacters();
    }

    void Create(ChatHandler* handler)
    {
        int32 total = 0;
        uint32 failed = 0;
        for (auto const& bot : _bots)
        {
            int32 const created = bot->Create();
            if (created < 0)
                ++failed;
            else
                total += created;
        }
        handler->PSendSysMessage("%d personnages créés, %u comptes en échec ou connectés.", total, failed);
        handler->SendSysMessage("Niveau 85, talents et équipement seront donnés à la première connexion de chaque bot.");
    }

    void Remove(ChatHandler* handler)
    {
        for (auto const& bot : _bots)
            bot->Quit();
        _auto = false;
        handler->SendSysMessage("Les bots se retirent. Arrivée automatique coupée (.azbot auto pour la remettre).");
    }

    void Status(ChatHandler* handler)
    {
        static char const* const states[] = { "déconnecté", "connexion", "entre dans le Goulet", "joue", "repart" };
        handler->PSendSysMessage("Arrivée automatique : %s. Équipes de %u, Goulet lancé après %u s d'attente.", _auto ? "oui" : "non", _teamSize, _queueWait / IN_MILLISECONDS);

        uint32 ready = 0, offline = 0;
        for (auto const& bot : _bots)
        {
            if (bot->Character(TEAM_ALLIANCE).Guid && bot->Character(TEAM_HORDE).Guid)
                ++ready;
            if (bot->State() == BOT_OFFLINE)
            {
                ++offline;
                continue;
            }

            BotCharacter const& character = bot->Character(bot->Team());
            Player* player = bot->GetPlayer();
            if (bot->State() == BOT_PLAYING && player && player->IsInWorld())
                handler->PSendSysMessage("%s (%s, %s) : %s, vie %u %%, objets %.0f, position %.0f %.0f %.0f", character.Name.c_str(), bot->Info().Label,
                    bot->Team() == TEAM_HORDE ? "Horde" : "Alliance", bot->Goal(), uint32(player->GetHealthPct()), player->GetAverageItemLevel(),
                    player->GetPositionX(), player->GetPositionY(), player->GetPositionZ());
            else
                handler->PSendSysMessage("%s (%s) : %s", character.Name.c_str(), bot->Info().Label, states[bot->State()]);
        }
        handler->PSendSysMessage("%u comptes prêts sur %u, %u déconnectés.", ready, uint32(_bots.size()), offline);
        if (ready < _bots.size())
            handler->SendSysMessage("Personnages manquants : .azbot creer");
    }

    void Update(uint32 diff)
    {
        _timer += diff;
        if (_timer < THINK_INTERVAL)
            return;
        uint32 const elapsed = _timer;
        _timer = 0;

        for (auto const& bot : _bots)
            bot->Update(elapsed);

        _managerTimer += elapsed;
        if (_managerTimer < 1000)
            return;
        uint32 const managerElapsed = _managerTimer;
        _managerTimer = 0;

        if (!_auto)
            return;
        StartWaitingBattleground();
        Balance(managerElapsed);
    }

private:
    Manager()
    {
        for (uint32 i = 0; i < BOT_COUNT; ++i)
            _bots.push_back(std::make_unique<Bot>(i));
    }

    bool HasReadyBot() const
    {
        for (auto const& bot : _bots)
            if (bot->IsAvailable(TEAM_ALLIANCE) || bot->IsAvailable(TEAM_HORDE))
                return true;
        return false;
    }

    // Un joueur seul dans la file du Goulet finit par jouer : le champ de bataille est lancé, les bots le complètent
    void StartWaitingBattleground()
    {
        if (!_queueWait || !HasReadyBot())
            return;
        PvPDifficultyEntry const* bracket = sDBCManager.GetBattlegroundBracketByLevel(WARSONG_MAP, BOT_LEVEL);
        if (!bracket)
            return;
        BattlegroundQueueTypeId const queue = BattlegroundMgr::BGQueueTypeId(BATTLEGROUND_WS, 0);
        if (sBattlegroundMgr->GetBattlegroundQueue(queue).StartIncomplete(BATTLEGROUND_WS, bracket, _queueWait))
            TC_LOG_INFO("scripts", "Azimov Bots : Goulet lancé, les bots vont compléter les équipes.");
    }

    void Balance(uint32 elapsed)
    {
        std::map<uint32, Battleground*> battlegrounds;
        for (auto const& itr : sWorld->GetAllSessions())
        {
            WorldSession* session = itr.second;
            if (!session || session->IsBot())
                continue;
            Player* player = session->GetPlayer();
            if (!player || !player->IsInWorld())
                continue;
            Battleground* bg = player->GetBattleground();
            if (IsWarsong(bg) && bg->IsPlayerInBattleground(player->GetGUID())
                && (bg->GetStatus() == STATUS_WAIT_JOIN || bg->GetStatus() == STATUS_IN_PROGRESS))
                battlegrounds[bg->GetInstanceID()] = bg;
        }

        for (auto itr = _waiting.begin(); itr != _waiting.end();)
            itr = battlegrounds.count(itr->first) ? std::next(itr) : _waiting.erase(itr);

        for (auto const& itr : battlegrounds)
        {
            uint32& waited = _waiting[itr.first];
            waited += elapsed;
            if (waited < _delay)
                continue;

            Battleground* bg = itr.second;
            uint32 real[2];
            for (uint8 team = TEAM_ALLIANCE; team <= TEAM_HORDE; ++team)
            {
                uint32 inside = 0;
                for (auto const& bot : _bots)
                    if (bot->IsInside(itr.first, team))
                        ++inside;
                uint32 const invited = bg->GetInvitedCount(TeamId[team]);
                real[team] = invited > inside ? invited - inside : 0;
            }

            // équipes égales et complètes ; un vrai joueur attend dans la file : un bot de son camp lui laisse la place
            uint32 const limit = bg->GetMaxPlayersPerTeam();
            uint32 target[2];
            for (uint8 team = TEAM_ALLIANCE; team <= TEAM_HORDE; ++team)
            {
                uint32 const room = limit > real[team] ? limit - real[team] : 0;
                target[team] = std::min(limit - std::min(limit, WaitingPlayers(bg, team, room)),
                    std::max(_teamSize, std::max(real[TEAM_ALLIANCE], real[TEAM_HORDE])));
            }

            // une seule connexion par seconde, tous champs de bataille confondus
            uint8 const first = real[TEAM_HORDE] < real[TEAM_ALLIANCE] ? TEAM_HORDE : TEAM_ALLIANCE;
            uint8 const order[2] = { first, uint8(first == TEAM_HORDE ? TEAM_ALLIANCE : TEAM_HORDE) };
            uint32 have[2] = { CountAssigned(itr.first, TEAM_ALLIANCE), CountAssigned(itr.first, TEAM_HORDE) };
            for (uint8 team : order)
                if (real[team] + have[team] > target[team] && have[team])
                    Release(bg, team);

            // remplir d'abord le camp le moins nombreux
            uint8 const weak = real[order[0]] + have[order[0]] <= real[order[1]] + have[order[1]] ? order[0] : order[1];
            if (real[weak] + have[weak] < target[weak] && AssignOne(itr.first, weak))
                return;
            uint8 const other = weak == TEAM_HORDE ? TEAM_ALLIANCE : TEAM_HORDE;
            if (real[other] + have[other] < target[other] && AssignOne(itr.first, other))
                return;
        }
    }

    // vrais joueurs de ce camp encore dans la file et qui tiendraient dans ce champ de bataille
    static uint32 WaitingPlayers(Battleground* bg, uint8 team, uint32 room)
    {
        BattlegroundQueueTypeId const type = BattlegroundMgr::BGQueueTypeId(bg->GetTypeID(), bg->GetArenaType());
        BattlegroundQueue const& queue = sBattlegroundMgr->GetBattlegroundQueue(type);
        uint32 count = 0;
        for (auto const& groups : queue.m_QueuedGroups[bg->GetBracketId()])
            for (GroupQueueInfo const* group : groups)
                if (!group->IsInvitedToBGInstanceGUID && group->Team == TeamId[team] && count + group->Players.size() <= room)
                    count += uint32(group->Players.size());
        return count;
    }

    uint32 CountAssigned(uint32 instance, uint8 team) const
    {
        uint32 count = 0;
        for (auto const& bot : _bots)
            if (bot->IsAssignedTo(instance, team))
                ++count;
        return count;
    }

    uint32 CountClass(uint32 instance, uint8 team, uint8 classId) const
    {
        uint32 count = 0;
        for (auto const& bot : _bots)
            if (bot->IsAssignedTo(instance, team) && bot->Info().Class == classId)
                ++count;
        return count;
    }

    // la classe la moins représentée, dans l'ordre de la liste
    bool AssignOne(uint32 instance, uint8 team)
    {
        Bot* best = nullptr;
        uint32 bestScore = std::numeric_limits<uint32>::max();
        for (auto const& bot : _bots)
        {
            if (!bot->IsAvailable(team))
                continue;
            uint32 const score = CountClass(instance, team, bot->Info().Class) * 100 + uint32(&bot->Info() - Classes);
            if (score < bestScore)
            {
                bestScore = score;
                best = bot.get();
            }
        }
        if (!best)
            return false;
        best->Assign(instance, team);
        return true;
    }

    // un vrai joueur a pris la place : le dernier de la liste s'en va, sauf s'il porte le drapeau
    void Release(Battleground* bg, uint8 team)
    {
        BattlegroundWS* warsong = static_cast<BattlegroundWS*>(bg);
        Bot* best = nullptr;
        uint32 bestScore = 0;
        for (auto const& bot : _bots)
        {
            if (!bot->IsAssignedTo(bg->GetInstanceID(), team))
                continue;
            ObjectGuid const guid = bot->Character(team).Guid;
            if (warsong->GetFlagPickerGUID(TEAM_ALLIANCE) == guid || warsong->GetFlagPickerGUID(TEAM_HORDE) == guid)
                continue;
            uint32 const score = CountClass(bg->GetInstanceID(), team, bot->Info().Class) * 100 + uint32(&bot->Info() - Classes) + 1
                - (bot->Info().Healer ? 1 : 0);
            if (score > bestScore)
            {
                bestScore = score;
                best = bot.get();
            }
        }
        if (best)
            best->Quit();
    }

    bool _auto = true;
    uint32 _delay = 5 * IN_MILLISECONDS;
    uint32 _queueWait = 2 * MINUTE * IN_MILLISECONDS;
    uint32 _teamSize = 10;
    uint32 _timer = 0;
    uint32 _managerTimer = 0;
    std::vector<std::unique_ptr<Bot>> _bots;
    std::map<uint32, uint32> _waiting;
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
        handler->PSendSysMessage("Arrivée automatique des bots : %s.", AzimovBots::Manager::instance()->ToggleAuto() ? "oui" : "non");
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
