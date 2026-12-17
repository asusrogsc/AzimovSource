/*
 * Azimov - Chasseur de démons (classe 10).
 * Étape 2 : kit Dévastation. Les sorts (1002000-1002013) sont dans Spell.dbc / SpellEffect.dbc ; ce script les apprend
 * automatiquement selon le niveau (connexion + passage de niveau), comme les techniques de classe.
 * Étape 3 : talents Dévastation (rangs 1002100-1002143, Barrage gangrené 1002200). Les talents « de sort »
 * sont des auras factices : ce script applique leur effet sur les sorts de la classe.
 * Étape 4 : spé Vengeance (sorts 1002300-1002313, talents 1002400-1002442, onglet 951). Les sorts propres à chaque
 * spécialisation sont appris ou retirés selon l'arbre principal choisi.
 * Étape 5 : mécaniques retail (Lames démoniaques, Élan, Fragments d'âme, Double saut, 1002500-1002504).
 * Étape 6 : utilitaires (Interruption, Nova du chaos, Brouillard, Emprisonnement, Sigils de misère et de silence, 1002600-1002605).
 * Règle : 2 effets maximum par sort custom (3 effets = plantage aléatoire du client au chargement).
 */

#include "ScriptMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "SpellAuras.h"
#include "SpellHistory.h"
#include "SpellScript.h"

namespace AzimovDemonHunter
{
enum Spells : uint32
{
    SPELL_DEMON_BITE        = 1002000,
    SPELL_CHAOS_STRIKE      = 1002001,
    SPELL_FEL_RUSH          = 1002002,
    SPELL_THROW_GLAIVE      = 1002004,
    SPELL_BLADE_DANCE       = 1002005,
    SPELL_BLADE_DANCE_DODGE = 1002006,
    SPELL_EYE_BEAM          = 1002008,
    SPELL_VENGEFUL_RETREAT  = 1002010,
    SPELL_METAMORPHOSIS     = 1002012,
    SPELL_META_HASTE        = 1002013,

    // Vengeance (étape 4)
    SPELL_SHEAR             = 1002300, // Tranchant
    SPELL_SOUL_CLEAVE       = 1002301, // Fendoir d'âme
    SPELL_SOUL_CLEAVE_HEAL  = 1002302,
    SPELL_IMMOLATION_AURA   = 1002303,
    SPELL_DEMON_SPIKES      = 1002305,
    SPELL_INFERNAL_STRIKE   = 1002306,
    SPELL_FIERY_BRAND       = 1002308,
    SPELL_TORMENT           = 1002309,
    SPELL_SIGIL_OF_FLAME    = 1002310,
    SPELL_META_VENGEANCE    = 1002311, // +30 % vie, +50 % armure
    SPELL_VENGEANCE_PASSIVE = 1002312, // menace +400 %, Endurance +10 %
    SPELL_PARRY             = 3127,
    SPELL_VENGEANCE_AP      = 93098,   // Vengeance (puissance d'attaque selon les dégâts subis, comme les autres tanks)

    // Mécaniques retail (étape 5)
    SPELL_DEMON_BLADES      = 1002500, // passif Dévastation : attaques auto +dégâts, +4 Fureur
    SPELL_MOMENTUM          = 1002501, // Élan : +15 % de dégâts après Vol fel / Retraite vengeresse
    SPELL_SOUL_FRAGMENT     = 1002502, // Fragment d'âme (5 cumuls max) : +20 % de soins de Fendoir d'âme par fragment
    SPELL_DOUBLE_JUMP       = 1002503,
    SPELL_DOUBLE_JUMP_USED  = 1002504, // marqueur : un seul double saut par saut
};

// Taille de la forme de démon retail (multiplie la taille du personnage pendant la Métamorphose)
constexpr float META_SCALE = 1.8f;

enum TalentTabs : uint32
{
    TALENT_TAB_HAVOC        = 950,
    TALENT_TAB_VENGEANCE    = 951,
};

enum Displays : uint32
{
    DISPLAY_META_MALE       = 50092, // Creature/DHMaleDPS
    DISPLAY_META_FEMALE     = 50093, // Creature/DHFemaleDPS
    DISPLAY_META_TANK_MALE  = 50094, // Creature/DHMaleTank
    DISPLAY_META_TANK_FEMALE = 50095, // Creature/DHFemaleTank
};

// Premier rang et nombre de rangs des talents à effet scripté
struct Talent { uint32 first; uint8 ranks; int32 perRank; };
Talent const TALENT_FEL_RUSH_CD      = { 1002106, 2, 3000 };  // -3 s par rang
Talent const TALENT_DEMON_BITE_FURY  = { 1002108, 3, 20 };    // +2 Fureur par rang (la rage compte en dixièmes)
Talent const TALENT_CHAOS_STRIKE_DMG = { 1002116, 3, 5 };     // +5 % par rang
Talent const TALENT_BLADE_DANCE_DMG  = { 1002123, 3, 10 };    // +10 % par rang
Talent const TALENT_GLAIVE_DMG       = { 1002126, 3, 10 };    // +10 % par rang
Talent const TALENT_EYE_BEAM_CD      = { 1002129, 1, 10000 }; // -10 s
Talent const TALENT_RETREAT_CD       = { 1002136, 2, 5000 };  // -5 s par rang
Talent const TALENT_META_DURATION    = { 1002138, 3, 3000 };  // +3 s par rang
// Talents Vengeance
Talent const TALENT_SOUL_CLEAVE_DMG  = { 1002409, 3, 10 };    // +10 % par rang
Talent const TALENT_INFERNAL_CD      = { 1002423, 2, 3000 };  // -3 s par rang
Talent const TALENT_FIERY_BRAND_CD   = { 1002425, 2, 10000 }; // -10 s par rang
Talent const TALENT_SOUL_CLEAVE_HEAL = { 1002427, 3, 10 };    // +10 % par rang
Talent const TALENT_SIGIL_DMG        = { 1002431, 3, 10 };    // +10 % par rang
Talent const TALENT_META_DURATION_V  = { 1002437, 3, 3000 };  // +3 s par rang

// Bonus du talent = rang possédé (le plus haut) x valeur par rang
int32 TalentBonus(Unit* unit, Talent const& talent)
{
    if (!unit)
        return 0;
    for (uint8 rank = talent.ranks; rank > 0; --rank)
        if (unit->HasAura(talent.first + rank - 1))
            return rank * talent.perRank;
    return 0;
}

void ReduceCooldown(Unit* caster, uint32 spellId, Talent const& talent)
{
    if (int32 ms = TalentBonus(caster, talent))
        caster->GetSpellHistory()->ModifyCooldown(spellId, -ms);
}

struct ClassSpell { uint8 level; uint32 spell; };

// Communs aux deux spécialisations
ClassSpell const SharedSpells[] =
{
    {  7, SPELL_THROW_GLAIVE },     // Lancer de glaive
    { 10, 1002007 },                // Plané
    { 10, SPELL_TORMENT },          // Tourment
    { 10, SPELL_DOUBLE_JUMP },      // Double saut
    { 10, 1002600 },                // Interruption
    { 22, 1002603 },                // Emprisonnement
    { 18, 1002011 },                // Vue spectrale
    { 20, SPELL_METAMORPHOSIS },    // Métamorphose
};

// Dévastation (et tant qu'aucune spécialisation n'est choisie)
ClassSpell const HavocSpells[] =
{
    {  1, SPELL_DEMON_BITE },       // Morsure du démon
    {  3, SPELL_CHAOS_STRIKE },     // Frappe du chaos
    {  5, SPELL_FEL_RUSH },         // Vol fel
    { 10, SPELL_BLADE_DANCE },      // Danse des lames
    { 12, SPELL_EYE_BEAM },         // Rayon accablant
    { 14, SPELL_VENGEFUL_RETREAT }, // Retraite vengeresse
    { 10, SPELL_DEMON_BLADES },     // Lames démoniaques (passif)
    { 16, 1002601 },                // Nova du chaos
    { 21, 1002602 },                // Brouillard
};

// Vengeance (spécialisation choisie au niveau 10)
ClassSpell const VengeanceSpells[] =
{
    { 10, SPELL_SHEAR },
    { 10, SPELL_SOUL_CLEAVE },
    { 10, SPELL_VENGEANCE_PASSIVE },
    { 10, SPELL_PARRY },
    { 10, SPELL_VENGEANCE_AP },
    { 12, SPELL_IMMOLATION_AURA },
    { 14, SPELL_DEMON_SPIKES },
    { 16, SPELL_INFERNAL_STRIKE },
    { 18, SPELL_FIERY_BRAND },
    { 20, SPELL_SIGIL_OF_FLAME },
    { 22, 1002604 },                // Sigil de misère
    { 24, 1002605 },                // Sigil de silence
};

bool IsVengeance(Unit* unit)
{
    Player* player = unit ? unit->ToPlayer() : nullptr;
    return player && player->GetPrimaryTalentTree(player->GetActiveSpec()) == TALENT_TAB_VENGEANCE;
}

template <size_t N>
void SyncSpells(Player* player, ClassSpell const (&spells)[N], bool active)
{
    for (ClassSpell const& entry : spells)
    {
        if (active && player->getLevel() >= entry.level)
        {
            if (!player->HasSpell(entry.spell))
                player->LearnSpell(entry.spell, false);
        }
        else if (player->HasSpell(entry.spell))
            player->RemoveSpell(entry.spell, false, false);
    }
}

// Apprend les sorts de la classe selon le niveau et la spécialisation (retire ceux de l'autre spécialisation)
void LearnClassSpells(Player* player)
{
    if (player->getClass() != CLASS_DEMON_HUNTER)
        return;

    bool vengeance = IsVengeance(player);
    SyncSpells(player, SharedSpells, true);
    SyncSpells(player, HavocSpells, !vengeance);
    SyncSpells(player, VengeanceSpells, vengeance);
}

// 1002000 - Morsure du démon : talent Faim insatiable (+2/4/6 Fureur)
class spell_azimov_dh_demon_bite : public SpellScript
{
    void HandleAfterHit()
    {
        Unit* caster = GetCaster();
        if (int32 fury = TalentBonus(caster, TALENT_DEMON_BITE_FURY))
            caster->ModifyPower(POWER_RAGE, fury);
    }

    void Register() override
    {
        AfterHit.Register(&spell_azimov_dh_demon_bite::HandleAfterHit);
    }
};

// 1002001 - Frappe du chaos : talent Frappe chaotique (+5/10/15 % de dégâts)
class spell_azimov_dh_chaos_strike : public SpellScript
{
    void HandleOnHit()
    {
        if (int32 pct = TalentBonus(GetCaster(), TALENT_CHAOS_STRIKE_DMG))
            SetHitDamage(GetHitDamage() * (100 + pct) / 100);
    }

    void Register() override
    {
        OnHit.Register(&spell_azimov_dh_chaos_strike::HandleOnHit);
    }
};

// 1002004 - Lancer de glaive : talent Glaives affûtés (+10/20/30 % de dégâts)
class spell_azimov_dh_throw_glaive : public SpellScript
{
    void HandleOnHit()
    {
        if (int32 pct = TalentBonus(GetCaster(), TALENT_GLAIVE_DMG))
            SetHitDamage(GetHitDamage() * (100 + pct) / 100);
    }

    void Register() override
    {
        OnHit.Register(&spell_azimov_dh_throw_glaive::HandleOnHit);
    }
};

// 1002002 - Vol fel : talent Ruée fel améliorée (-3/6 s de recharge)
class spell_azimov_dh_fel_rush : public SpellScript
{
    void HandleAfterCast()
    {
        if (Unit* caster = GetCaster())
        {
            ReduceCooldown(caster, SPELL_FEL_RUSH, TALENT_FEL_RUSH_CD);
            caster->CastSpell(caster, SPELL_MOMENTUM, true);
        }
    }

    void Register() override
    {
        AfterCast.Register(&spell_azimov_dh_fel_rush::HandleAfterCast);
    }
};

// 1002008 - Rayon accablant : talent Regard du démon (-10 s de recharge)
class spell_azimov_dh_eye_beam : public SpellScript
{
    void HandleAfterCast()
    {
        if (Unit* caster = GetCaster())
            ReduceCooldown(caster, SPELL_EYE_BEAM, TALENT_EYE_BEAM_CD);
    }

    void Register() override
    {
        AfterCast.Register(&spell_azimov_dh_eye_beam::HandleAfterCast);
    }
};

// 1002010 - Retraite vengeresse : talent Retraite rapide (-5/10 s de recharge)
class spell_azimov_dh_vengeful_retreat : public SpellScript
{
    void HandleAfterCast()
    {
        if (Unit* caster = GetCaster())
        {
            ReduceCooldown(caster, SPELL_VENGEFUL_RETREAT, TALENT_RETREAT_CD);
            caster->CastSpell(caster, SPELL_MOMENTUM, true);
        }
    }

    void Register() override
    {
        AfterCast.Register(&spell_azimov_dh_vengeful_retreat::HandleAfterCast);
    }
};

// 1002005 - Danse des lames : +100 % d'esquive pendant 1 s (1002006) + talent Lames tourbillonnantes
// (esquive lancée par script : le client 4.3.4 plante avec des sorts custom à 3 effets)
class spell_azimov_dh_blade_dance : public SpellScript
{
    void HandleOnHit()
    {
        if (int32 pct = TalentBonus(GetCaster(), TALENT_BLADE_DANCE_DMG))
            SetHitDamage(GetHitDamage() * (100 + pct) / 100);
    }

    void HandleAfterCast()
    {
        if (Unit* caster = GetCaster())
            caster->CastSpell(caster, SPELL_BLADE_DANCE_DODGE, true);
    }

    void Register() override
    {
        OnHit.Register(&spell_azimov_dh_blade_dance::HandleOnHit);
        AfterCast.Register(&spell_azimov_dh_blade_dance::HandleAfterCast);
    }
};

// 1002012 - Métamorphose : +20 % de hâte (1002013) pendant la même durée + talent Métamorphose prolongée
class spell_azimov_dh_metamorphosis : public SpellScript
{
    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        bool vengeance = IsVengeance(caster);
        uint32 buff = vengeance ? SPELL_META_VENGEANCE : SPELL_META_HASTE;
        caster->CastSpell(caster, buff, true);

        // Forme de démon retail (Dévastation ou Vengeance, homme / femme) : remplace le modèle de la transformation,
        // restauré à la fin de l'aura
        if (caster->HasAura(SPELL_METAMORPHOSIS))
        {
            bool male = caster->getGender() == GENDER_MALE;
            if (vengeance)
                caster->SetDisplayId(male ? DISPLAY_META_TANK_MALE : DISPLAY_META_TANK_FEMALE);
            else
                caster->SetDisplayId(male ? DISPLAY_META_MALE : DISPLAY_META_FEMALE);

            // Azimov 16/12 : la forme retail était à peine plus grande qu'un nain -> taille × META_SCALE pendant la forme
            // (remise à la normale par spell_azimov_dh_metamorphosis_aura quand la transformation se termine)
            caster->SetObjectScale(caster->GetObjectScale() * META_SCALE);
        }

        int32 ms = TalentBonus(caster, TALENT_META_DURATION) + TalentBonus(caster, TALENT_META_DURATION_V);
        if (ms)
            for (uint32 spellId : { uint32(SPELL_METAMORPHOSIS), buff })
                if (Aura* aura = caster->GetAura(spellId))
                {
                    aura->SetMaxDuration(aura->GetMaxDuration() + ms);
                    aura->SetDuration(aura->GetDuration() + ms);
                }
    }

    void Register() override
    {
        AfterCast.Register(&spell_azimov_dh_metamorphosis::HandleAfterCast);
    }
};

// 1002012 - Métamorphose (aura) : fin de la transformation -> taille normale
class spell_azimov_dh_metamorphosis_aura : public AuraScript
{
    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->RecalculateObjectScale();
    }

    void Register() override
    {
        AfterEffectRemove.Register(&spell_azimov_dh_metamorphosis_aura::HandleRemove, EFFECT_0, SPELL_AURA_TRANSFORM, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1002301 - Fendoir d'âme : soins = puissance d'attaque (+ Faim de l'âme), dégâts + Fendoir affûté
class spell_azimov_dh_soul_cleave : public SpellScript
{
    void HandleOnHit()
    {
        if (int32 pct = TalentBonus(GetCaster(), TALENT_SOUL_CLEAVE_DMG))
            SetHitDamage(GetHitDamage() * (100 + pct) / 100);
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        int32 heal = int32(caster->GetTotalAttackPowerValue(BASE_ATTACK));
        int32 bonus = TalentBonus(caster, TALENT_SOUL_CLEAVE_HEAL);
        if (Aura* fragments = caster->GetAura(SPELL_SOUL_FRAGMENT))
        {
            bonus += 20 * fragments->GetStackAmount();
            fragments->Remove();
        }
        heal = heal * (100 + bonus) / 100;
        if (heal > 0)
            caster->CastSpell(caster, SPELL_SOUL_CLEAVE_HEAL, CastSpellExtraArgs(true).AddSpellBP0(heal));
    }

    void Register() override
    {
        OnHit.Register(&spell_azimov_dh_soul_cleave::HandleOnHit);
        AfterCast.Register(&spell_azimov_dh_soul_cleave::HandleAfterCast);
    }
};

// 1002306 - Frappe infernale : talent Frappe infernale améliorée (-3/6 s)
class spell_azimov_dh_infernal_strike : public SpellScript
{
    void HandleAfterCast()
    {
        if (Unit* caster = GetCaster())
            ReduceCooldown(caster, SPELL_INFERNAL_STRIKE, TALENT_INFERNAL_CD);
    }

    void Register() override
    {
        AfterCast.Register(&spell_azimov_dh_infernal_strike::HandleAfterCast);
    }
};

// 1002308 - Marque ardente : talent Marque brûlante (-10/20 s)
class spell_azimov_dh_fiery_brand : public SpellScript
{
    void HandleAfterCast()
    {
        if (Unit* caster = GetCaster())
            ReduceCooldown(caster, SPELL_FIERY_BRAND, TALENT_FIERY_BRAND_CD);
    }

    void Register() override
    {
        AfterCast.Register(&spell_azimov_dh_fiery_brand::HandleAfterCast);
    }
};

// 1002310 - Sigil de flammes : talent Sigil renforcé (+10/20/30 % sur les dégâts directs)
class spell_azimov_dh_sigil_of_flame : public SpellScript
{
    void HandleOnHit()
    {
        if (int32 pct = TalentBonus(GetCaster(), TALENT_SIGIL_DMG))
            SetHitDamage(GetHitDamage() * (100 + pct) / 100);
    }

    void Register() override
    {
        OnHit.Register(&spell_azimov_dh_sigil_of_flame::HandleOnHit);
    }
};

// 1002300 - Tranchant : crée un Fragment d'âme (5 max)
class spell_azimov_dh_shear : public SpellScript
{
    void HandleAfterHit()
    {
        if (Unit* caster = GetCaster())
            caster->CastSpell(caster, SPELL_SOUL_FRAGMENT, true);
    }

    void Register() override
    {
        AfterHit.Register(&spell_azimov_dh_shear::HandleAfterHit);
    }
};

// 1002503 - Double saut : une seule fois tant que le joueur n'a pas touché le sol (marqueur 1002504, ~4 s)
class spell_azimov_dh_double_jump : public SpellScript
{
    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        if (caster && caster->IsFalling() && caster->HasAura(SPELL_DOUBLE_JUMP_USED))
            return SPELL_FAILED_NOT_READY;
        return SPELL_CAST_OK;
    }

    void HandleAfterCast()
    {
        if (Unit* caster = GetCaster())
            caster->CastSpell(caster, SPELL_DOUBLE_JUMP_USED, true);
    }

    void Register() override
    {
        OnCheckCast.Register(&spell_azimov_dh_double_jump::CheckCast);
        AfterCast.Register(&spell_azimov_dh_double_jump::HandleAfterCast);
    }
};

// Lames démoniaques : attaques automatiques +10 % de la puissance d'attaque et +4 Fureur (Dévastation)
class unit_azimov_dh_demon_blades : public UnitScript
{
public:
    unit_azimov_dh_demon_blades() : UnitScript("unit_azimov_dh_demon_blades") { }

    void ModifyMeleeDamage(Unit* /*target*/, Unit* attacker, uint32& damage) override
    {
        if (!attacker || attacker->GetTypeId() != TYPEID_PLAYER || attacker->getClass() != CLASS_DEMON_HUNTER)
            return;
        if (!attacker->HasAura(SPELL_DEMON_BLADES))
            return;

        damage += uint32(attacker->GetTotalAttackPowerValue(BASE_ATTACK) * 0.10f);
        attacker->ModifyPower(POWER_RAGE, 40);
    }
};

class player_azimov_demon_hunter : public PlayerScript
{
public:
    player_azimov_demon_hunter() : PlayerScript("player_azimov_demon_hunter") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        LearnClassSpells(player);
    }

    void OnLevelChanged(Player* player, uint8 /*oldLevel*/) override
    {
        LearnClassSpells(player);
    }

    // Choix ou changement de spécialisation : points de talent dépensés, talents réinitialisés, sauvegarde régulière
    void OnFreeTalentPointsChanged(Player* player, uint32 /*points*/) override
    {
        LearnClassSpells(player);
    }

    void OnTalentsReset(Player* player, bool /*noCost*/) override
    {
        LearnClassSpells(player);
    }

    void OnSave(Player* player) override
    {
        LearnClassSpells(player);
    }

    // Double saut à la barre d'espace : en l'air, le client 4.3.4 n'envoie aucun paquet de mouvement quand on appuie sur Espace.
    // L'addon AzimovQuality (AzimovClasses.lua) s'accroche à JumpOrAscendStart (la touche Sauter) et, si le personnage est en chute,
    // envoie « AZDJ_S » (préfixe AZDJ, chuchotement à soi-même) : le serveur lance alors le Double saut.
    void OnChat(Player* player, uint32 /*type*/, uint32 lang, std::string& msg, Player* receiver) override
    {
        if (lang != LANG_ADDON || receiver != player || msg != "AZDJ_S")
            return;
        if (player->getClass() != CLASS_DEMON_HUNTER || !player->IsAlive() || !player->HasSpell(SPELL_DOUBLE_JUMP))
            return;
        if (!player->IsFalling() || player->HasAura(SPELL_DOUBLE_JUMP_USED) || player->IsMounted() || player->IsInWater()
            || player->IsFlying() || player->GetVehicle() || player->IsInFlight() || player->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED))
            return;
        player->CastSpell(player, SPELL_DOUBLE_JUMP, true);
    }
};
}

void AddSC_azimov_demon_hunter()
{
    using namespace AzimovDemonHunter;
    new player_azimov_demon_hunter();
    RegisterSpellScript(spell_azimov_dh_demon_bite);
    RegisterSpellScript(spell_azimov_dh_chaos_strike);
    RegisterSpellScript(spell_azimov_dh_throw_glaive);
    RegisterSpellScript(spell_azimov_dh_fel_rush);
    RegisterSpellScript(spell_azimov_dh_eye_beam);
    RegisterSpellScript(spell_azimov_dh_vengeful_retreat);
    RegisterSpellScript(spell_azimov_dh_blade_dance);
    RegisterSpellAndAuraScriptPair(spell_azimov_dh_metamorphosis, spell_azimov_dh_metamorphosis_aura);
    RegisterSpellScript(spell_azimov_dh_soul_cleave);
    RegisterSpellScript(spell_azimov_dh_infernal_strike);
    RegisterSpellScript(spell_azimov_dh_fiery_brand);
    RegisterSpellScript(spell_azimov_dh_sigil_of_flame);
    RegisterSpellScript(spell_azimov_dh_shear);
    RegisterSpellScript(spell_azimov_dh_double_jump);
    new unit_azimov_dh_demon_blades();
}
