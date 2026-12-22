/*
 * Azimov - Terrasse des Magistères (Midnight, map 1402) : boss 2 « Gunzou » <Agent du cosmo>
 *   PNJ 1045227 (Normal) / 1045228 (Héroïque, difficulty_entry_1) / 1045229 (Tourment, difficulty_entry_3).
 *   Adds : « Fût expérimental » 1045303, « Sablier fêlé » 1045304.
 *   Sac de butin : gameobject 990110 (butin = gameobject_loot_template 1045227).
 *
 *   Gorille-mécano au service des Infinis et du Cosmo. Il teste des magies sur lui-même pour « évoluer »
 *   et boit de la bière. Il ne meurt pas : à 1 PV il s'enfuit, laisse son sac de butin, et sa fuite est
 *   enregistrée en coulisse (characters.azimov_gunzou_fuite) pour un combat futur.
 *
 *   Toutes phases
 *     - Coup de chope (tank) : dégâts physiques + étourdissement bref.
 *     - Fût expérimental : un fût apparaît dans la salle. S'il est encore là après 12/10/8 s, Gunzou va le
 *       boire : +1 Ivresse (+10 % de dégâts par couche, il grossit un peu). Fût détruit = éclaboussure de
 *       bière (vitesse d'attaque réduite des joueurs proches) et Gunzou râle.
 *       L'Ivresse perd 1 couche toutes les 30 s en Normal/Héroïque, jamais en Tourment.
 *     - Charge titubante (à partir de 2 couches d'Ivresse) : fonce sur un joueur au hasard + Coup de tonnerre.
 *   Phase 1 (100-66 %) « la bonne vieille méthode » : Rot cosmique (cône), Lancer de tonneau (joueur au hasard).
 *   Phase 2 (66-33 %) « essai : magie de l'Infini » : Sabliers fêlés (2/3/4) ; ceux encore debout après 12 s
 *     soignent Gunzou de 3 % chacun. Rot et tonneaux continuent.
 *   Phase 3 (33-1 %) « essai : le Cosmo » : Surcharge des gantelets (chaîne d'éclairs), Puits de gravité
 *     (attire vers un point qui fait mal, 6 s), Orbes instables (comètes à esquiver, comme Azop).
 *     En Tourment, les Sabliers continuent en phase 3.
 *   Tourment : Berserk (26662) après 6 minutes.
 *   1 PV : fuite (texte, sac de butin, téléportation, plus de respawn dans l'instance).
 */

#include "ScriptMgr.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "GameObjectData.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "ScriptedCreature.h"
#include "SpellDefines.h"
#include "TemporarySummon.h"
#include <vector>

// Haut fait « Dévoreur d'Astre » (azimov_terrasse_hm.cpp) : 0 Azop, 1 Gunzou, 2 Nasmus, 3 Biloutte
void AzimovTerrasseBossVaincu(Creature* boss, uint8 numero);

namespace AzGunzou
{
    constexpr uint32 NPC_FUT     = 1045303;
    constexpr uint32 NPC_SABLIER = 1045304;
    constexpr uint32 GO_SAC      = 990110;
    constexpr uint32 GO_SAC_HM   = 990119;   // Héroïque : même sac, butin 416 (gameobject_loot_template 1045228)

    // Sorts du Spell.dbc de l'utilisateur (vérifiés le 17/12/2026)
    constexpr uint32 SPELL_CHOPE          = 50276;    // La chope de Chuck : dégâts physiques (cible)
    constexpr uint32 SPELL_ETOURDIR       = 34510;    // Etourdir
    constexpr uint32 SPELL_ROT            = 88609;    // Rot : cône devant le lanceur
    constexpr uint32 SPELL_TONNEAU        = 64377;    // Lancer de tonneau : tonneau explosif (eff. 1 = dégâts)
    constexpr uint32 SPELL_ECLABOUSSURE   = 35240;    // Ivresse masse-sanglante : vitesse d'attaque -30 %
    constexpr uint32 SPELL_VISUEL_IVRESSE = 35777;    // Visuel d'Ivresse (visuel seul)
    constexpr uint32 SPELL_COUP_TONNERRE  = 96340;    // Coup de tonnerre (zone autour du lanceur)
    constexpr uint32 SPELL_ECLAIRS        = 28293;    // Chaîne d'éclairs (3 cibles)
    constexpr uint32 SPELL_COMETE_VISUEL  = 1002635;  // météorite des Arcanes (custom Azimov, chute 1 s)
    constexpr uint32 SPELL_COMETE_DEGATS  = 1002629;  // dégâts des Arcanes, zone 20 m (custom Azimov)
    constexpr uint32 SPELL_TELEPORT       = 52233;    // Visuel de téléportation (maléfique)
    constexpr uint32 SPELL_BERSERK        = 26662;
    constexpr float  RAYON_SORT_DEGATS    = 20.0f;

    //                                       Normal   Héroïque  Tourment
    constexpr int32  DEGATS_CHOPE[3]       = {  60000,   90000,  140000 };
    constexpr int32  DEGATS_ROT[3]         = {  80000,  115000,  200000 };
    constexpr int32  DEGATS_TONNEAU[3]     = {  50000,   75000,  120000 };
    constexpr int32  DEGATS_CHARGE[3]      = {  60000,   90000,  140000 };
    constexpr int32  DEGATS_ECLAIRS[3]     = {  45000,   65000,  100000 };
    constexpr int32  DEGATS_ORBE[3]        = {  70000,  100000,  160000 };
    constexpr int32  DEGATS_PUITS[3]       = {  25000,   35000,   60000 };   // par seconde au centre
    constexpr uint32 PV_FUT[3]             = { 600000, 1200000, 2500000 };
    constexpr uint32 DELAI_FUT[3]          = {  10000,    8000,    7000 };   // 17/12 : il boit plus vite
    constexpr uint32 RECHARGE_FUT[3]       = {  25000,   22000,   18000 };   // 17/12 : fûts plus fréquents
    constexpr uint32 PV_SABLIER[3]         = { 450000,  900000, 1800000 };   // 17/12 : x1,5
    constexpr uint8  NB_SABLIERS[3]        = {      2,       3,       4 };
    constexpr uint32 RECHARGE_ORBE[3]      = {  15000,   13000,   11000 };

    constexpr float  BONUS_IVRESSE   = 0.15f;   // dégâts par couche (17/12 : 10 % -> 15 %)
    constexpr float  GROSSIT_IVRESSE = 0.04f;   // taille par couche
    constexpr uint8  IVRESSE_MAX     = 10;
    constexpr int32  SOIN_SABLIER_PCT = 3;
    constexpr uint32 BERSERK_MS = 6 * MINUTE * IN_MILLISECONDS;

    enum Points { POINT_FUT = 1, POINT_CHARGE = 2 };

    enum Textes
    {
        TEXTE_AGGRO      = 0,
        TEXTE_FUT        = 1,   // un fût apparaît
        TEXTE_FUT_BU     = 2,   // emote : il boit le fût
        TEXTE_FUT_CASSE  = 3,   // fût détruit
        TEXTE_ROT        = 4,   // emote
        TEXTE_PHASE2     = 5,
        TEXTE_SABLIERS   = 6,
        TEXTE_SOIN       = 7,   // emote : les sabliers le soignent
        TEXTE_PHASE3     = 8,
        TEXTE_PUITS      = 9,   // emote
        TEXTE_CHARGE     = 10,  // emote ($n = joueur visé)
        TEXTE_TUE        = 11,
        TEXTE_ECHEC      = 12,
        TEXTE_FUITE      = 13,
        TEXTE_BERSERK    = 14,
        TEXTE_FUITE_2    = 15,  // dernière réplique avant la téléportation
    };

    enum Evenements
    {
        EV_CHOPE = 1,
        EV_ROT,
        EV_TONNEAU,
        EV_FUT,
        EV_FUT_BOIRE,
        EV_FUT_TIMEOUT,
        EV_IVRESSE_BAISSE,
        EV_CHARGE,
        EV_SABLIERS,
        EV_SABLIERS_SOIN,
        EV_ECLAIRS,
        EV_PUITS,
        EV_ORBE,
        EV_BERSERK,
    };

    // ------------------------------------------------------------------------------------------------
    // Adds immobiles et passifs : fût et sablier
    // ------------------------------------------------------------------------------------------------
    struct npc_azimov_gunzou_objetAI : public ScriptedAI
    {
        npc_azimov_gunzou_objetAI(Creature* creature) : ScriptedAI(creature) { }

        void Reset() override
        {
            me->SetReactState(REACT_PASSIVE);
            me->SetControlled(true, UNIT_STATE_ROOT);
        }

        void AttackStart(Unit* /*who*/) override { }
        void UpdateAI(uint32 /*diff*/) override { }
    };

    // ------------------------------------------------------------------------------------------------
    // Gunzou
    // ------------------------------------------------------------------------------------------------
    struct boss_azimov_gunzouAI : public ScriptedAI
    {
        boss_azimov_gunzouAI(Creature* creature) : ScriptedAI(creature), _summons(creature)
        {
            _tailleBase = me->GetObjectScale();
        }

        void Reset() override
        {
            _events.Reset();
            _summons.DespawnAll();
            _phase = 1;
            _ivresse = 0;
            _boit = false;
            _futGuid.Clear();
            me->SetObjectScale(_tailleBase);
            me->RemoveAurasDueToSpell(SPELL_VISUEL_IVRESSE);
            if (!_fuite)
                me->SetReactState(REACT_AGGRESSIVE);
        }

        uint8 Mode() const
        {
            uint8 const d = uint8(me->GetMap()->GetDifficulty());
            return d >= 3 ? 2 : (d >= 1 ? 1 : 0);   // Prestige (2) éventuel = valeurs héroïques
        }

        void JustEngagedWith(Unit* /*who*/) override
        {
            Talk(TEXTE_AGGRO);
            uint8 const m = Mode();
            _events.ScheduleEvent(EV_CHOPE, 6000);
            _events.ScheduleEvent(EV_ROT, 12000);
            _events.ScheduleEvent(EV_TONNEAU, 9000);
            _events.ScheduleEvent(EV_FUT, 15000);
            _events.ScheduleEvent(EV_CHARGE, 20000);
            if (m != 2)
                _events.ScheduleEvent(EV_IVRESSE_BAISSE, 30000);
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
            if (_fuite)
                return;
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

        void SummonedCreatureDies(Creature* summon, Unit* /*killer*/) override
        {
            if (summon->GetEntry() != NPC_FUT || _fuite)
                return;
            // Fût détruit : éclaboussure de bière sur les joueurs proches
            Talk(TEXTE_FUT_CASSE);
            Map::PlayerList const& joueurs = me->GetMap()->GetPlayers();
            for (Map::PlayerList::const_iterator itr = joueurs.begin(); itr != joueurs.end(); ++itr)
                if (Player* p = itr->GetSource())
                    if (p->IsAlive() && !p->IsGameMaster() && p->GetDistance(summon) <= 8.0f)
                        me->AddAura(SPELL_ECLABOUSSURE, p);
            if (summon->GetGUID() == _futGuid)
            {
                _futGuid.Clear();
                _events.CancelEvent(EV_FUT_BOIRE);
                if (_boit)
                    FinBoire(false);
            }
        }

        // L'Ivresse augmente tous les dégâts infligés
        void DamageDealt(Unit* /*victim*/, uint32& damage, DamageEffectType /*type*/) override
        {
            if (_ivresse)
                damage = uint32(damage * (1.0f + BONUS_IVRESSE * _ivresse));
        }

        void DamageTaken(Unit* /*attacker*/, uint32& damage) override
        {
            if (_fuite)
            {
                damage = 0;
                return;
            }
            // Ne meurt jamais : bloqué à 1 PV, puis fuite
            if (damage >= me->GetHealth())
            {
                damage = me->GetHealth() > 1 ? uint32(me->GetHealth() - 1) : 0;
                Fuite();
                return;
            }

            if (_phase == 1 && me->HealthBelowPctDamaged(66, damage))
            {
                _phase = 2;
                Talk(TEXTE_PHASE2);
                me->HandleEmoteCommand(EMOTE_ONESHOT_EAT);
                _events.ScheduleEvent(EV_SABLIERS, 4000);
            }
            else if (_phase == 2 && me->HealthBelowPctDamaged(33, damage))
            {
                _phase = 3;
                Talk(TEXTE_PHASE3);
                me->HandleEmoteCommand(EMOTE_ONESHOT_EAT);
                if (Mode() != 2)
                    _events.CancelEvent(EV_SABLIERS);
                _events.ScheduleEvent(EV_ECLAIRS, 5000);
                _events.ScheduleEvent(EV_ORBE, 8000);
                _events.ScheduleEvent(EV_PUITS, 14000);
            }
        }

        void MovementInform(uint32 type, uint32 id) override
        {
            if (id == POINT_FUT && type == POINT_MOTION_TYPE && _boit)
                BoireFut();
            else if (id == POINT_CHARGE && type == EFFECT_MOTION_TYPE && !_fuite)
                me->CastSpell(me, SPELL_COUP_TONNERRE, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(DEGATS_CHARGE[Mode()]));
        }

        void UpdateAI(uint32 diff) override
        {
            if (_fuite || !UpdateVictim())
                return;

            _events.Update(diff);

            // Pendant qu'il va boire, seuls le fût et la sécurité comptent
            if (_boit)
            {
                while (uint32 ev = _events.ExecuteEvent())
                    if (ev == EV_FUT_TIMEOUT)
                        FinBoire(false);
                    else
                        _events.Repeat(Milliseconds(1000));   // reporté
                return;
            }

            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;

            uint8 const m = Mode();
            while (uint32 ev = _events.ExecuteEvent())
            {
                switch (ev)
                {
                    case EV_CHOPE:
                        if (Unit* victim = me->GetVictim())
                        {
                            me->CastSpell(victim, SPELL_CHOPE, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(DEGATS_CHOPE[m]));
                            me->CastSpell(victim, SPELL_ETOURDIR, true);
                        }
                        _events.ScheduleEvent(EV_CHOPE, 9000);
                        break;
                    case EV_ROT:
                        if (Unit* victim = me->GetVictim())
                        {
                            Talk(TEXTE_ROT);
                            me->SetFacingToObject(victim);
                            me->CastSpell(victim, SPELL_ROT, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(DEGATS_ROT[m]));
                        }
                        _events.ScheduleEvent(EV_ROT, urand(18000, 22000));
                        break;
                    case EV_TONNEAU:
                        if (Unit* cible = JoueurAuHasard())
                            me->CastSpell(cible, SPELL_TONNEAU, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                                .AddSpellMod(SPELLVALUE_BASE_POINT1, DEGATS_TONNEAU[m]));
                        _events.ScheduleEvent(EV_TONNEAU, 10000);   // 17/12 : 14 s -> 10 s
                        break;
                    case EV_FUT:
                        InvoquerFut();
                        _events.ScheduleEvent(EV_FUT, RECHARGE_FUT[m]);
                        break;
                    case EV_FUT_BOIRE:
                        AllerBoire();
                        break;
                    case EV_IVRESSE_BAISSE:
                        if (_ivresse)
                            ChangerIvresse(-1);
                        _events.ScheduleEvent(EV_IVRESSE_BAISSE, 30000);
                        break;
                    case EV_CHARGE:
                        if (_ivresse >= 2)
                            if (Unit* cible = JoueurAuHasard())
                            {
                                Talk(TEXTE_CHARGE, cible);
                                me->GetMotionMaster()->MoveCharge(cible->GetPositionX(), cible->GetPositionY(), cible->GetPositionZ(), 30.0f, POINT_CHARGE);
                            }
                        _events.ScheduleEvent(EV_CHARGE, 14000);   // 17/12 : 20 s -> 14 s
                        break;
                    case EV_SABLIERS:
                        InvoquerSabliers();
                        _events.ScheduleEvent(EV_SABLIERS_SOIN, 12000);
                        _events.ScheduleEvent(EV_SABLIERS, 40000);
                        break;
                    case EV_SABLIERS_SOIN:
                        SoinSabliers();
                        break;
                    case EV_ECLAIRS:
                        if (Unit* cible = JoueurAuHasard())
                            me->CastSpell(cible, SPELL_ECLAIRS, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(DEGATS_ECLAIRS[m]));
                        _events.ScheduleEvent(EV_ECLAIRS, 12000);
                        break;
                    case EV_ORBE:
                        if (Unit* cible = JoueurAuHasard())
                            OrbeInstable(cible->GetPosition());
                        _events.ScheduleEvent(EV_ORBE, RECHARGE_ORBE[m]);
                        break;
                    case EV_PUITS:
                        if (Unit* cible = JoueurAuHasard())
                            PuitsDeGravite(cible->GetPosition());
                        _events.ScheduleEvent(EV_PUITS, 28000);
                        break;
                    case EV_BERSERK:
                        Talk(TEXTE_BERSERK);
                        DoCastSelf(SPELL_BERSERK, true);
                        break;
                    default:
                        break;
                }
                if (me->HasUnitState(UNIT_STATE_CASTING) || _boit)
                    return;
            }

            DoMeleeAttackIfReady();
        }

    private:
        Unit* JoueurAuHasard()
        {
            if (Unit* t = SelectTarget(SELECT_TARGET_RANDOM, 1, 100.0f, true))
                return t;
            return SelectTarget(SELECT_TARGET_RANDOM, 0, 100.0f, true);
        }

        Position PointDansLaSalle(float dmin, float dmax) const
        {
            Position p = me->GetHomePosition();
            float const a = frand(0.0f, 2.0f * float(M_PI));
            float const d = frand(dmin, dmax);
            p.m_positionX += d * std::cos(a);
            p.m_positionY += d * std::sin(a);
            me->UpdateAllowedPositionZ(p.m_positionX, p.m_positionY, p.m_positionZ);
            return p;
        }

        void ChangerIvresse(int8 delta)
        {
            int32 n = int32(_ivresse) + delta;
            _ivresse = uint8(std::max(0, std::min<int32>(IVRESSE_MAX, n)));
            me->SetObjectScale(_tailleBase * (1.0f + GROSSIT_IVRESSE * _ivresse));
            if (_ivresse && !me->HasAura(SPELL_VISUEL_IVRESSE))
                me->AddAura(SPELL_VISUEL_IVRESSE, me);
            else if (!_ivresse)
                me->RemoveAurasDueToSpell(SPELL_VISUEL_IVRESSE);
        }

        // --- Fûts ---------------------------------------------------------------------------------
        void InvoquerFut()
        {
            if (!_futGuid.IsEmpty())
                return;
            Position const p = PointDansLaSalle(14.0f, 22.0f);
            Creature* fut = me->SummonCreature(NPC_FUT, p, TEMPSUMMON_MANUAL_DESPAWN);
            if (!fut)
                return;
            uint32 const pv = PV_FUT[Mode()];
            fut->SetMaxHealth(pv);
            fut->SetFullHealth();
            _futGuid = fut->GetGUID();
            Talk(TEXTE_FUT);
            _events.ScheduleEvent(EV_FUT_BOIRE, DELAI_FUT[Mode()]);
        }

        void AllerBoire()
        {
            Creature* fut = ObjectAccessor::GetCreature(*me, _futGuid);
            if (!fut || !fut->IsAlive())
            {
                _futGuid.Clear();
                return;
            }
            _boit = true;
            me->AttackStop();
            me->SetReactState(REACT_PASSIVE);
            me->InterruptNonMeleeSpells(false);
            me->GetMotionMaster()->MovePoint(POINT_FUT, fut->GetPositionX(), fut->GetPositionY(), fut->GetPositionZ());
            _events.ScheduleEvent(EV_FUT_TIMEOUT, 10000);
        }

        void BoireFut()
        {
            Creature* fut = ObjectAccessor::GetCreature(*me, _futGuid);
            if (fut && fut->IsAlive())
            {
                me->HandleEmoteCommand(EMOTE_ONESHOT_EAT);
                fut->DespawnOrUnsummon();
                ChangerIvresse(+1);
                Talk(TEXTE_FUT_BU);
            }
            _futGuid.Clear();
            FinBoire(true);
        }

        void FinBoire(bool /*aBu*/)
        {
            _boit = false;
            _events.CancelEvent(EV_FUT_TIMEOUT);
            me->SetReactState(REACT_AGGRESSIVE);
            me->GetMotionMaster()->Clear();
            if (Unit* cible = SelectTarget(SELECT_TARGET_MAXTHREAT, 0, 0.0f, true))
                AttackStart(cible);
        }

        // --- Sabliers ------------------------------------------------------------------------------
        void InvoquerSabliers()
        {
            Talk(TEXTE_SABLIERS);
            uint8 const n = NB_SABLIERS[Mode()];
            uint32 const pv = PV_SABLIER[Mode()];
            Position const centre = me->GetHomePosition();
            float const depart = frand(0.0f, 2.0f * float(M_PI));
            for (uint8 i = 0; i < n; ++i)
            {
                Position p = centre;
                float const a = depart + float(i) * 2.0f * float(M_PI) / float(n);
                p.m_positionX += 13.0f * std::cos(a);
                p.m_positionY += 13.0f * std::sin(a);
                me->UpdateAllowedPositionZ(p.m_positionX, p.m_positionY, p.m_positionZ);
                if (Creature* s = me->SummonCreature(NPC_SABLIER, p, TEMPSUMMON_MANUAL_DESPAWN))
                {
                    s->SetMaxHealth(pv);
                    s->SetFullHealth();
                }
            }
        }

        void SoinSabliers()
        {
            uint32 vivants = 0;
            std::vector<ObjectGuid> const liste(_summons.begin(), _summons.end());
            for (ObjectGuid const& g : liste)
                if (Creature* s = ObjectAccessor::GetCreature(*me, g))
                    if (s->GetEntry() == NPC_SABLIER)
                    {
                        if (s->IsAlive())
                            ++vivants;
                        s->DespawnOrUnsummon();
                    }
            if (vivants)
            {
                Talk(TEXTE_SOIN);
                me->ModifyHealth(int32(me->CountPctFromMaxHealth(SOIN_SABLIER_PCT * int32(vivants))));
            }
        }

        // --- Phase 3 -------------------------------------------------------------------------------
        void OrbeInstable(Position const& point)
        {
            me->CastSpell(point, SPELL_COMETE_VISUEL, true);
            Creature* boss = me;
            int32 const degats = DEGATS_ORBE[Mode()];
            me->m_Events.AddEventAtOffset([boss, point, degats]()
            {
                if (!boss->IsInWorld() || !boss->IsAlive() || !boss->IsEngaged())
                    return;
                boss->CastSpell(point, SPELL_COMETE_DEGATS, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                    .AddSpellBP0(degats)
                    .AddSpellMod(SPELLVALUE_RADIUS_MOD, int32(8.0f / RAYON_SORT_DEGATS * 10000.0f)));
            }, Milliseconds(1000));
        }

        void PuitsDeGravite(Position const& centre)
        {
            Talk(TEXTE_PUITS);
            me->CastSpell(centre, SPELL_COMETE_VISUEL, true);
            Creature* boss = me;
            int32 const degats = DEGATS_PUITS[Mode()];
            for (uint8 t = 1; t <= 6; ++t)
            {
                me->m_Events.AddEventAtOffset([boss, centre, degats]()
                {
                    if (!boss->IsInWorld() || !boss->IsAlive() || !boss->IsEngaged())
                        return;
                    Map::PlayerList const& joueurs = boss->GetMap()->GetPlayers();
                    for (Map::PlayerList::const_iterator itr = joueurs.begin(); itr != joueurs.end(); ++itr)
                    {
                        Player* p = itr->GetSource();
                        if (!p || !p->IsAlive() || p->IsGameMaster())
                            continue;
                        float const d = p->GetExactDist2d(centre.GetPositionX(), centre.GetPositionY());
                        if (d > 3.0f && d < 25.0f)
                            p->KnockbackFrom(centre.GetPositionX(), centre.GetPositionY(), -7.0f, 1.0f);   // attiré
                    }
                    boss->CastSpell(centre, SPELL_COMETE_DEGATS, CastSpellExtraArgs(TRIGGERED_FULL_MASK)
                        .AddSpellBP0(degats)
                        .AddSpellMod(SPELLVALUE_RADIUS_MOD, int32(5.0f / RAYON_SORT_DEGATS * 10000.0f)));
                }, Milliseconds(1000 * t));
            }
        }

        // --- Fuite à 1 PV --------------------------------------------------------------------------
        void Fuite()
        {
            if (_fuite)
                return;
            _fuite = true;
            _boit = false;
            _events.Reset();
            _summons.DespawnAll();
            me->m_Events.KillAllEvents(false);
            me->InterruptNonMeleeSpells(true);
            me->RemoveAllAuras();
            me->SetReactState(REACT_PASSIVE);
            me->AttackStop();
            me->SetImmuneToAll(true);
            me->CombatStop(true);
            me->GetMotionMaster()->Clear();
            me->GetMotionMaster()->MoveIdle();
            Talk(TEXTE_FUITE);
            me->HandleEmoteCommand(EMOTE_ONESHOT_EAT);

            // Fuite enregistrée en coulisse pour chaque joueur présent (combat futur)
            uint32 const difficulte = uint32(me->GetMap()->GetDifficulty());
            Map::PlayerList const& joueurs = me->GetMap()->GetPlayers();
            for (Map::PlayerList::const_iterator itr = joueurs.begin(); itr != joueurs.end(); ++itr)
                if (Player* p = itr->GetSource())
                    CharacterDatabase.PExecute("INSERT INTO azimov_gunzou_fuite (guid, difficulte, nombre, derniere) VALUES (%u, %u, 1, UNIX_TIMESTAMP()) "
                        "ON DUPLICATE KEY UPDATE nombre = nombre + 1, derniere = UNIX_TIMESTAMP()", p->GetGUID().GetCounter(), difficulte);

            // Sac de butin posé devant lui
            Position sac = me->GetPosition();
            me->MovePosition(sac, 4.0f, 0.0f);
            QuaternionData const rotation = QuaternionData::fromEulerAnglesZYX(sac.GetOrientation(), 0.0f, 0.0f);
            GameObject* butin = nullptr;
            if (difficulte == uint32(DUNGEON_DIFFICULTY_HEROIC))
                butin = me->SummonGameObject(GO_SAC_HM, sac, rotation, 3600, GO_SUMMON_TIMED_DESPAWN);
            if (!butin)   // autres modes, ou SQL du butin héroïque pas encore passé
                me->SummonGameObject(GO_SAC, sac, rotation, 3600, GO_SUMMON_TIMED_DESPAWN);

            AzimovTerrasseBossVaincu(me, 1);

            // Classements (Infos serveur) : Gunzou ne meurt jamais, sa fuite compte comme un boss tué
            // (score JcE, boss tués, premiers du royaume) pour tous les joueurs de l'instance.
            if (AzimovCreatureDied)
                AzimovCreatureDied(me);

            Creature* boss = me;
            me->m_Events.AddEventAtOffset([boss]()
            {
                if (boss_azimov_gunzouAI* ai = dynamic_cast<boss_azimov_gunzouAI*>(boss->AI()))
                    ai->Talk(TEXTE_FUITE_2);
                boss->CastSpell(boss, SPELL_TELEPORT, true);
            }, Milliseconds(5000));
            // Disparaît et ne revient pas dans cette instance (7 jours)
            me->DespawnOrUnsummon(Milliseconds(7000), Seconds(7 * DAY));
        }

        EventMap _events;
        SummonList _summons;
        ObjectGuid _futGuid;
        float _tailleBase = 1.0f;
        uint8 _phase = 1;
        uint8 _ivresse = 0;
        bool _boit = false;
        bool _fuite = false;
    };
}

void AddSC_azimov_boss_gunzou()
{
    using namespace AzGunzou;
    RegisterCreatureAI(boss_azimov_gunzouAI);
    RegisterCreatureAI(npc_azimov_gunzou_objetAI);
}
