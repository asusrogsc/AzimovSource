/*
 * Azimov - Terrasse des Magistères (Midnight, map 1402) : boss final « Nasmus » <Le Dévoreur d'Astre>
 *   PNJ 1045230 (Normal) / 1045231 (Héroïque, difficulty_entry_1) / 1045232 (Tourment, difficulty_entry_3).
 *   Adds : « Astre captif » 1045305, « Astre figé » 1045306, « Trou noir » 1045307.
 *
 *   Commandant du Cosmo et des Infinis. Il se nourrit d'étoiles : plus le combat dure, plus il grandit.
 *
 *   Toutes phases
 *     - Frappe quantique (tank) : gros coup physique + armure fracassée (cumulable).
 *     - Chute d'étoile : une comète tombe sur 1 / 2 / 3 joueurs, à esquiver.
 *     - Appel du Néant : attire tous les joueurs à lui, puis Onde de dévoration 3 s après (12 m) : s'éloigner.
 *     - Astres captifs (3 / 4 / 5) : ils dérivent vers lui. Chaque astre qui l'atteint est dévoré :
 *       +10 % de dégâts, +5 % de vie max, 3 % de vie rendue, il grandit (10 fois au maximum). Il faut les détruire avant.
 *   Phase 2 (70 %) « le Cosmo s'ouvre »
 *     - Big Bang : il se place au centre, le ciel devient l'espace, 3 / 2 / 1 Astres figés apparaissent.
 *       8 s pour se cacher DERRIÈRE un astre figé (l'astre entre lui et le joueur). Mortel en Tourment.
 *     - Trou noir : s'ouvre sous un joueur, aspire et blesse ceux qui restent près, 15 s.
 *   Phase 3 (35 %) « la galaxie s'effondre »
 *     - Spirale galactique : trois bras d'étoiles tournent autour de lui et s'élargissent.
 *     - Les astres captifs avancent plus vite. Le ciel reste dans l'espace jusqu'à la fin.
 *   Tourment : Berserk (26662) après 7 minutes.
 *   Mort : fin du donjon pour l'outil Donjons (boss final, Biloutte est optionnel).
 *
 *   Onde, Big Bang, Trou noir et Spirale ne blessent que les joueurs : les sujets ne savent pas les éviter.
 */

#include "ScriptMgr.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "Group.h"
#include "LFGMgr.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "ScriptedCreature.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellDefines.h"
#include "TemporarySummon.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

// Haut fait « Dévoreur d'Astre » (azimov_terrasse_hm.cpp) : 0 Azop, 1 Gunzou, 2 Nasmus, 3 Biloutte
void AzimovTerrasseBossVaincu(Creature* boss, uint8 numero);

namespace AzNasmus
{
    constexpr uint32 NPC_ASTRE      = 1045305;
    constexpr uint32 NPC_ASTRE_FIGE = 1045306;
    constexpr uint32 NPC_TROU_NOIR  = 1045307;

    // Sorts du Spell.dbc de l'utilisateur (vérifiés le 20/12/2026)
    constexpr uint32 SPELL_FRAPPE         = 64395;    // Frappe quantique : dégâts physiques (cible)
    constexpr uint32 SPELL_FRACASSER      = 58461;    // Fracasser armure (cumulable)
    constexpr uint32 SPELL_BIG_BANG       = 64443;    // Big Bang : incantation de 8 s + explosion (dégâts ramenés à 1)
    constexpr uint32 SPELL_ONDE_VISUEL    = 64122;    // Explosion de trou noir (dégâts ramenés à 1, rayon 200 m réduit)
    constexpr uint32 SPELL_TROU_VISUEL    = 64135;    // Etat trou noir (visuel)
    constexpr uint32 SPELL_TELEPORT       = 52233;    // Visuel de téléportation (maléfique)
    constexpr uint32 SPELL_COMETE_VISUEL  = 1002635;  // météorite des Arcanes (custom Azimov, chute 1 s)
    constexpr uint32 SPELL_COMETE_DEGATS  = 1002629;  // dégâts des Arcanes, zone 20 m (custom Azimov)
    constexpr uint32 SPELL_GRAVITE        = 79249;    // Puits de gravité : dégâts d'Ombre sur une seule cible
    constexpr uint32 SPELL_SATIETE        = 90107;    // Absorption d'essence : améliorer visible (taille, vie max, dégâts), infini
    constexpr uint32 SPELL_BERSERK        = 26662;
    constexpr float  RAYON_SORT_DEGATS    = 20.0f;    // rayon du DBC de 1002629

    // Ciel : lumière de la map 1402 (Light.dbc), remplacée par celle de l'Œil de l'éternité
    constexpr uint32 LUMIERE_TERRASSE = 3567;
    constexpr uint32 LUMIERE_ESPACE   = 1822;

    //                                       Normal   Héroïque  Tourment
    constexpr int32  DEGATS_FRAPPE[3]      = {  80000,  115000,  180000 };
    constexpr int32  DEGATS_ETOILE[3]      = {  70000,  100000,  160000 };
    constexpr int32  DEGATS_ONDE[3]        = { 100000,  145000,  240000 };
    constexpr int32  DEGATS_TROU[3]        = {  25000,   35000,   60000 };   // par seconde
    constexpr int32  DEGATS_SPIRALE[3]     = {  50000,   70000,  115000 };   // par étoile
    constexpr int32  BIG_BANG_PCT[3]       = {     70,      90,     300 };   // % de la vie max du joueur
    constexpr uint32 PV_ASTRE[3]           = { 350000,  700000, 1400000 };
    constexpr uint8  NB_ASTRES[3]          = {      3,       4,       5 };
    constexpr uint8  NB_ASTRES_FIGES[3]    = {      3,       2,       1 };
    constexpr uint8  NB_ETOILES[3]         = {      1,       2,       3 };

    // Par astre dévoré, en % (cumulés dans l'amélioration affichée sur son portrait)
    constexpr int32  BONUS_SATIETE    = 10;      // dégâts
    constexpr int32  VIE_SATIETE      = 5;       // vie maximale (la vie actuelle suit)
    constexpr int32  GROSSIT_SATIETE  = 7;       // taille
    constexpr uint8  SATIETE_MAX      = 10;
    constexpr int32  SOIN_ASTRE_PCT   = 3;
    constexpr float  RAYON_ETOILE     = 7.0f;
    constexpr float  RAYON_ONDE       = 12.0f;
    constexpr float  RAYON_ABRI       = 3.5f;    // largeur de l'ombre d'un astre figé, de chaque côté
    constexpr float  TAILLE_ASTRE     = 0.6f;
    constexpr float  TAILLE_ASTRE_FIGE = 1.5f;
    constexpr uint32 DUREE_TROU_S     = 15;
    constexpr uint32 BERSERK_MS       = 7 * MINUTE * IN_MILLISECONDS;
    constexpr float  PORTEE_INTRO     = 45.0f;

    // pas 1-10 : le script du Big Bang d'Algalon peut envoyer sa propre action au lanceur
    enum Actions { ACTION_DEVORER = 1045305 };

    enum Textes
    {
        TEXTE_INTRO       = 0,
        TEXTE_AGGRO       = 1,
        TEXTE_ASTRES      = 2,
        TEXTE_DEVORE      = 3,   // emote
        TEXTE_APPEL       = 4,
        TEXTE_APPEL_EMOTE = 5,   // emote
        TEXTE_PHASE2      = 6,
        TEXTE_BIG_BANG    = 7,
        TEXTE_BB_EMOTE    = 8,   // emote
        TEXTE_TROU        = 9,   // emote ($n = joueur visé)
        TEXTE_PHASE3      = 10,
        TEXTE_SPIRALE     = 11,  // emote
        TEXTE_TUE         = 12,
        TEXTE_ECHEC       = 13,
        TEXTE_BERSERK     = 14,
        TEXTE_MORT        = 15,
    };

    enum Evenements
    {
        EV_FRAPPE = 1,
        EV_ETOILE,
        EV_APPEL,
        EV_ASTRES,
        EV_BIG_BANG,
        EV_BIG_BANG_IMPACT,
        EV_TROU,
        EV_SPIRALE,
        EV_BERSERK,
    };

    // ------------------------------------------------------------------------------------------------
    // Astre captif : dérive vers Nasmus et se fait dévorer au contact
    // ------------------------------------------------------------------------------------------------
    struct npc_azimov_nasmus_astreAI : public ScriptedAI
    {
        npc_azimov_nasmus_astreAI(Creature* creature) : ScriptedAI(creature) { }

        void Reset() override
        {
            me->SetReactState(REACT_PASSIVE);
            me->SetWalk(true);
        }

        void AttackStart(Unit* /*who*/) override { }
        void EnterEvadeMode(EvadeReason /*why*/) override { }

        void UpdateAI(uint32 diff) override
        {
            if (!me->IsAlive() || _devore)
                return;
            _age += diff;
            if (_timer > diff)
            {
                _timer -= diff;
                return;
            }
            _timer = 500;

            TempSummon* invoc = me->ToTempSummon();
            Creature* boss = invoc ? ObjectAccessor::GetCreature(*me, invoc->GetSummonerGUID()) : nullptr;
            if (!boss || !boss->IsAlive() || !boss->IsEngaged())
                return;

            // 45 s : sécurité si l'astre est coincé par un mur
            if (me->GetExactDist2d(boss->GetPositionX(), boss->GetPositionY()) <= 5.0f || _age > 45000)
            {
                _devore = true;
                boss->AI()->DoAction(ACTION_DEVORER);
                me->DespawnOrUnsummon();
                return;
            }
            me->GetMotionMaster()->MovePoint(1, boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ());
        }

    private:
        uint32 _timer = 1500;
        uint32 _age = 0;
        bool _devore = false;
    };

    // Astre figé et Trou noir : décor, gérés par Nasmus
    struct npc_azimov_nasmus_decorAI : public ScriptedAI
    {
        npc_azimov_nasmus_decorAI(Creature* creature) : ScriptedAI(creature) { }

        void Reset() override
        {
            me->SetReactState(REACT_PASSIVE);
            me->SetControlled(true, UNIT_STATE_ROOT);
        }

        void AttackStart(Unit* /*who*/) override { }
        void EnterEvadeMode(EvadeReason /*why*/) override { }
        void UpdateAI(uint32 /*diff*/) override { }
    };

    // ------------------------------------------------------------------------------------------------
    // Nasmus
    // ------------------------------------------------------------------------------------------------
    struct boss_azimov_nasmusAI : public ScriptedAI
    {
        boss_azimov_nasmusAI(Creature* creature) : ScriptedAI(creature), _summons(creature)
        {
            _tailleBase = me->GetObjectScale();
        }

        void Reset() override
        {
            _events.Reset();
            _summons.DespawnAll();
            _phase = 1;
            _satiete = 0;
            _bigBang = false;
            ++_combat;
            me->RemoveAurasDueToSpell(SPELL_SATIETE);
            me->SetObjectScale(_tailleBase);
            me->SetControlled(false, UNIT_STATE_ROOT);
            me->SetReactState(REACT_AGGRESSIVE);
            Ciel(false);
        }

        uint8 Mode() const
        {
            uint8 const d = uint8(me->GetMap()->GetDifficulty());
            return d >= 3 ? 2 : (d >= 1 ? 1 : 0);   // Prestige (2) éventuel = valeurs héroïques
        }

        void MoveInLineOfSight(Unit* who) override
        {
            if (!_introFaite && who && who->GetTypeId() == TYPEID_PLAYER && !me->IsEngaged()
                && me->IsValidAttackTarget(who) && me->IsWithinDist(who, PORTEE_INTRO) && me->IsWithinLOSInMap(who))
            {
                _introFaite = true;
                Talk(TEXTE_INTRO);
                me->HandleEmoteCommand(EMOTE_ONESHOT_LAUGH);
            }
            ScriptedAI::MoveInLineOfSight(who);
        }

        void JustEngagedWith(Unit* /*who*/) override
        {
            _introFaite = true;
            Talk(TEXTE_AGGRO);
            me->HandleEmoteCommand(EMOTE_ONESHOT_ROAR);
            _events.ScheduleEvent(EV_FRAPPE, 6000);
            _events.ScheduleEvent(EV_ETOILE, 9000);
            _events.ScheduleEvent(EV_ASTRES, 14000);
            _events.ScheduleEvent(EV_APPEL, 28000);
            if (Mode() == 2)
                _events.ScheduleEvent(EV_BERSERK, BERSERK_MS);
        }

        void KilledUnit(Unit* victim) override
        {
            if (victim->GetTypeId() == TYPEID_PLAYER && roll_chance_i(60))
                Talk(TEXTE_TUE);
        }

        void EnterEvadeMode(EvadeReason why) override
        {
            if (me->IsEngaged())
                Talk(TEXTE_ECHEC);
            me->InterruptNonMeleeSpells(true);
            me->SetControlled(false, UNIT_STATE_ROOT);
            _summons.DespawnAll();
            ScriptedAI::EnterEvadeMode(why);
        }

        void JustDied(Unit* /*killer*/) override
        {
            AzimovTerrasseBossVaincu(me, 2);
            ++_combat;
            Talk(TEXTE_MORT);
            _summons.DespawnAll();
            Ciel(false);

            // Boss final : fin du donjon pour l'outil Donjons (groupe formé par la recherche)
            Map::PlayerList const& joueurs = me->GetMap()->GetPlayers();
            for (Map::PlayerList::const_iterator itr = joueurs.begin(); itr != joueurs.end(); ++itr)
                if (Player* p = itr->GetSource())
                    if (Group* g = p->GetGroup())
                    {
                        if (g->isLFGGroup())
                            sLFGMgr->FinishDungeon(g->GetGUID(), sLFGMgr->GetDungeon(g->GetGUID()), me->GetMap());
                        break;
                    }
        }

        void JustSummoned(Creature* summon) override
        {
            _summons.Summon(summon);
        }

        void SummonedCreatureDespawn(Creature* summon) override
        {
            _summons.Despawn(summon);
        }

        void DoAction(int32 action) override
        {
            if (action != ACTION_DEVORER || !me->IsAlive() || !me->IsEngaged())
                return;
            Talk(TEXTE_DEVORE);
            Onde();
            if (_satiete < SATIETE_MAX)
                ++_satiete;

            // Vraie amélioration : icône et nombre d'astres sur le portrait, dégâts comptés dans le journal de combat
            Aura* aura = me->GetAura(SPELL_SATIETE);
            if (!aura)
            {
                me->CastSpell(me, SPELL_SATIETE, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                    .AddSpellMod(SPELLVALUE_BASE_POINT0, BONUS_SATIETE)
                    .AddSpellMod(SPELLVALUE_BASE_POINT1, VIE_SATIETE)
                    .AddSpellMod(SPELLVALUE_BASE_POINT2, GROSSIT_SATIETE));
                aura = me->GetAura(SPELL_SATIETE);
            }
            if (aura && aura->GetStackAmount() != _satiete)
                aura->SetStackAmount(_satiete);

            // Soin affiché (chiffre vert + journal de combat)
            if (SpellInfo const* info = sSpellMgr->GetSpellInfo(SPELL_SATIETE))
            {
                HealInfo soin(me, me, me->CountPctFromMaxHealth(SOIN_ASTRE_PCT), info, info->GetSchoolMask());
                me->HealBySpell(soin);
            }
        }

        void DamageTaken(Unit* /*attacker*/, uint32& damage) override
        {
            if (damage >= me->GetHealth())
                return;
            if (_phase == 1 && me->HealthBelowPctDamaged(70, damage))
            {
                _phase = 2;
                Talk(TEXTE_PHASE2);
                _events.ScheduleEvent(EV_BIG_BANG, 5000);
                _events.ScheduleEvent(EV_TROU, 22000);
            }
            else if (_phase == 2 && !_bigBang && me->HealthBelowPctDamaged(35, damage))
            {
                _phase = 3;
                Talk(TEXTE_PHASE3);
                me->HandleEmoteCommand(EMOTE_ONESHOT_ROAR);
                Ciel(true);
                _events.ScheduleEvent(EV_SPIRALE, 6000);
            }
        }

        void UpdateAI(uint32 diff) override
        {
            if (!UpdateVictim())
                return;

            _events.Update(diff);

            // Pendant le Big Bang, il reste au centre ; tout le reste attend (voir BigBang)
            if (_bigBang)
            {
                while (uint32 ev = _events.ExecuteEvent())
                    if (ev == EV_BIG_BANG_IMPACT)
                        BigBangImpact();
                    else
                        _events.ScheduleEvent(ev, 1000);
                return;
            }

            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;

            uint8 const m = Mode();
            while (uint32 ev = _events.ExecuteEvent())
            {
                switch (ev)
                {
                    case EV_FRAPPE:
                        if (Unit* victim = me->GetVictim())
                        {
                            me->CastSpell(victim, SPELL_FRAPPE, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(DEGATS_FRAPPE[m]));
                            me->CastSpell(victim, SPELL_FRACASSER, true);
                        }
                        _events.ScheduleEvent(EV_FRAPPE, 9000);
                        break;
                    case EV_ETOILE:
                        ChuteDEtoiles();
                        _events.ScheduleEvent(EV_ETOILE, _phase == 3 ? 14000 : 11000);
                        break;
                    case EV_ASTRES:
                        InvoquerAstres();
                        _events.ScheduleEvent(EV_ASTRES, 40000);
                        break;
                    case EV_APPEL:
                        AppelDuNeant();
                        _events.DelayEvents(uint32(5000));
                        _events.ScheduleEvent(EV_APPEL, 35000);
                        break;
                    case EV_BIG_BANG:
                        BigBang();
                        return;
                    case EV_TROU:
                        TrouNoir();
                        _events.ScheduleEvent(EV_TROU, 32000);
                        break;
                    case EV_SPIRALE:
                        Spirale();
                        _events.DelayEvents(uint32(6000));
                        _events.ScheduleEvent(EV_SPIRALE, 27000);
                        break;
                    case EV_BERSERK:
                        Talk(TEXTE_BERSERK);
                        DoCastSelf(SPELL_BERSERK, true);
                        break;
                    default:
                        break;
                }
                if (me->HasUnitState(UNIT_STATE_CASTING))
                    return;
            }

            DoMeleeAttackIfReady();
        }

    private:
        // --- Outils --------------------------------------------------------------------------------
        // Exécute plus tard, seulement si c'est toujours le même combat
        void PlusTard(uint32 ms, std::function<void(boss_azimov_nasmusAI*)> action)
        {
            Creature* boss = me;
            uint32 const combat = _combat;
            me->m_Events.AddEventAtOffset([boss, combat, action]()
            {
                if (!boss->IsInWorld() || !boss->IsAlive() || !boss->IsEngaged())
                    return;
                boss_azimov_nasmusAI* ai = dynamic_cast<boss_azimov_nasmusAI*>(boss->AI());
                if (ai && ai->_combat == combat)
                    action(ai);
            }, Milliseconds(ms));
        }

        std::vector<Player*> Joueurs(float portee) const
        {
            std::vector<Player*> liste;
            Map::PlayerList const& joueurs = me->GetMap()->GetPlayers();
            for (Map::PlayerList::const_iterator itr = joueurs.begin(); itr != joueurs.end(); ++itr)
                if (Player* p = itr->GetSource())
                    if (p->IsAlive() && !p->IsGameMaster() && p->GetDistance(me) <= portee)
                        liste.push_back(p);
            return liste;
        }

        // Dégâts pour un seul joueur (jamais ses voisins ni les sujets)
        void Frapper(Player* p, int32 degats)
        {
            me->CastSpell(p, SPELL_GRAVITE, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(std::max<int32>(1, degats)));
        }

        // Onde visuelle autour de lui, sans dégâts réels
        void Onde()
        {
            me->CastSpell(me, SPELL_ONDE_VISUEL, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                .AddSpellBP0(1)
                .AddSpellMod(SPELLVALUE_RADIUS_MOD, 1));
        }

        // Point autour d'un centre, rapproché tant qu'un mur le cache
        Position PointVisible(Position const& centre, float angle, float distance) const
        {
            Position p = centre;
            for (float d = distance; d >= 4.0f; d -= 2.0f)
            {
                p.m_positionX = centre.GetPositionX() + d * std::cos(angle);
                p.m_positionY = centre.GetPositionY() + d * std::sin(angle);
                p.m_positionZ = centre.GetPositionZ();
                me->UpdateAllowedPositionZ(p.m_positionX, p.m_positionY, p.m_positionZ);
                if (std::fabs(p.GetPositionZ() - centre.GetPositionZ()) <= 5.0f
                    && me->IsWithinLOS(p.GetPositionX(), p.GetPositionY(), p.GetPositionZ() + 2.0f))
                    break;
            }
            return p;
        }

        void Ciel(bool espace)
        {
            if (espace == _ciel)
                return;
            _ciel = espace;
            me->GetMap()->SetZoneOverrideLight(me->GetZoneId(), LUMIERE_TERRASSE, espace ? LUMIERE_ESPACE : 0, 2000);
        }

        // --- Chute d'étoile ------------------------------------------------------------------------
        void ChuteDEtoiles()
        {
            std::vector<Player*> cibles = Joueurs(100.0f);
            uint8 n = NB_ETOILES[Mode()];
            int32 const degats = DEGATS_ETOILE[Mode()];
            while (n && !cibles.empty())
            {
                size_t const i = urand(0, uint32(cibles.size() - 1));
                Position const point = cibles[i]->GetPosition();
                cibles.erase(cibles.begin() + i);
                --n;
                me->CastSpell(point, SPELL_COMETE_VISUEL, true);
                PlusTard(1000, [point, degats](boss_azimov_nasmusAI* ai)
                {
                    ai->me->CastSpell(point, SPELL_COMETE_DEGATS, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                        .AddSpellBP0(degats)
                        .AddSpellMod(SPELLVALUE_RADIUS_MOD, int32(RAYON_ETOILE / RAYON_SORT_DEGATS * 10000.0f)));
                });
            }
        }

        // --- Astres captifs ------------------------------------------------------------------------
        void InvoquerAstres()
        {
            Talk(TEXTE_ASTRES);
            uint8 const m = Mode();
            uint8 const n = NB_ASTRES[m];
            float const depart = frand(0.0f, 2.0f * float(M_PI));
            for (uint8 i = 0; i < n; ++i)
            {
                Position const p = PointVisible(me->GetPosition(), depart + float(i) * 2.0f * float(M_PI) / float(n), 24.0f);
                if (Creature* astre = me->SummonCreature(NPC_ASTRE, p, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 3000))
                {
                    astre->SetMaxHealth(PV_ASTRE[m]);
                    astre->SetFullHealth();
                    astre->SetObjectScale(TAILLE_ASTRE);
                    astre->SetSpeedRate(MOVE_WALK, _phase == 3 ? 0.7f : 0.5f);   // 2,5 m/s x taux
                }
            }
        }

        // --- Appel du Néant ------------------------------------------------------------------------
        void AppelDuNeant()
        {
            Talk(TEXTE_APPEL);
            Talk(TEXTE_APPEL_EMOTE);
            me->HandleEmoteCommand(EMOTE_ONESHOT_ROAR);
            PlusTard(1500, [](boss_azimov_nasmusAI* ai)
            {
                for (Player* p : ai->Joueurs(60.0f))
                {
                    float const d = p->GetExactDist2d(ai->me->GetPositionX(), ai->me->GetPositionY());
                    if (p == ai->me->GetVictim() || d <= 5.0f || !ai->me->IsWithinLOSInMap(p))
                        continue;
                    // environ 0,6 s en l'air : arrive à 3 m de lui
                    p->KnockbackFrom(ai->me->GetPositionX(), ai->me->GetPositionY(), -std::min(45.0f, (d - 3.0f) / 0.62f), 6.0f);
                }
            });
            int32 const degats = DEGATS_ONDE[Mode()];
            PlusTard(4500, [degats](boss_azimov_nasmusAI* ai)
            {
                ai->Onde();
                for (Player* p : ai->Joueurs(60.0f))
                    if (p != ai->me->GetVictim() && p->GetExactDist2d(ai->me->GetPositionX(), ai->me->GetPositionY()) <= RAYON_ONDE)
                        ai->Frapper(p, degats);
            });
        }

        // --- Big Bang ------------------------------------------------------------------------------
        void BigBang()
        {
            _bigBang = true;
            Talk(TEXTE_BIG_BANG);
            Talk(TEXTE_BB_EMOTE);
            Position const centre = me->GetHomePosition();
            me->InterruptNonMeleeSpells(false);
            me->AttackStop();
            me->SetReactState(REACT_PASSIVE);
            me->GetMotionMaster()->Clear();
            me->GetMotionMaster()->MoveIdle();
            me->CastSpell(me, SPELL_TELEPORT, true);
            me->NearTeleportTo(centre.GetPositionX(), centre.GetPositionY(), centre.GetPositionZ(), centre.GetOrientation());
            me->SetControlled(true, UNIT_STATE_ROOT);
            Ciel(true);

            uint8 const n = NB_ASTRES_FIGES[Mode()];
            float const depart = frand(0.0f, 2.0f * float(M_PI));
            for (uint8 i = 0; i < n; ++i)
            {
                Position const p = PointVisible(centre, depart + float(i) * 2.0f * float(M_PI) / float(n), 12.0f);
                if (Creature* astre = me->SummonCreature(NPC_ASTRE_FIGE, p, TEMPSUMMON_TIMED_DESPAWN, 11000))
                    astre->SetObjectScale(TAILLE_ASTRE_FIGE);
            }

            // Les autres techniques reprennent après l'explosion
            _events.DelayEvents(uint32(12000));
            _events.ScheduleEvent(EV_BIG_BANG_IMPACT, 8500);
            _events.ScheduleEvent(EV_BIG_BANG, 62000);
            me->CastSpell(me, SPELL_BIG_BANG, CastSpellExtraArgs().AddSpellBP0(1));
        }

        // Caché = un astre figé se trouve entre Nasmus et le joueur
        bool EstCache(Player const* p) const
        {
            float const bx = me->GetPositionX(), by = me->GetPositionY();
            float const vx = p->GetPositionX() - bx, vy = p->GetPositionY() - by;
            float const longueur = std::sqrt(vx * vx + vy * vy);
            if (longueur < 1.0f)
                return false;
            for (ObjectGuid const& g : _summons)
            {
                Creature* astre = ObjectAccessor::GetCreature(*me, g);
                if (!astre || astre->GetEntry() != NPC_ASTRE_FIGE)
                    continue;
                float const sx = astre->GetPositionX() - bx, sy = astre->GetPositionY() - by;
                float const avant = (sx * vx + sy * vy) / longueur;            // distance de l'astre le long du rayon
                float const cote = std::fabs(sx * vy - sy * vx) / longueur;    // écart entre l'astre et le rayon
                if (avant > 0.0f && longueur > avant && cote <= RAYON_ABRI)
                    return true;
            }
            return false;
        }

        void BigBangImpact()
        {
            int32 const pct = BIG_BANG_PCT[Mode()];
            for (Player* p : Joueurs(150.0f))
                if (!EstCache(p))
                    Frapper(p, int32(p->CountPctFromMaxHealth(pct)));

            _summons.DespawnEntry(NPC_ASTRE_FIGE);
            _bigBang = false;
            me->SetControlled(false, UNIT_STATE_ROOT);
            me->SetReactState(REACT_AGGRESSIVE);
            if (Unit* cible = SelectTarget(SELECT_TARGET_MAXTHREAT, 0, 0.0f, false))
                AttackStart(cible);
            if (_phase < 3)
                PlusTard(3000, [](boss_azimov_nasmusAI* ai)
                {
                    if (ai->_phase < 3)
                        ai->Ciel(false);
                });
        }

        // --- Trou noir -----------------------------------------------------------------------------
        void TrouNoir()
        {
            std::vector<Player*> cibles = Joueurs(100.0f);
            if (cibles.empty())
                return;
            // pas sur le tank s'il y a quelqu'un d'autre
            if (cibles.size() > 1)
                cibles.erase(std::remove(cibles.begin(), cibles.end(), me->GetVictim()), cibles.end());
            Player* cible = cibles[urand(0, uint32(cibles.size() - 1))];
            Talk(TEXTE_TROU, cible);
            Position const centre = cible->GetPosition();
            if (Creature* trou = me->SummonCreature(NPC_TROU_NOIR, centre, TEMPSUMMON_TIMED_DESPAWN, (DUREE_TROU_S + 2) * IN_MILLISECONDS))
                trou->CastSpell(trou, SPELL_TROU_VISUEL, true);

            int32 const degats = DEGATS_TROU[Mode()];
            for (uint32 t = 0; t < DUREE_TROU_S; ++t)
                PlusTard(2000 + 1000 * t, [centre, degats, t](boss_azimov_nasmusAI* ai)
                {
                    if (ai->_bigBang)   // pas d'aspiration pendant qu'il faut se cacher
                        return;
                    for (Player* p : ai->Joueurs(150.0f))
                    {
                        float const d = p->GetExactDist2d(centre.GetPositionX(), centre.GetPositionY());
                        if (d > 14.0f || std::fabs(p->GetPositionZ() - centre.GetPositionZ()) > 8.0f)
                            continue;
                        if (d <= 5.0f)
                            ai->Frapper(p, degats);
                        else if (t % 3 == 0)
                            p->KnockbackFrom(centre.GetPositionX(), centre.GetPositionY(), -6.0f, 2.0f);
                    }
                });
        }

        // --- Spirale galactique --------------------------------------------------------------------
        void Spirale()
        {
            Talk(TEXTE_SPIRALE);
            Position const centre = me->GetPosition();
            float const depart = frand(0.0f, 2.0f * float(M_PI));
            float const sens = urand(0, 1) ? 1.0f : -1.0f;
            int32 const degats = DEGATS_SPIRALE[Mode()];
            for (uint8 etape = 0; etape < 9; ++etape)
                PlusTard(1500 + 450 * etape, [centre, depart, sens, degats, etape](boss_azimov_nasmusAI* ai)
                {
                    std::vector<Position> points;
                    for (uint8 bras = 0; bras < 3; ++bras)
                    {
                        float const angle = depart + float(bras) * 2.0f * float(M_PI) / 3.0f + sens * float(etape) * 0.45f;
                        float const rayon = 5.0f + 2.5f * float(etape);
                        Position p = centre;
                        p.m_positionX += rayon * std::cos(angle);
                        p.m_positionY += rayon * std::sin(angle);
                        ai->me->UpdateAllowedPositionZ(p.m_positionX, p.m_positionY, p.m_positionZ);
                        if (std::fabs(p.GetPositionZ() - centre.GetPositionZ()) > 6.0f)
                            continue;   // mur, trou ou autre étage
                        points.push_back(p);
                        ai->me->CastSpell(p, SPELL_COMETE_VISUEL, true);
                    }
                    ai->PlusTard(1000, [points, degats](boss_azimov_nasmusAI* ai2)
                    {
                        for (Player* p : ai2->Joueurs(150.0f))
                            for (Position const& point : points)
                                if (p->GetDistance(point) <= 4.0f)
                                {
                                    ai2->Frapper(p, degats);
                                    break;
                                }
                    });
                });
        }

        EventMap _events;
        SummonList _summons;
        float _tailleBase = 1.0f;
        uint32 _combat = 0;
        uint8 _phase = 1;
        uint8 _satiete = 0;
        bool _bigBang = false;
        bool _ciel = false;
        bool _introFaite = false;
    };
}

void AddSC_azimov_boss_nasmus()
{
    using namespace AzNasmus;
    RegisterCreatureAI(boss_azimov_nasmusAI);
    RegisterCreatureAI(npc_azimov_nasmus_astreAI);
    RegisterCreatureAI(npc_azimov_nasmus_decorAI);
}
