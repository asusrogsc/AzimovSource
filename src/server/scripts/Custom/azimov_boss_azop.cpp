/*
 * Azimov - Terrasse des Magistères (Midnight, map 1402) : boss « Azop » <Du Cosmo infini>
 *   PNJ 1045218 (Normal) / 1045219 (Héroïque, difficulty_entry_1) / 1045220 (Tourment, difficulty_entry_3).
 *   Adds « Éclat d'étoile » 1045300 / 1045301 / 1045302.
 *
 *   Entrée de la salle : au premier joueur hostile à moins de 10 m du point d'entrée, Azop parle (texte 0,
 *     son 26687 « respiration »), une seule fois, sans engager le combat.
 *
 *   Phase 1 (100-60 %)
 *     - Comète cosmique : un joueur au hasard (le tank seulement s'il est seul) est marqué 3 s, puis une
 *       comète des Arcanes tombe là où il se trouve : gros dégâts à 8 m.
 *     - Souffle du Vide : Souffle infini (102569, cône devant lui), dégâts fixés par le script.
 *     - Griffe stellaire : Fracasser armure (58461) sur le tank, se cumule.
 *   Phase 2 (60-30 %) : en plus, Pluie de comètes : 5 comètes (0,5 s d'écart) sur des joueurs au hasard,
 *     6 m ; les premiers impacts font naître des Éclats d'étoile (1 / 2 / 3 selon le mode) qui foncent
 *     sur un joueur au hasard (pas le tank).
 *   Phase 3 (< 30 %) : Effondrement stellaire toutes les 30 s : annoncé 5 s avant, comète au centre de la
 *     salle, dégâts selon la distance (100 % au centre, 10 % à 40 m et plus). Comètes cosmiques plus
 *     rapprochées. En Tourment la Pluie continue aussi en phase 3.
 *   Tourment : Berserk (26662) après 6 minutes.
 *   Mort : fin du donjon pour l'outil Donjons (groupe de recherche) via LFGMgr::FinishDungeon.
 *
 * Visuel des comètes = sort 1002635 (météorite des Arcanes de la cape des comètes, chute 1 s),
 * dégâts = 1002629 (zone 20 m réduite par SPELLVALUE_RADIUS_MOD), montants réglés ci-dessous par mode.
 */

#include "ScriptMgr.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "Group.h"
#include "LFGMgr.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "ScriptedCreature.h"
#include "SpellDefines.h"
#include "TemporarySummon.h"
#include <vector>

namespace AzAzop
{
    constexpr uint32 NPC_ECLAT = 1045300;

    constexpr uint32 SPELL_COMETE_VISUEL = 1002635;   // météorite + cratère (Arcanes), chute de 1 s
    constexpr uint32 SPELL_COMETE_DEGATS = 1002629;   // dégâts des Arcanes, zone 20 m
    constexpr uint32 SPELL_SOUFFLE       = 102569;    // Souffle infini (cône)
    constexpr uint32 SPELL_GRIFFE        = 58461;     // Fracasser armure (cumulable)
    constexpr uint32 SPELL_BERSERK       = 26662;
    constexpr float  RAYON_SORT_DEGATS   = 20.0f;     // rayon du DBC de 1002629

    //                                       Normal   Héroïque  Tourment
    constexpr int32 DEGATS_COMETE[3]       = {  70000,  100000,  160000 };
    constexpr int32 DEGATS_PLUIE[3]        = {  35000,   50000,   80000 };
    constexpr int32 DEGATS_SOUFFLE[3]      = {  90000,  130000,  220000 };
    constexpr int32 DEGATS_EFFONDREMENT[3] = { 180000,  260000,  400000 };
    constexpr uint8 ECLATS_PAR_PLUIE[3]    = {      1,       2,       3 };
    constexpr uint32 RECHARGE_COMETE[3]    = {  15000,   13000,   11000 };
    constexpr uint32 RECHARGE_PLUIE[3]     = {  20000,   18000,   15000 };

    constexpr float RAYON_COMETE  = 8.0f;
    constexpr float RAYON_PLUIE   = 6.0f;
    constexpr float PORTEE_EFFONDREMENT = 40.0f;
    constexpr uint32 BERSERK_MS   = 6 * MINUTE * IN_MILLISECONDS;

    // Entrée de la salle (.gps du 16/12/2026)
    constexpr float ENTREE_X = 11373.08f, ENTREE_Y = -5111.64f, ENTREE_Z = 192.79f, ENTREE_RAYON = 10.0f;

    enum Textes
    {
        TEXTE_ENTREE        = 0,   // + son 26687
        TEXTE_AGGRO         = 1,
        TEXTE_COMETE_EMOTE  = 2,   // emote de raid ($n = joueur visé)
        TEXTE_COMETE_MURMURE= 3,   // murmure de raid au joueur visé
        TEXTE_COMETE_CRI    = 4,
        TEXTE_PHASE2        = 5,
        TEXTE_PLUIE         = 6,
        TEXTE_PHASE3        = 7,
        TEXTE_EFFONDREMENT  = 8,
        TEXTE_TUE           = 9,
        TEXTE_ECHEC         = 10,
        TEXTE_MORT          = 11,
        TEXTE_BERSERK       = 12,
        TEXTE_SOUFFLE       = 13,
    };

    enum Evenements
    {
        EV_COMETE = 1,
        EV_SOUFFLE,
        EV_GRIFFE,
        EV_PLUIE,
        EV_EFFONDREMENT,
        EV_BERSERK,
    };

    struct boss_azimov_azopAI : public ScriptedAI
    {
        boss_azimov_azopAI(Creature* creature) : ScriptedAI(creature), _summons(creature) { }

        void Reset() override
        {
            _events.Reset();
            _summons.DespawnAll();
            _phase = 1;
        }

        uint8 Mode() const
        {
            uint8 const d = uint8(me->GetMap()->GetDifficulty());
            return d >= 3 ? 2 : (d >= 1 ? 1 : 0);   // Prestige (2) éventuel = valeurs héroïques
        }

        void MoveInLineOfSight(Unit* who) override
        {
            if (!_entreeFaite && who && who->GetTypeId() == TYPEID_PLAYER && !me->IsEngaged()
                && me->IsValidAttackTarget(who)
                && who->GetDistance(ENTREE_X, ENTREE_Y, ENTREE_Z) <= ENTREE_RAYON)
            {
                _entreeFaite = true;
                Talk(TEXTE_ENTREE);
            }
            ScriptedAI::MoveInLineOfSight(who);
        }

        void JustEngagedWith(Unit* /*who*/) override
        {
            _entreeFaite = true;
            Talk(TEXTE_AGGRO);
            uint8 const m = Mode();
            _events.ScheduleEvent(EV_GRIFFE, 6000);
            _events.ScheduleEvent(EV_COMETE, 10000);
            _events.ScheduleEvent(EV_SOUFFLE, 16000);
            if (m == 2)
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
            _summons.DespawnAll();
            ScriptedAI::EnterEvadeMode(why);
        }

        void JustSummoned(Creature* summon) override
        {
            _summons.Summon(summon);
        }

        void SummonedCreatureDespawn(Creature* summon) override
        {
            _summons.Despawn(summon);
        }

        void JustDied(Unit* /*killer*/) override
        {
            Talk(TEXTE_MORT);
            _summons.DespawnAll();

            // Fin du donjon pour l'outil Donjons (groupe formé par la recherche)
            Map::PlayerList const& joueurs = me->GetMap()->GetPlayers();
            for (Map::PlayerList::const_iterator itr = joueurs.begin(); itr != joueurs.end(); ++itr)
            {
                Player* p = itr->GetSource();
                if (!p)
                    continue;
                if (Group* g = p->GetGroup())
                {
                    if (g->isLFGGroup())
                        sLFGMgr->FinishDungeon(g->GetGUID(), sLFGMgr->GetDungeon(g->GetGUID()), me->GetMap());
                    break;
                }
            }
        }

        void DamageTaken(Unit* /*attacker*/, uint32& /*damage*/) override
        {
            if (_phase == 1 && HealthBelowPct(60))
            {
                _phase = 2;
                Talk(TEXTE_PHASE2);
                _events.ScheduleEvent(EV_PLUIE, 3000);
            }
            else if (_phase == 2 && HealthBelowPct(30))
            {
                _phase = 3;
                Talk(TEXTE_PHASE3);
                if (Mode() != 2)
                    _events.CancelEvent(EV_PLUIE);
                _events.ScheduleEvent(EV_EFFONDREMENT, 5000);
            }
        }

        void UpdateAI(uint32 diff) override
        {
            if (!UpdateVictim())
                return;

            _events.Update(diff);
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;

            uint8 const m = Mode();
            while (uint32 ev = _events.ExecuteEvent())
            {
                switch (ev)
                {
                    case EV_GRIFFE:
                        DoCastVictim(SPELL_GRIFFE);
                        _events.ScheduleEvent(EV_GRIFFE, 8000);
                        break;
                    case EV_COMETE:
                        CometeCosmique();
                        _events.ScheduleEvent(EV_COMETE, _phase == 3 ? RECHARGE_COMETE[m] * 3 / 4 : RECHARGE_COMETE[m]);
                        break;
                    case EV_SOUFFLE:
                        if (Unit* victim = me->GetVictim())
                        {
                            Talk(TEXTE_SOUFFLE);
                            me->CastSpell(victim, SPELL_SOUFFLE, CastSpellExtraArgs().AddSpellBP0(DEGATS_SOUFFLE[m]));
                        }
                        _events.ScheduleEvent(EV_SOUFFLE, urand(20000, 25000));
                        break;
                    case EV_PLUIE:
                        PluieDeCometes();
                        _events.ScheduleEvent(EV_PLUIE, RECHARGE_PLUIE[m]);
                        break;
                    case EV_EFFONDREMENT:
                        EffondrementStellaire();
                        _events.ScheduleEvent(EV_EFFONDREMENT, 30000);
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
        // Joueur au hasard, hors tank s'il y a quelqu'un d'autre
        Unit* JoueurAuHasard()
        {
            if (Unit* t = SelectTarget(SELECT_TARGET_RANDOM, 1, 100.0f, true))
                return t;
            return SelectTarget(SELECT_TARGET_RANDOM, 0, 100.0f, true);
        }

        // Comète : visuel tout de suite, dégâts 1 s après (chute du modèle)
        void Comete(Position const& point, int32 degats, float rayon, bool eclat)
        {
            me->CastSpell(point, SPELL_COMETE_VISUEL, true);
            Creature* boss = me;
            me->m_Events.AddEventAtOffset([boss, point, degats, rayon, eclat]()
            {
                if (!boss->IsInWorld() || !boss->IsAlive() || !boss->IsEngaged())
                    return;
                boss->CastSpell(point, SPELL_COMETE_DEGATS, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                    .AddSpellBP0(degats)
                    .AddSpellMod(SPELLVALUE_RADIUS_MOD, int32(rayon / RAYON_SORT_DEGATS * 10000.0f)));
                if (eclat)
                    if (boss_azimov_azopAI* ai = dynamic_cast<boss_azimov_azopAI*>(boss->AI()))
                        ai->InvoquerEclat(point);
            }, Milliseconds(1000));
        }

        void CometeCosmique()
        {
            Unit* cible = JoueurAuHasard();
            if (!cible)
                return;
            Talk(TEXTE_COMETE_EMOTE, cible);
            Talk(TEXTE_COMETE_MURMURE, cible);
            if (roll_chance_i(30))
                Talk(TEXTE_COMETE_CRI);
            ObjectGuid const guid = cible->GetGUID();
            int32 const degats = DEGATS_COMETE[Mode()];
            Creature* boss = me;
            // 3 s pour s'éloigner : la comète tombe là où le joueur se trouve à ce moment-là
            me->m_Events.AddEventAtOffset([boss, guid, degats]()
            {
                if (!boss->IsInWorld() || !boss->IsAlive() || !boss->IsEngaged())
                    return;
                Unit* u = ObjectAccessor::GetUnit(*boss, guid);
                if (!u || !u->IsAlive() || u->GetMap() != boss->GetMap())
                    return;
                if (boss_azimov_azopAI* ai = dynamic_cast<boss_azimov_azopAI*>(boss->AI()))
                    ai->Comete(u->GetPosition(), degats, RAYON_COMETE, false);
            }, Milliseconds(3000));
        }

        void PluieDeCometes()
        {
            Talk(TEXTE_PLUIE);
            uint8 const m = Mode();
            uint8 const eclats = ECLATS_PAR_PLUIE[m];
            int32 const degats = DEGATS_PLUIE[m];
            Creature* boss = me;
            for (uint8 i = 0; i < 5; ++i)
            {
                bool const eclat = i < eclats;
                me->m_Events.AddEventAtOffset([boss, degats, eclat]()
                {
                    if (!boss->IsInWorld() || !boss->IsAlive() || !boss->IsEngaged())
                        return;
                    boss_azimov_azopAI* ai = dynamic_cast<boss_azimov_azopAI*>(boss->AI());
                    if (!ai)
                        return;
                    Unit* u = ai->JoueurAuHasard();
                    if (!u)
                        return;
                    ai->Comete(u->GetRandomNearPosition(3.0f), degats, RAYON_PLUIE, eclat);
                }, Milliseconds(500 * i));
            }
        }

        void EffondrementStellaire()
        {
            Talk(TEXTE_EFFONDREMENT);
            Position const centre = me->GetHomePosition();
            int32 const max = DEGATS_EFFONDREMENT[Mode()];
            Creature* boss = me;
            // visuel : une comète au centre et 6 autour, 4 s après l'annonce ; dégâts 1 s plus tard
            me->m_Events.AddEventAtOffset([boss, centre]()
            {
                if (!boss->IsInWorld() || !boss->IsAlive() || !boss->IsEngaged())
                    return;
                boss->CastSpell(centre, SPELL_COMETE_VISUEL, true);
                for (uint8 i = 0; i < 6; ++i)
                {
                    Position p = centre;
                    float const a = float(i) * float(M_PI) / 3.0f;
                    p.m_positionX += 7.0f * std::cos(a);
                    p.m_positionY += 7.0f * std::sin(a);
                    boss->CastSpell(p, SPELL_COMETE_VISUEL, true);
                }
            }, Milliseconds(4000));
            me->m_Events.AddEventAtOffset([boss, centre, max]()
            {
                if (!boss->IsInWorld() || !boss->IsAlive() || !boss->IsEngaged())
                    return;
                Map::PlayerList const& joueurs = boss->GetMap()->GetPlayers();
                for (Map::PlayerList::const_iterator itr = joueurs.begin(); itr != joueurs.end(); ++itr)
                {
                    Player* p = itr->GetSource();
                    if (!p || !p->IsAlive() || p->IsGameMaster() || p->GetDistance(centre) > 100.0f)
                        continue;
                    float const d = p->GetExactDist2d(centre.GetPositionX(), centre.GetPositionY());
                    float const part = std::max(0.10f, 1.0f - d / PORTEE_EFFONDREMENT);
                    // petite zone (1 m) centrée sur le joueur : chacun reçoit ses propres dégâts
                    boss->CastSpell(p->GetPosition(), SPELL_COMETE_DEGATS, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                        .AddSpellBP0(std::max<int32>(1, int32(max * part)))
                        .AddSpellMod(SPELLVALUE_RADIUS_MOD, int32(1.0f / RAYON_SORT_DEGATS * 10000.0f)));
                }
            }, Milliseconds(5000));
        }

    public:
        void InvoquerEclat(Position const& point)
        {
            Creature* eclat = me->SummonCreature(NPC_ECLAT, point, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 5000);
            if (!eclat)
                return;
            if (Unit* cible = JoueurAuHasard())
            {
                eclat->GetThreatManager().AddThreat(cible, 100000.0f);
                eclat->AI()->AttackStart(cible);
            }
            else
                eclat->AI()->DoZoneInCombat();
        }

    private:
        EventMap _events;
        SummonList _summons;
        uint8 _phase = 1;
        bool _entreeFaite = false;
    };
}

void AddSC_azimov_boss_azop()
{
    using namespace AzAzop;
    RegisterCreatureAI(boss_azimov_azopAI);
}
