/*
 * Appel de la meute (Azimov) - sort 1000113, pouvoir du légendaire jambes chasseur
 *
 * Tant que le chasseur a son familier principal sorti, un second familier combat à ses côtés :
 * le premier familier de l'écurie (emplacements 6 à 20 de l'écurie). Si l'écurie est vide,
 * le premier familier actif (Appel du familier 1 à 5) qui n'est pas déjà sorti.
 *
 * Le second familier est un gardien (pas un vrai familier) :
 *   - il copie les stats du familier principal (vie, armure, puissance d'attaque, dégâts de l'arme)
 *     à EffectBasePoints % (100 dans Spell.dbc, modifiable sans recompiler) ;
 *   - il attaque la cible du familier principal et défend le chasseur (sauf si le principal est en passif) ;
 *   - il utilise l'attaque de base de sa famille (Griffe / Morsure / Fracasser) ;
 *   - il disparaît quand le familier principal est renvoyé ou meurt, et revient avec lui ;
 *   - s'il meurt, il revient DELAI_RETOUR_MS plus tard ;
 *   - il reçoit les mêmes avantages que le principal : chaque seconde, les auras bénéfiques du principal
 *     qui modifient vitesse d'attaque, hâte, critique, toucher, expertise, dégâts infligés / subis,
 *     esquive, soins reçus et vitesse de course sont recopiées (même valeur, mêmes charges, même durée),
 *     dont la Hâte du dompteur (gants, 45 %) et les buffs de talents du chasseur.
 *     Vie, armure, puissance d'attaque et dégâts ne passent pas par là : CopierStats copie déjà les totaux ;
 *   - compteurs de dégâts (Skada, Recount...) : le serveur envoie l'événement « invocation » du journal de combat
 *     (SPELL_SUMMON, chasseur -> second familier, sort 1000113) après l'apparition puis toutes les 60 s,
 *     pour que ses dégâts soient comptés avec ceux du chasseur, même après un /reload.
 *
 * Spell.dbc (client + serveur) : sort passif, APPLY_AURA 226 (PERIODIC_DUMMY), période 1000 ms.
 * Lien : spell_script_names (1000113, 'spell_azimov_appel_meute').
 */

#include "ScriptMgr.h"
#include "CharmInfo.h"
#include "Containers.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "DBCStores.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Pet.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "WorldPacket.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

namespace AzMeute
{
    constexpr uint32 SUMMON_PROPERTIES = 61;      // allié, gardien, sans emplacement (comme les compagnons)
    constexpr uint32 DELAI_RETOUR_MS   = 30000;   // retour après la mort du second familier
    constexpr float  DIST_SUIVI        = 2.0f;
    constexpr float  ANGLE_SUIVI       = float(M_PI) * 1.5f; // côté droit (le familier principal est à gauche)
    constexpr float  DIST_TELEPORT     = 60.0f;   // trop loin du chasseur : il le rejoint
    constexpr uint32 RECHARGE_ATTAQUE  = 3000;    // attaque de base toutes les 3 s
    constexpr bool   ECURIE_D_ABORD    = true;    // false = prendre d'abord les familiers actifs 1 à 5
    constexpr uint32 SPELL_EFFECT_INVOCATION = 28; // SPELL_EFFECT_SUMMON : produit SPELL_SUMMON dans le journal de combat
    constexpr uint32 ANNONCE_MS        = 60000;   // renvoi périodique (Skada perd ses liens au /reload)

    // Journal de combat : « <chasseur> invoque <second familier> » (format de Spell::SendLogExecute)
    void AnnoncerInvocation(Player* player, Creature* second, uint32 spellId)
    {
        WorldPacket data(SMSG_SPELLLOGEXECUTE, 8 + 4 + 4 + 4 + 4 + 8);
        data << player->GetPackGUID();
        data << uint32(spellId);
        data << uint32(1);                        // nombre d'effets
        data << uint32(SPELL_EFFECT_INVOCATION);
        data << uint32(1);                        // nombre de cibles
        data << second->GetPackGUID();
        player->SendMessageToSet(&data, true);
    }

    // Attaques de base des familiers de chasseur (une par famille)
    constexpr uint32 SPELL_GRIFFE      = 16827;
    constexpr uint32 SPELL_MORSURE     = 17253;
    constexpr uint32 SPELL_FRACASSER   = 49966;

    uint32 AttaqueDeBase(uint32 entry)
    {
        CreatureTemplate const* tmpl = sObjectMgr->GetCreatureTemplate(entry);
        if (!tmpl || !tmpl->family)
            return SPELL_MORSURE;

        CreatureFamilyEntry const* family = sCreatureFamilyStore.LookupEntry(tmpl->family);
        if (!family)
            return SPELL_MORSURE;

        for (uint32 spell : { SPELL_GRIFFE, SPELL_MORSURE, SPELL_FRACASSER })
        {
            SkillLineAbilityMapBounds bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spell);
            for (auto itr = bounds.first; itr != bounds.second; ++itr)
                if (itr->second->SkillLine && (itr->second->SkillLine == family->SkillLine[0] || itr->second->SkillLine == family->SkillLine[1]))
                    return spell;
        }

        return SPELL_MORSURE;
    }

    // Familier principal sorti et vivant
    Pet* Principal(Player* player)
    {
        Pet* pet = player ? player->GetPet() : nullptr;
        if (!pet || !pet->IsAlive() || !pet->IsInWorld() || pet->getPetType() != HUNTER_PET)
            return nullptr;
        return pet;
    }

    PlayerPetData* ChoisirFamilier(Player* player, Pet* principal)
    {
        uint32 actuel = (principal && principal->GetCharmInfo()) ? principal->GetCharmInfo()->GetPetNumber() : 0;

        auto valide = [&](uint8 slot) -> PlayerPetData*
        {
            PlayerPetData* data = player->GetPlayerPetDataBySlot(slot);
            if (!data || data->Type != HUNTER_PET || data->PetId == actuel || !data->CreatureId)
                return nullptr;
            return sObjectMgr->GetCreatureTemplate(data->CreatureId) ? data : nullptr;
        };

        auto chercher = [&](uint8 first, uint8 last) -> PlayerPetData*
        {
            for (uint8 slot = first; slot <= last; ++slot)
                if (PlayerPetData* data = valide(slot))
                    return data;
            return nullptr;
        };

        PlayerPetData* data = nullptr;
        if (ECURIE_D_ABORD)
        {
            data = chercher(PET_SLOT_FIRST_STABLE_SLOT, PET_SLOT_LAST_STABLE_SLOT);
            if (!data)
                data = chercher(PET_SLOT_FIRST_ACTIVE_SLOT, PET_SLOT_LAST_ACTIVE_SLOT);
        }
        else
        {
            data = chercher(PET_SLOT_FIRST_ACTIVE_SLOT, PET_SLOT_LAST_ACTIVE_SLOT);
            if (!data)
                data = chercher(PET_SLOT_FIRST_STABLE_SLOT, PET_SLOT_LAST_STABLE_SLOT);
        }
        return data;
    }

    // Effets d'aura recopiés du principal (ceux que CopierStats ne prend pas déjà en compte)
    bool EffetCopiable(uint32 auraType)
    {
        switch (auraType)
        {
            case SPELL_AURA_MOD_ATTACKSPEED:
            case SPELL_AURA_MOD_DAMAGE_DONE:
            case SPELL_AURA_MOD_INCREASE_SPEED:
            case SPELL_AURA_MOD_DODGE_PERCENT:
            case SPELL_AURA_MOD_WEAPON_CRIT_PERCENT:
            case SPELL_AURA_MOD_HIT_CHANCE:
            case SPELL_AURA_MOD_CASTING_SPEED_NOT_STACK:
            case SPELL_AURA_MOD_DAMAGE_PERCENT_DONE:
            case SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN:
            case SPELL_AURA_MOD_HEALING_PCT:
            case SPELL_AURA_MOD_SPEED_ALWAYS:
            case SPELL_AURA_MOD_MELEE_HASTE:
            case SPELL_AURA_MOD_RANGED_HASTE:
            case SPELL_AURA_MOD_ATTACKER_MELEE_CRIT_CHANCE:
            case SPELL_AURA_MOD_MELEE_RANGED_HASTE:
            case SPELL_AURA_MOD_MELEE_HASTE_2:
            case SPELL_AURA_MOD_EXPERTISE:
            case SPELL_AURA_MOD_CRIT_PCT:
            case SPELL_AURA_MOD_MELEE_HASTE_3:
                return true;
            default:
                return false;
        }
    }

    // Aura bénéfique dont tous les effets sont copiables
    bool AuraCopiable(AuraApplication const* app)
    {
        if (!app || !app->IsPositive())
            return false;
        Aura const* aura = app->GetBase();
        bool effet = false;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            if (AuraEffect const* eff = aura->GetEffect(i))
            {
                if (!EffetCopiable(eff->GetAuraType()))
                    return false;
                effet = true;
            }
        }
        return effet;
    }

    // Copie les stats du familier principal (pct = 100 -> identique)
    void CopierStats(Creature* second, Pet* principal, float pct)
    {
        float const mult = pct / 100.0f;
        float const vieAvant = second->GetMaxHealth() ? second->GetHealthPct() : 100.0f;

        if (second->getLevel() != principal->getLevel())
            second->SetLevel(principal->getLevel());

        // Vie
        second->SetCreateHealth(std::max<uint32>(1, uint32(principal->GetMaxHealth() * mult)));
        second->SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, 0.0f);
        second->SetStatFlatModifier(UNIT_MOD_HEALTH, TOTAL_VALUE, 0.0f);
        second->UpdateMaxHealth();

        // Armure
        second->SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, float(principal->GetArmor()) * mult);
        second->SetStatFlatModifier(UNIT_MOD_ARMOR, TOTAL_VALUE, 0.0f);
        second->UpdateArmor();

        // Arme
        second->SetBaseAttackTime(BASE_ATTACK, principal->GetBaseAttackTime(BASE_ATTACK));
        second->SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, principal->GetWeaponDamageRange(BASE_ATTACK, MINDAMAGE) * mult);
        second->SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, principal->GetWeaponDamageRange(BASE_ATTACK, MAXDAMAGE) * mult);

        // Puissance d'attaque : celle du gardien vient de sa Force, on ajoute l'écart en TOTAL_VALUE
        second->SetStatFlatModifier(UNIT_MOD_ATTACK_POWER, TOTAL_VALUE, 0.0f);
        second->UpdateAttackPowerAndDamage(false);
        float voulu = principal->GetTotalAttackPowerValue(BASE_ATTACK) * mult;
        float actuel = second->GetTotalAttackPowerValue(BASE_ATTACK);
        second->SetStatFlatModifier(UNIT_MOD_ATTACK_POWER, TOTAL_VALUE, voulu - actuel);
        second->UpdateAttackPowerAndDamage(false);

        second->SetHealth(std::max<uint32>(1, uint32(second->GetMaxHealth() * vieAvant / 100.0f)));
    }

    class SecondFamilierAI : public CreatureAI
    {
    public:
        SecondFamilierAI(Creature* creature, ObjectGuid owner, uint32 attaque, float pct)
            : CreatureAI(creature), _owner(owner), _attaque(attaque), _pct(pct) { }

        void SetPct(float pct) { _pct = pct; }

        void InitializeAI() override
        {
            me->SetReactState(REACT_DEFENSIVE);
            Suivre();
        }

        Player* Maitre() const { return ObjectAccessor::GetPlayer(*me, _owner); }

        void Suivre()
        {
            if (Player* p = Maitre())
                if (me->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
                    me->GetMotionMaster()->MoveFollow(p, DIST_SUIVI, ANGLE_SUIVI);
        }

        bool PeutAttaquer(Unit* cible) const
        {
            return cible && cible->IsAlive() && me->IsValidAttackTarget(cible) && !cible->HasBreakableByDamageCrowdControlAura();
        }

        void Attaquer(Unit* cible)
        {
            if (!PeutAttaquer(cible) || me->GetVictim() == cible)
                return;
            me->Attack(cible, true);
            me->GetMotionMaster()->MoveChase(cible);
        }

        void EnterEvadeMode(EvadeReason /*why*/) override
        {
            me->AttackStop();
            me->CombatStop(true);
            me->GetThreatManager().ClearAllThreat();
            me->GetMotionMaster()->Clear();
            Suivre();
        }

        // Le familier principal en passif => le second ne prend aucune initiative
        bool PrincipalPassif() const
        {
            Pet* principal = Principal(Maitre());
            return !principal || principal->HasReactState(REACT_PASSIVE);
        }

        void AttackStart(Unit* who) override { if (!PrincipalPassif()) Attaquer(who); }
        void OwnerAttackedBy(Unit* attacker) override { if (!PrincipalPassif()) Attaquer(attacker); }
        void OwnerAttacked(Unit* target) override { if (!PrincipalPassif()) Attaquer(target); }

        Unit* ChoisirCible(Player* p, Pet* principal) const
        {
            // 1) la cible du familier principal (ordres d'attaque du chasseur compris)
            if (Unit* v = principal->GetVictim())
                if (PeutAttaquer(v))
                    return v;

            if (principal->HasReactState(REACT_PASSIVE))
                return nullptr;

            // 2) défense : ce qui attaque le chasseur, le principal ou le second
            for (Unit* u : { static_cast<Unit*>(p), static_cast<Unit*>(principal), static_cast<Unit*>(me) })
                for (Unit* a : u->getAttackers())
                    if (PeutAttaquer(a) && me->IsWithinDistInMap(a, 40.0f))
                        return a;

            return nullptr;
        }

        void UpdateAI(uint32 diff) override
        {
            Player* p = Maitre();
            if (!p || !p->IsInWorld() || p->GetMap() != me->GetMap())
            {
                me->DespawnOrUnsummon();
                return;
            }

            Pet* principal = Principal(p);
            if (!principal)
                return; // l'aura le renvoie au prochain tic

            if (!me->IsWithinDistInMap(p, DIST_TELEPORT))
            {
                EnterEvadeMode(EVADE_REASON_OTHER);
                me->NearTeleportTo(p->GetPositionX(), p->GetPositionY(), p->GetPositionZ(), p->GetOrientation());
                return;
            }

            if (_stats <= diff)
            {
                _stats = 2000;
                CopierStats(me, principal, _pct);
            }
            else
                _stats -= diff;

            if (_auras <= diff)
            {
                _auras = 1000;
                CopierAuras(principal);
            }
            else
                _auras -= diff;

            if (_reflexion <= diff)
            {
                _reflexion = 500;
                Unit* cible = ChoisirCible(p, principal);
                if (cible)
                    Attaquer(cible);
                else if (me->GetVictim() && (!principal->GetVictim() || !PeutAttaquer(me->GetVictim())))
                    EnterEvadeMode(EVADE_REASON_OTHER); // « Suivre » / passif : il revient
            }
            else
                _reflexion -= diff;

            Unit* victim = me->GetVictim();
            if (!victim)
                return;

            if (_recharge <= diff)
            {
                _recharge = 0;
                if (_attaque && !me->HasUnitState(UNIT_STATE_CASTING) && me->IsWithinMeleeRange(victim))
                {
                    CastSpellExtraArgs args(TriggerCastFlags(TRIGGERED_IGNORE_POWER_COST | TRIGGERED_IGNORE_GCD));
                    if (me->CastSpell(victim, _attaque, args) == SPELL_CAST_OK)
                        _recharge = uint32(RECHARGE_ATTAQUE * std::max(0.1f, me->m_modAttackSpeedPct[BASE_ATTACK])); // la hâte raccourcit aussi l'attaque de base
                }
            }
            else
                _recharge -= diff;

            DoMeleeAttackIfReady();
        }

        // Recopie les auras bénéfiques du principal (Hâte du dompteur, talents, buffs...) et retire celles qu'il n'a plus
        void CopierAuras(Pet* principal)
        {
            std::set<uint32> voulues;
            for (auto const& paire : principal->GetAppliedAuras())
            {
                AuraApplication const* app = paire.second;
                if (!AuraCopiable(app))
                    continue;

                Aura const* source = app->GetBase();
                uint32 const id = source->GetId();
                if (!voulues.insert(id).second)
                    continue;

                Aura* copie = me->GetAura(id);
                if (!copie)
                {
                    copie = me->AddAura(id, me);
                    if (!copie)
                        continue;
                    _copiees.insert(id);
                }
                else if (!_copiees.count(id))
                    continue; // aura propre au second : on n'y touche pas

                if (copie->GetStackAmount() != source->GetStackAmount())
                    copie->SetStackAmount(source->GetStackAmount());
                if (copie->GetMaxDuration() != source->GetMaxDuration())
                    copie->SetMaxDuration(source->GetMaxDuration());
                if (!source->IsPermanent())
                    copie->SetDuration(source->GetDuration());
                for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
                    if (AuraEffect const* src = source->GetEffect(i))
                        if (AuraEffect* dst = copie->GetEffect(i))
                            if (dst->GetAmount() != src->GetAmount())
                                dst->ChangeAmount(src->GetAmount());
            }

            for (auto it = _copiees.begin(); it != _copiees.end();)
            {
                if (!voulues.count(*it))
                {
                    me->RemoveAurasDueToSpell(*it);
                    it = _copiees.erase(it);
                }
                else
                    ++it;
            }
        }

    protected:   // CorbeauAI (arc Thori'dal) s'en sert aussi
        ObjectGuid _owner;
        uint32 _attaque;
        float _pct;
        std::set<uint32> _copiees;
        uint32 _auras = 0;
        uint32 _stats = 0;
        uint32 _reflexion = 0;
        uint32 _recharge = 0;
    };
}

class spell_azimov_appel_meute : public AuraScript
{
    Creature* Second() const
    {
        if (_second.IsEmpty())
            return nullptr;
        return ObjectAccessor::GetCreature(*GetTarget(), _second);
    }

    void Renvoyer()
    {
        if (Creature* second = Second())
            if (TempSummon* summon = second->ToTempSummon())
                summon->UnSummon();
        _second.Clear();
        _petId = 0;
    }

    void Invoquer(Player* player, Pet* principal, PlayerPetData* data, float pct)
    {
        SummonPropertiesEntry const* properties = sSummonPropertiesStore.LookupEntry(AzMeute::SUMMON_PROPERTIES);
        if (!properties)
            return;

        SummonCreatureExtraArgs args;
        args.SummonProperties = properties;
        args.Summoner = player;
        args.CreatureLevel = uint8(principal->getLevel());

        Position pos = player->GetNearPosition(AzMeute::DIST_SUIVI, AzMeute::ANGLE_SUIVI);
        TempSummon* summon = player->GetMap()->SummonCreature(data->CreatureId, pos, args);
        if (!summon)
            return;

        summon->RemoveAllAuras();
        summon->SetUInt32Value(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_NONE);
        summon->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_PACIFIED | UNIT_FLAG_STUNNED);
        summon->SetFaction(player->GetFaction());
        if (data->DisplayId)
            summon->SetDisplayId(data->DisplayId, true);
        // Azimov : taille d'un vrai familier de chasseur (CreatureFamily min/max selon le niveau, comme
        // Pet::GetNativeObjectScale) ; un gardien garde sinon l'echelle de la creature sauvage (diablosaure geant).
        {
            CreatureFamilyEntry const* family = sCreatureFamilyStore.LookupEntry(summon->GetCreatureTemplate()->family);
            CreatureDisplayInfoEntry const* displayInfo = sCreatureDisplayInfoStore.LookupEntry(summon->GetNativeDisplayId());
            CreatureModelDataEntry const* modelData = displayInfo ? sCreatureModelDataStore.LookupEntry(displayInfo->ModelID) : nullptr;
            if (family && modelData && family->MinScale > 0.0f)
            {
                float level = float(principal->getLevel());
                float minLevel = float(family->MinScaleLevel);
                float span = float(family->MaxScaleLevel) - minLevel;
                float mod = span > 0.0f ? std::min(std::max(level - minLevel, 0.0f), span) / span : 0.0f;
                float scale = (family->MaxScale - family->MinScale) * mod + family->MinScale;
                if (modelData->TamedPetBaseScale > 0.0f)
                    scale *= modelData->TamedPetBaseScale;
                summon->SetObjectScale(scale);
            }
        }
        if (summon->GetCreatorGUID().IsEmpty())
            summon->SetCreatorGUID(player->GetGUID()); // « créé par » : le client le classe parmi les créatures du chasseur

        AzMeute::CopierStats(summon, principal, pct);
        summon->SetFullHealth();
        summon->AIM_Initialize(new AzMeute::SecondFamilierAI(summon, player->GetGUID(), AzMeute::AttaqueDeBase(data->CreatureId), pct));

        _second = summon->GetGUID();
        _petId = data->PetId;
        _annonce = 0; // annonce au tic suivant, une fois la créature connue du client
    }

    void HandlePeriodic(AuraEffect const* aurEff)
    {
        Player* player = GetTarget()->ToPlayer();
        if (!player || player->getClass() != CLASS_HUNTER || !player->IsInWorld())
            return;

        float pct = float(std::max(1, aurEff->GetAmount()));
        Pet* principal = AzMeute::Principal(player);

        // Pas de familier principal (renvoyé, mort, vol, véhicule...) : pas de second non plus
        if (!principal || !player->IsAlive())
        {
            Renvoyer();
            _retour = 0;
            return;
        }

        Creature* second = Second();

        // Mort : il revient plus tard
        if (second && !second->IsAlive())
        {
            Renvoyer();
            _retour = AzMeute::DELAI_RETOUR_MS;
            return;
        }

        if (_retour)
        {
            uint32 period = std::max<uint32>(1, uint32(aurEff->GetPeriod()));
            _retour = _retour > period ? _retour - period : 0;
            return;
        }

        PlayerPetData* data = AzMeute::ChoisirFamilier(player, principal);
        if (!data)
        {
            Renvoyer();
            return;
        }

        // Déjà là, et toujours le bon familier (l'écurie a pu être réorganisée)
        if (second && second->GetMap() == player->GetMap() && _petId == data->PetId)
        {
            uint32 period = std::max<uint32>(1, uint32(aurEff->GetPeriod()));
            if (_annonce <= period)
            {
                AzMeute::AnnoncerInvocation(player, second, GetId());
                _annonce = AzMeute::ANNONCE_MS;
            }
            else
                _annonce -= period;
            return;
        }

        Renvoyer();
        Invoquer(player, principal, data, pct);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Renvoyer();
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_azimov_appel_meute::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
        AfterEffectRemove.Register(&spell_azimov_appel_meute::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }

    ObjectGuid _second;
    uint32 _petId = 0;
    uint32 _retour = 0;
    uint32 _annonce = 0;
};

// ---------------------------------------------------------------------------
// Thori'dal, la Fureur des étoiles (arc légendaire) : 1002819 (légendaire, 10 %) / 1002820 (qualité 8, 15 %)
//   Chaque tir du chasseur (tir automatique ou technique à distance, une seule chance par tir) peut appeler un
//   corbeau des étoiles (PNJ 1009300) pendant 15 s, 5 au maximum, en plus du familier et du second familier.
//   - couleur au hasard parmi les 7 Serres-de-Flammes, sans doublon ;
//   - aussi fort que le familier sorti (stats et avantages recopiés) ; sans familier : calculé sur le chasseur ;
//   - attaque la cible des tirs du chasseur et rien d'autre ;
//   - compté avec les dégâts du chasseur dans Skada / Recount.
// Chance = effet 0 du sort passif (Spell.dbc), modifiable sans recompiler.
// ---------------------------------------------------------------------------
namespace AzThoridal
{
    constexpr uint32 SPELL_LEGENDAIRE = 1002819;
    constexpr uint32 SPELL_QUALITE8   = 1002820;
    constexpr uint32 SPELL_TIR_AUTO   = 75;
    constexpr uint32 NPC_CORBEAU      = 1009300;
    constexpr uint32 DUREE_MS         = 15000;
    constexpr uint32 CORBEAUX_MAX     = 5;
    constexpr float  DIST_SUIVI       = 3.0f;
    // argenté, du Vide, sacré, de givre, rose, sanglant, céleste
    constexpr uint32 COULEURS[]       = { 50098, 50099, 50100, 50101, 50102, 50103, 50104 };

    // Chasseur sans familier sorti : un familier « moyen » d'après son niveau et sa puissance d'attaque à distance
    void StatsSansFamilier(Creature* corbeau, Player* player)
    {
        float const niveau = float(player->getLevel());
        float const vieAvant = corbeau->GetMaxHealth() ? corbeau->GetHealthPct() : 100.0f;

        corbeau->SetCreateHealth(std::max<uint32>(1, uint32(player->GetMaxHealth() * 0.6f)));
        corbeau->SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, 0.0f);
        corbeau->SetStatFlatModifier(UNIT_MOD_HEALTH, TOTAL_VALUE, 0.0f);
        corbeau->UpdateMaxHealth();

        corbeau->SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, float(player->GetArmor()));
        corbeau->SetStatFlatModifier(UNIT_MOD_ARMOR, TOTAL_VALUE, 0.0f);
        corbeau->UpdateArmor();

        corbeau->SetBaseAttackTime(BASE_ATTACK, BASE_ATTACK_TIME);
        corbeau->SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, niveau * 0.75f);
        corbeau->SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, niveau * 1.25f);

        corbeau->SetStatFlatModifier(UNIT_MOD_ATTACK_POWER, TOTAL_VALUE, 0.0f);
        corbeau->UpdateAttackPowerAndDamage(false);
        float const voulu = player->GetTotalAttackPowerValue(RANGED_ATTACK) * 0.425f;
        float const actuel = corbeau->GetTotalAttackPowerValue(BASE_ATTACK);
        corbeau->SetStatFlatModifier(UNIT_MOD_ATTACK_POWER, TOTAL_VALUE, voulu - actuel);
        corbeau->UpdateAttackPowerAndDamage(false);

        corbeau->SetHealth(std::max<uint32>(1, uint32(corbeau->GetMaxHealth() * vieAvant / 100.0f)));
    }

    void MettreAJourStats(Creature* corbeau, Player* player)
    {
        if (Pet* principal = AzMeute::Principal(player))
            AzMeute::CopierStats(corbeau, principal, 100.0f);
        else
            StatsSansFamilier(corbeau, player);
    }

    class CorbeauAI : public AzMeute::SecondFamilierAI
    {
    public:
        CorbeauAI(Creature* creature, ObjectGuid owner, uint32 sort, ObjectGuid cible, float angle)
            : SecondFamilierAI(creature, owner, AzMeute::SPELL_GRIFFE, 100.0f), _sort(sort), _cible(cible), _angle(angle) { }

        void InitializeAI() override
        {
            me->SetReactState(REACT_PASSIVE);   // aucune initiative : seulement la cible des tirs
            Revenir();
        }

        void SetCible(ObjectGuid cible) { _cible = cible; }

        void AttackStart(Unit* /*who*/) override { }
        void OwnerAttackedBy(Unit* /*attacker*/) override { }
        void OwnerAttacked(Unit* /*target*/) override { }

        void EnterEvadeMode(EvadeReason /*why*/) override
        {
            me->AttackStop();
            me->CombatStop(true);
            me->GetThreatManager().ClearAllThreat();
            me->GetMotionMaster()->Clear();
            Revenir();
        }

        void UpdateAI(uint32 diff) override
        {
            Player* p = Maitre();
            if (!p || !p->IsInWorld() || !p->IsAlive() || p->GetMap() != me->GetMap())
            {
                me->DespawnOrUnsummon();
                return;
            }

            // Journal de combat : une fois le corbeau connu du client
            if (!_annonce)
            {
                _annonce = true;
                AzMeute::AnnoncerInvocation(p, me, _sort);
            }

            if (!me->IsWithinDistInMap(p, AzMeute::DIST_TELEPORT))
            {
                EnterEvadeMode(EVADE_REASON_OTHER);
                me->NearTeleportTo(p->GetPositionX(), p->GetPositionY(), p->GetPositionZ(), p->GetOrientation());
                return;
            }

            if (_stats <= diff)
            {
                _stats = 2000;
                MettreAJourStats(me, p);
            }
            else
                _stats -= diff;

            if (_auras <= diff)
            {
                _auras = 1000;
                if (Pet* principal = AzMeute::Principal(p))
                    CopierAuras(principal);
            }
            else
                _auras -= diff;

            if (_reflexion <= diff)
            {
                _reflexion = 500;
                if (Unit* cible = Choisir(p))
                    Attaquer(cible);
                else if (me->GetVictim())
                    EnterEvadeMode(EVADE_REASON_OTHER);
            }
            else
                _reflexion -= diff;

            Unit* victim = me->GetVictim();
            if (!victim)
                return;

            if (_recharge <= diff)
            {
                _recharge = 0;
                if (!me->HasUnitState(UNIT_STATE_CASTING) && me->IsWithinMeleeRange(victim))
                {
                    CastSpellExtraArgs args(TriggerCastFlags(TRIGGERED_IGNORE_POWER_COST | TRIGGERED_IGNORE_GCD));
                    if (me->CastSpell(victim, _attaque, args) == SPELL_CAST_OK)
                        _recharge = uint32(AzMeute::RECHARGE_ATTAQUE * std::max(0.1f, me->m_modAttackSpeedPct[BASE_ATTACK]));
                }
            }
            else
                _recharge -= diff;

            DoMeleeAttackIfReady();
        }

    private:
        void Revenir()
        {
            if (Player* p = Maitre())
                me->GetMotionMaster()->MoveFollow(p, DIST_SUIVI, _angle);
        }

        // La cible du dernier tir ; si elle est morte, la cible sélectionnée du chasseur s'il se bat déjà avec elle
        Unit* Choisir(Player* p) const
        {
            if (Unit* cible = ObjectAccessor::GetUnit(*me, _cible))
                if (PeutAttaquer(cible))
                    return cible;
            if (Unit* cible = p->GetSelectedUnit())
                if (PeutAttaquer(cible) && p->IsInCombatWith(cible))
                    return cible;
            return nullptr;
        }

        uint32 _sort;
        ObjectGuid _cible;
        float _angle;
        bool _annonce = false;
    };

    std::vector<Creature*> Corbeaux(Player* player)
    {
        std::vector<Creature*> liste;
        for (Unit* unit : player->m_Controlled)
            if (Creature* creature = unit->ToCreature())
                if (creature->GetEntry() == NPC_CORBEAU && creature->IsAlive() && creature->IsInWorld())
                    liste.push_back(creature);
        return liste;
    }

    void Appeler(Player* player, Unit* cible, uint32 sort, std::vector<Creature*> const& actifs)
    {
        SummonPropertiesEntry const* properties = sSummonPropertiesStore.LookupEntry(AzMeute::SUMMON_PROPERTIES);
        if (!properties)
            return;

        std::vector<uint32> couleurs;
        for (uint32 couleur : COULEURS)
            if (std::none_of(actifs.begin(), actifs.end(), [couleur](Creature* c) { return c->GetDisplayId() == couleur; }))
                couleurs.push_back(couleur);
        if (couleurs.empty())
            return;

        float const angle = frand(0.0f, float(M_PI) * 2.0f);

        SummonCreatureExtraArgs args;
        args.SummonProperties = properties;
        args.Summoner = player;
        args.SummonDuration = DUREE_MS;
        args.SummonSpellId = sort;
        args.CreatureLevel = uint8(player->getLevel());

        TempSummon* corbeau = player->GetMap()->SummonCreature(NPC_CORBEAU, player->GetNearPosition(DIST_SUIVI, angle), args);
        if (!corbeau)
            return;

        corbeau->RemoveAllAuras();
        corbeau->SetUInt32Value(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_NONE);
        corbeau->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC | UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_PACIFIED | UNIT_FLAG_STUNNED);
        corbeau->SetFaction(player->GetFaction());
        corbeau->SetDisplayId(Trinity::Containers::SelectRandomContainerElement(couleurs), true);
        if (corbeau->GetCreatorGUID().IsEmpty())
            corbeau->SetCreatorGUID(player->GetGUID());

        MettreAJourStats(corbeau, player);
        corbeau->SetFullHealth();
        corbeau->AIM_Initialize(new CorbeauAI(corbeau, player->GetGUID(), sort, cible->GetGUID(), angle));
    }
}

class azimov_thoridal_player : public PlayerScript
{
public:
    azimov_thoridal_player() : PlayerScript("azimov_thoridal_player") { }

    void OnSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        using namespace AzThoridal;
        if (player->getClass() != CLASS_HUNTER)
            return;

        SpellInfo const* info = spell->GetSpellInfo();
        if (info->DmgClass != SPELL_DAMAGE_CLASS_RANGED || (spell->IsTriggered() && info->Id != SPELL_TIR_AUTO))
            return;

        int32 chance = 0;
        uint32 sort = 0;
        for (uint32 id : { SPELL_LEGENDAIRE, SPELL_QUALITE8 })   // porté + cube : la meilleure chance, sans cumul
            if (AuraEffect const* effet = player->GetAuraEffect(id, EFFECT_0))
                if (effet->GetAmount() > chance)
                {
                    chance = effet->GetAmount();
                    sort = id;
                }
        if (!chance)
            return;

        Unit* cible = spell->m_targets.GetUnitTarget();
        if (!cible || !cible->IsAlive() || !player->IsValidAttackTarget(cible))
            return;

        std::vector<Creature*> const actifs = Corbeaux(player);
        for (Creature* corbeau : actifs)
            if (CorbeauAI* ai = dynamic_cast<CorbeauAI*>(corbeau->AI()))
                ai->SetCible(cible->GetGUID());

        if (actifs.size() < CORBEAUX_MAX && roll_chance_i(chance))
            Appeler(player, cible, sort, actifs);
    }
};

// ---------------------------------------------------------------------------
// Maîtrise « Maître des bêtes » (76657) pour le second familier (Appel de la meute) et les corbeaux de Thori'dal.
// Le familier principal la reçoit par un effet caché que CopierStats / CopierAuras ne recopient pas :
// on applique ici le même bonus de dégâts, lu en direct sur le chasseur (mêlée et techniques).
// ---------------------------------------------------------------------------
namespace AzMaitrise
{
    constexpr uint32 SPELL_MAITRE_DES_BETES = 76657;

    float Bonus(Unit* attacker)
    {
        Creature* creature = attacker ? attacker->ToCreature() : nullptr;
        if (!creature || !creature->IsSummon() || !dynamic_cast<AzMeute::SecondFamilierAI*>(creature->AI()))
            return 0.0f;

        Unit* summoner = creature->ToTempSummon()->GetSummoner();
        Player* player = summoner ? summoner->ToPlayer() : nullptr;
        if (!player || !player->HasAura(SPELL_MAITRE_DES_BETES))
            return 0.0f;

        if (AuraEffect const* effet = player->GetAuraEffect(SPELL_MAITRE_DES_BETES, EFFECT_0))
            if (effet->GetAmount() > 0)
                return float(effet->GetAmount());
        return player->GetFloatValue(PLAYER_MASTERY) * 1.67f;
    }
}

class azimov_meute_maitrise : public UnitScript
{
public:
    azimov_meute_maitrise() : UnitScript("azimov_meute_maitrise") { }

    void ModifyMeleeDamage(Unit* /*target*/, Unit* attacker, uint32& damage) override
    {
        if (float const pct = AzMaitrise::Bonus(attacker))
            damage = uint32(damage * (1.0f + pct / 100.0f));
    }

    void ModifySpellDamageTaken(Unit* /*target*/, Unit* attacker, int32& damage) override
    {
        if (damage > 0)
            if (float const pct = AzMaitrise::Bonus(attacker))
                damage = int32(damage * (1.0f + pct / 100.0f));
    }
};

void AddSC_azimov_appel_meute()
{
    new azimov_meute_maitrise();
    RegisterSpellScript(spell_azimov_appel_meute);
    new azimov_thoridal_player();
}
