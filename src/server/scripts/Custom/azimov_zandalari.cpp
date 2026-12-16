/*
 * Azimov - Troll zandalari (race 13) : traits raciaux
 *   1002800 Régénératiooon            (actif, canalisé : 100 % de la vie en 6 s, 2 min 30)
 *   1002801 Peau de jade              (passif, -10 % durée immobilisation / ralentissement)
 *   1002802 Piqué de ptérreurodactyle (passif ; MovementHandler pose 1002803 après 2 s de chute)
 *   1002804 Repos en paix             (passif ; 1002805 +10 % vitesse en fantôme, retiré dans ResurrectPlayer)
 *   1002806-1002811 Étreinte des loa  (un seul à la fois, choisi chez la Gardienne des loa 1009200)
 * Les sorts sont dans Spell.dbc (client + serveur). Ce script les apprend aux zandalari
 * à chaque connexion et retire les raciaux troll hérités du modèle.
 */

#include "ScriptMgr.h"
#include "Player.h"
#include "Creature.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "WorldSession.h"
#include <array>

namespace
{
    constexpr uint8 RACE_AZIMOV_ZANDALARI = 13;

    constexpr std::array<uint32, 4> ZandalariRacials =
    {
        1002800, // Régénératiooon
        1002801, // Peau de jade
        1002802, // Piqué de ptérreurodactyle
        1002804, // Repos en paix
    };

    // Raciaux troll (race 8) qui ne doivent pas rester sur un zandalari
    constexpr std::array<uint32, 6> TrollRacials =
    {
        26297, // Berserker
        20555, // Régénération
        20557, // Tueur de bêtes
        26290, // Spécialisation Arcs
        58943, // Vaudou
        20558, // Spécialisation Armes de jet (anciennes versions)
    };

    struct LoaInfo
    {
        uint32 spell;
        char const* label;
    };

    constexpr std::array<LoaInfo, 6> Loas =
    {{
        { 1002806, "Akunda, loa de l'équilibre : +2 % de soins prodigués" },
        { 1002807, "Bwonsamdi, loa de la mort : +3 % de soins reçus" },
        { 1002808, "Gonk, loa des raptors : +4 % de vitesse de déplacement" },
        { 1002809, "Kimbul, loa des chasseurs : +1 % de coups critiques" },
        { 1002810, "Krag'wa, loa des crapauds : +5 % d'armure" },
        { 1002811, "Pa'ku, loa des vents : +1 % de hâte" },
    }};

    void LearnZandalariRacials(Player* player)
    {
        for (uint32 spellId : TrollRacials)
            if (player->HasSpell(spellId))
                player->RemoveSpell(spellId, false, false);

        for (uint32 spellId : ZandalariRacials)
            if (!player->HasSpell(spellId))
                player->LearnSpell(spellId, false);
    }

    uint32 CurrentLoa(Player* player)
    {
        for (LoaInfo const& loa : Loas)
            if (player->HasSpell(loa.spell))
                return loa.spell;
        return 0;
    }
}

class azimov_zandalari_racials : public PlayerScript
{
public:
    azimov_zandalari_racials() : PlayerScript("azimov_zandalari_racials") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (player && player->getRace() == RACE_AZIMOV_ZANDALARI)
            LearnZandalariRacials(player);
    }

    void OnPlayerRepop(Player* player) override
    {
        if (player && player->HasSpell(1002804))
            player->CastSpell(player, 1002805, true);
    }
};

// 1009200 - Gardienne des loa (Vallée des Épreuves, Orgrimmar)
struct npc_azimov_gardienne_loa : public ScriptedAI
{
    npc_azimov_gardienne_loa(Creature* creature) : ScriptedAI(creature) { }

    bool GossipHello(Player* player) override
    {
        if (player->getRace() != RACE_AZIMOV_ZANDALARI)
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Les loa ne parlent qu'aux enfants de Zandalar.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 99);
            SendGossipMenuFor(player, player->GetGossipTextId(me), me->GetGUID());
            return true;
        }

        uint32 current = CurrentLoa(player);
        for (uint32 i = 0; i < Loas.size(); ++i)
        {
            std::string text = std::string(Loas[i].spell == current ? "[Actuel] " : "Choisir ") + Loas[i].label;
            AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, text, GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + i);
        }
        SendGossipMenuFor(player, player->GetGossipTextId(me), me->GetGUID());
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId) - GOSSIP_ACTION_INFO_DEF;
        CloseGossipMenuFor(player);

        if (player->getRace() != RACE_AZIMOV_ZANDALARI || action >= Loas.size())
            return true;

        uint32 chosen = Loas[action].spell;
        if (player->HasSpell(chosen))
            return true;

        for (LoaInfo const& loa : Loas)
            if (player->HasSpell(loa.spell))
                player->RemoveSpell(loa.spell, false, false);

        player->LearnSpell(chosen, false);
        player->GetSession()->SendNotification("Vous recevez l'étreinte d'un loa.");
        return true;
    }
};

void AddSC_azimov_zandalari()
{
    new azimov_zandalari_racials();
    RegisterCreatureAI(npc_azimov_gardienne_loa);
}
