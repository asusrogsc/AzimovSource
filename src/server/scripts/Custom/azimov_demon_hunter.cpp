/*
 * Azimov - Chasseur de démons (classe 10).
 * Étape 2 : kit Dévastation. Les sorts (1002000-1002013) sont dans Spell.dbc / SpellEffect.dbc ; ce script les apprend
 * automatiquement selon le niveau (connexion + passage de niveau), comme les techniques de classe.
 * Étape 3 : talents Dévastation (rangs 1002100-1002143, Barrage gangrené 1002200). Les talents « de sort »
 * sont des auras factices : ce script applique leur effet sur les sorts de la classe.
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
};

enum Displays : uint32
{
    DISPLAY_META_MALE       = 50092, // Creature/DHMaleDPS
    DISPLAY_META_FEMALE     = 50093, // Creature/DHFemaleDPS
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

ClassSpell const ClassSpells[] =
{
    {  1, SPELL_DEMON_BITE },       // Morsure du démon
    {  3, SPELL_CHAOS_STRIKE },     // Frappe du chaos
    {  5, SPELL_FEL_RUSH },         // Vol fel
    {  7, SPELL_THROW_GLAIVE },     // Lancer de glaive
    { 10, SPELL_BLADE_DANCE },      // Danse des lames
    { 10, 1002007 },                // Plané
    { 12, SPELL_EYE_BEAM },         // Rayon accablant
    { 14, SPELL_VENGEFUL_RETREAT }, // Retraite vengeresse
    { 18, 1002011 },                // Vue spectrale
    { 20, SPELL_METAMORPHOSIS },    // Métamorphose
};

void LearnClassSpells(Player* player)
{
    if (player->getClass() != CLASS_DEMON_HUNTER)
        return;

    for (ClassSpell const& entry : ClassSpells)
        if (player->getLevel() >= entry.level && !player->HasSpell(entry.spell))
            player->LearnSpell(entry.spell, false);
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
            ReduceCooldown(caster, SPELL_FEL_RUSH, TALENT_FEL_RUSH_CD);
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
            ReduceCooldown(caster, SPELL_VENGEFUL_RETREAT, TALENT_RETREAT_CD);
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

        caster->CastSpell(caster, SPELL_META_HASTE, true);

        // Forme de démon retail (homme / femme) : remplace le modèle de la transformation, restauré à la fin de l'aura
        if (caster->HasAura(SPELL_METAMORPHOSIS))
            caster->SetDisplayId(caster->getGender() == GENDER_MALE ? DISPLAY_META_MALE : DISPLAY_META_FEMALE);

        if (int32 ms = TalentBonus(caster, TALENT_META_DURATION))
            for (uint32 spellId : { uint32(SPELL_METAMORPHOSIS), uint32(SPELL_META_HASTE) })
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
    RegisterSpellScript(spell_azimov_dh_metamorphosis);
}
