/*
 * La cape de l'embuscade (Azimov) - pouvoir des capes légendaires
 *
 *   1002613 « Embuscade » (cape légendaire, +15 %) et 1002614 « Embuscade » (cape qualité 8, +20 %) :
 *     passifs à l'équipement, APPLY_AURA 226 (PERIODIC_DUMMY), période 1000 ms.
 *     Après 5 secondes sans bouger, hors combat (pas en champ de bataille / arène, pas monté, pas en vol,
 *     pas en véhicule, pas déjà camouflé ou invisible, pas en train d'incanter), le joueur se camoufle :
 *   1002615 « Camouflage de l'embuscade » : camouflage (aura 16), interruptions de Camouflage dans l'ombre
 *     (déplacement, attaque, sort...), durée infinie.
 *   À la sortie du camouflage (déplacement, action, annulation, entrée en combat) :
 *   1002616 « Sortie d'embuscade » (+15 % de hâte, 10 s) ou 1002617 (+20 %), selon la cape.
 *     Recharge : 30 s (le camouflage revient quand même, sans bonus pendant la recharge).
 *   Pas de bonus si le camouflage tombe à la mort, en champ de bataille / arène, ou parce que la cape est retirée.
 *
 * Liens : spell_script_names (1002613 et 1002614, 'spell_azimov_embuscade'), (1002615, 'spell_azimov_embuscade_camouflage').
 */

#include "ScriptMgr.h"
#include "Map.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include <chrono>

namespace AzEmbuscade
{
    constexpr uint32 SPELL_PASSIF_LEGENDAIRE = 1002613;
    constexpr uint32 SPELL_PASSIF_QUALITE8   = 1002614;
    constexpr uint32 SPELL_CAMOUFLAGE        = 1002615;
    constexpr uint32 SPELL_HATE_LEGENDAIRE   = 1002616;
    constexpr uint32 SPELL_HATE_QUALITE8     = 1002617;
    constexpr uint32 IMMOBILE_MS             = 5000;  // temps sans bouger avant le camouflage
    constexpr uint32 RECHARGE_S              = 30;    // recharge du bonus de hâte
    constexpr float  TOLERANCE_DEPLACEMENT   = 0.1f;  // mètres

    bool ZoneInterdite(Player const* player)
    {
        return player->GetMap()->IsBattlegroundOrArena();
    }

    bool PeutSeCamoufler(Player const* player)
    {
        return player->IsAlive() && !player->IsInCombat() && !ZoneInterdite(player)
            && !player->IsMounted() && !player->IsInFlight() && !player->GetVehicle()
            && !player->isMoving() && !player->IsFalling()
            && !player->HasStealthAura() && !player->HasInvisibilityAura()
            && !player->IsNonMeleeSpellCast(false);
    }
}

// Passif de la cape : compte le temps immobile et pose le camouflage
class spell_azimov_embuscade : public AuraScript
{
    void HandlePeriodic(AuraEffect const* aurEff)
    {
        Player* player = GetTarget()->ToPlayer();
        if (!player || !player->IsInWorld())
            return;

        // Une autre cape (copie du cube) s'en occupe déjà
        if (player->HasAura(AzEmbuscade::SPELL_CAMOUFLAGE))
        {
            _immobile = 0;
            _position.WorldRelocate(player->GetMapId(), *player);
            // Sécurité : entrée en combat ou arrivée en champ de bataille pendant le camouflage
            if (player->IsInCombat() || AzEmbuscade::ZoneInterdite(player))
                player->RemoveAurasDueToSpell(AzEmbuscade::SPELL_CAMOUFLAGE);
            return;
        }

        bool aBouge = _position.GetExactDist(player) > AzEmbuscade::TOLERANCE_DEPLACEMENT
            || _position.GetMapId() != player->GetMapId();
        _position.WorldRelocate(player->GetMapId(), *player);

        if (aBouge || !AzEmbuscade::PeutSeCamoufler(player))
        {
            _immobile = 0;
            return;
        }

        _immobile += std::max<uint32>(1, uint32(aurEff->GetPeriod()));
        if (_immobile >= AzEmbuscade::IMMOBILE_MS)
        {
            _immobile = 0;
            player->CastSpell(player, AzEmbuscade::SPELL_CAMOUFLAGE, true);
        }
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        // Plus aucune cape (ni copie du cube) : on retire le camouflage, sans bonus (voir plus bas)
        if (!target->HasAura(AzEmbuscade::SPELL_PASSIF_LEGENDAIRE) && !target->HasAura(AzEmbuscade::SPELL_PASSIF_QUALITE8))
            target->RemoveAurasDueToSpell(AzEmbuscade::SPELL_CAMOUFLAGE);
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_azimov_embuscade::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
        AfterEffectRemove.Register(&spell_azimov_embuscade::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }

    uint32 _immobile = 0;
    WorldLocation _position;
};

// Camouflage : à la sortie, bonus de hâte selon la cape portée
class spell_azimov_embuscade_camouflage : public AuraScript
{
    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Player* player = GetTarget()->ToPlayer();
        if (!player || !player->IsInWorld() || !player->IsAlive())
            return;

        auto mode = GetTargetApplication()->GetRemoveMode();
        if (mode.HasFlag(AuraRemoveFlags::ByDeath) || mode.HasFlag(AuraRemoveFlags::Expired) || mode.HasFlag(AuraRemoveFlags::ByEnemySpell))
            return;
        if (AzEmbuscade::ZoneInterdite(player))
            return;

        uint32 hate = 0;
        if (player->HasAura(AzEmbuscade::SPELL_PASSIF_QUALITE8))
            hate = AzEmbuscade::SPELL_HATE_QUALITE8;
        else if (player->HasAura(AzEmbuscade::SPELL_PASSIF_LEGENDAIRE))
            hate = AzEmbuscade::SPELL_HATE_LEGENDAIRE;
        if (!hate)
            return; // cape retirée

        // Recharge commune aux deux bonus
        if (player->GetSpellHistory()->HasCooldown(AzEmbuscade::SPELL_HATE_LEGENDAIRE))
            return;

        player->CastSpell(player, hate, true);
        player->GetSpellHistory()->AddCooldown(AzEmbuscade::SPELL_HATE_LEGENDAIRE, 0, std::chrono::seconds(AzEmbuscade::RECHARGE_S));
    }

    void Register() override
    {
        AfterEffectRemove.Register(&spell_azimov_embuscade_camouflage::HandleRemove, EFFECT_0, SPELL_AURA_MOD_STEALTH, AURA_EFFECT_HANDLE_REAL);
    }
};

void AddSC_azimov_cape_camouflage()
{
    RegisterSpellScript(spell_azimov_embuscade);
    RegisterSpellScript(spell_azimov_embuscade_camouflage);
}
