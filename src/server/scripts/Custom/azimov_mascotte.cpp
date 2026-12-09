/*
 * Azimov - Mascotte de services (creature_template 1000025, ScriptName npc_azimov_mascotte)
 * Menu à icônes : capitale Azimov (map 1400), capitales de la faction + cités neutres,
 * réparation directe, banque (+ banque de bataillon), marchand.
 * Ramassage de l'or : la mascotte court jusqu'aux cadavres que son maître a le droit de fouiller
 * (25 m autour de lui) et lui rapporte l'or (partagé avec le groupe comme une fouille normale).
 * Les objets restent sur le cadavre.
 */

#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "Player.h"
#include "ObjectMgr.h"
#include "WorldSession.h"
#include "Chat.h"
#include "TemporarySummon.h"
#include "Map.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Loot.h"
#include "LootPackets.h"
#include "MotionMaster.h"
#include "CellImpl.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include <list>
#include <string>

namespace
{
    enum MascotteSenders : uint32
    {
        SENDER_MENU    = 1, // action = sous-menu à afficher
        SENDER_TELE    = 2, // action = index dans Destinations
        SENDER_SERVICE = 3  // action = MascotteServices
    };

    enum MascotteMenus : uint32
    {
        MENU_MAIN      = 0,
        MENU_CAPITALES = 1
    };

    enum MascotteServices : uint32
    {
        SERVICE_REPAIR = 1,
        SERVICE_BANK   = 2,
        SERVICE_VENDOR = 3
    };

    enum DestGroup : uint8
    {
        GROUP_AZIMOV   = 0,
        GROUP_ALLIANCE = 1,
        GROUP_HORDE    = 2,
        GROUP_NEUTRE   = 3
    };

    struct Destination
    {
        char const* Name;
        char const* Icon;   // Interface\Icons\<Icon>
        DestGroup Group;
        char const* Tele;   // nom game_tele (prioritaire) ou nullptr
        uint32 Map;
        float X, Y, Z, O;
    };

    // Ajouter une ligne ici suffit pour une nouvelle destination.
    Destination const Destinations[] =
    {
        { "Capitale Azimov",  "Spell_Arcane_PortalDalaran",        GROUP_AZIMOV,   nullptr,   1400, -1770.511f, -1800.243f, 17.7746f, 6.27528f },
        { "Hurlevent",        "Spell_Arcane_TeleportStormWind",    GROUP_ALLIANCE, nullptr,   0,   -8833.38f, 628.628f,   94.0066f,  1.06535f },
        { "Forgefer",         "Spell_Arcane_TeleportIronForge",    GROUP_ALLIANCE, nullptr,   0,   -4918.88f, -940.406f,  501.564f,  5.42347f },
        { "Darnassus",        "Spell_Arcane_TeleportDarnassus",    GROUP_ALLIANCE, nullptr,   1,   9949.56f,  2284.21f,   1341.4f,   1.59587f },
        { "L'Exodar",         "Spell_Arcane_TeleportExodar",       GROUP_ALLIANCE, nullptr,   530, -3965.7f,  -11653.6f,  -138.844f, 0.852154f },
        { "Orgrimmar",        "Spell_Arcane_TeleportOrgrimmar",    GROUP_HORDE,    nullptr,   1,   1629.36f,  -4373.39f,  31.2564f,  3.54839f },
        { "Fossoyeuse",       "Spell_Arcane_TeleportUnderCity",    GROUP_HORDE,    nullptr,   0,   1584.07f,  241.987f,   -52.1534f, 0.049647f },
        { "Les Pitons-du-Tonnerre", "Spell_Arcane_TeleportThunderBluff", GROUP_HORDE, nullptr, 1,  -1277.37f, 124.804f,   131.287f,  5.22274f },
        { "Lune-d'Argent",    "Spell_Arcane_TeleportSilvermoon",   GROUP_HORDE,    nullptr,   530, 9487.69f,  -7279.2f,   14.2866f,  6.16478f },
        { "Shattrath",        "Spell_Arcane_TeleportShattrath",    GROUP_NEUTRE,   nullptr,   530, -1838.16f, 5301.79f,   -12.428f,  5.9517f },
        { "Dalaran",          "Spell_Arcane_TeleportDalaran",      GROUP_NEUTRE,   nullptr,   571, 5804.15f,  624.771f,   647.767f,  1.64f     },
    };

    uint32 const DestinationCount = sizeof(Destinations) / sizeof(Destinations[0]);

    // Couleurs lisibles sur le parchemin du dialogue
    char const* const COL_AZIMOV   = "|cff6a0dad";
    char const* const COL_ALLIANCE = "|cff0044aa";
    char const* const COL_HORDE    = "|cff8b0000";
    char const* const COL_NEUTRE   = "|cff1e5f1e";
    char const* const COL_SERVICE  = "|cff5a3a00";
    char const* const COL_RETOUR   = "|cff555555";

    std::string Icon(char const* icon)
    {
        return std::string("|TInterface\\Icons\\") + icon + ":26:26:-12:0|t";
    }

    std::string Label(char const* icon, char const* color, std::string const& text)
    {
        return Icon(icon) + color + text + "|r";
    }

    char const* GroupColor(DestGroup g)
    {
        switch (g)
        {
            case GROUP_AZIMOV:   return COL_AZIMOV;
            case GROUP_ALLIANCE: return COL_ALLIANCE;
            case GROUP_HORDE:    return COL_HORDE;
            default:             return COL_NEUTRE;
        }
    }

    std::string MoneyString(uint32 copper)
    {
        uint32 const g = copper / 10000, s = (copper % 10000) / 100, c = copper % 100;
        std::string out;
        if (g) out += std::to_string(g) + "|TInterface\\MoneyFrame\\UI-GoldIcon:0:0:2:0|t ";
        if (s || g) out += std::to_string(s) + "|TInterface\\MoneyFrame\\UI-SilverIcon:0:0:2:0|t ";
        out += std::to_string(c) + "|TInterface\\MoneyFrame\\UI-CopperIcon:0:0:2:0|t";
        return out;
    }
}

// cadavres de créatures à portée du maître
struct CadavresProches
{
    CadavresProches(WorldObject const* centre, float portee) : _centre(centre), _portee(portee) { }
    bool operator()(Creature* c) const { return !c->IsAlive() && _centre->IsWithinDistInMap(c, _portee); }
    WorldObject const* _centre;
    float _portee;
};

struct npc_azimov_mascotte : public ScriptedAI
{
    npc_azimov_mascotte(Creature* creature) : ScriptedAI(creature) { }

    // ---------- ramassage de l'or ----------
    static constexpr uint32 POINT_CADAVRE      = 1;
    static constexpr uint32 PERIODE_RECHERCHE  = 1000;
    static constexpr float  PORTEE_RECHERCHE   = 25.0f;
    static constexpr uint32 DELAI_MAX_COURSE   = 6000;

    ObjectGuid _cadavre;
    uint32 _recherche = PERIODE_RECHERCHE;
    uint32 _course = 0;

    Player* Maitre() const
    {
        if (TempSummon const* summon = me->ToTempSummon())
            return ObjectAccessor::GetPlayer(*me, summon->GetSummonerGUID());
        return nullptr;
    }

    static bool OrRamassable(Player* maitre, Creature* c)
    {
        // loot_type reste LOOT_NONE tant que personne n'a ouvert le cadavre (Player::SendLoot le fixe à l'ouverture)
        return c && !c->IsAlive() && (c->loot.loot_type == LOOT_NONE || c->loot.loot_type == LOOT_CORPSE) && c->loot.gold > 0
            && c->HasFlag(UNIT_DYNAMIC_FLAGS, UNIT_DYNFLAG_LOOTABLE) && maitre->isAllowedToLoot(c);
    }

    void Revenir(Player* maitre)
    {
        _cadavre.Clear();
        _course = 0;
        if (maitre)
            me->FollowTarget(maitre);
    }

    void DonnerOr(Player* maitre, Creature* cadavre)
    {
        Loot* loot = &cadavre->loot;
        loot->NotifyMoneyRemoved();

        std::vector<Player*> proches;
        if (Group* group = maitre->GetGroup())
        {
            for (GroupReference* itr = group->GetFirstMember(); itr != nullptr; itr = itr->next())
                if (Player* membre = itr->GetSource())
                    if (maitre->IsAtGroupRewardDistance(membre))
                        proches.push_back(membre);
        }
        if (proches.empty())
            proches.push_back(maitre);

        uint32 const part = uint32(loot->gold / proches.size());
        for (Player* p : proches)
        {
            uint32 const gain = AzimovMoneyGain ? AzimovMoneyGain(p, part) : part; // bonus d'or du Prestige
            p->ModifyMoney(gain);
            p->UpdateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_LOOT_MONEY, gain);
            if (Guild* guild = sGuildMgr->GetGuildById(p->GetGuildId()))
                if (uint32 guildGold = CalculatePct(gain, p->GetTotalAuraModifier(SPELL_AURA_DEPOSIT_BONUS_MONEY_IN_GUILD_BANK_ON_LOOT)))
                    guild->HandleMemberDepositMoney(p->GetSession(), guildGold, true);

            WorldPackets::Loot::LootMoneyNotify packet;
            packet.Money = gain;
            packet.SoleLooter = proches.size() <= 1;
            p->SendDirectMessage(packet.Write());
        }
        loot->gold = 0;

        // plus rien sur le cadavre : il n'est plus fouillable (comme après une fouille complète)
        if (loot->isLooted())
        {
            cadavre->RemoveFlag(UNIT_DYNAMIC_FLAGS, UNIT_DYNFLAG_LOOTABLE);
            cadavre->AllLootRemovedFromCorpse();
            loot->clear();
        }
        else
            cadavre->ForceValuesUpdateAtIndex(UNIT_DYNAMIC_FLAGS);

        me->HandleEmoteCommand(EMOTE_ONESHOT_LOOT);
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != POINT_MOTION_TYPE || id != POINT_CADAVRE)
            return;
        Player* maitre = Maitre();
        Creature* cadavre = _cadavre ? ObjectAccessor::GetCreature(*me, _cadavre) : nullptr;
        if (maitre && OrRamassable(maitre, cadavre))
            DonnerOr(maitre, cadavre);
        Revenir(maitre);
    }

    void UpdateAI(uint32 diff) override
    {
        Player* maitre = Maitre();
        if (!maitre || !maitre->IsInWorld() || maitre->GetMap() != me->GetMap())
            return;

        // course en cours : abandon si trop longue ou si le cadavre n'a plus d'or
        if (_cadavre)
        {
            _course += diff;
            Creature* cadavre = ObjectAccessor::GetCreature(*me, _cadavre);
            if (_course > DELAI_MAX_COURSE || !OrRamassable(maitre, cadavre))
                Revenir(maitre);
            return;
        }

        if (_recherche > diff)
        {
            _recherche -= diff;
            return;
        }
        _recherche = PERIODE_RECHERCHE;

        if (!maitre->IsAlive() || maitre->IsInFlight())
            return;

        std::list<Creature*> morts;
        CadavresProches check(maitre, PORTEE_RECHERCHE);
        Trinity::CreatureListSearcher<CadavresProches> searcher(maitre, morts, check);
        Cell::VisitGridObjects(maitre, searcher, PORTEE_RECHERCHE);

        Creature* cible = nullptr;
        for (Creature* c : morts)
            if (OrRamassable(maitre, c) && (!cible || me->GetExactDist(c) < me->GetExactDist(cible)))
                cible = c;
        if (!cible)
            return;

        _cadavre = cible->GetGUID();
        _course = 0;
        Position point = cible->GetPosition();
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MovePoint(POINT_CADAVRE, point, true, me->GetSpeed(MOVE_RUN) * 1.5f);
    }

    bool IsOwner(Player* player) const
    {
        if (TempSummon const* summon = me->ToTempSummon())
            return summon->GetSummonerGUID() == player->GetGUID();
        return true; // PNJ posé dans le monde : ouvert à tous
    }

    void ShowMain(Player* player)
    {
        ClearGossipMenuFor(player);
        bool const alliance = player->GetTeam() == ALLIANCE;

        AddGossipItemFor(player, GOSSIP_ICON_TAXI, Label(Destinations[0].Icon, COL_AZIMOV, "Capitale Azimov"), SENDER_TELE, 0);
        AddGossipItemFor(player, GOSSIP_ICON_TAXI,
            Label(alliance ? "INV_BannerPVP_02" : "INV_BannerPVP_01", alliance ? COL_ALLIANCE : COL_HORDE,
                  alliance ? "Capitales de l'Alliance" : "Capitales de la Horde"),
            SENDER_MENU, MENU_CAPITALES);
        AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, Label("Trade_BlackSmithing", COL_SERVICE, "Réparer tout mon équipement"), SENDER_SERVICE, SERVICE_REPAIR);
        AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG, Label("Achievement_GuildPerk_MobileBanking", COL_SERVICE, "Ouvrir ma banque"), SENDER_SERVICE, SERVICE_BANK);
        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, Label("INV_Misc_Coin_02", COL_SERVICE, "Vendre mes objets"), SENDER_SERVICE, SERVICE_VENDOR);

        SendGossipMenuFor(player, player->GetGossipTextId(me), me->GetGUID());
    }

    void ShowCapitales(Player* player)
    {
        ClearGossipMenuFor(player);
        DestGroup const faction = player->GetTeam() == ALLIANCE ? GROUP_ALLIANCE : GROUP_HORDE;

        for (uint32 i = 0; i < DestinationCount; ++i)
        {
            Destination const& d = Destinations[i];
            if (d.Group == faction || d.Group == GROUP_NEUTRE)
                AddGossipItemFor(player, GOSSIP_ICON_TAXI, Label(d.Icon, GroupColor(d.Group), d.Name), SENDER_TELE, i);
        }

        AddGossipItemFor(player, GOSSIP_ICON_CHAT, std::string(COL_RETOUR) + "<< Retour|r", SENDER_MENU, MENU_MAIN);
        SendGossipMenuFor(player, player->GetGossipTextId(me), me->GetGUID());
    }

    void Teleport(Player* player, uint32 index)
    {
        CloseGossipMenuFor(player);
        if (index >= DestinationCount)
            return;

        if (player->IsInCombat())
        {
            player->GetSession()->SendNotification("Impossible de se téléporter en combat.");
            return;
        }
        if (player->GetMap()->IsBattlegroundOrArena())
        {
            player->GetSession()->SendNotification("Impossible de se téléporter ici.");
            return;
        }

        Destination const& d = Destinations[index];
        if (d.Tele)
        {
            GameTele const* tele = sObjectMgr->GetGameTele(std::string(d.Tele));
            if (!tele)
            {
                player->GetSession()->SendNotification("Destination introuvable (game_tele).");
                return;
            }
            player->TeleportTo(tele->mapId, tele->position_x, tele->position_y, tele->position_z, tele->orientation);
        }
        else
            player->TeleportTo(d.Map, d.X, d.Y, d.Z, d.O);
    }

    void Repair(Player* player)
    {
        CloseGossipMenuFor(player);
        uint64 const before = player->GetMoney();
        player->DurabilityRepairAll(true, player->GetReputationPriceDiscount(me), false);
        uint64 const after = player->GetMoney();
        uint32 const cost = before > after ? uint32(before - after) : 0;
        ChatHandler handler(player->GetSession());
        if (cost)
            handler.SendSysMessage((std::string("|cff6a0dad[Mascotte]|r Équipement réparé pour ") + MoneyString(cost) + ".").c_str());
        else
            handler.SendSysMessage("|cff6a0dad[Mascotte]|r Ton équipement est déjà en parfait état.");
    }

    bool GossipHello(Player* player) override
    {
        if (!IsOwner(player))
        {
            CloseGossipMenuFor(player);
            player->GetSession()->SendNotification("Cette mascotte n'est pas la tienne.");
            return true;
        }
        ShowMain(player);
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        uint32 const sender = player->PlayerTalkClass->GetGossipOptionSender(gossipListId);
        uint32 const action = GetGossipActionFor(player, gossipListId);

        if (!IsOwner(player))
        {
            CloseGossipMenuFor(player);
            return true;
        }

        switch (sender)
        {
            case SENDER_MENU:
                if (action == MENU_CAPITALES)
                    ShowCapitales(player);
                else
                    ShowMain(player);
                break;
            case SENDER_TELE:
                Teleport(player, action);
                break;
            case SENDER_SERVICE:
                switch (action)
                {
                    case SERVICE_REPAIR:
                        Repair(player);
                        break;
                    case SERVICE_BANK:
                        CloseGossipMenuFor(player);
                        player->GetSession()->SendShowBank(me->GetGUID());
                        break;
                    case SERVICE_VENDOR:
                        CloseGossipMenuFor(player);
                        player->GetSession()->SendListInventory(me->GetGUID());
                        break;
                    default:
                        CloseGossipMenuFor(player);
                        break;
                }
                break;
            default:
                CloseGossipMenuFor(player);
                break;
        }
        return true;
    }
};

void AddSC_azimov_mascotte()
{
    RegisterCreatureAI(npc_azimov_mascotte);
}
