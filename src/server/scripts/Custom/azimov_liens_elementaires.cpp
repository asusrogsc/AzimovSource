/*
 * azimov_liens_elementaires.cpp - Série « L'appel du chaman universel » / Liens élémentaires (Cataclysm 4.2)
 *
 * La base (fork et TDB 4.4.2) n'a aucun script, aucun texte et peu de PNJ placés pour cette série.
 * Les identifiants (PNJ, sorts, barres de progression, points d'apparition) viennent du client 4.3.4
 * (Spell.dbc / SpellEffect.dbc) et de la TDB 4.4.2 (spell_target_position, créatures placées).
 * Les répliques sont écrites pour Azimov (le texte officiel n'est pas dans la base).
 *
 * Partie 1 (cette version) :
 *   29326 Le sommet de Nordrassil : à l'acceptation auprès de Thrall (54313), cérémonie personnelle
 *          (Aspects, Malfurion, Aggra), attaque de l'Inconnu et de Fandral, l'esprit de Thrall éclate
 *          en quatre éléments -> crédit 54306. On rend la quête à Aggra (54312).
 *   29335 Des vents violents : Aggra (54312) emmène le joueur auprès de Cyclonas (Uldum).
 *   29327 Doute : Cyclonas (53524) emmène le joueur sur la plateforme où l'esprit de l'air de Thrall
 *          est retenu. Barre de progression 68 (sort 99358) : Essence du Doute 53516 = +5,
 *          Ombre du Doute 53530 = +15. Mort, chute ou sortie de la plateforme = barre remise à zéro.
 *          À 100 : dialogue final, crédit 53518. On rend la quête à Aggra (53519).
 * Partie 2 :
 *   29336 Marées cajoleuses : Aggra (53519, Uldum) emmène le joueur à la Brèche abyssale ; Hydrius (53677)
 *          parle quand on lui rend la quête.
 *   29328 Désir : à l'acceptation auprès d'Aggra (53652), contrôleur personnel 53655 : barre 69 (sort 99642),
 *          Marée du désir 53646 = +5, Vortex du désir 53647 = +15 ; visions à 25 / 50 / 75 % (Doomhammer et
 *          Varian ; Aggra ; la famille) ; à 100 % crédit 53655, puis Aggra (53670) dérive vers le tourbillon
 *          dans sa bulle : clic droit pour la libérer -> crédit 53670, Hydrius et l'eau de Thrall concluent.
 *          Mort, sortie de la zone ou chute dans le tourbillon : on recommence en parlant à Aggra (la part de
 *          Thrall reste acquise).
 * Partie 3 :
 *   29337 Terre constante : Aggra (53652) emmène le joueur au Trône de Therazane ; à la remise, Therazane
 *          et Aggra (53738) parlent (contrôleur personnel 53824, à la place du sort 100168).
 *   29329 Patience : Aggra (53738) emmène le joueur dans les bosquets de basalte ; contrôleur personnel 53744 :
 *          Thrall prisonnier de la pierre (53755) et Aggra (53895) personnels, barre 72 (sort 99961),
 *          Élément de patience 53739 = +5, Pierre de patience 53894 = +15 ; « MAINTENANT. ÉVEILLE-TOI. »,
 *          Thrall est arraché par le feu -> crédit 53744, retour au Trône. Échec : on recommence auprès d'Aggra.
 * Partie 4 :
 *   29338 Flamme implacable : option d'Aggra (53738) -> crédit 53738 + Terres de Feu (carte 861, point du
 *          sort 100508) ; on la rend à Aggra (54014, point du sort 100560).
 *   29330 Fureur : Aggra (54014) ; contrôleur personnel 53926 : Thrall enchaîné (53905), totems personnels
 *          Air (ouest), Eau (nord), Terre (est), Feu (près de Thrall) ; barre 78 (sort 100439) ; 5 points par
 *          élémentaire (Flammes 53929 / Graine 53928 de fureur, personnels) tué à moins de 30 m du totem demandé,
 *          25 par totem ; mort = retour au début du totem en cours ; finale : les quatre esprits rejoignent
 *          Thrall (53956-53960) -> crédit 53926 (quête auto-complétable, rendue depuis le journal). Aggra ramène
 *          ensuite au Mont Hyjal.
 * Partie 5 :
 *   29331 Le serment : acceptée automatiquement après Fureur, rendue à Thrall (54168) sous l'Arbre-Monde ;
 *          à la remise, contrôleur personnel 54181 (point du sort 100807) : Aggra (54171), Jaina, Tyrande,
 *          Malfurion, Alexstrasza et Ysera ; Thrall fait sa demande, Aggra accepte (pluie de roses 100815,
 *          feux d'artifice 100817).
 */

#include "ScriptMgr.h"
#include "Chat.h"
#include "Creature.h"
#include "EventMap.h"
#include "GridDefines.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "QuestDef.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SpellAuras.h"
#include "TemporarySummon.h"
#include "WorldSession.h"
#include <cmath>
#include <iterator>
#include <list>
#include <string>
#include <vector>

namespace LiensElementaires
{
    // ---------- Quêtes ----------
    constexpr uint32 QUEST_SOMMET_NORDRASSIL = 29326;
    constexpr uint32 QUEST_VENTS_VIOLENTS    = 29335;
    constexpr uint32 QUEST_DOUTE             = 29327;

    // ---------- PNJ ----------
    constexpr uint32 NPC_THRALL_NORDRASSIL   = 54313;
    constexpr uint32 NPC_AGGRA_NORDRASSIL    = 54312;
    constexpr uint32 NPC_INTRO_CREDIT        = 54306;   // aussi le « metteur en scène » invisible de la cérémonie
    constexpr uint32 NPC_INTRO_AGGRA         = 54307;
    constexpr uint32 NPC_INTRO_YSERA         = 54172;
    constexpr uint32 NPC_INTRO_MALFURION     = 54173;
    constexpr uint32 NPC_INTRO_NOZDORMU      = 54174;
    constexpr uint32 NPC_INTRO_KALECGOS      = 54175;
    constexpr uint32 NPC_INTRO_ALEXSTRASZA   = 54176;
    constexpr uint32 NPC_INTRO_INCONNU       = 54241;   // Mysterious Stranger
    constexpr uint32 NPC_INTRO_FANDRAL       = 52801;
    constexpr uint32 NPC_INTRO_DRUIDE_FLAMME = 54304;
    constexpr uint32 NPC_THRALL_AIR          = 54297;
    constexpr uint32 NPC_THRALL_EAU          = 54300;
    constexpr uint32 NPC_THRALL_TERRE        = 54301;
    constexpr uint32 NPC_THRALL_FEU          = 54302;

    constexpr uint32 NPC_CYCLONAS            = 53524;
    constexpr uint32 NPC_CONTROLEUR_ULDUM    = 53525;
    constexpr uint32 NPC_THRALL_ULDUM        = 53518;   // aussi l'objectif de 29327
    constexpr uint32 NPC_AGGRA_ULDUM         = 53519;
    constexpr uint32 NPC_AGGRA_ULDUM_SCENE   = 53536;
    constexpr uint32 NPC_ESSENCE_DOUTE       = 53516;
    constexpr uint32 NPC_OMBRE_DOUTE         = 53530;

    // ---------- Sorts (client 4.3.4) ----------
    constexpr uint32 SPELL_ULDUM_POWER_BAR   = 99358;   // barre 68
    constexpr uint32 SPELL_ULDUM_SKYBOX      = 99360;   // effet d'écran de l'air
    constexpr uint32 SPELL_THRALL_AIR_AURA   = 101161;
    constexpr uint32 SPELL_THRALL_EAU_AURA   = 99628;
    constexpr uint32 SPELL_THRALL_FEU_AURA   = 100480;
    constexpr uint32 SPELL_ULDUM_EXPLOSION   = 100705;  // Thrall Lightning Explosion (visuel)

    constexpr uint32 DISPLAY_INVISIBLE       = 11686;

    // ---------- Positions ----------
    // Nordrassil : Thrall (5304.9, -3503.4, 1579.0) ; points des sorts d'invocation de la TDB
    Position const PosIntroAggra      = { 5308.11f, -3496.17f, 1576.76f, 5.50f };   // 99887
    Position const PosIntroAir        = { 5336.73f, -3485.51f, 1573.11f, 3.50f };   // 101141
    Position const PosIntroEau        = { 5337.59f, -3486.43f, 1574.75f, 3.50f };   // 101145
    Position const PosIntroTerre      = { 5337.84f, -3488.22f, 1573.11f, 3.50f };   // 101147
    Position const PosIntroFeu        = { 5335.41f, -3487.60f, 1572.07f, 3.50f };   // 101148
    Position const PosIntroYsera      = { 5330.0f,  -3470.0f,  1574.0f,  4.20f };
    Position const PosIntroMalfurion  = { 5322.0f,  -3474.0f,  1575.0f,  4.40f };
    Position const PosIntroNozdormu   = { 5340.0f,  -3474.0f,  1573.0f,  4.00f };
    Position const PosIntroKalecgos   = { 5346.0f,  -3482.0f,  1572.0f,  3.70f };
    Position const PosIntroAlex       = { 5346.0f,  -3494.0f,  1572.0f,  3.20f };
    Position const PosIntroInconnu    = { 5362.0f,  -3500.0f,  1571.0f,  2.90f };
    Position const PosIntroFandral    = { 5360.0f,  -3488.0f,  1571.0f,  3.10f };

    // Uldum : falaise du Vent du Sud (vortex d'Aggra, sort 100539) et plateforme de Thrall (contrôleur, sort 99345)
    Position const PosFalaiseVentSud  = { -11692.1f, -507.27f, 122.68f, 0.90f };
    Position const PosPlateformeCentre = { -11255.8f, 310.92f, 630.27f, 0.0f };
    Position const PosPlateformeArrivee = { -11237.2f, 257.70f, 633.80f, 1.80f };  // point d'une Essence du Doute (sol)
    constexpr float PLATEFORME_RAYON = 75.0f;
    constexpr float PLATEFORME_Z_MIN = 600.0f;

    // ---------- Outils ----------
    TempSummon* SummonPerso(Player* player, uint32 entry, Position pos, uint32 despawnMs)
    {
        float z = player->GetMapHeight(pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ() + 5.0f);
        if (z > INVALID_HEIGHT && std::fabs(z - pos.GetPositionZ()) < 15.0f)
            pos.m_positionZ = z;
        TempSummon* s = player->SummonCreature(entry, pos, TEMPSUMMON_TIMED_DESPAWN, despawnMs, 0, player->GetGUID());
        if (s)
        {
            s->SetReactState(REACT_PASSIVE);
            s->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
            s->SetHomePosition(s->GetPosition());
        }
        return s;
    }

    void TeleportSol(Player* player, Position const& pos)
    {
        float z = player->GetMapHeight(pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ() + 10.0f);
        if (z <= INVALID_HEIGHT || std::fabs(z - pos.GetPositionZ()) > 30.0f)
            z = pos.GetPositionZ();
        player->NearTeleportTo(pos.GetPositionX(), pos.GetPositionY(), z + 0.5f, pos.GetOrientation());
    }

    bool QueteEnCours(Player* player, uint32 quest)
    {
        return player && player->GetQuestStatus(quest) == QUEST_STATUS_INCOMPLETE;
    }

    // ---------- Cérémonie de Nordrassil ----------
    enum class Acteur : uint8 { Thrall, Aggra, Ysera, Malfurion, Nozdormu, Kalecgos, Alex, Inconnu, Fandral, Action };

    enum IntroAction : uint8
    {
        ACT_NONE = 0,
        ACT_ATTAQUE,        // l'Inconnu, Fandral et les druides apparaissent
        ACT_ECLATEMENT,     // Thrall éclate en quatre esprits
        ACT_ENVOL,          // les esprits s'envolent, l'Inconnu et Fandral disparaissent
    };

    struct Replique { Acteur who; bool yell; char const* text; uint32 delayAfter; uint8 action; };

    Replique const Ceremonie[] =
    {
        { Acteur::Thrall,    false, "Les Aspects sont réunis. Il est temps. Es-tu prêt, $n ?",                                       5000, ACT_NONE },
        { Acteur::Aggra,     false, "Go'el, je suis là. Quoi qu'il arrive, je reste à tes côtés.",                                   5000, ACT_NONE },
        { Acteur::Ysera,     false, "Bienvenue, Thrall. Bienvenue, Aggra. L'Arbre-Monde vous attendait.",                            5000, ACT_NONE },
        { Acteur::Malfurion, false, "Le Cercle cénarien salue le Cercle terrestre. Ensemble, nous guérirons Nordrassil.",            5500, ACT_NONE },
        { Acteur::Ysera,     false, "Druides et chamans unis : par cet arbre, c'est Azeroth tout entière qui sera soignée.",          5500, ACT_NONE },
        { Acteur::Nozdormu,  false, "Le temps nous est compté. Commençons le rituel.",                                               4500, ACT_NONE },
        { Acteur::Kalecgos,  false, "Attendez... Le ciel brûle !",                                                                   3000, ACT_ATTAQUE },
        { Acteur::Inconnu,   true,  "Quelle touchante assemblée. Thrall... tu es le dernier obstacle sur la route du Prophète du Crépuscule.", 6000, ACT_NONE },
        { Acteur::Alex,      true,  "Qui ose profaner ce lieu ?",                                                                    3500, ACT_NONE },
        { Acteur::Inconnu,   true,  "Que ton esprit soit déchiré et dispersé aux quatre plans élémentaires !",                        3500, ACT_ECLATEMENT },
        { Acteur::Thrall,    true,  "Aaargh... Aggra... !",                                                                          4000, ACT_ENVOL },
        { Acteur::Malfurion, true,  "Fandral ?! Que t'est-il arrivé ?",                                                              4000, ACT_NONE },
        { Acteur::Fandral,   true,  "Tu ne peux plus rien pour moi, Malfurion. La flamme de la vengeance approche !",                5500, ACT_NONE },
        { Acteur::Ysera,     false, "Sans Thrall, la cérémonie ne peut continuer...",                                                4500, ACT_NONE },
        { Acteur::Aggra,     true,  "Non ! Je ne l'abandonnerai pas. Où qu'il soit, je le retrouverai !",                             5000, ACT_NONE },
    };
}

using namespace LiensElementaires;

// 54306 « Intro Scene Quest Credit » : metteur en scène personnel et invisible de la cérémonie
struct npc_azimov_eb_ceremonie : public ScriptedAI
{
    npc_azimov_eb_ceremonie(Creature* creature) : ScriptedAI(creature), _line(0) { }

    void IsSummonedBy(Unit* summoner) override
    {
        if (summoner->GetTypeId() != TYPEID_PLAYER)
            return;
        Player* player = summoner->ToPlayer();
        _playerGuid = player->GetGUID();

        me->SetDisplayId(DISPLAY_INVISIBLE);
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);

        Add(Acteur::Aggra,     SummonPerso(player, NPC_INTRO_AGGRA,       PosIntroAggra,     150000));
        Add(Acteur::Ysera,     SummonPerso(player, NPC_INTRO_YSERA,       PosIntroYsera,     150000));
        Add(Acteur::Malfurion, SummonPerso(player, NPC_INTRO_MALFURION,   PosIntroMalfurion, 150000));
        Add(Acteur::Nozdormu,  SummonPerso(player, NPC_INTRO_NOZDORMU,    PosIntroNozdormu,  150000));
        Add(Acteur::Kalecgos,  SummonPerso(player, NPC_INTRO_KALECGOS,    PosIntroKalecgos,  150000));
        Add(Acteur::Alex,      SummonPerso(player, NPC_INTRO_ALEXSTRASZA, PosIntroAlex,      150000));

        _events.ScheduleEvent(1, 3000);
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);
        while (uint32 ev = _events.ExecuteEvent())
        {
            Player* player = ObjectAccessor::GetPlayer(*me, _playerGuid);
            if (!player || !QueteEnCours(player, QUEST_SOMMET_NORDRASSIL) || player->GetDistance(me) > 120.0f)
            {
                Fin(false);
                return;
            }

            if (ev == 2)
            {
                player->KilledMonsterCredit(NPC_INTRO_CREDIT);
                Fin(true);
                return;
            }

            if (_line >= std::size(Ceremonie))
            {
                _events.ScheduleEvent(2, 2000);
                continue;
            }

            Replique const& r = Ceremonie[_line++];
            Action(player, r.action);
            if (Creature* who = Get(player, r.who))
            {
                std::string text = r.text;
                size_t p = text.find("$n");
                if (p != std::string::npos)
                    text.replace(p, 2, player->GetName());
                if (r.yell)
                    who->Yell(text, LANG_UNIVERSAL, player);
                else
                    who->Say(text, LANG_UNIVERSAL, player);
            }
            _events.ScheduleEvent(1, r.delayAfter);
        }
    }

private:
    void Add(Acteur a, TempSummon* s)
    {
        if (s)
            _actors.push_back({ a, s->GetGUID() });
    }

    Creature* Get(Player* player, Acteur a)
    {
        if (a == Acteur::Thrall)
            return me->FindNearestCreature(NPC_THRALL_NORDRASSIL, 80.0f);
        for (auto const& p : _actors)
            if (p.first == a)
                return ObjectAccessor::GetCreature(*me, p.second);
        (void)player;
        return nullptr;
    }

    void Action(Player* player, uint8 action)
    {
        switch (action)
        {
            case ACT_ATTAQUE:
                Add(Acteur::Inconnu, SummonPerso(player, NPC_INTRO_INCONNU, PosIntroInconnu, 60000));
                Add(Acteur::Fandral, SummonPerso(player, NPC_INTRO_FANDRAL, PosIntroFandral, 60000));
                for (int i = 0; i < 3; ++i)
                {
                    Position p = PosIntroInconnu;
                    p.m_positionX += 4.0f - 4.0f * i;
                    p.m_positionY += 6.0f;
                    Add(Acteur::Action, SummonPerso(player, NPC_INTRO_DRUIDE_FLAMME, p, 60000));
                }
                break;
            case ACT_ECLATEMENT:
            {
                struct { uint32 entry; Position pos; uint32 aura; } const esprits[] =
                {
                    { NPC_THRALL_AIR,   PosIntroAir,   SPELL_THRALL_AIR_AURA },
                    { NPC_THRALL_EAU,   PosIntroEau,   SPELL_THRALL_EAU_AURA },
                    { NPC_THRALL_TERRE, PosIntroTerre, 0 },
                    { NPC_THRALL_FEU,   PosIntroFeu,   SPELL_THRALL_FEU_AURA },
                };
                for (auto const& e : esprits)
                    if (TempSummon* s = SummonPerso(player, e.entry, e.pos, 30000))
                    {
                        if (e.aura)
                            s->AddAura(e.aura, s);
                        _spirits.push_back(s->GetGUID());
                    }
                break;
            }
            case ACT_ENVOL:
            {
                float angle = 0.0f;
                for (ObjectGuid const& g : _spirits)
                    if (Creature* s = ObjectAccessor::GetCreature(*me, g))
                    {
                        s->SetDisableGravity(true);
                        s->SetCanFly(true);
                        s->GetMotionMaster()->MovePoint(1, s->GetPositionX() + 40.0f * std::cos(angle),
                            s->GetPositionY() + 40.0f * std::sin(angle), s->GetPositionZ() + 60.0f, false);
                        s->DespawnOrUnsummon(8000);
                        angle += float(M_PI) / 2.0f;
                    }
                for (auto const& p : _actors)
                    if (p.first == Acteur::Inconnu || p.first == Acteur::Action)
                        if (Creature* c = ObjectAccessor::GetCreature(*me, p.second))
                            c->DespawnOrUnsummon(3000);
                break;
            }
            default:
                break;
        }
    }

    void Fin(bool /*reussi*/)
    {
        _events.Reset();
        for (auto const& p : _actors)
            if (Creature* c = ObjectAccessor::GetCreature(*me, p.second))
                c->DespawnOrUnsummon(5000);
        for (ObjectGuid const& g : _spirits)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                c->DespawnOrUnsummon(5000);
        _actors.clear();
        _spirits.clear();
        me->DespawnOrUnsummon(6000);
    }

    EventMap _events;
    ObjectGuid _playerGuid;
    size_t _line;
    std::vector<std::pair<Acteur, ObjectGuid>> _actors;
    std::vector<ObjectGuid> _spirits;
};

// 54313 Thrall (Nordrassil) : lance la cérémonie à l'acceptation de 29326
struct npc_azimov_eb_thrall_nordrassil : public ScriptedAI
{
    npc_azimov_eb_thrall_nordrassil(Creature* creature) : ScriptedAI(creature) { }

    void QuestAccept(Player* player, Quest const* quest) override
    {
        if (quest->GetQuestId() == QUEST_SOMMET_NORDRASSIL)
            LancerCeremonie(player);
    }

    bool GossipHello(Player* player) override
    {
        player->PrepareQuestMenu(me->GetGUID());
        if (QueteEnCours(player, QUEST_SOMMET_NORDRASSIL))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Je suis prêt. Que la cérémonie commence.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 1);
        SendGossipMenuFor(player, player->GetGossipTextId(me), me);
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
        CloseGossipMenuFor(player);
        if (action == GOSSIP_ACTION_INFO_DEF + 1 && QueteEnCours(player, QUEST_SOMMET_NORDRASSIL))
            LancerCeremonie(player);
        return true;
    }

private:
    void LancerCeremonie(Player* player)
    {
        // une seule cérémonie à la fois par joueur
        std::list<Creature*> deja;
        player->GetCreatureListWithEntryInGrid(deja, NPC_INTRO_CREDIT, 150.0f);
        for (Creature* c : deja)
            if (c->GetPrivateObjectOwner() == player->GetGUID())
                return;
        player->SummonCreature(NPC_INTRO_CREDIT, me->GetPosition(), TEMPSUMMON_TIMED_DESPAWN, 180000, 0, player->GetGUID());
    }
};

// 54312 Aggra (Nordrassil) : Des vents violents -> falaise du Vent du Sud, auprès de Cyclonas
struct npc_azimov_eb_aggra_nordrassil : public ScriptedAI
{
    npc_azimov_eb_aggra_nordrassil(Creature* creature) : ScriptedAI(creature) { }

    bool GossipHello(Player* player) override
    {
        player->PrepareQuestMenu(me->GetGUID());
        if (QueteEnCours(player, QUEST_VENTS_VIOLENTS))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Aggra, je suis prêt. Emmène-moi en Uldum.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 1);
        SendGossipMenuFor(player, player->GetGossipTextId(me), me);
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
        CloseGossipMenuFor(player);
        if (action == GOSSIP_ACTION_INFO_DEF + 1 && QueteEnCours(player, QUEST_VENTS_VIOLENTS))
        {
            me->Say("Le premier fragment de son esprit est prisonnier des vents. Cyclonas nous attend.", LANG_UNIVERSAL, player);
            TeleportSol(player, PosFalaiseVentSud);
        }
        return true;
    }
};

// 53524 Cyclonas : Doute -> plateforme de l'esprit de l'air
struct npc_azimov_eb_cyclonas : public ScriptedAI
{
    npc_azimov_eb_cyclonas(Creature* creature) : ScriptedAI(creature) { }

    bool GossipHello(Player* player) override
    {
        player->PrepareQuestMenu(me->GetGUID());
        if (QueteEnCours(player, QUEST_DOUTE))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Je suis prêt, élémentaire. Emmène-moi auprès de Thrall.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 1);
        SendGossipMenuFor(player, player->GetGossipTextId(me), me);
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
        CloseGossipMenuFor(player);
        if (action == GOSSIP_ACTION_INFO_DEF + 1 && QueteEnCours(player, QUEST_DOUTE))
        {
            me->Say("Les vents te porteront, mortel. Ne tombe pas.", LANG_UNIVERSAL, player);
            TeleportSol(player, PosPlateformeArrivee);
            DemarrerDoute(player);
        }
        return true;
    }

    static void DemarrerDoute(Player* player)
    {
        std::list<Creature*> deja;
        player->GetCreatureListWithEntryInGrid(deja, NPC_CONTROLEUR_ULDUM, 400.0f);
        for (Creature* c : deja)
            if (c->GetPrivateObjectOwner() == player->GetGUID())
                c->DespawnOrUnsummon();
        player->SummonCreature(NPC_CONTROLEUR_ULDUM, PosPlateformeCentre, TEMPSUMMON_MANUAL_DESPAWN, 0, 0, player->GetGUID());
    }
};

// 53525 contrôleur (personnel, invisible) : barre de progression, dialogue, échec, réussite
struct npc_azimov_eb_controleur_uldum : public ScriptedAI
{
    npc_azimov_eb_controleur_uldum(Creature* creature) : ScriptedAI(creature), _palier(0), _fin(false), _finLine(0) { }

    void IsSummonedBy(Unit* summoner) override
    {
        if (summoner->GetTypeId() != TYPEID_PLAYER)
            return;
        Player* player = summoner->ToPlayer();
        _playerGuid = player->GetGUID();

        me->SetDisplayId(DISPLAY_INVISIBLE);
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);

        player->RemoveAurasDueToSpell(SPELL_ULDUM_POWER_BAR);
        player->AddAura(SPELL_ULDUM_POWER_BAR, player);
        player->AddAura(SPELL_ULDUM_SKYBOX, player);
        if (player->GetMaxPower(POWER_ALTERNATE_POWER) == 0)
            player->SetMaxPower(POWER_ALTERNATE_POWER, 100);
        player->SetPower(POWER_ALTERNATE_POWER, 0);

        _events.ScheduleEvent(1, 1000);   // surveillance
        _events.ScheduleEvent(2, 2500);   // première réplique
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);
        while (uint32 ev = _events.ExecuteEvent())
        {
            Player* player = ObjectAccessor::GetPlayer(*me, _playerGuid);
            if (!player || !player->IsInWorld())
            {
                me->DespawnOrUnsummon();
                return;
            }

            switch (ev)
            {
                case 1:   // surveillance
                {
                    if (_fin)
                        break;
                    bool dehors = !player->IsAlive() || player->GetMapId() != me->GetMapId()
                        || player->GetExactDist2d(&PosPlateformeCentre) > PLATEFORME_RAYON || player->GetPositionZ() < PLATEFORME_Z_MIN;
                    if (dehors || !QueteEnCours(player, QUEST_DOUTE))
                    {
                        if (dehors && QueteEnCours(player, QUEST_DOUTE))
                            ChatHandlerMessage(player, "|cffff8000Le lien avec l'esprit de Thrall s'est rompu. Retournez voir Cyclonas pour recommencer.|r");
                        Nettoyer(player);
                        return;
                    }
                    uint32 cur = player->GetPower(POWER_ALTERNATE_POWER);
                    uint32 max = std::max<uint32>(1, player->GetMaxPower(POWER_ALTERNATE_POWER));
                    uint32 pct = cur * 100 / max;
                    if (pct >= 100)
                    {
                        _fin = true;
                        _events.ScheduleEvent(3, 1000);
                        break;
                    }
                    // répliques de Thrall à 25 / 50 / 75 %
                    static char const* const paliers[] =
                    {
                        "Ces doutes... ils me hurlent que j'ai échoué. Que je ne suis pas digne de guider qui que ce soit.",
                        "Le vent ne m'écoute plus... Suis-je encore un chaman ?",
                        "Aggra... je t'entends. Ta voix porte plus loin que la tempête.",
                    };
                    uint32 palier = pct / 25;
                    if (palier > _palier && palier <= 3)
                    {
                        _palier = palier;
                        if (Creature* thrall = me->FindNearestCreature(NPC_THRALL_ULDUM, 60.0f))
                            thrall->Say(paliers[palier - 1], LANG_UNIVERSAL, player);
                    }
                    _events.ScheduleEvent(1, 1000);
                    break;
                }
                case 2:
                    if (Creature* aggra = Aggra(player))
                        aggra->Yell("Go'el ! Ces élémentaires se nourrissent de tes doutes. " + player->GetName() + ", abats-les, libère-le !", LANG_UNIVERSAL, player);
                    break;
                case 3:   // dialogue final
                {
                    static struct { bool thrall; char const* text; uint32 delay; } const finale[] =
                    {
                        { false, "Go'el, regarde-moi. Tu n'es pas seul, tu ne l'as jamais été.",                 5000 },
                        { true,  "Aggra... Tu as raison. Le doute est un vent qui passe. Je suis toujours là.",   5000 },
                        { false, "Alors reviens-moi. Un fragment à la fois, s'il le faut.",                      4500 },
                        { true,  "Qu'est-ce que... de l'eau ?",                                                  3000 },
                    };
                    if (_finLine < std::size(finale))
                    {
                        auto const& l = finale[_finLine++];
                        if (l.thrall)
                        {
                            if (Creature* thrall = me->FindNearestCreature(NPC_THRALL_ULDUM, 60.0f))
                                thrall->Say(l.text, LANG_UNIVERSAL, player);
                        }
                        else if (Creature* aggra = Aggra(player))
                            aggra->Say(l.text, LANG_UNIVERSAL, player);
                        if (_finLine == 2)
                            if (Creature* thrall = me->FindNearestCreature(NPC_THRALL_ULDUM, 60.0f))
                                thrall->CastSpell(thrall, SPELL_ULDUM_EXPLOSION, true);
                        _events.ScheduleEvent(3, l.delay);
                    }
                    else
                    {
                        if (QueteEnCours(player, QUEST_DOUTE))
                            player->KilledMonsterCredit(NPC_THRALL_ULDUM);
                        Nettoyer(player);
                        return;
                    }
                    break;
                }
            }
        }
    }

    // appelé par le PlayerScript à chaque monstre tué par le joueur
    static void Progres(Player* player, Creature* killed)
    {
        if (!player->HasAura(SPELL_ULDUM_POWER_BAR) || !QueteEnCours(player, QUEST_DOUTE))
            return;
        if (killed->GetExactDist2d(&PosPlateformeCentre) > PLATEFORME_RAYON + 10.0f)
            return;
        uint32 gain = 0;
        if (killed->GetEntry() == NPC_ESSENCE_DOUTE)
            gain = 5;
        else if (killed->GetEntry() == NPC_OMBRE_DOUTE)
            gain = 15;
        if (!gain)
            return;
        uint32 max = std::max<uint32>(1, player->GetMaxPower(POWER_ALTERNATE_POWER));
        uint32 cur = player->GetPower(POWER_ALTERNATE_POWER);
        player->SetPower(POWER_ALTERNATE_POWER, std::min<uint32>(max, cur + gain * max / 100));
    }

private:
    static void ChatHandlerMessage(Player* player, char const* text)
    {
        ChatHandler(player->GetSession()).SendSysMessage(text);
    }

    Creature* Aggra(Player* player)
    {
        if (Creature* a = me->FindNearestCreature(NPC_AGGRA_ULDUM, 80.0f))
            return a;
        if (Creature* a = ObjectAccessor::GetCreature(*me, _aggraGuid))
            return a;
        Position p = PosPlateformeCentre;
        p.m_positionX -= 4.0f;
        p.m_positionZ = 636.0f;
        if (TempSummon* s = SummonPerso(player, NPC_AGGRA_ULDUM_SCENE, p, 600000))
        {
            _aggraGuid = s->GetGUID();
            return s;
        }
        return nullptr;
    }

    void Nettoyer(Player* player)
    {
        _events.Reset();
        player->RemoveAurasDueToSpell(SPELL_ULDUM_POWER_BAR);
        player->RemoveAurasDueToSpell(SPELL_ULDUM_SKYBOX);
        player->SetPower(POWER_ALTERNATE_POWER, 0);
        if (Creature* a = ObjectAccessor::GetCreature(*me, _aggraGuid))
            a->DespawnOrUnsummon(3000);
        me->DespawnOrUnsummon(500);
    }

    EventMap _events;
    ObjectGuid _playerGuid;
    ObjectGuid _aggraGuid;
    uint32 _palier;
    bool _fin;
    size_t _finLine;
};


// =====================================================================================================
// Partie 2 : Vashj'ir — 29336 Marées cajoleuses, 29328 Désir
// =====================================================================================================
namespace LiensElementaires
{
    constexpr uint32 QUEST_MAREES             = 29336;
    constexpr uint32 QUEST_DESIR              = 29328;

    constexpr uint32 NPC_HYDRIUS              = 53677;
    constexpr uint32 NPC_HYDRIUS_SCENE        = 53678;
    constexpr uint32 NPC_AGGRA_ABIME          = 53652;
    constexpr uint32 NPC_CONTROLEUR_VASHJIR   = 53655;   // aussi l'objectif 1 de 29328
    constexpr uint32 NPC_AGGRA_BULLE          = 53670;   // aussi l'objectif 2 de 29328
    constexpr uint32 NPC_MAREE_DESIR          = 53646;   // Tides of Longing
    constexpr uint32 NPC_VORTEX_DESIR         = 53647;   // Vortex of Longing (élite)
    constexpr uint32 NPC_VISION_A_THRALL      = 53657;
    constexpr uint32 NPC_VISION_A_VARIAN      = 53660;
    constexpr uint32 NPC_VISION_A_DOOMHAMMER  = 53669;
    constexpr uint32 NPC_VISION_B_THRALL      = 53663;
    constexpr uint32 NPC_VISION_B_AGGRA       = 53664;
    constexpr uint32 NPC_VISION_C_THRALL      = 53667;
    constexpr uint32 NPC_VISION_C_AGGRA       = 53668;
    constexpr uint32 NPC_VISION_C_ENFANT_1    = 53665;
    constexpr uint32 NPC_VISION_C_ENFANT_2    = 53666;
    constexpr uint32 NPC_THRALL_EAU_FINAL     = 53676;

    constexpr uint32 SPELL_VASHJIR_POWER_BAR  = 99642;   // barre 69
    constexpr uint32 SPELL_VASHJIR_REVE       = 99698;   // effet d'écran pendant les visions

    // Brèche abyssale (TDB : World Trigger du tourbillon, points des sorts 99661-99703)
    Position const PosTourbillon      = { -5702.10f, 5354.50f, -1210.0f, 0.0f };
    Position const PosAggraAbime      = { -5835.42f, 5388.52f, -1213.07f, 6.03f };   // 99697
    Position const PosArriveeAbime    = { -5848.0f,  5392.0f,  -1214.0f,  6.03f };
    Position const PosVisionGauche    = { -5701.55f, 5329.55f, -1210.0f, 1.57f };   // Thrall des visions
    Position const PosVisionDroite    = { -5702.00f, 5398.45f, -1210.0f, 4.71f };   // second acteur
    Position const PosVisionMilieu    = { -5702.00f, 5373.45f, -1210.0f, 4.71f };   // Doomhammer / enfants
    Position const PosThrallEauFinal  = { -5731.22f, 5370.68f, -1235.65f, 3.0f };   // 99701
    Position const PosHydriusFinal    = { -5900.0f,  5398.60f, -1200.95f, 6.1f };   // 99703
    constexpr float ABIME_RAYON = 260.0f;
    constexpr float ABIME_Z_MIN = -1320.0f;

    TempSummon* SummonFlottant(Player* player, uint32 entry, Position const& pos, uint32 despawnMs)
    {
        TempSummon* s = player->SummonCreature(entry, pos, TEMPSUMMON_TIMED_DESPAWN, despawnMs, 0, player->GetGUID());
        if (s)
        {
            s->SetReactState(REACT_PASSIVE);
            s->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
            s->SetDisableGravity(true);
            s->SetSwim(true);
            s->SetHomePosition(s->GetPosition());
        }
        return s;
    }

    void Parler(Creature* c, Player* player, char const* text, bool yell = false)
    {
        if (!c)
            return;
        std::string t = text;
        size_t p = t.find("$n");
        if (p != std::string::npos)
            t.replace(p, 2, player->GetName());
        if (yell)
            c->Yell(t, LANG_UNIVERSAL, player);
        else
            c->Say(t, LANG_UNIVERSAL, player);
    }

    bool ControleurActif(Player* player, uint32 entry)
    {
        std::list<Creature*> l;
        player->GetCreatureListWithEntryInGrid(l, entry, 500.0f);
        for (Creature* c : l)
            if (c->GetPrivateObjectOwner() == player->GetGUID() && c->IsAlive())
                return true;
        return false;
    }
}

// 53519 Aggra (Uldum, Terrasse des Nuages) : Marées cajoleuses -> Brèche abyssale
struct npc_azimov_eb_aggra_uldum : public ScriptedAI
{
    npc_azimov_eb_aggra_uldum(Creature* creature) : ScriptedAI(creature) { }

    bool GossipHello(Player* player) override
    {
        player->PrepareQuestMenu(me->GetGUID());
        if (QueteEnCours(player, QUEST_MAREES))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Aggra, je suis prêt à rejoindre la Brèche abyssale.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 1);
        SendGossipMenuFor(player, player->GetGossipTextId(me), me);
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
        CloseGossipMenuFor(player);
        if (action == GOSSIP_ACTION_INFO_DEF + 1 && QueteEnCours(player, QUEST_MAREES))
        {
            Parler(me, player, "Go'el nous attend au fond de l'océan. Accroche-toi, $n.");
            player->TeleportTo(0, PosArriveeAbime.GetPositionX(), PosArriveeAbime.GetPositionY(), PosArriveeAbime.GetPositionZ(), PosArriveeAbime.GetOrientation());
        }
        return true;
    }
};

// 53677 Hydrius : dialogue quand on lui rend Marées cajoleuses
struct npc_azimov_eb_hydrius : public ScriptedAI
{
    npc_azimov_eb_hydrius(Creature* creature) : ScriptedAI(creature), _step(0) { }

    void QuestReward(Player* player, Quest const* quest, uint32 /*opt*/) override
    {
        if (quest->GetQuestId() != QUEST_MAREES)
            return;
        _playerGuid = player->GetGUID();
        _step = 0;
        _events.Reset();
        _events.ScheduleEvent(1, 1000);
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);
        while (_events.ExecuteEvent())
        {
            Player* player = ObjectAccessor::GetPlayer(*me, _playerGuid);
            if (!player)
                return;
            Creature* aggra = me->FindNearestCreature(NPC_AGGRA_ABIME, 60.0f);
            switch (_step++)
            {
                case 0: Parler(me, player, "Je sais pourquoi vous êtes venus. Votre chaman, Go'el, s'est perdu dans les profondeurs obscures."); _events.ScheduleEvent(1, 5500); break;
                case 1: Parler(me, player, "Ce qui reste de lui ne fait plus que dévorer, comme l'abîme lui-même."); _events.ScheduleEvent(1, 5000); break;
                case 2: Parler(aggra, player, "Non... L'océan ne l'aura pas. Pas tant que je respire."); _events.ScheduleEvent(1, 4500); break;
                case 3: Parler(me, player, "Alors hâtez-vous. Ragnaros n'est pas plus mon ami que le vôtre."); break;
                default: break;
            }
        }
    }

private:
    EventMap _events;
    ObjectGuid _playerGuid;
    uint32 _step;
};

bool AggraAbimeOptionTerre(Player* player, Creature* me, bool select, uint32 action);

// 53652 Aggra (Brèche abyssale) : lance Désir à l'acceptation ; option pour recommencer
struct npc_azimov_eb_aggra_abime : public ScriptedAI
{
    npc_azimov_eb_aggra_abime(Creature* creature) : ScriptedAI(creature) { }

    void QuestAccept(Player* player, Quest const* quest) override
    {
        if (quest->GetQuestId() == QUEST_DESIR)
            Lancer(player);
    }

    bool GossipHello(Player* player) override
    {
        player->PrepareQuestMenu(me->GetGUID());
        if (QueteEnCours(player, QUEST_DESIR) && !ControleurActif(player, NPC_CONTROLEUR_VASHJIR))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Aggra, je suis prêt. Allons chercher Go'el.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 1);
        AggraAbimeOptionTerre(player, me, false, 0);
        SendGossipMenuFor(player, player->GetGossipTextId(me), me);
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
        CloseGossipMenuFor(player);
        if (action == GOSSIP_ACTION_INFO_DEF + 1 && QueteEnCours(player, QUEST_DESIR))
            Lancer(player);
        AggraAbimeOptionTerre(player, me, true, action);
        return true;
    }

    static void Lancer(Player* player)
    {
        if (ControleurActif(player, NPC_CONTROLEUR_VASHJIR))
            return;
        player->SummonCreature(NPC_CONTROLEUR_VASHJIR, PosTourbillon, TEMPSUMMON_MANUAL_DESPAWN, 0, 0, player->GetGUID());
    }
};

// 53655 contrôleur (personnel, invisible) : barre 69, visions, puis Aggra dans sa bulle
struct npc_azimov_eb_controleur_vashjir : public ScriptedAI
{
    enum Phase : uint8 { PHASE_THRALL = 1, PHASE_AGGRA, PHASE_FIN };
    enum Ev : uint32 { EV_SURVEILLE = 1, EV_VISION, EV_BULLE, EV_DERIVE, EV_FINALE };

    npc_azimov_eb_controleur_vashjir(Creature* creature) : ScriptedAI(creature),
        _phase(PHASE_THRALL), _vision(0), _visionLine(0), _visionEnCours(false), _finLine(0) { }

    void IsSummonedBy(Unit* summoner) override
    {
        if (summoner->GetTypeId() != TYPEID_PLAYER)
            return;
        Player* player = summoner->ToPlayer();
        _playerGuid = player->GetGUID();

        me->SetDisplayId(DISPLAY_INVISIBLE);
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
        me->SetDisableGravity(true);

        if (player->GetReqKillOrCastCurrentCount(QUEST_DESIR, NPC_CONTROLEUR_VASHJIR) >= 1)
        {
            _phase = PHASE_AGGRA;     // la part de Thrall est déjà faite : directement la bulle
            _events.ScheduleEvent(EV_BULLE, 2000);
        }
        else
        {
            player->RemoveAurasDueToSpell(SPELL_VASHJIR_POWER_BAR);
            player->AddAura(SPELL_VASHJIR_POWER_BAR, player);
            if (player->GetMaxPower(POWER_ALTERNATE_POWER) == 0)
                player->SetMaxPower(POWER_ALTERNATE_POWER, 100);
            player->SetPower(POWER_ALTERNATE_POWER, 0);
            if (Creature* aggra = player->FindNearestCreature(NPC_AGGRA_ABIME, 80.0f))
                Parler(aggra, player, "Go'el ! Ces marées se repaissent de tes désirs. $n, repousse-les !", true);
        }
        _events.ScheduleEvent(EV_SURVEILLE, 1000);
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);
        while (uint32 ev = _events.ExecuteEvent())
        {
            Player* player = ObjectAccessor::GetPlayer(*me, _playerGuid);
            if (!player || !player->IsInWorld())
            {
                Nettoyer(nullptr);
                return;
            }
            switch (ev)
            {
                case EV_SURVEILLE: Surveiller(player); break;
                case EV_VISION:    Vision(player); break;
                case EV_BULLE:     Bulle(player); break;
                case EV_DERIVE:    Derive(player); break;
                case EV_FINALE:    Finale(player); break;
            }
            if (!me->IsInWorld() || _phase == 0)
                return;
        }
    }

    // appelé par la bulle quand le joueur la touche
    void AggraLiberee(Player* player)
    {
        if (_phase != PHASE_AGGRA)
            return;
        _phase = PHASE_FIN;
        _events.CancelEvent(EV_DERIVE);
        if (Creature* aggra = ObjectAccessor::GetCreature(*me, _bulleGuid))
        {
            aggra->RemoveFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
            aggra->GetMotionMaster()->Clear();
            aggra->GetMotionMaster()->MovePoint(2, PosAggraAbime, false);
            Parler(aggra, player, "Merci, $n ! J'ai cru que l'abîme allait m'engloutir.");
        }
        if (QueteEnCours(player, QUEST_DESIR))
            player->KilledMonsterCredit(NPC_AGGRA_BULLE);
        _finLine = 0;
        _events.ScheduleEvent(EV_FINALE, 6000);
    }

    // appelé par le PlayerScript
    static void Progres(Player* player, Creature* killed)
    {
        if (!player->HasAura(SPELL_VASHJIR_POWER_BAR) || !QueteEnCours(player, QUEST_DESIR))
            return;
        if (killed->GetExactDist2d(&PosTourbillon) > ABIME_RAYON + 20.0f)
            return;
        uint32 gain = killed->GetEntry() == NPC_MAREE_DESIR ? 5 : (killed->GetEntry() == NPC_VORTEX_DESIR ? 15 : 0);
        if (!gain)
            return;
        uint32 max = std::max<uint32>(1, player->GetMaxPower(POWER_ALTERNATE_POWER));
        player->SetPower(POWER_ALTERNATE_POWER, std::min<uint32>(max, player->GetPower(POWER_ALTERNATE_POWER) + gain * max / 100));
    }

private:
    bool Dehors(Player* player) const
    {
        return !player->IsAlive() || player->GetMapId() != me->GetMapId()
            || player->GetExactDist2d(&PosTourbillon) > ABIME_RAYON || player->GetPositionZ() < ABIME_Z_MIN;
    }

    void Surveiller(Player* player)
    {
        if (!QueteEnCours(player, QUEST_DESIR) || (Dehors(player) && _phase != PHASE_FIN))
        {
            if (QueteEnCours(player, QUEST_DESIR))
                ChatHandler(player->GetSession()).SendSysMessage("|cffff8000Le lien avec l'esprit de Thrall s'est rompu. Parlez à Aggra à la Brèche abyssale pour recommencer.|r");
            Nettoyer(player);
            return;
        }
        if (_phase == PHASE_THRALL && !_visionEnCours)
        {
            uint32 max = std::max<uint32>(1, player->GetMaxPower(POWER_ALTERNATE_POWER));
            uint32 pct = player->GetPower(POWER_ALTERNATE_POWER) * 100 / max;
            if (_vision < 3 && pct >= uint32(_vision + 1) * 25)
            {
                _visionEnCours = true;
                _visionLine = 0;
                ++_vision;
                player->AddAura(SPELL_VASHJIR_REVE, player);
                _events.ScheduleEvent(EV_VISION, 500);
            }
            else if (pct >= 100 && _vision >= 3)
            {
                player->RemoveAurasDueToSpell(SPELL_VASHJIR_POWER_BAR);
                player->SetPower(POWER_ALTERNATE_POWER, 0);
                player->KilledMonsterCredit(NPC_CONTROLEUR_VASHJIR);
                if (Creature* aggra = player->FindNearestCreature(NPC_AGGRA_ABIME, 120.0f))
                    Parler(aggra, player, "Je le sens, il revient ! Non... le courant... il m'emporte !", true);
                _phase = PHASE_AGGRA;
                _events.ScheduleEvent(EV_BULLE, 3000);
            }
        }
        _events.ScheduleEvent(EV_SURVEILLE, 1000);
    }

    struct VisionLine { uint8 acteur; char const* text; uint32 delay; };   // acteur : 0 = Thrall, 1 = second, 2 = troisième

    void Vision(Player* player)
    {
        static VisionLine const visionA[] =
        {
            { 2, "Prends mon armure et mon marteau, Thrall. Désormais, c'est toi qui mènes notre peuple.", 6000 },
            { 1, "Toujours ta Horde, orc. Toujours tes guerres. Quand cela finira-t-il ?",                5500 },
            { 0, "Je n'ai jamais voulu de ce fardeau... Je voulais seulement la paix.",                   5000 },
        };
        static VisionLine const visionB[] =
        {
            { 1, "Pose ce fardeau, Go'el. Tu as assez donné.",                                            5000 },
            { 0, "Une vie simple... loin des trônes et des guerres. Avec toi.",                           5000 },
            { 1, "Alors reste. Rien ne t'oblige à repartir.",                                             4500 },
        };
        static VisionLine const visionC[] =
        {
            { 2, "Père ! Regarde, j'ai appelé le vent !",                                                 4500 },
            { 1, "Il te ressemble, Go'el. Têtu comme toi.",                                               4500 },
            { 0, "Une famille... Est-ce donc cela que je désire au fond de moi ?",                        5000 },
        };
        VisionLine const* lignes = _vision == 1 ? visionA : (_vision == 2 ? visionB : visionC);
        size_t nb = 3;

        if (_visionLine == 0)
        {
            uint32 entries[3];
            if (_vision == 1)      { entries[0] = NPC_VISION_A_THRALL; entries[1] = NPC_VISION_A_VARIAN; entries[2] = NPC_VISION_A_DOOMHAMMER; }
            else if (_vision == 2) { entries[0] = NPC_VISION_B_THRALL; entries[1] = NPC_VISION_B_AGGRA;  entries[2] = 0; }
            else                   { entries[0] = NPC_VISION_C_THRALL; entries[1] = NPC_VISION_C_AGGRA;  entries[2] = NPC_VISION_C_ENFANT_1; }
            Position const* pos[3] = { &PosVisionGauche, &PosVisionDroite, &PosVisionMilieu };
            _acteurs.clear();
            for (int i = 0; i < 3; ++i)
            {
                TempSummon* s = entries[i] ? SummonFlottant(player, entries[i], *pos[i], 40000) : nullptr;
                _acteurs.push_back(s ? s->GetGUID() : ObjectGuid::Empty);
            }
            if (_vision == 3)
            {
                Position p = PosVisionMilieu;
                p.m_positionX += 3.0f;
                if (TempSummon* s = SummonFlottant(player, NPC_VISION_C_ENFANT_2, p, 40000))
                    _extras.push_back(s->GetGUID());
            }
        }

        if (_visionLine < nb)
        {
            VisionLine const& l = lignes[_visionLine++];
            if (l.acteur < _acteurs.size())
                Parler(ObjectAccessor::GetCreature(*me, _acteurs[l.acteur]), player, l.text);
            _events.ScheduleEvent(EV_VISION, l.delay);
            return;
        }

        // fin de la vision
        for (ObjectGuid const& g : _acteurs)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                c->DespawnOrUnsummon(1000);
        for (ObjectGuid const& g : _extras)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                c->DespawnOrUnsummon(1000);
        _acteurs.clear();
        _extras.clear();
        player->RemoveAurasDueToSpell(SPELL_VASHJIR_REVE);
        _visionEnCours = false;
    }

    void Bulle(Player* player)
    {
        if (Creature* old = ObjectAccessor::GetCreature(*me, _bulleGuid))
            old->DespawnOrUnsummon();
        TempSummon* aggra = SummonFlottant(player, NPC_AGGRA_BULLE, PosAggraAbime, 600000);
        if (!aggra)
            return;
        aggra->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE);
        aggra->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP);
        aggra->SetWalk(true);
        _bulleGuid = aggra->GetGUID();
        Parler(aggra, player, "$n ! À l'aide ! Le tourbillon m'entraîne !", true);
        Position cible = PosTourbillon;
        cible.m_positionZ -= 20.0f;
        aggra->GetMotionMaster()->MovePoint(1, cible, false);
        _events.ScheduleEvent(EV_DERIVE, 2000);
    }

    void Derive(Player* player)
    {
        Creature* aggra = ObjectAccessor::GetCreature(*me, _bulleGuid);
        if (!aggra)
        {
            _events.ScheduleEvent(EV_BULLE, 5000);
            return;
        }
        if (aggra->GetExactDist2d(&PosTourbillon) < 12.0f)
        {
            ChatHandler(player->GetSession()).SendSysMessage("|cffff8000Aggra a été aspirée par le tourbillon... Elle reparaît près de la Brèche : libérez-la à temps (clic droit).|r");
            aggra->DespawnOrUnsummon();
            _events.ScheduleEvent(EV_BULLE, 6000);
            return;
        }
        _events.ScheduleEvent(EV_DERIVE, 1000);
    }

    void Finale(Player* player)
    {
        static struct { uint8 qui; char const* text; uint32 delay; } const lignes[] =   // 0 Thrall, 1 Aggra, 2 Hydrius
        {
            { 2, "La mer relâche son emprise. Ce fragment de votre chaman vous appartient de nouveau.",  5500 },
            { 0, "Aggra... Je voulais tout abandonner. Tout, sauf toi.",                                 5000 },
            { 1, "Alors tiens bon, Go'el. Nous n'en avons pas fini.",                                    4500 },
            { 1, "L'air, l'eau... et maintenant la terre ?",                                             4000 },
        };
        if (_finLine == 0)
        {
            if (TempSummon* h = SummonFlottant(player, NPC_HYDRIUS_SCENE, PosHydriusFinal, 40000))
            {
                _extras.push_back(h->GetGUID());
                h->GetMotionMaster()->MovePoint(1, PosAggraAbime.GetPositionX() - 12.0f, PosAggraAbime.GetPositionY() + 4.0f, PosAggraAbime.GetPositionZ() + 3.0f, false);
            }
            if (TempSummon* t = SummonFlottant(player, NPC_THRALL_EAU_FINAL, PosThrallEauFinal, 40000))
            {
                _extras.push_back(t->GetGUID());
                t->AddAura(SPELL_THRALL_EAU_AURA, t);
            }
        }
        if (_finLine < std::size(lignes))
        {
            auto const& l = lignes[_finLine++];
            Creature* who = nullptr;
            for (ObjectGuid const& g : _extras)
                if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                    if ((l.qui == 0 && c->GetEntry() == NPC_THRALL_EAU_FINAL) || (l.qui == 2 && c->GetEntry() == NPC_HYDRIUS_SCENE))
                        who = c;
            if (l.qui == 1)
                who = ObjectAccessor::GetCreature(*me, _bulleGuid);
            Parler(who, player, l.text);
            _events.ScheduleEvent(EV_FINALE, l.delay);
            return;
        }
        Nettoyer(player);
    }

    void Nettoyer(Player* player)
    {
        _events.Reset();
        _phase = Phase(0);
        if (player)
        {
            player->RemoveAurasDueToSpell(SPELL_VASHJIR_POWER_BAR);
            player->RemoveAurasDueToSpell(SPELL_VASHJIR_REVE);
            player->SetPower(POWER_ALTERNATE_POWER, 0);
        }
        for (ObjectGuid const& g : _acteurs)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                c->DespawnOrUnsummon(1000);
        for (ObjectGuid const& g : _extras)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                c->DespawnOrUnsummon(2000);
        if (Creature* c = ObjectAccessor::GetCreature(*me, _bulleGuid))
            c->DespawnOrUnsummon(2000);
        me->DespawnOrUnsummon(500);
    }

    EventMap _events;
    ObjectGuid _playerGuid;
    ObjectGuid _bulleGuid;
    std::vector<ObjectGuid> _acteurs;
    std::vector<ObjectGuid> _extras;
    uint8 _phase;
    uint8 _vision;
    size_t _visionLine;
    bool _visionEnCours;
    size_t _finLine;
};

// 53670 Aggra dans sa bulle (personnelle) : clic droit pour la libérer
struct npc_azimov_eb_aggra_bulle : public ScriptedAI
{
    npc_azimov_eb_aggra_bulle(Creature* creature) : ScriptedAI(creature) { }

    bool GossipHello(Player* player) override
    {
        CloseGossipMenuFor(player);
        if (me->GetPrivateObjectOwner() != player->GetGUID())
            return true;
        std::list<Creature*> l;
        me->GetCreatureListWithEntryInGrid(l, NPC_CONTROLEUR_VASHJIR, 500.0f);
        for (Creature* c : l)
            if (c->GetPrivateObjectOwner() == player->GetGUID())
                if (npc_azimov_eb_controleur_vashjir* ai = CAST_AI(npc_azimov_eb_controleur_vashjir, c->AI()))
                    ai->AggraLiberee(player);
        return true;
    }
};


// =====================================================================================================
// Partie 3 : Le Tréfonds — 29337 Terre constante, 29329 Patience
// =====================================================================================================
namespace LiensElementaires
{
    constexpr uint32 QUEST_TERRE_CONSTANTE    = 29337;
    constexpr uint32 QUEST_PATIENCE           = 29329;

    constexpr uint32 NPC_THERAZANE            = 42465;
    constexpr uint32 NPC_AGGRA_TREFONDS       = 53738;
    constexpr uint32 NPC_CONTROLEUR_THERAZANE = 53824;   // dialogue à la remise de Terre constante
    constexpr uint32 NPC_CONTROLEUR_TREFONDS  = 53744;   // aussi l'objectif de 29329
    constexpr uint32 NPC_THRALL_PIERRE        = 53755;
    constexpr uint32 NPC_AGGRA_BOSQUET        = 53895;
    constexpr uint32 NPC_ELEMENT_PATIENCE     = 53739;
    constexpr uint32 NPC_PIERRE_PATIENCE      = 53894;   // Corestone of Patience (élite)

    constexpr uint32 SPELL_TREFONDS_POWER_BAR = 99961;   // barre 72
    constexpr uint32 SPELL_THRALL_EXPLOSION   = 100004;  // Thrall Explosion (visuel)

    // Trône de Therazane (sort 100335) et bosquets de basalte (Thrall : sort 99983, élémentaires de la TDB)
    Position const PosTroneTherazane  = { 2355.30f, 181.20f, 180.89f, 0.30f };
    Position const PosThrallPierre    = { 1214.46f, -219.41f, 35.79f, 3.30f };
    Position const PosArriveeBosquet  = { 1191.20f, -217.40f, 24.00f, 0.0f };
    Position const PosAggraBosquet    = { 1205.0f,  -214.0f,  30.0f,  6.0f };
    constexpr float BOSQUET_RAYON = 140.0f;
    constexpr float BOSQUET_Z_MIN = -20.0f;

    void TeleportTrefonds(Player* player, Position const& pos)
    {
        if (player->GetMapId() == 646)
            TeleportSol(player, pos);
        else
            player->TeleportTo(646, pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ() + 1.0f, pos.GetOrientation());
    }
}

// 53652 Aggra (Brèche abyssale) : option Terre constante -> Trône de Therazane. Ajoutée au script de la partie 2.
bool AggraAbimeOptionTerre(Player* player, Creature* me, bool select, uint32 action)
{
    if (!select)
    {
        if (QueteEnCours(player, QUEST_TERRE_CONSTANTE))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Aggra, je suis prêt à partir pour le Tréfonds.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 2);
        return false;
    }
    if (action == GOSSIP_ACTION_INFO_DEF + 2 && QueteEnCours(player, QUEST_TERRE_CONSTANTE))
    {
        Parler(me, player, "La Mère de pierre nous attend. Que la terre nous soit favorable.");
        TeleportTrefonds(player, PosTroneTherazane);
        return true;
    }
    return false;
}

// 53824 contrôleur (personnel, invisible) : Therazane accepte d'aider, à la remise de Terre constante
struct npc_azimov_eb_controleur_therazane : public ScriptedAI
{
    npc_azimov_eb_controleur_therazane(Creature* creature) : ScriptedAI(creature), _step(0) { }

    void IsSummonedBy(Unit* summoner) override
    {
        if (summoner->GetTypeId() == TYPEID_PLAYER)
            _playerGuid = summoner->GetGUID();
        me->SetDisplayId(DISPLAY_INVISIBLE);
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
        _events.ScheduleEvent(1, 1500);
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);
        while (_events.ExecuteEvent())
        {
            Player* player = ObjectAccessor::GetPlayer(*me, _playerGuid);
            if (!player)
            {
                me->DespawnOrUnsummon();
                return;
            }
            Creature* therazane = me->FindNearestCreature(NPC_THERAZANE, 80.0f);
            Creature* aggra = me->FindNearestCreature(NPC_AGGRA_TREFONDS, 80.0f);
            switch (_step++)
            {
                case 0: Parler(therazane, player, "Votre chaman s'est fondu dans la pierre de ce monde. Ce qu'il reste de lui dort sous nos pieds."); _events.ScheduleEvent(1, 6000); break;
                case 1: Parler(therazane, player, "La terre est patiente, mais même elle entend le cri d'un cœur qui aime."); _events.ScheduleEvent(1, 5500); break;
                case 2: Parler(therazane, player, "Descendez dans les bosquets de basalte. Je vous ouvrirai le chemin."); _events.ScheduleEvent(1, 5000); break;
                case 3: Parler(aggra, player, "Il est juste en dessous... Go'el, j'arrive."); _events.ScheduleEvent(1, 3000); break;
                default: me->DespawnOrUnsummon(); return;
            }
        }
    }

private:
    EventMap _events;
    ObjectGuid _playerGuid;
    uint32 _step;
};

bool AggraTrefondsOptionFeu(Player* player, Creature* me, bool select, uint32 action);

// 53738 Aggra (Trône de Therazane) : Patience -> bosquets de basalte
struct npc_azimov_eb_aggra_trefonds : public ScriptedAI
{
    npc_azimov_eb_aggra_trefonds(Creature* creature) : ScriptedAI(creature) { }

    void QuestAccept(Player* player, Quest const* quest) override
    {
        if (quest->GetQuestId() == QUEST_PATIENCE)
            Parler(me, player, "Avec la bénédiction de la Mère de pierre, je peux nous mener jusqu'à lui. Dis-moi quand tu es prêt, $n.");
    }

    bool GossipHello(Player* player) override
    {
        player->PrepareQuestMenu(me->GetGUID());
        if (QueteEnCours(player, QUEST_PATIENCE) && !ControleurActif(player, NPC_CONTROLEUR_TREFONDS))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Aggra, je suis prêt. Allons rejoindre Thrall.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 1);
        AggraTrefondsOptionFeu(player, me, false, 0);
        SendGossipMenuFor(player, player->GetGossipTextId(me), me);
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
        CloseGossipMenuFor(player);
        if (action == GOSSIP_ACTION_INFO_DEF + 1 && QueteEnCours(player, QUEST_PATIENCE) && !ControleurActif(player, NPC_CONTROLEUR_TREFONDS))
        {
            TeleportTrefonds(player, PosArriveeBosquet);
            player->SummonCreature(NPC_CONTROLEUR_TREFONDS, PosThrallPierre, TEMPSUMMON_MANUAL_DESPAWN, 0, 0, player->GetGUID());
        }
        AggraTrefondsOptionFeu(player, me, true, action);
        return true;
    }
};

// 53744 contrôleur (personnel, invisible) : barre 72, Thrall prisonnier de la pierre, Aggra
struct npc_azimov_eb_controleur_trefonds : public ScriptedAI
{
    npc_azimov_eb_controleur_trefonds(Creature* creature) : ScriptedAI(creature), _palier(0), _fin(false), _finLine(0), _patient(0) { }

    void IsSummonedBy(Unit* summoner) override
    {
        if (summoner->GetTypeId() != TYPEID_PLAYER)
            return;
        Player* player = summoner->ToPlayer();
        _playerGuid = player->GetGUID();

        me->SetDisplayId(DISPLAY_INVISIBLE);
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);

        if (TempSummon* t = SummonPerso(player, NPC_THRALL_PIERRE, PosThrallPierre, 1800000))
        {
            t->SetControlled(true, UNIT_STATE_ROOT);
            _thrallGuid = t->GetGUID();
        }
        if (TempSummon* a = SummonPerso(player, NPC_AGGRA_BOSQUET, PosAggraBosquet, 1800000))
        {
            a->SetFacingToObject(me);
            _aggraGuid = a->GetGUID();
        }

        player->RemoveAurasDueToSpell(SPELL_TREFONDS_POWER_BAR);
        player->AddAura(SPELL_TREFONDS_POWER_BAR, player);
        if (player->GetMaxPower(POWER_ALTERNATE_POWER) == 0)
            player->SetMaxPower(POWER_ALTERNATE_POWER, 100);
        player->SetPower(POWER_ALTERNATE_POWER, 0);

        _events.ScheduleEvent(1, 1000);    // surveillance
        _events.ScheduleEvent(2, 3000);    // Aggra : début
        _events.ScheduleEvent(4, 15000);   // Thrall : « Nous sommes patients. »
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);
        while (uint32 ev = _events.ExecuteEvent())
        {
            Player* player = ObjectAccessor::GetPlayer(*me, _playerGuid);
            if (!player || !player->IsInWorld())
            {
                Nettoyer(nullptr);
                return;
            }
            Creature* thrall = ObjectAccessor::GetCreature(*me, _thrallGuid);
            Creature* aggra = ObjectAccessor::GetCreature(*me, _aggraGuid);
            switch (ev)
            {
                case 1:
                {
                    if (_fin)
                        break;
                    bool dehors = !player->IsAlive() || player->GetMapId() != me->GetMapId()
                        || player->GetExactDist2d(&PosThrallPierre) > BOSQUET_RAYON || player->GetPositionZ() < BOSQUET_Z_MIN;
                    if (dehors || !QueteEnCours(player, QUEST_PATIENCE))
                    {
                        if (dehors && QueteEnCours(player, QUEST_PATIENCE))
                            ChatHandler(player->GetSession()).SendSysMessage("|cffff8000Le lien avec l'esprit de Thrall s'est rompu. Parlez à Aggra, au Trône de Therazane, pour recommencer.|r");
                        Nettoyer(player);
                        return;
                    }
                    uint32 max = std::max<uint32>(1, player->GetMaxPower(POWER_ALTERNATE_POWER));
                    uint32 pct = player->GetPower(POWER_ALTERNATE_POWER) * 100 / max;
                    if (pct >= 100)
                    {
                        _fin = true;
                        _events.CancelEvent(4);
                        _events.ScheduleEvent(3, 500);
                        break;
                    }
                    static char const* const paliers[] =
                    {
                        "Go'el, tu m'entends ? La pierre ne te gardera pas !",
                        "Nous sommes presque arrivés, $n. Reste encore un peu à mes côtés.",
                        "Go'el ! Écoute ma voix, rien qu'elle !",
                    };
                    uint32 palier = pct / 25;
                    if (palier > _palier && palier <= 3)
                    {
                        _palier = palier;
                        Parler(aggra, player, paliers[palier - 1]);
                    }
                    _events.ScheduleEvent(1, 1000);
                    break;
                }
                case 2:
                    Parler(aggra, player, "Ces élémentaires veulent le garder figé pour toujours. $n, brise-les !", true);
                    break;
                case 4:
                {
                    static char const* const patience[] =
                    {
                        "Nous sommes patients...",
                        "Nous sommes la pierre. Nous attendons.",
                        "Rien ne presse... Nous sommes patients.",
                    };
                    Parler(thrall, player, patience[_patient++ % 3]);
                    _events.ScheduleEvent(4, urand(18000, 25000));
                    break;
                }
                case 3:
                {
                    static struct { bool thrall; bool yell; char const* text; uint32 delay; } const finale[] =
                    {
                        { true,  true,  "MAINTENANT. ÉVEILLE-TOI.",                                           3500 },
                        { true,  false, "Aggra... J'ai entendu ta voix... Elle m'appelait...",                5000 },
                        { false, false, "Tu y es presque, mon amour... Jamais je ne t'abandonnerai !",        5000 },
                        { true,  true,  "Aaaah ! Le feu... Il m'emporte !",                                   3000 },
                        { false, false, "Go'el... Retournons auprès de la Mère de pierre, $n.",               4000 },
                    };
                    if (_finLine < std::size(finale))
                    {
                        auto const& l = finale[_finLine++];
                        if (_finLine == 1 && thrall)
                            thrall->CastSpell(thrall, SPELL_THRALL_EXPLOSION, true);
                        if (_finLine == 4 && thrall)
                        {
                            thrall->AddAura(SPELL_THRALL_FEU_AURA, thrall);
                            thrall->DespawnOrUnsummon(2500);
                        }
                        Parler(l.thrall ? thrall : aggra, player, l.text, l.yell);
                        _events.ScheduleEvent(3, l.delay);
                        break;
                    }
                    if (QueteEnCours(player, QUEST_PATIENCE))
                        player->KilledMonsterCredit(NPC_CONTROLEUR_TREFONDS);
                    Nettoyer(player);
                    TeleportSol(player, PosTroneTherazane);
                    return;
                }
            }
        }
    }

    static void Progres(Player* player, Creature* killed)
    {
        if (!player->HasAura(SPELL_TREFONDS_POWER_BAR) || !QueteEnCours(player, QUEST_PATIENCE))
            return;
        if (killed->GetExactDist2d(&PosThrallPierre) > BOSQUET_RAYON + 20.0f)
            return;
        uint32 gain = killed->GetEntry() == NPC_ELEMENT_PATIENCE ? 5 : (killed->GetEntry() == NPC_PIERRE_PATIENCE ? 15 : 0);
        if (!gain)
            return;
        uint32 max = std::max<uint32>(1, player->GetMaxPower(POWER_ALTERNATE_POWER));
        player->SetPower(POWER_ALTERNATE_POWER, std::min<uint32>(max, player->GetPower(POWER_ALTERNATE_POWER) + gain * max / 100));
    }

private:
    void Nettoyer(Player* player)
    {
        _events.Reset();
        if (player)
        {
            player->RemoveAurasDueToSpell(SPELL_TREFONDS_POWER_BAR);
            player->SetPower(POWER_ALTERNATE_POWER, 0);
        }
        if (Creature* c = ObjectAccessor::GetCreature(*me, _thrallGuid))
            c->DespawnOrUnsummon(2000);
        if (Creature* c = ObjectAccessor::GetCreature(*me, _aggraGuid))
            c->DespawnOrUnsummon(2000);
        me->DespawnOrUnsummon(500);
    }

    EventMap _events;
    ObjectGuid _playerGuid;
    ObjectGuid _thrallGuid;
    ObjectGuid _aggraGuid;
    uint32 _palier;
    bool _fin;
    size_t _finLine;
    uint32 _patient;
};


// =====================================================================================================
// Partie 4 : Les Terres de Feu (carte 861) — 29338 Flamme implacable, 29330 Fureur
// =====================================================================================================
namespace LiensElementaires
{
    constexpr uint32 QUEST_FLAMME_IMPLACABLE  = 29338;
    constexpr uint32 QUEST_FUREUR             = 29330;
    constexpr uint32 QUEST_SERMENT            = 29331;

    constexpr uint32 NPC_AGGRA_FEU            = 54014;   // valideuse de 29338, donneuse de 29330
    constexpr uint32 NPC_CONTROLEUR_FEU       = 53926;   // aussi l'objectif de 29330
    constexpr uint32 NPC_THRALL_FEU_LIE       = 53905;   // Thrall prisonnier des flammes
    constexpr uint32 NPC_TOTEM_FEU            = 53915;
    constexpr uint32 NPC_TOTEM_AIR            = 53916;
    constexpr uint32 NPC_TOTEM_EAU            = 53917;
    constexpr uint32 NPC_TOTEM_TERRE          = 53918;
    constexpr uint32 NPC_GRAINE_FUREUR        = 53928;   // Seed of Fury
    constexpr uint32 NPC_FLAMMES_FUREUR       = 53929;   // Flames of Fury
    constexpr uint32 NPC_THRALL_F_AIR         = 53956;
    constexpr uint32 NPC_THRALL_F_EAU         = 53957;
    constexpr uint32 NPC_THRALL_F_TERRE       = 53958;
    constexpr uint32 NPC_THRALL_F_FEU         = 53959;
    constexpr uint32 NPC_THRALL_F_CHAIR       = 53960;

    constexpr uint32 SPELL_FEU_POWER_BAR      = 100439;  // barre 78
    constexpr uint32 SPELL_RAYON_AIR          = 100417;
    constexpr uint32 SPELL_RAYON_EAU          = 100419;
    constexpr uint32 SPELL_RAYON_TERRE        = 100421;
    constexpr uint32 SPELL_RAYON_FEU          = 100430;

    constexpr uint32 MAP_TERRES_DE_FEU        = 861;

    // Points des sorts de la TDB : arrivée (100508), Aggra (100560), esprits de Thrall (100482-100492)
    Position const PosArriveeFeu      = { 1447.82f, 341.19f, 49.99f, 5.50f };
    Position const PosAggraFeu        = { 1450.10f, 343.17f, 51.66f, 5.50f };
    Position const PosThrallLie       = { 1494.84f, 318.36f, 61.80f, 3.70f };   // Thrall de chair (100492)
    Position const PosEspritAir       = { 1471.01f, 310.55f, 75.03f, 0.0f };
    Position const PosEspritEau       = { 1479.10f, 304.69f, 80.50f, 0.0f };
    Position const PosEspritTerre     = { 1481.76f, 295.15f, 73.96f, 0.0f };
    Position const PosEspritFeu       = { 1480.37f, 306.43f, 69.25f, 0.0f };
    // Totems autour de Thrall (x = nord, y = ouest) : Air à l'ouest, Eau au nord, Terre à l'est, Feu près de Thrall.
    // Estimations : à ajuster ici si un totem tombe dans la lave.
    Position const PosTotems[4] =
    {
        { 1478.0f, 352.0f, 62.0f, 0.0f },   // Air
        { 1528.0f, 318.0f, 62.0f, 0.0f },   // Eau
        { 1490.0f, 276.0f, 62.0f, 0.0f },   // Terre
        { 1486.0f, 324.0f, 62.0f, 0.0f },   // Feu
    };
    uint32 const TotemEntries[4] = { NPC_TOTEM_AIR, NPC_TOTEM_EAU, NPC_TOTEM_TERRE, NPC_TOTEM_FEU };
    uint32 const TotemRayons[4]  = { SPELL_RAYON_AIR, SPELL_RAYON_EAU, SPELL_RAYON_TERRE, SPELL_RAYON_FEU };
    char const* const TotemNoms[4] = { "de l'Air, à l'ouest", "de l'Eau, au nord", "de la Terre, à l'est", "du Feu, près de Go'el" };
    constexpr float FEU_RAYON       = 200.0f;
    constexpr float TOTEM_PORTEE    = 30.0f;

    Position Sol(Player* player, Position pos)
    {
        float z = player->GetMapHeight(pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ() + 40.0f);
        if (z > INVALID_HEIGHT && std::fabs(z - pos.GetPositionZ()) < 45.0f)
            pos.m_positionZ = z;
        return pos;
    }
}

// 53738 Aggra (Trône de Therazane) : option Flamme implacable -> Terres de Feu. Ajoutée au script de la partie 3.
bool AggraTrefondsOptionFeu(Player* player, Creature* me, bool select, uint32 action)
{
    if (!select)
    {
        if (QueteEnCours(player, QUEST_FLAMME_IMPLACABLE))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Je suis prêt. Partons pour les Terres de Feu.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 3);
        return false;
    }
    if (action == GOSSIP_ACTION_INFO_DEF + 3 && QueteEnCours(player, QUEST_FLAMME_IMPLACABLE))
    {
        Parler(me, player, "Les Terres de Feu sont un endroit dangereux. Reste près de moi, $n.");
        player->KilledMonsterCredit(NPC_AGGRA_TREFONDS);   // objectif « Se téléporter dans les Terres de Feu »
        player->TeleportTo(MAP_TERRES_DE_FEU, PosArriveeFeu.GetPositionX(), PosArriveeFeu.GetPositionY(), PosArriveeFeu.GetPositionZ(), PosArriveeFeu.GetOrientation());
        return true;
    }
    return false;
}

// 54014 Aggra (Terres de Feu) : rend Flamme implacable, lance Fureur ; après Fureur, retour au Mont Hyjal
struct npc_azimov_eb_aggra_feu : public ScriptedAI
{
    npc_azimov_eb_aggra_feu(Creature* creature) : ScriptedAI(creature) { }

    void QuestAccept(Player* player, Quest const* quest) override
    {
        if (quest->GetQuestId() == QUEST_FUREUR)
            Lancer(player);
    }

    void QuestReward(Player* player, Quest const* quest, uint32 /*opt*/) override
    {
        if (quest->GetQuestId() == QUEST_FLAMME_IMPLACABLE)
            Parler(me, player, "Il est là, enchaîné par les flammes de Ragnaros. Sois prêt, $n.");
    }

    bool GossipHello(Player* player) override
    {
        player->PrepareQuestMenu(me->GetGUID());
        if (QueteEnCours(player, QUEST_FUREUR) && !ControleurActif(player, NPC_CONTROLEUR_FEU)
            && player->GetReqKillOrCastCurrentCount(QUEST_FUREUR, NPC_CONTROLEUR_FEU) == 0)
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Aggra, je suis prêt. Libérons Go'el.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 1);
        if (player->GetQuestStatus(QUEST_SERMENT) != QUEST_STATUS_NONE && !player->GetQuestRewardStatus(QUEST_SERMENT))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Retournons à l'Arbre-Monde.", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 2);
        SendGossipMenuFor(player, player->GetGossipTextId(me), me);
        return true;
    }

    bool GossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
    {
        uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
        CloseGossipMenuFor(player);
        if (action == GOSSIP_ACTION_INFO_DEF + 1 && QueteEnCours(player, QUEST_FUREUR))
            Lancer(player);
        else if (action == GOSSIP_ACTION_INFO_DEF + 2)
            player->TeleportTo(1, 5308.0f, -3496.0f, 1577.0f, 5.5f);   // Nordrassil, auprès de Thrall
        return true;
    }

    static void Lancer(Player* player)
    {
        if (ControleurActif(player, NPC_CONTROLEUR_FEU))
            return;
        player->SummonCreature(NPC_CONTROLEUR_FEU, PosThrallLie, TEMPSUMMON_MANUAL_DESPAWN, 0, 0, player->GetGUID());
    }
};

// 53926 contrôleur (personnel, invisible) : quatre totems à activer, 25 points chacun, barre 78
struct npc_azimov_eb_controleur_feu : public ScriptedAI
{
    npc_azimov_eb_controleur_feu(Creature* creature) : ScriptedAI(creature), _totem(0), _fin(false), _finLine(0), _mort(false) { }

    void IsSummonedBy(Unit* summoner) override
    {
        if (summoner->GetTypeId() != TYPEID_PLAYER)
            return;
        Player* player = summoner->ToPlayer();
        _playerGuid = player->GetGUID();

        me->SetDisplayId(DISPLAY_INVISIBLE);
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);

        if (TempSummon* t = SummonPerso(player, NPC_THRALL_FEU_LIE, PosThrallLie, 3600000))
        {
            t->SetControlled(true, UNIT_STATE_ROOT);
            t->AddAura(SPELL_THRALL_FEU_AURA, t);
            _thrallGuid = t->GetGUID();
        }
        for (int i = 0; i < 4; ++i)
            if (TempSummon* t = SummonPerso(player, TotemEntries[i], Sol(player, PosTotems[i]), 3600000))
            {
                t->SetControlled(true, UNIT_STATE_ROOT);
                t->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE);
                _totems[i] = t->GetGUID();
            }

        player->RemoveAurasDueToSpell(SPELL_FEU_POWER_BAR);
        player->AddAura(SPELL_FEU_POWER_BAR, player);
        if (player->GetMaxPower(POWER_ALTERNATE_POWER) == 0)
            player->SetMaxPower(POWER_ALTERNATE_POWER, 100);
        player->SetPower(POWER_ALTERNATE_POWER, 0);

        AnnoncerTotem(player);
        _events.ScheduleEvent(1, 1000);   // surveillance
        _events.ScheduleEvent(2, 3000);   // élémentaires
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);
        while (uint32 ev = _events.ExecuteEvent())
        {
            Player* player = ObjectAccessor::GetPlayer(*me, _playerGuid);
            if (!player || !player->IsInWorld() || player->GetMapId() != me->GetMapId())
            {
                Nettoyer(player);
                return;
            }
            switch (ev)
            {
                case 1: if (!Surveiller(player)) return; break;
                case 2: Renforts(player); _events.ScheduleEvent(2, 6000); break;
                case 3: if (!Finale(player)) return; break;
            }
        }
    }

    // appelé par le PlayerScript : 5 points par élémentaire tué à moins de 30 m du totem demandé
    void Tue(Player* player, Creature* killed)
    {
        if (_fin || _totem >= 4)
            return;
        Creature* totem = ObjectAccessor::GetCreature(*me, _totems[_totem]);
        if (!totem || killed->GetDistance(totem) > TOTEM_PORTEE)
        {
            ChatHandler(player->GetSession()).PSendSysMessage("|cffff8000Trop loin du totem %s.|r", TotemNoms[_totem]);
            return;
        }
        uint32 max = std::max<uint32>(1, player->GetMaxPower(POWER_ALTERNATE_POWER));
        uint32 palierFin = (_totem + 1) * max / 4;
        uint32 cur = std::min<uint32>(palierFin, player->GetPower(POWER_ALTERNATE_POWER) + 5 * max / 100);
        player->SetPower(POWER_ALTERNATE_POWER, cur);
        if (cur >= palierFin)
        {
            if (Creature* thrall = ObjectAccessor::GetCreature(*me, _thrallGuid))
                totem->CastSpell(thrall, TotemRayons[_totem], true);
            ++_totem;
            for (ObjectGuid const& g : _mobs)
                if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                    if (c->IsAlive() && !c->IsInCombat())
                        c->DespawnOrUnsummon();
            _mobs.clear();
            if (_totem >= 4)
            {
                _fin = true;
                _events.CancelEvent(2);
                _events.ScheduleEvent(3, 2000);
            }
            else
                AnnoncerTotem(player);
        }
    }

    static npc_azimov_eb_controleur_feu* Pour(Player* player)
    {
        std::list<Creature*> l;
        player->GetCreatureListWithEntryInGrid(l, NPC_CONTROLEUR_FEU, 300.0f);
        for (Creature* c : l)
            if (c->GetPrivateObjectOwner() == player->GetGUID())
                return CAST_AI(npc_azimov_eb_controleur_feu, c->AI());
        return nullptr;
    }

private:
    Creature* Aggra() { return me->FindNearestCreature(NPC_AGGRA_FEU, 120.0f); }

    void AnnoncerTotem(Player* player)
    {
        static char const* const lignes[4] =
        {
            "Mes totems puisent dans la fureur de ce lieu. Tue les élémentaires près du totem de l'Air, à l'ouest !",
            "L'Air répond ! Maintenant, le totem de l'Eau, au nord !",
            "L'Eau coule à nouveau ! Vite, le totem de la Terre, à l'est !",
            "Il ne reste que le Feu ! Près de Go'el, $n, le dernier totem !",
        };
        Parler(Aggra(), player, lignes[_totem], true);
    }

    bool Surveiller(Player* player)
    {
        if (_fin)
        {
            _events.ScheduleEvent(1, 1000);
            return true;
        }
        if (!QueteEnCours(player, QUEST_FUREUR) || player->GetExactDist2d(&PosThrallLie) > FEU_RAYON)
        {
            if (QueteEnCours(player, QUEST_FUREUR))
                ChatHandler(player->GetSession()).SendSysMessage("|cffff8000Vous vous êtes trop éloigné de Thrall. Parlez à Aggra pour recommencer.|r");
            Nettoyer(player);
            return false;
        }
        // mort : retour au début du totem en cours
        if (!player->IsAlive() && !_mort)
        {
            _mort = true;
            uint32 max = std::max<uint32>(1, player->GetMaxPower(POWER_ALTERNATE_POWER));
            player->SetPower(POWER_ALTERNATE_POWER, _totem * max / 4);
        }
        else if (player->IsAlive() && _mort)
        {
            _mort = false;
            if (!player->HasAura(SPELL_FEU_POWER_BAR))
                player->AddAura(SPELL_FEU_POWER_BAR, player);
            uint32 max = std::max<uint32>(1, player->GetMaxPower(POWER_ALTERNATE_POWER));
            player->SetPower(POWER_ALTERNATE_POWER, _totem * max / 4);
            AnnoncerTotem(player);
        }
        _events.ScheduleEvent(1, 1000);
        return true;
    }

    // garde 4 Flammes de fureur (et une Graine par totem) autour du totem demandé
    void Renforts(Player* player)
    {
        if (_totem >= 4 || !player->IsAlive())
            return;
        Creature* totem = ObjectAccessor::GetCreature(*me, _totems[_totem]);
        if (!totem)
            return;
        uint32 vivants = 0;
        for (ObjectGuid const& g : _mobs)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                if (c->IsAlive())
                    ++vivants;
        for (; vivants < 4; ++vivants)
        {
            float a = frand(0.0f, 2.0f * float(M_PI));
            Position p = { totem->GetPositionX() + 14.0f * std::cos(a), totem->GetPositionY() + 14.0f * std::sin(a), totem->GetPositionZ(), a + float(M_PI) };
            uint32 entry = (_graines <= _totem) ? NPC_GRAINE_FUREUR : NPC_FLAMMES_FUREUR;
            if (entry == NPC_GRAINE_FUREUR)
                ++_graines;
            if (TempSummon* m = player->SummonCreature(entry, Sol(player, p), TEMPSUMMON_CORPSE_TIMED_DESPAWN, 10000, 0, player->GetGUID()))
            {
                _mobs.push_back(m->GetGUID());
                m->SetHomePosition(m->GetPosition());
            }
        }
    }

    bool Finale(Player* player)
    {
        static struct { uint8 qui; bool yell; char const* text; uint32 delay; } const lignes[] =   // 0 Thrall, 1 Aggra
        {
            { 1, true,  "Les quatre totems chantent ! Go'el, reviens-moi !",                         4000 },
            { 0, true,  "L'air... l'eau... la terre... le feu... Je les sens tous à nouveau !",      5000 },
            { 0, false, "Aggra... C'est ta voix qui m'a guidé à travers chaque tempête.",            5000 },
            { 1, false, "Et elle te guidera encore. Rentrons, Go'el. Retournons à l'Arbre-Monde.",   5000 },
            { 0, false, "Rejoins-nous à Nordrassil, $n. Il me reste une promesse à tenir.",          4000 },
        };
        Creature* thrall = ObjectAccessor::GetCreature(*me, _thrallGuid);
        if (_finLine == 0)
        {
            player->RemoveAurasDueToSpell(SPELL_FEU_POWER_BAR);
            player->SetPower(POWER_ALTERNATE_POWER, 0);
            struct { uint32 entry; Position const* pos; } const esprits[] =
            {
                { NPC_THRALL_F_AIR, &PosEspritAir }, { NPC_THRALL_F_EAU, &PosEspritEau },
                { NPC_THRALL_F_TERRE, &PosEspritTerre }, { NPC_THRALL_F_FEU, &PosEspritFeu },
            };
            for (auto const& e : esprits)
                if (TempSummon* s = SummonFlottant(player, e.entry, *e.pos, 20000))
                {
                    s->SetSwim(false);
                    s->GetMotionMaster()->MovePoint(1, PosThrallLie.GetPositionX(), PosThrallLie.GetPositionY(), PosThrallLie.GetPositionZ() + 2.0f, false);
                    s->DespawnOrUnsummon(6000);
                    _extras.push_back(s->GetGUID());
                }
            if (Creature* aggra = Aggra())
                aggra->GetMotionMaster()->MovePoint(1, PosThrallLie.GetPositionX() - 4.0f, PosThrallLie.GetPositionY() + 3.0f, PosThrallLie.GetPositionZ(), true);
        }
        if (_finLine == 2 && thrall)
        {
            // Thrall de chair, libéré
            thrall->RemoveAurasDueToSpell(SPELL_THRALL_FEU_AURA);
            if (TempSummon* chair = SummonPerso(player, NPC_THRALL_F_CHAIR, PosThrallLie, 120000))
            {
                thrall->DespawnOrUnsummon(500);
                _thrallGuid = chair->GetGUID();
                thrall = chair;
            }
        }
        if (_finLine < std::size(lignes))
        {
            auto const& l = lignes[_finLine++];
            Parler(l.qui == 0 ? thrall : Aggra(), player, l.text, l.yell);
            _events.ScheduleEvent(3, l.delay);
            return true;
        }
        if (QueteEnCours(player, QUEST_FUREUR))
            player->KilledMonsterCredit(NPC_CONTROLEUR_FEU);
        ChatHandler(player->GetSession()).SendSysMessage("|cff00ff00Ouvrez le journal de quêtes pour terminer « Liens élémentaires : Fureur ». Aggra peut ensuite vous ramener au Mont Hyjal.|r");
        if (Creature* aggra = Aggra())
            aggra->GetMotionMaster()->MoveTargetedHome();
        Nettoyer(player);
        return false;
    }

    void Nettoyer(Player* player)
    {
        _events.Reset();
        if (player)
        {
            player->RemoveAurasDueToSpell(SPELL_FEU_POWER_BAR);
            player->SetPower(POWER_ALTERNATE_POWER, 0);
        }
        for (ObjectGuid const& g : _totems)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                c->DespawnOrUnsummon(1000);
        for (ObjectGuid const& g : _mobs)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                c->DespawnOrUnsummon(1000);
        for (ObjectGuid const& g : _extras)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                c->DespawnOrUnsummon(1000);
        if (Creature* c = ObjectAccessor::GetCreature(*me, _thrallGuid))
            c->DespawnOrUnsummon(8000);
        me->DespawnOrUnsummon(500);
    }

    EventMap _events;
    ObjectGuid _playerGuid;
    ObjectGuid _thrallGuid;
    ObjectGuid _totems[4];
    std::vector<ObjectGuid> _mobs;
    std::vector<ObjectGuid> _extras;
    uint32 _totem;
    uint32 _graines = 0;
    bool _fin;
    size_t _finLine;
    bool _mort;
};


// =====================================================================================================
// Partie 5 : Nordrassil — 29331 Le serment
// =====================================================================================================
namespace LiensElementaires
{
    constexpr uint32 NPC_THRALL_SERMENT       = 54168;   // valideur de 29331 (placé par la base)
    constexpr uint32 NPC_AGGRA_SERMENT        = 54171;
    constexpr uint32 NPC_CONTROLEUR_SERMENT   = 54181;
    constexpr uint32 NPC_SERMENT_TYRANDE      = 54179;
    constexpr uint32 NPC_SERMENT_JAINA        = 54180;

    constexpr uint32 SPELL_CASCADE_ROSES      = 100815;
    constexpr uint32 SPELL_FEUX_ARTIFICE      = 100817;

    // Sort 100807 (contrôleur du Serment) : sous l'Arbre-Monde
    Position const PosSerment         = { 5354.50f, -3487.40f, 1570.70f, 0.0f };
    Position const PosSermentAggra    = { 5355.5f,  -3485.5f,  1570.7f,  3.93f };
    Position const PosSermentInvites[5] =
    {
        { 5346.0f, -3480.0f, 1571.0f, 5.60f },   // Jaina
        { 5348.5f, -3477.0f, 1571.0f, 5.40f },   // Tyrande
        { 5351.5f, -3475.5f, 1571.0f, 5.10f },   // Malfurion
        { 5362.0f, -3480.0f, 1571.0f, 3.90f },   // Alexstrasza
        { 5363.0f, -3484.5f, 1571.0f, 3.60f },   // Ysera
    };
    uint32 const SermentInvites[5] = { NPC_SERMENT_JAINA, NPC_SERMENT_TYRANDE, NPC_INTRO_MALFURION, NPC_INTRO_ALEXSTRASZA, NPC_INTRO_YSERA };
}

// 54181 contrôleur (personnel, invisible) : la demande de Thrall, à la remise du Serment
struct npc_azimov_eb_controleur_serment : public ScriptedAI
{
    npc_azimov_eb_controleur_serment(Creature* creature) : ScriptedAI(creature), _line(0) { }

    void IsSummonedBy(Unit* summoner) override
    {
        if (summoner->GetTypeId() != TYPEID_PLAYER)
            return;
        Player* player = summoner->ToPlayer();
        _playerGuid = player->GetGUID();
        me->SetDisplayId(DISPLAY_INVISIBLE);
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);

        if (TempSummon* a = SummonPerso(player, NPC_AGGRA_SERMENT, PosSermentAggra, 150000))
            _acteurs[1] = a->GetGUID();
        for (int i = 0; i < 5; ++i)
            if (TempSummon* g = SummonPerso(player, SermentInvites[i], PosSermentInvites[i], 150000))
                _invites[i] = g->GetGUID();
        _events.ScheduleEvent(1, 2500);
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);
        while (_events.ExecuteEvent())
        {
            Player* player = ObjectAccessor::GetPlayer(*me, _playerGuid);
            if (!player || player->GetDistance(me) > 150.0f)
            {
                Fin();
                return;
            }
            // 0 Thrall, 1 Aggra, 2 Jaina, 3 Tyrande, 4 Malfurion, 5 Alexstrasza, 6 Ysera
            static struct { uint8 qui; char const* text; uint32 delay; uint8 effet; } const lignes[] =
            {
                { 0, "Merci d'être venus. Et merci à toi, $n : sans toi, je serais encore dispersé aux quatre vents.", 6000, 0 },
                { 0, "Aggra... Quand j'étais perdu, c'est ta voix que j'ai suivie. Dans le doute, dans le désir, dans la pierre et dans le feu.", 7000, 0 },
                { 1, "Je te l'ai dit, Go'el. Je ne t'abandonnerai jamais.", 4500, 0 },
                { 0, "Alors je te le demande devant l'Arbre-Monde et devant nos amis : veux-tu partager ma vie, pour toutes les saisons à venir ?", 7000, 0 },
                { 1, "Espèce de grand idiot têtu... Oui. Mille fois oui.", 4500, 1 },
                { 2, "Je n'aurais jamais cru voir ce jour. Félicitations, Thrall.", 4500, 0 },
                { 3, "Qu'Elune bénisse votre union.", 4000, 0 },
                { 4, "La nature elle-même se réjouit. Nordrassil vous salue.", 4500, 0 },
                { 5, "La vie trouve toujours son chemin. Que la vôtre soit longue et heureuse.", 5000, 2 },
                { 6, "Le Rêve gardera longtemps le souvenir de ce moment.", 4500, 0 },
                { 0, "$n, la Terre-Mère n'oubliera pas ce que tu as fait. Ni moi.", 5000, 0 },
            };
            if (_line >= std::size(lignes))
            {
                Fin();
                return;
            }
            auto const& l = lignes[_line++];
            Creature* who = nullptr;
            if (l.qui == 0)
                who = me->FindNearestCreature(NPC_THRALL_SERMENT, 40.0f);
            else if (l.qui == 1)
                who = ObjectAccessor::GetCreature(*me, _acteurs[1]);
            else
                who = ObjectAccessor::GetCreature(*me, _invites[l.qui - 2]);
            Parler(who, player, l.text);
            if (l.effet == 1)
            {
                if (Creature* a = ObjectAccessor::GetCreature(*me, _acteurs[1]))
                    a->HandleEmoteCommand(EMOTE_ONESHOT_CHEER);
                player->CastSpell(player, SPELL_CASCADE_ROSES, true);
            }
            else if (l.effet == 2)
            {
                me->CastSpell(me, SPELL_FEUX_ARTIFICE, true);
                for (ObjectGuid const& g : _invites)
                    if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                        c->HandleEmoteCommand(EMOTE_ONESHOT_APPLAUD);
            }
            _events.ScheduleEvent(1, l.delay);
        }
    }

private:
    void Fin()
    {
        _events.Reset();
        for (ObjectGuid const& g : _invites)
            if (Creature* c = ObjectAccessor::GetCreature(*me, g))
                c->DespawnOrUnsummon(4000);
        if (Creature* c = ObjectAccessor::GetCreature(*me, _acteurs[1]))
            c->DespawnOrUnsummon(4000);
        me->DespawnOrUnsummon(5000);
    }

    EventMap _events;
    ObjectGuid _playerGuid;
    ObjectGuid _acteurs[2];
    ObjectGuid _invites[5];
    size_t _line;
};

class azimov_liens_elementaires_player : public PlayerScript
{
public:
    azimov_liens_elementaires_player() : PlayerScript("azimov_liens_elementaires_player") { }

    void OnCreatureKill(Player* killer, Creature* killed) override
    {
        if (killer && killed)
        {
            npc_azimov_eb_controleur_uldum::Progres(killer, killed);
            npc_azimov_eb_controleur_vashjir::Progres(killer, killed);
            npc_azimov_eb_controleur_trefonds::Progres(killer, killed);
            if ((killed->GetEntry() == NPC_FLAMMES_FUREUR || killed->GetEntry() == NPC_GRAINE_FUREUR) && QueteEnCours(killer, QUEST_FUREUR))
                if (npc_azimov_eb_controleur_feu* feu = npc_azimov_eb_controleur_feu::Pour(killer))
                    feu->Tue(killer, killed);
        }
    }

    void OnQuestStatusChange(Player* player, uint32 questId) override
    {
        // Le serment rendu à Thrall : la demande (remplace le sort de récompense 100807)
        if (questId == QUEST_SERMENT && player->GetQuestRewardStatus(QUEST_SERMENT)
            && !ControleurActif(player, NPC_CONTROLEUR_SERMENT))
            player->SummonCreature(NPC_CONTROLEUR_SERMENT, PosSerment, TEMPSUMMON_TIMED_DESPAWN, 150000, 0, player->GetGUID());

        // Terre constante rendue à Therazane : dialogue (remplace le sort de récompense 100168)
        if (questId == QUEST_TERRE_CONSTANTE && player->GetQuestRewardStatus(QUEST_TERRE_CONSTANTE)
            && !ControleurActif(player, NPC_CONTROLEUR_THERAZANE))
        {
            if (Creature* therazane = player->FindNearestCreature(NPC_THERAZANE, 80.0f))
                player->SummonCreature(NPC_CONTROLEUR_THERAZANE, therazane->GetPosition(), TEMPSUMMON_TIMED_DESPAWN, 60000, 0, player->GetGUID());
        }
    }
};

void AddSC_azimov_liens_elementaires()
{
    RegisterCreatureAI(npc_azimov_eb_ceremonie);
    RegisterCreatureAI(npc_azimov_eb_thrall_nordrassil);
    RegisterCreatureAI(npc_azimov_eb_aggra_nordrassil);
    RegisterCreatureAI(npc_azimov_eb_cyclonas);
    RegisterCreatureAI(npc_azimov_eb_controleur_uldum);
    RegisterCreatureAI(npc_azimov_eb_aggra_uldum);
    RegisterCreatureAI(npc_azimov_eb_hydrius);
    RegisterCreatureAI(npc_azimov_eb_aggra_abime);
    RegisterCreatureAI(npc_azimov_eb_controleur_vashjir);
    RegisterCreatureAI(npc_azimov_eb_aggra_bulle);
    RegisterCreatureAI(npc_azimov_eb_controleur_therazane);
    RegisterCreatureAI(npc_azimov_eb_aggra_trefonds);
    RegisterCreatureAI(npc_azimov_eb_controleur_trefonds);
    RegisterCreatureAI(npc_azimov_eb_aggra_feu);
    RegisterCreatureAI(npc_azimov_eb_controleur_feu);
    RegisterCreatureAI(npc_azimov_eb_controleur_serment);
    new azimov_liens_elementaires_player();
}
