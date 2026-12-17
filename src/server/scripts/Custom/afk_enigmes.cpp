/*
 * afk_enigmes.cpp
 *
 * 1) Joueur AFK ~10 min -> teleporte a GM Island devant le "Gardien des enigmes" (PNJ 1001920).
 *    La position d'origine est enregistree avant la teleportation.
 * 2) Le Gardien pose des questions simples tirees AU HASARD (ordre melange, reponses melangees).
 *    Il faut 2 BONNES REPONSES pour sortir. Sortie = retour a la position d'origine.
 *    (Si la position est perdue, par ex. redemarrage du serveur : retour a la pierre de foyer.)
 *
 * Fonctionne avec Salle_enigmes.sql (a appliquer d'abord sur la base world).
 * A placer dans src/server/scripts/Custom/ puis declarer AddSC_afk_enigmes() (voir LISEZMOI.txt).
 */

#include "ScriptMgr.h"
#include "ScriptedGossip.h"
#include "World.h"
#include "WorldSession.h"
#include "Player.h"
#include "Creature.h"
#include "Map.h"
#include "Chat.h"
#include "Random.h"
#include <unordered_map>
#include <vector>

namespace
{
    // ---- Reglages AFK ----
    constexpr uint32 CHECK_INTERVAL_MS   = 5000;     // verification toutes les 5 s
    constexpr uint32 AFK_DELAY_SEC       = 300;      // delai en plus apres le drapeau AFK (le client le met seul apres ~5 min) => ~10 min au total
    constexpr uint32 COOLDOWN_SEC        = 900;      // pas de nouvelle teleportation pendant 15 min apres la precedente
    constexpr uint32 ROOM_MAP            = 1;        // GM Island
    constexpr float  ROOM_X              = 16223.2f; // le PNJ est en x=16226.2, y=16257
    constexpr float  ROOM_Y              = 16257.0f;
    constexpr float  ROOM_Z              = 13.2022f;
    constexpr float  ROOM_O              = 0.0f;     // face au PNJ
    constexpr float  ROOM_RADIUS         = 300.0f;   // en dessous : le joueur est deja dans la salle

    // ---- Reglages des enigmes ----
    constexpr uint32 NPC_TEXT_QUESTION   = 1090001;  // texte de la question n = 1090001 + n (n = 0..9), dans npc_text
    constexpr uint32 NPC_TEXT_WIN        = 1090201;
    constexpr uint32 NPC_TEXT_FAIL       = 1090202;
    constexpr uint8  GOOD_NEEDED         = 2;        // bonnes reponses necessaires
    constexpr uint32 SPELL_HEARTHSTONE   = 8690;     // repli si la position d'origine est inconnue

    enum Actions : uint32
    {
        ACTION_ANSWER  = 1000,   // 1000, 1001, 1002 = position de la reponse choisie
        ACTION_EXIT    = 2000,
        ACTION_RESTART = 2001
    };

    // Les textes des questions sont dans npc_text (meme ordre). Ici : les reponses et l'index de la bonne.
    struct Question
    {
        char const* answers[3];
        uint8 correct;
    };

    Question const QUESTIONS[] =
    {
        { { "Hurlevent", "Orgrimmar", "Fossoyeuse" },                                       0 },
        { { "Gris", "Violet", "Blanc" },                                                    1 },
        { { "Trois", "Cinq", "Quatre" },                                                    2 },
        { { "Un chat", "Un chien", "Un cheval" },                                           0 },
        { { "Darnassus", "Orgrimmar", "Forgefer" },                                         1 },
        { { "À voler de l'or", "À construire des maisons", "À soigner ses alliés" },        2 },
        { { "Bleu", "Vert", "Noir" },                                                       0 },
        { { "Des cailloux", "L'or", "Des bonbons" },                                        1 },
        { { "Une chaise", "Une pierre", "Une potion de soins" },                            2 },
        { { "Arthas", "Thrall", "Illidan" },                                                0 }
    };
    constexpr uint8 QUESTION_COUNT = sizeof(QUESTIONS) / sizeof(QUESTIONS[0]);

    struct AfkState
    {
        time_t afkSince = 0;   // debut du drapeau AFK vu par le script (0 = pas AFK)
        time_t lastSent = 0;   // derniere teleportation

        // position d'origine, enregistree juste avant la teleportation dans la salle
        bool   hasReturn = false;
        uint32 retMap = 0;
        float  retX = 0.f, retY = 0.f, retZ = 0.f, retO = 0.f;
    };

    struct RiddleState
    {
        uint8 order[QUESTION_COUNT];  // ordre melange des questions
        uint8 pos = 0;                // question en cours (index dans order)
        uint8 good = 0;               // bonnes reponses
        uint8 perm[3] = { 0, 1, 2 };  // ordre melange des reponses de la question en cours
    };

    std::unordered_map<uint32, AfkState>    g_afk;     // cle = id du compte
    std::unordered_map<uint32, RiddleState> g_riddle;  // cle = id du compte

    template <typename T>
    void Shuffle(T* arr, uint32 n)
    {
        for (uint32 i = n; i > 1; --i)
        {
            uint32 j = urand(0, i - 1);
            T tmp = arr[i - 1];
            arr[i - 1] = arr[j];
            arr[j] = tmp;
        }
    }

    bool InRoom(Player* player)
    {
        return player->GetMapId() == ROOM_MAP && player->GetDistance(ROOM_X, ROOM_Y, ROOM_Z) < ROOM_RADIUS;
    }
}

// ============================================================================
//  Partie 1 : detection AFK et teleportation
// ============================================================================
class afk_enigmes_world : public WorldScript
{
public:
    afk_enigmes_world() : WorldScript("afk_enigmes_world"), _timer(CHECK_INTERVAL_MS) { }

    void OnUpdate(uint32 diff) override
    {
        if (_timer > diff)
        {
            _timer -= diff;
            return;
        }
        _timer = CHECK_INTERVAL_MS;

        time_t const now = time(nullptr);

        for (auto const& itr : sWorld->GetAllSessions())
        {
            WorldSession* session = itr.second;
            if (!session)
                continue;

            Player* player = session->GetPlayer();
            if (!player || !player->IsInWorld())
            {
                // on garde l'etat si une position de retour est en attente (deconnexion dans la salle)
                auto it = g_afk.find(itr.first);
                if (it != g_afk.end() && !it->second.hasReturn)
                    g_afk.erase(it);
                continue;
            }

            AfkState& st = g_afk[itr.first];

            if (!player->isAFK())
            {
                st.afkSince = 0;
                continue;
            }

            if (!st.afkSince)
                st.afkSince = now;

            if (now - st.afkSince < AFK_DELAY_SEC)
                continue;
            if (st.lastSent && now - st.lastSent < COOLDOWN_SEC)
                continue;
            if (!CanTeleport(player))
                continue;

            // on enregistre ou il est, pour l'y ramener apres les enigmes
            st.hasReturn = true;
            st.retMap    = player->GetMapId();
            st.retX      = player->GetPositionX();
            st.retY      = player->GetPositionY();
            st.retZ      = player->GetPositionZ();
            st.retO      = player->GetOrientation();

            player->TeleportTo(ROOM_MAP, ROOM_X, ROOM_Y, ROOM_Z, ROOM_O);
            ChatHandler(session).SendSysMessage("Tu es reste inactif trop longtemps : le Gardien des enigmes t'a appele. Reponds juste a 2 questions pour sortir.");
            st.lastSent = now;
            st.afkSince = 0;
        }
    }

private:
    static bool CanTeleport(Player* player)
    {
        if (player->GetSession()->GetSecurity() > SEC_PLAYER) return false; // MJ / admins : jamais
        if (player->IsGameMaster())                            return false;
        if (!player->IsAlive())                                return false;
        if (player->IsInCombat())                              return false;
        if (player->IsBeingTeleported())                       return false;
        if (player->IsInFlight())                              return false; // taxi
        if (player->GetTransport() || player->GetVehicle())    return false;
        if (player->InBattleground() || player->InArena())     return false;
        if (player->GetMap()->Instanceable())                  return false; // donjons, raids
        if (player->GetGroup() && player->GetGroup()->isLFGGroup()) return false;
        if (InRoom(player))                                    return false; // deja dans la salle
        return true;
    }

    uint32 _timer;
};

// ============================================================================
//  Partie 2 : le Gardien des enigmes (questions au hasard, 2 bonnes reponses)
// ============================================================================
class npc_gardien_enigmes : public CreatureScript
{
public:
    npc_gardien_enigmes() : CreatureScript("npc_gardien_enigmes") { }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        RiddleState& rs = g_riddle[player->GetSession()->GetAccountId()];
        for (uint8 i = 0; i < QUESTION_COUNT; ++i)
            rs.order[i] = i;
        Shuffle(rs.order, QUESTION_COUNT);
        rs.pos = 0;
        rs.good = 0;

        ChatHandler(player->GetSession()).SendSysMessage("Gardien des enigmes : reponds juste a 2 questions pour repartir.");
        ShowStep(player, creature, rs);
        return true;
    }

    bool OnGossipSelect(Player* player, Creature* creature, uint32 /*sender*/, uint32 action) override
    {
        ClearGossipMenuFor(player);

        auto it = g_riddle.find(player->GetSession()->GetAccountId());
        if (it == g_riddle.end())
        {
            CloseGossipMenuFor(player);
            return true;
        }
        RiddleState& rs = it->second;

        if (action == ACTION_EXIT)
        {
            CloseGossipMenuFor(player);
            if (rs.good >= GOOD_NEEDED)
                LeaveRoom(player, creature);
            return true;
        }

        if (action == ACTION_RESTART)
        {
            for (uint8 i = 0; i < QUESTION_COUNT; ++i)
                rs.order[i] = i;
            Shuffle(rs.order, QUESTION_COUNT);
            rs.pos = 0;
            rs.good = 0;
            ShowStep(player, creature, rs);
            return true;
        }

        if (action >= ACTION_ANSWER && action < ACTION_ANSWER + 3 && rs.pos < QUESTION_COUNT && rs.good < GOOD_NEEDED)
        {
            uint8 const chosen = rs.perm[action - ACTION_ANSWER];
            Question const& q = QUESTIONS[rs.order[rs.pos]];

            if (chosen == q.correct)
            {
                ++rs.good;
                if (rs.good < GOOD_NEEDED)
                    ChatHandler(player->GetSession()).SendSysMessage("Bonne reponse ! Encore une.");
            }
            else
                ChatHandler(player->GetSession()).SendSysMessage("Rate ! Question suivante.");

            ++rs.pos;
        }

        ShowStep(player, creature, rs);
        return true;
    }

private:
    static void ShowStep(Player* player, Creature* creature, RiddleState& rs)
    {
        ClearGossipMenuFor(player);

        if (rs.good >= GOOD_NEEDED)
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Quitter cette salle", GOSSIP_SENDER_MAIN, ACTION_EXIT);
            SendGossipMenuFor(player, NPC_TEXT_WIN, creature->GetGUID());
            return;
        }

        if (rs.pos >= QUESTION_COUNT)
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Recommencer", GOSSIP_SENDER_MAIN, ACTION_RESTART);
            SendGossipMenuFor(player, NPC_TEXT_FAIL, creature->GetGUID());
            return;
        }

        uint8 const qi = rs.order[rs.pos];
        rs.perm[0] = 0; rs.perm[1] = 1; rs.perm[2] = 2;
        Shuffle(rs.perm, 3);

        for (uint8 k = 0; k < 3; ++k)
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, QUESTIONS[qi].answers[rs.perm[k]], GOSSIP_SENDER_MAIN, ACTION_ANSWER + k);

        SendGossipMenuFor(player, NPC_TEXT_QUESTION + qi, creature->GetGUID());
    }

    static void LeaveRoom(Player* player, Creature* creature)
    {
        uint32 const acc = player->GetSession()->GetAccountId();
        auto it = g_afk.find(acc);

        if (it != g_afk.end() && it->second.hasReturn)
        {
            AfkState& st = it->second;
            st.hasReturn = false;
            player->TeleportTo(st.retMap, st.retX, st.retY, st.retZ, st.retO);
            ChatHandler(player->GetSession()).SendSysMessage("Bien joue ! Tu retournes la ou tu etais.");
        }
        else
        {
            // position d'origine inconnue : pierre de foyer
            creature->CastSpell(player, SPELL_HEARTHSTONE, true);
        }

        g_riddle.erase(acc);
    }
};

void AddSC_afk_enigmes()
{
    new afk_enigmes_world();
    new npc_gardien_enigmes();
}
