/*
 * Azimov - Aura vampirique (20810), sort des Colliers Azimov (héritage)
 * À l'origine 20810 était un simple soin de 45 points de vie, lancé une seule fois quand on équipe le collier.
 * Dans Spell.dbc (client + serveur), 20810 est devenu un passif qui se déclenche sur les attaques de mêlée
 * (coups automatiques + techniques de mêlée) ; ce script rend 5 % (valeur de l'effet 0) des dégâts infligés
 * avec le sort de soin 1002674.
 */

#include "ScriptMgr.h"
#include "Chat.h"
#include "Containers.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "Unit.h"
#include <algorithm>
#include <array>

namespace AzAuraVampirique
{
    constexpr uint32 SPELL_SOIN_VAMPIRIQUE = 1002674;
}

// 20810 - Aura vampirique
class spell_azimov_aura_vampirique : public AuraScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ AzAuraVampirique::SPELL_SOIN_VAMPIRIQUE });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage() > 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        if (!target || !target->IsAlive() || target->IsFullHealth())
            return;

        int32 soin = CalculatePct(int32(eventInfo.GetDamageInfo()->GetDamage()), aurEff->GetAmount());
        if (soin <= 0)
            return;

        target->CastSpell(target, AzAuraVampirique::SPELL_SOIN_VAMPIRIQUE, CastSpellExtraArgs(aurEff).AddSpellBP0(soin));
    }

    void Register() override
    {
        DoCheckProc.Register(&spell_azimov_aura_vampirique::CheckProc);
        OnEffectProc.Register(&spell_azimov_aura_vampirique::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// ---------------------------------------------------------------------------
// 86939 Lire le journal (Journal d'aventurier 62237, calligraphie) : effet « script » sans script dans ce fork,
// la lecture ne donnait rien. Comme sur Cataclysm : un des bonus d'une heure au hasard, seulement sous le
// niveau 85 ; un nouveau bonus remplace le précédent.
// ---------------------------------------------------------------------------
namespace AzJournal
{
    constexpr std::array<uint32, 11> Bonus =
    {
        86963, // Apprentissage par l'exemple (+10 % d'XP de quête)
        86972, // Expert du terrain (+15 % de vitesse)
        86988, // La vie éternelle (soins en infligeant des dégâts)
        86992, // La grande chasse (bêtes)
        86980, // Conduite mortelle (humanoïdes)
        86975, // Plaie des dragons (draconiens)
        86983, // 28 chapitres plus tard (morts-vivants)
        86977, // Pète-rotule (géants)
        86976, // Feu et eau (élémentaires)
        86982, // Aptitudes mécaniques (machines)
        86974, // Tueur de démon (démons)
    };
}

class spell_azimov_lire_journal : public SpellScript
{
    void HandleScript(SpellEffIndex effIndex)
    {
        PreventHitDefaultEffect(effIndex);
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return;

        if (player->getLevel() >= 85)
        {
            ChatHandler(player->GetSession()).SendSysMessage("Vous n'apprenez rien de nouveau dans ce journal.");
            return;
        }

        for (uint32 bonus : AzJournal::Bonus)
            player->RemoveAurasDueToSpell(bonus);

        player->CastSpell(player, Trinity::Containers::SelectRandomContainerElement(AzJournal::Bonus), true);
    }

    void Register() override
    {
        OnEffectHitTarget.Register(&spell_azimov_lire_journal::HandleScript, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// ---------------------------------------------------------------------------
// 1002675 Foulées éternelles (bottes légendaires) : l'aura 330 « incanter en se déplaçant » de famille 0
// suffit au serveur, mais le client 4.3.4 n'accepte que des sorts de la même famille de classe : il refusait
// l'incantation en mouvement avant même de l'envoyer. On pose donc en plus la version de la classe du
// porteur (1002678-1002687, une par famille, dans Spell.dbc client + serveur).
// ---------------------------------------------------------------------------
namespace AzFoulees
{
    uint32 SortDeClasse(uint8 classe)
    {
        switch (classe)
        {
            case CLASS_WARRIOR:      return 1002678;
            case CLASS_PALADIN:      return 1002679;
            case CLASS_HUNTER:       return 1002680;
            case CLASS_ROGUE:        return 1002681;
            case CLASS_PRIEST:       return 1002682;
            case CLASS_DEATH_KNIGHT: return 1002683;
            case CLASS_SHAMAN:       return 1002684;
            case CLASS_MAGE:         return 1002685;
            case CLASS_WARLOCK:      return 1002686;
            case CLASS_DRUID:        return 1002687;
            default:                 return 0;   // chasseur de démons : sorts de famille 0, l'aura de base suffit
        }
    }
}

class spell_azimov_foulees_eternelles : public AuraScript
{
    void AfterApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (Unit* target = GetTarget())
            if (uint32 sort = AzFoulees::SortDeClasse(target->getClass()))
                target->CastSpell(target, sort, true);
    }

    void AfterRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (Unit* target = GetTarget())
            if (uint32 sort = AzFoulees::SortDeClasse(target->getClass()))
                target->RemoveAurasDueToSpell(sort);
    }

    void Register() override
    {
        AfterEffectApply.Register(&spell_azimov_foulees_eternelles::AfterApply, EFFECT_0, SPELL_AURA_CAST_WHILE_WALKING, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove.Register(&spell_azimov_foulees_eternelles::AfterRemove, EFFECT_0, SPELL_AURA_CAST_WHILE_WALKING, AURA_EFFECT_HANDLE_REAL);
    }
};

// ---------------------------------------------------------------------------
// 1002817 Brasier d'Azimov : passif des Brassards Azimov (héritage), remplace 16898 (110 dégâts fixes, et 0 %
// de chances de se déclencher dans le DBC). Attaques de mêlée, à distance et sorts de dégâts : 10 % de chances
// (SpellAuraOptions) de poser 1002818, une brûlure de Feu de 30 s (10 tics de 3 s) qui suit le niveau.
//   Total = niveau x 10 + 150 % (effet 0 du passif) de la puissance d'attaque ou des sorts, la plus haute.
// ---------------------------------------------------------------------------
namespace AzBrasier
{
    constexpr uint32 SPELL_BRULURE      = 1002818;
    constexpr int32  DEGATS_PAR_NIVEAU  = 10;
    constexpr int32  NOMBRE_TICS        = 10;
    constexpr int32  DUREE_RESTANTE_MIN = 3000;  // pas de nouvelle pose tant qu'il reste plus d'un tic
}

class spell_azimov_brasier : public AuraScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ AzBrasier::SPELL_BRULURE });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage())
            return false;

        Unit* porteur = GetTarget();
        Unit* cible = damageInfo->GetVictim();
        if (!cible || cible == porteur || !cible->IsAlive())
            return false;

        Aura* brulure = cible->GetAura(AzBrasier::SPELL_BRULURE, porteur->GetGUID());
        return !brulure || brulure->GetDuration() <= AzBrasier::DUREE_RESTANTE_MIN;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* porteur = GetTarget();
        float puissance = std::max(porteur->GetTotalAttackPowerValue(BASE_ATTACK), porteur->GetTotalAttackPowerValue(RANGED_ATTACK));
        puissance = std::max(puissance, float(porteur->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FIRE)));

        float const total = float(porteur->getLevel()) * AzBrasier::DEGATS_PAR_NIVEAU + puissance * aurEff->GetAmount() / 100.0f;
        int32 const tic = std::max<int32>(1, int32(total / AzBrasier::NOMBRE_TICS + 0.5f));
        porteur->CastSpell(eventInfo.GetDamageInfo()->GetVictim(), AzBrasier::SPELL_BRULURE, CastSpellExtraArgs(aurEff).AddSpellBP0(tic));
    }

    void Register() override
    {
        DoCheckProc.Register(&spell_azimov_brasier::CheckProc);
        OnEffectProc.Register(&spell_azimov_brasier::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

void AddSC_azimov_aura_vampirique()
{
    RegisterSpellScript(spell_azimov_aura_vampirique);
    RegisterSpellScript(spell_azimov_lire_journal);
    RegisterSpellScript(spell_azimov_foulees_eternelles);
    RegisterSpellScript(spell_azimov_brasier);
}
