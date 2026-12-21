/*
 * Azimov - Terrasse des Magistères (Midnight, map 1402) : « Biloutte », boss optionnel
 *   PNJ 1045233 (Normal) / 1045234 (Héroïque, difficulty_entry_1) / 1045235 (Tourment, difficulty_entry_3).
 *   Adds : « Œuf de l'Infini » 1045308, « Poussin de l'Infini » 1045309.
 *
 *   Oiseau de l'Infini, très agressif : il ne laisse jamais souffler, et sa fureur monte tout le combat.
 *   Comme tout bon perroquet, il a retenu les attaques et les phrases des trois autres boss.
 *
 *   Toutes phases
 *     - Coup de bec (tank) : gros coup, armure réduite (cumulable), saignement.
 *     - Piqué : fond sur un joueur ; l'endroit visé est fixé 1,8 s avant, il suffit de s'écarter (7 m).
 *     - Œufs de l'Infini (2 / 3 / 4) : éclosent après 14 / 12 / 10 s en Poussin enragé. À casser avant.
 *     - Bourrasque : repousse tous les joueurs.
 *     - Fureur : +4 % de dégâts par charge, une charge toutes les 30 / 25 / 20 s et une par joueur tué.
 *   Phase 2 (70 %)
 *     - Imitation : à tour de rôle, la pluie de comètes d'Azop, les tonneaux de Gunzou, l'attraction de Nasmus.
 *     - Envol : monte dans les airs, 6 vagues de plumes d'étoiles, puis s'écrase sur un joueur (9 m).
 *   Phase 3 (35 %) : Frénésie (vitesse d'attaque), piqués par trois,
 *     - Ouragan de l'Infini : 3,5 s pour se coller à lui (10 m), tout ce qui est plus loin prend de gros dégâts.
 *   Tourment : Berserk (26662) après 7 minutes.
 *   Boss optionnel : la fin du donjon (outil Donjons) est donnée par Nasmus.
 *
 *   Piqué, Envol, Ouragan et Imitations (sauf tonneaux) ne blessent que les joueurs : les sujets ne savent pas les éviter.
 */

#include "ScriptMgr.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "ScriptedCreature.h"
#include "SpellAuras.h"
#include "SpellDefines.h"
#include "TemporarySummon.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

// Haut fait « Dévoreur d'Astre » (azimov_terrasse_hm.cpp) : 0 Azop, 1 Gunzou, 2 Nasmus, 3 Biloutte
void AzimovTerrasseBossVaincu(Creature* boss, uint8 numero);

namespace AzBiloutte
{
    constexpr uint32 NPC_OEUF    = 1045308;
    constexpr uint32 NPC_POUSSIN = 1045309;

    // Sorts du Spell.dbc de l'utilisateur (vérifiés le 20/12/2026)
    constexpr uint32 SPELL_BEC            = 59605;    // Coup transperçant : dégâts de l'arme + BP0, armure réduite (3 charges)
    constexpr uint32 SPELL_SAIGNEMENT     = 70278;    // Blessure transperçante : saignement 5 s
    constexpr uint32 SPELL_FUREUR         = 66721;    // Fureur ardente : +dégâts (BP0) et taille (BP1), cumulable, infini
    constexpr uint32 SPELL_FRENESIE       = 48142;    // Enrager : dégâts (BP0), vitesse d'attaque (BP1), taille (BP2), infini
    constexpr uint32 SPELL_TORNADE_VISUEL = 78274;    // Visuel de cyclone (visuel, infini)
    constexpr uint32 SPELL_PIQUE_VISUEL   = 23145;    // Plongeon (traînée + vitesse)
    constexpr uint32 SPELL_ONDE_VISUEL    = 64122;    // onde d'Ombre (dégâts ramenés à 1, rayon réduit)
    constexpr uint32 SPELL_COMETE_VISUEL  = 1002635;  // météorite des Arcanes (custom Azimov, chute 1 s)
    constexpr uint32 SPELL_DEGATS         = 79249;    // Puits de gravité : dégâts d'Ombre sur une seule cible
    constexpr uint32 SPELL_TONNEAU        = 64377;    // Lancer de tonneau (eff. 1 = dégâts), comme Gunzou
    constexpr uint32 SPELL_BERSERK        = 26662;

    // Cris du sombre phénix et de l'aigle d'Akil'zon (déjà dans le jeu)
    constexpr uint32 SON_PIQUE  = 15118;
    constexpr uint32 SON_ATTAQUE = 19162;
    constexpr uint32 SON_AILES  = 9978;

    // ----- Réglages : Normal / Héroïque / Tourment -----
    // 21/12 : dégâts des techniques et des poussins ×1,5 (premier essai jugé trop léger)
    constexpr int32  DEGATS_BEC[3]         = {   90000,  135000,  225000 };   // en plus du coup normal
    constexpr int32  DEGATS_SAIGNEMENT[3]  = {   12000,   18000,   30000 };   // par battement
    constexpr int32  DEGATS_PIQUE[3]       = {  112000,  158000,  255000 };
    constexpr int32  DEGATS_PLUME[3]       = {   75000,  112000,  180000 };
    constexpr int32  DEGATS_ECRASEMENT[3]  = {  135000,  195000,  315000 };
    constexpr int32  DEGATS_OURAGAN[3]     = {   45000,   68000,  120000 };   // par seconde
    constexpr int32  DEGATS_COMETE[3]      = {   82000,  120000,  195000 };
    constexpr int32  DEGATS_TONNEAU[3]     = {   75000,  105000,  165000 };
    constexpr int32  DEGATS_ONDE[3]        = {  120000,  172000,  285000 };
    constexpr uint32 PV_OEUF[3]            = { 300000,  600000, 1200000 };
    constexpr uint32 PV_POUSSIN[3]         = { 400000,  800000, 1600000 };
    constexpr float  MELEE_POUSSIN[3]      = {   13500,   21000,   36000 };   // par coup, avant armure
    constexpr uint8  NB_OEUFS[3]           = {      2,       3,       4 };
    constexpr uint32 ECLOSION_MS[3]        = {  14000,   12000,   10000 };
    constexpr uint32 FUREUR_MS[3]          = {  30000,   25000,   20000 };

    constexpr int32  FUREUR_DEGATS    = 4;        // % par charge
    constexpr int32  FUREUR_TAILLE    = 1;        // % par charge
    constexpr uint8  FUREUR_MAX       = 20;
    constexpr int32  FRENESIE_VITESSE = 30;       // % de vitesse d'attaque en phase 3
    constexpr float  RAYON_PIQUE      = 7.0f;
    constexpr float  RAYON_PLUME      = 4.5f;
    constexpr float  RAYON_ECRASEMENT = 9.0f;
    constexpr float  RAYON_OEIL       = 10.0f;    // zone sûre de l'Ouragan
    constexpr float  RAYON_ONDE       = 12.0f;
    constexpr float  HAUTEUR_ENVOL    = 11.0f;    // réduite toute seule si le plafond est bas
    constexpr float  TAILLE_POUSSIN   = 0.45f;
    constexpr uint32 BERSERK_MS       = 420000;
    constexpr float  PORTEE_INTRO     = 40.0f;

    enum Textes
    {
        TEXTE_INTRO        = 0,
        TEXTE_AGGRO        = 1,
        TEXTE_PIQUE        = 2,   // emote ($n = joueur visé)
        TEXTE_OEUFS        = 3,
        TEXTE_ECLOSION     = 4,   // emote
        TEXTE_PHASE2       = 5,
        TEXTE_IMITE_AZOP   = 6,
        TEXTE_IMITE_GUNZOU = 7,
        TEXTE_IMITE_NASMUS = 8,
        TEXTE_ENVOL        = 9,   // emote
        TEXTE_PHASE3       = 10,
        TEXTE_OURAGAN      = 11,  // emote
        TEXTE_TUE          = 12,
        TEXTE_ECHEC        = 13,
        TEXTE_BERSERK      = 14,
        TEXTE_MORT         = 15,
        TEXTE_IMITE_ONDE   = 16,  // emote
    };

    enum Evenements
    {
        EV_BEC = 1,
        EV_PIQUE,
        EV_OEUFS,
        EV_BOURRASQUE,
        EV_FUREUR,
        EV_IMITATION,
        EV_ENVOL,
        EV_OURAGAN,
        EV_BERSERK,
    };

    enum Points { POINT_PIQUE = 1, POINT_ENVOL, POINT_ATTERRIR };

    uint8 ModeDe(Creature const* c)
    {
        uint8 const d = uint8(c->GetMap()->GetDifficulty());
        return d >= 3 ? 2 : (d >= 1 ? 1 : 0);   // Prestige (2) éventuel = valeurs héroïques
    }

    // ------------------------------------------------------------------------------------------------
    // Œuf : éclot en Poussin s'il n'est pas cassé à temps
    // ------------------------------------------------------------------------------------------------
    struct npc_azimov_biloutte_oeufAI : public ScriptedAI
    {
        npc_azimov_biloutte_oeufAI(Creature* creature) : ScriptedAI(creature) { }

        void Reset() override
        {
            me->SetReactState(REACT_PASSIVE);
            me->SetControlled(true, UNIT_STATE_ROOT);
            _eclosion = ECLOSION_MS[ModeDe(me)];
        }

        void AttackStart(Unit* /*who*/) override { }
        void EnterEvadeMode(EvadeReason /*why*/) override { }

        void UpdateAI(uint32 diff) override
        {
            if (!me->IsAlive() || _eclos)
                return;
            if (_eclosion > diff)
            {
                _eclosion -= diff;
                return;
            }
            _eclos = true;
            TempSummon* invoc = me->ToTempSummon();
            Creature* boss = invoc ? ObjectAccessor::GetCreature(*me, invoc->GetSummonerGUID()) : nullptr;
            if (boss && boss->IsAlive() && boss->IsEngaged())
                boss->SummonCreature(NPC_POUSSIN, me->GetPosition(), TEMPSUMMON_CORPSE_TIMED_DESPAWN, 5000);
            me->DespawnOrUnsummon();
        }

    private:
        uint32 _eclosion = 14000;
        bool _eclos = false;
    };

    // Poussin : petit, rapide, saute sur un joueur au hasard
    struct npc_azimov_biloutte_poussinAI : public ScriptedAI
    {
        npc_azimov_biloutte_poussinAI(Creature* creature) : ScriptedAI(creature) { }

        void EnterEvadeMode(EvadeReason /*why*/) override
        {
            me->DespawnOrUnsummon();
        }

        void UpdateAI(uint32 /*diff*/) override
        {
            if (UpdateVictim())
                DoMeleeAttackIfReady();
        }
    };

    // ------------------------------------------------------------------------------------------------
    // Biloutte
    // ------------------------------------------------------------------------------------------------
    struct boss_azimov_biloutteAI : public ScriptedAI
    {
        boss_azimov_biloutteAI(Creature* creature) : ScriptedAI(creature), _summons(creature) { }

        void Reset() override
        {
            _events.Reset();
            _summons.DespawnAll();
            _phase = 1;
            _fureur = 0;
            _occupe = 0;
            _imitation = uint8(urand(0, 2));
            ++_combat;
            me->RemoveAurasDueToSpell(SPELL_FUREUR);
            me->RemoveAurasDueToSpell(SPELL_FRENESIE);
            me->RemoveAurasDueToSpell(SPELL_TORNADE_VISUEL);
            me->RemoveAurasDueToSpell(SPELL_PIQUE_VISUEL);
            me->SetControlled(false, UNIT_STATE_ROOT);
            me->SetDisableGravity(false);
            me->SetReactState(REACT_AGGRESSIVE);
        }

        void MoveInLineOfSight(Unit* who) override
        {
            if (!_introFaite && who && who->GetTypeId() == TYPEID_PLAYER && !me->IsEngaged()
                && me->IsValidAttackTarget(who) && me->IsWithinDist(who, PORTEE_INTRO) && me->IsWithinLOSInMap(who))
            {
                _introFaite = true;
                Talk(TEXTE_INTRO);
            }
            ScriptedAI::MoveInLineOfSight(who);
        }

        void JustEngagedWith(Unit* /*who*/) override
        {
            _introFaite = true;
            Talk(TEXTE_AGGRO);
            Plumes(10);
            _events.ScheduleEvent(EV_BEC, 4000);
            _events.ScheduleEvent(EV_PIQUE, 8000);
            _events.ScheduleEvent(EV_OEUFS, 15000);
            _events.ScheduleEvent(EV_BOURRASQUE, 24000);
            _events.ScheduleEvent(EV_FUREUR, FUREUR_MS[ModeDe(me)]);
            if (ModeDe(me) == 2)
                _events.ScheduleEvent(EV_BERSERK, BERSERK_MS);
        }

        void KilledUnit(Unit* victim) override
        {
            if (victim->GetTypeId() != TYPEID_PLAYER)
                return;
            Fureur(1);
            Talk(TEXTE_TUE);
        }

        void EnterEvadeMode(EvadeReason why) override
        {
            if (me->IsEngaged())
                Talk(TEXTE_ECHEC);
            me->SetControlled(false, UNIT_STATE_ROOT);
            me->SetDisableGravity(false);
            _summons.DespawnAll();
            ScriptedAI::EnterEvadeMode(why);
        }

        void JustDied(Unit* /*killer*/) override
        {
            AzimovTerrasseBossVaincu(me, 3);
            ++_combat;
            Talk(TEXTE_MORT);
            _summons.DespawnAll();
        }

        void JustSummoned(Creature* summon) override
        {
            _summons.Summon(summon);
            uint8 const m = ModeDe(me);
            if (summon->GetEntry() == NPC_OEUF)
            {
                summon->SetMaxHealth(PV_OEUF[m]);
                summon->SetFullHealth();
            }
            else if (summon->GetEntry() == NPC_POUSSIN)
            {
                summon->SetMaxHealth(PV_POUSSIN[m]);
                summon->SetFullHealth();
                summon->SetObjectScale(TAILLE_POUSSIN);
                // le core multiplie par la durée de l'attaque en secondes
                float const melee = MELEE_POUSSIN[m] * 1000.0f / float(std::max<uint32>(500, summon->GetBaseAttackTime(BASE_ATTACK)));
                summon->SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, melee * 0.85f);
                summon->SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, melee * 1.15f);
                summon->UpdateDamagePhysical(BASE_ATTACK);
                summon->SetSpeedRate(MOVE_RUN, 1.3f);
                Talk(TEXTE_ECLOSION);
                if (Player* cible = JoueurAuHasard())
                    if (summon->AI())
                        summon->AI()->AttackStart(cible);
            }
        }

        void SummonedCreatureDespawn(Creature* summon) override
        {
            _summons.Despawn(summon);
        }

        void DamageTaken(Unit* /*attacker*/, uint32& damage) override
        {
            if (damage >= me->GetHealth())
                return;
            if (_phase == 1 && me->HealthBelowPctDamaged(70, damage))
            {
                _phase = 2;
                Talk(TEXTE_PHASE2);
                _events.ScheduleEvent(EV_ENVOL, 3000);
                _events.ScheduleEvent(EV_IMITATION, 12000);
            }
            else if (_phase == 2 && !_occupe && me->HealthBelowPctDamaged(35, damage))
            {
                _phase = 3;
                Talk(TEXTE_PHASE3);
                Plumes(16);
                me->CastSpell(me, SPELL_FRENESIE, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                    .AddSpellMod(SPELLVALUE_BASE_POINT0, 10)
                    .AddSpellMod(SPELLVALUE_BASE_POINT1, FRENESIE_VITESSE)
                    .AddSpellMod(SPELLVALUE_BASE_POINT2, 10));
                _events.ScheduleEvent(EV_OURAGAN, 6000);
            }
        }

        void UpdateAI(uint32 diff) override
        {
            if (!UpdateVictim())
                return;

            // Envol et Ouragan : le reste attend (avec une durée limite, pour ne jamais rester bloqué)
            if (_occupe)
            {
                if (_occupe > diff)
                    _occupe -= diff;
                else
                    Reprendre();
                return;
            }

            _events.Update(diff);
            if (me->HasUnitState(UNIT_STATE_CASTING | UNIT_STATE_CHARGING))
                return;

            uint8 const m = ModeDe(me);
            while (uint32 ev = _events.ExecuteEvent())
            {
                switch (ev)
                {
                    case EV_BEC:
                        if (Unit* victim = me->GetVictim())
                            if (me->IsWithinMeleeRange(victim))
                            {
                                me->CastSpell(victim, SPELL_BEC, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(DEGATS_BEC[m]));
                                me->CastSpell(victim, SPELL_SAIGNEMENT, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(DEGATS_SAIGNEMENT[m]));
                                _events.ScheduleEvent(EV_BEC, 8000);
                                break;
                            }
                        _events.ScheduleEvent(EV_BEC, 1000);
                        break;
                    case EV_PIQUE:
                        Pique();
                        if (_phase == 3)
                        {
                            PlusTard(3500, [](boss_azimov_biloutteAI* ai) { ai->Pique(); });
                            PlusTard(7000, [](boss_azimov_biloutteAI* ai) { ai->Pique(); });
                            _events.DelayEvents(uint32(7500));
                        }
                        _events.ScheduleEvent(EV_PIQUE, _phase == 3 ? 23000 : 13000);
                        break;
                    case EV_OEUFS:
                        Pondre();
                        _events.ScheduleEvent(EV_OEUFS, 42000);
                        break;
                    case EV_BOURRASQUE:
                        Bourrasque();
                        _events.ScheduleEvent(EV_BOURRASQUE, 28000);
                        break;
                    case EV_FUREUR:
                        Fureur(1);
                        _events.ScheduleEvent(EV_FUREUR, FUREUR_MS[m]);
                        break;
                    case EV_IMITATION:
                        Imiter();
                        _events.DelayEvents(uint32(4000));
                        _events.ScheduleEvent(EV_IMITATION, 26000);
                        break;
                    case EV_ENVOL:
                        _events.ScheduleEvent(EV_ENVOL, 65000);
                        Envol();
                        return;
                    case EV_OURAGAN:
                        _events.ScheduleEvent(EV_OURAGAN, 45000);
                        Ouragan();
                        return;
                    case EV_BERSERK:
                        Talk(TEXTE_BERSERK);
                        DoCastSelf(SPELL_BERSERK, true);
                        break;
                    default:
                        break;
                }
            }

            DoMeleeAttackIfReady();
        }

    private:
        // --- Outils --------------------------------------------------------------------------------
        // Exécute plus tard, seulement si c'est toujours le même combat
        void PlusTard(uint32 ms, std::function<void(boss_azimov_biloutteAI*)> action)
        {
            Creature* boss = me;
            uint32 const combat = _combat;
            me->m_Events.AddEventAtOffset([boss, combat, action]()
            {
                if (!boss->IsInWorld() || !boss->IsAlive() || !boss->IsEngaged())
                    return;
                boss_azimov_biloutteAI* ai = dynamic_cast<boss_azimov_biloutteAI*>(boss->AI());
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

        // Un joueur au hasard, pas le tank s'il y a quelqu'un d'autre
        Player* JoueurAuHasard() const
        {
            std::vector<Player*> liste = Joueurs(80.0f);
            if (liste.size() > 1)
                liste.erase(std::remove(liste.begin(), liste.end(), me->GetVictim()), liste.end());
            return liste.empty() ? nullptr : liste[urand(0, uint32(liste.size() - 1))];
        }

        // Dégâts pour un seul joueur (jamais ses voisins ni les sujets)
        void Frapper(Player* p, int32 degats)
        {
            me->CastSpell(p, SPELL_DEGATS, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(std::max<int32>(1, degats)));
        }

        // Joueurs autour d'un point au sol
        void FrapperZone(Position const& centre, float rayon, int32 degats)
        {
            for (Player* p : Joueurs(150.0f))
                if (p->GetExactDist2d(centre.GetPositionX(), centre.GetPositionY()) <= rayon
                    && std::fabs(p->GetPositionZ() - centre.GetPositionZ()) <= 8.0f)
                    Frapper(p, degats);
        }

        // Battement d'ailes (son seulement).
        // Ne pas utiliser 39166 « Explosion du cyclone de plumes » : son projectile fige le client 4.3.4 (testé en jeu le 20/12).
        void Plumes(uint8 /*n*/)
        {
            me->PlayDirectSound(SON_AILES);
        }

        void Onde()
        {
            me->CastSpell(me, SPELL_ONDE_VISUEL, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                .AddSpellBP0(1)
                .AddSpellMod(SPELLVALUE_RADIUS_MOD, 1));
        }

        // Comètes : 1 s de chute, puis dégâts (une seule fois par joueur, même si plusieurs tombent au même endroit)
        void Cometes(std::vector<Position> const& points, float rayon, int32 degats)
        {
            for (Position const& point : points)
                me->CastSpell(point, SPELL_COMETE_VISUEL, true);
            PlusTard(1000, [points, rayon, degats](boss_azimov_biloutteAI* ai)
            {
                for (Player* p : ai->Joueurs(150.0f))
                    for (Position const& point : points)
                        if (p->GetExactDist2d(point.GetPositionX(), point.GetPositionY()) <= rayon
                            && std::fabs(p->GetPositionZ() - point.GetPositionZ()) <= 8.0f)
                        {
                            ai->Frapper(p, degats);
                            break;
                        }
            });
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
                    return p;
            }
            return centre;
        }

        void Fureur(uint8 charges)
        {
            if (_fureur >= FUREUR_MAX)
                return;
            _fureur = std::min<uint8>(FUREUR_MAX, _fureur + charges);
            Aura* aura = me->GetAura(SPELL_FUREUR);
            if (!aura)
            {
                me->CastSpell(me, SPELL_FUREUR, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                    .AddSpellMod(SPELLVALUE_BASE_POINT0, FUREUR_DEGATS)
                    .AddSpellMod(SPELLVALUE_BASE_POINT1, FUREUR_TAILLE));
                aura = me->GetAura(SPELL_FUREUR);
            }
            if (aura && aura->GetStackAmount() != _fureur)
                aura->SetStackAmount(_fureur);
        }

        // Arrête tout le reste pendant au plus « ms »
        void Occuper(uint32 ms)
        {
            _occupe = ms;
            me->AttackStop();
            me->SetReactState(REACT_PASSIVE);
            me->GetMotionMaster()->Clear();
            me->GetMotionMaster()->MoveIdle();
        }

        void Reprendre()
        {
            _occupe = 0;
            me->RemoveAurasDueToSpell(SPELL_TORNADE_VISUEL);
            me->SetControlled(false, UNIT_STATE_ROOT);
            me->SetDisableGravity(false);

            // Sécurité : jamais coincé en l'air
            float x = me->GetPositionX(), y = me->GetPositionY(), z = _sol.GetPositionZ();
            me->UpdateAllowedPositionZ(x, y, z);
            if (std::fabs(me->GetPositionZ() - z) > 5.0f)
                me->NearTeleportTo(x, y, z, me->GetOrientation());

            me->SetReactState(REACT_AGGRESSIVE);
            if (Unit* cible = SelectTarget(SELECT_TARGET_MAXTHREAT, 0, 0.0f, false))
                AttackStart(cible);
        }

        // --- Piqué ---------------------------------------------------------------------------------
        void Pique()
        {
            if (_occupe)
                return;
            Player* cible = JoueurAuHasard();
            if (!cible)
                return;
            Talk(TEXTE_PIQUE, cible);
            me->PlayDirectSound(SON_PIQUE);
            Position const point = cible->GetPosition();
            int32 const degats = DEGATS_PIQUE[ModeDe(me)];
            PlusTard(1800, [point, degats](boss_azimov_biloutteAI* ai)
            {
                if (ai->_occupe)
                    return;
                float const d = ai->me->GetExactDist(point);
                ai->me->CastSpell(ai->me, SPELL_PIQUE_VISUEL, true);
                ai->me->GetMotionMaster()->MoveCharge(point.GetPositionX(), point.GetPositionY(), point.GetPositionZ(), 45.0f, POINT_PIQUE);
                ai->PlusTard(std::max<uint32>(100, uint32(d / 45.0f * 1000.0f)), [point, degats](boss_azimov_biloutteAI* ai2)
                {
                    ai2->me->RemoveAurasDueToSpell(SPELL_PIQUE_VISUEL);
                    ai2->Onde();
                    ai2->Plumes(4);
                    ai2->FrapperZone(point, RAYON_PIQUE, degats);
                });
            });
        }

        // --- Œufs ----------------------------------------------------------------------------------
        void Pondre()
        {
            Talk(TEXTE_OEUFS);
            uint8 const n = NB_OEUFS[ModeDe(me)];
            float const depart = frand(0.0f, 2.0f * float(M_PI));
            for (uint8 i = 0; i < n; ++i)
                me->SummonCreature(NPC_OEUF, PointVisible(me->GetPosition(), depart + float(i) * 2.0f * float(M_PI) / float(n), 15.0f),
                    TEMPSUMMON_CORPSE_TIMED_DESPAWN, 2000);
        }

        // --- Bourrasque ----------------------------------------------------------------------------
        void Bourrasque()
        {
            Plumes(12);
            me->PlayDirectSound(SON_ATTAQUE);
            for (Player* p : Joueurs(35.0f))
                if (p != me->GetVictim() && me->IsWithinLOSInMap(p))
                    p->KnockbackFrom(me->GetPositionX(), me->GetPositionY(), 14.0f, 7.0f);   // environ 10 m
        }

        // --- Imitations ----------------------------------------------------------------------------
        void Imiter()
        {
            uint8 const m = ModeDe(me);
            switch (_imitation++ % 3)
            {
                case 0:   // Azop : pluie de comètes
                {
                    Talk(TEXTE_IMITE_AZOP);
                    int32 const degats = DEGATS_COMETE[m];
                    for (uint8 i = 0; i < 5; ++i)
                        PlusTard(1200 + 700 * i, [degats](boss_azimov_biloutteAI* ai)
                        {
                            std::vector<Player*> const liste = ai->Joueurs(80.0f);
                            if (!liste.empty())
                                ai->Cometes({ liste[urand(0, uint32(liste.size() - 1))]->GetPosition() }, 6.0f, degats);
                        });
                    break;
                }
                case 1:   // Gunzou : tonneaux
                {
                    Talk(TEXTE_IMITE_GUNZOU);
                    int32 const degats = DEGATS_TONNEAU[m];
                    for (uint8 i = 0; i < 3; ++i)
                        PlusTard(1200 + 1200 * i, [degats](boss_azimov_biloutteAI* ai)
                        {
                            if (Player* cible = ai->JoueurAuHasard())
                                ai->me->CastSpell(cible, SPELL_TONNEAU, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                                    .AddSpellMod(SPELLVALUE_BASE_POINT1, degats));
                        });
                    break;
                }
                default:  // Nasmus : attire tout le monde, puis onde 3 s après
                {
                    Talk(TEXTE_IMITE_NASMUS);
                    Talk(TEXTE_IMITE_ONDE);
                    int32 const degats = DEGATS_ONDE[m];
                    PlusTard(1500, [](boss_azimov_biloutteAI* ai)
                    {
                        for (Player* p : ai->Joueurs(60.0f))
                        {
                            float const d = p->GetExactDist2d(ai->me->GetPositionX(), ai->me->GetPositionY());
                            if (p == ai->me->GetVictim() || d <= 5.0f || !ai->me->IsWithinLOSInMap(p))
                                continue;
                            p->KnockbackFrom(ai->me->GetPositionX(), ai->me->GetPositionY(), -std::min(45.0f, (d - 3.0f) / 0.62f), 6.0f);
                        }
                    });
                    PlusTard(4500, [degats](boss_azimov_biloutteAI* ai)
                    {
                        ai->Onde();
                        for (Player* p : ai->Joueurs(60.0f))
                            if (p != ai->me->GetVictim() && p->GetExactDist2d(ai->me->GetPositionX(), ai->me->GetPositionY()) <= RAYON_ONDE)
                                ai->Frapper(p, degats);
                    });
                    break;
                }
            }
        }

        // --- Envol ---------------------------------------------------------------------------------
        void Envol()
        {
            Talk(TEXTE_ENVOL);
            me->PlayDirectSound(SON_ATTAQUE);
            Plumes(12);
            _sol = me->GetPosition();
            Occuper(14000);

            // Hauteur réduite sous un plafond bas
            float h = HAUTEUR_ENVOL;
            while (h > 4.0f && !me->IsWithinLOS(_sol.GetPositionX(), _sol.GetPositionY(), _sol.GetPositionZ() + h + 4.0f))
                h -= 1.0f;
            me->SetDisableGravity(true);
            Position haut = _sol;
            haut.m_positionZ += h;
            me->GetMotionMaster()->MoveTakeoff(POINT_ENVOL, haut, 9.0f);

            uint8 const m = ModeDe(me);
            int32 const degats = DEGATS_PLUME[m];
            uint8 const enPlus = uint8(2 + m);
            for (uint8 vague = 0; vague < 6; ++vague)
                PlusTard(2000 + 1300 * vague, [degats, enPlus](boss_azimov_biloutteAI* ai)
                {
                    ai->Plumes(5);
                    std::vector<Position> points;
                    for (Player* p : ai->Joueurs(80.0f))
                        points.push_back(p->GetPosition());
                    for (uint8 i = 0; i < enPlus; ++i)
                        points.push_back(ai->PointVisible(ai->_sol, frand(0.0f, 2.0f * float(M_PI)), frand(5.0f, 20.0f)));
                    ai->Cometes(points, RAYON_PLUME, degats);
                });

            // Retour au sol sur un joueur
            int32 const ecrasement = DEGATS_ECRASEMENT[m];
            PlusTard(10300, [ecrasement](boss_azimov_biloutteAI* ai)
            {
                Player* cible = ai->JoueurAuHasard();
                Position const point = cible ? cible->GetPosition() : ai->_sol;
                if (cible)
                    ai->Talk(TEXTE_PIQUE, cible);
                ai->me->PlayDirectSound(SON_PIQUE);
                ai->PlusTard(1500, [point, ecrasement](boss_azimov_biloutteAI* ai2)
                {
                    float const d = ai2->me->GetExactDist(point);
                    ai2->me->GetMotionMaster()->MoveLand(POINT_ATTERRIR, point, 30.0f);
                    ai2->PlusTard(std::max<uint32>(100, uint32(d / 30.0f * 1000.0f)), [point, ecrasement](boss_azimov_biloutteAI* ai3)
                    {
                        ai3->_sol = point;
                        ai3->Onde();
                        ai3->Plumes(8);
                        ai3->FrapperZone(point, RAYON_ECRASEMENT, ecrasement);
                        if (ai3->_occupe)
                            ai3->Reprendre();
                    });
                });
            });
        }

        // --- Ouragan de l'Infini -------------------------------------------------------------------
        void Ouragan()
        {
            Talk(TEXTE_OURAGAN);
            me->PlayDirectSound(SON_ATTAQUE);
            _sol = me->GetPosition();
            Occuper(13500);
            me->SetControlled(true, UNIT_STATE_ROOT);
            me->CastSpell(me, SPELL_TORNADE_VISUEL, true);

            int32 const degats = DEGATS_OURAGAN[ModeDe(me)];
            for (uint8 t = 0; t < 7; ++t)
                PlusTard(3500 + 1000 * t, [degats](boss_azimov_biloutteAI* ai)
                {
                    ai->Plumes(8);
                    for (Player* p : ai->Joueurs(150.0f))
                        if (p->GetExactDist2d(ai->me->GetPositionX(), ai->me->GetPositionY()) > RAYON_OEIL)
                            ai->Frapper(p, degats);
                });
            PlusTard(10500, [](boss_azimov_biloutteAI* ai)
            {
                if (ai->_occupe)
                    ai->Reprendre();
                ai->Bourrasque();
            });
        }

        EventMap _events;
        SummonList _summons;
        Position _sol;
        uint32 _combat = 0;
        uint32 _occupe = 0;      // ms restantes d'Envol / Ouragan, 0 = combat normal
        uint8 _phase = 1;
        uint8 _fureur = 0;
        uint8 _imitation = 0;
        bool _introFaite = false;
    };
}

void AddSC_azimov_boss_biloutte()
{
    using namespace AzBiloutte;
    RegisterCreatureAI(boss_azimov_biloutteAI);
    RegisterCreatureAI(npc_azimov_biloutte_oeufAI);
    RegisterCreatureAI(npc_azimov_biloutte_poussinAI);
}
