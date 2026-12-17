/*
 * Gardé par la Lumière (Azimov) - sort 1000112, version toutes classes
 *
 * Copie de 85646 (talent paladin) sans la restriction à Mot de gloire :
 * tout excédent de soin de vos sorts (soins directs ET soins sur la durée)
 * crée sur la cible soignée le bouclier 88063 "Gardé par la Lumière" (6 s).
 *
 * Les excédents s'additionnent au bouclier restant, plafonné à
 * SHIELD_CAP_PCT % (ou la valeur du passif) de la vie max de la cible (sinon un petit tic de HoT
 * écraserait un gros bouclier).
 */

#include "ScriptMgr.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "Unit.h"

namespace AzGarde
{
    constexpr uint32 SPELL_SHIELD   = 88063; // Gardé par la Lumière (absorption, 6 s)
    constexpr uint32 SPELL_SHIELD_VALANYR = 64413; // Protection des anciens rois (bouclier doré visible de la Val'anyr d'Ulduar)
    constexpr uint32 SPELL_GARDE_LUMIERE  = 1000112; // passif d'origine : garde le bouclier 88063
    constexpr int32  SHIELD_DURATION_MS   = 6000;
    constexpr int32  SHIELD_CAP_PCT = 30;    // plafond par défaut (sort 1000112) : % de la vie max de la cible
}

class spell_custom_garde_lumiere : public AuraScript
{
    bool CheckProc(ProcEventInfo& eventInfo)
    {
        HealInfo* healInfo = eventInfo.GetHealInfo();
        if (!healInfo || !healInfo->GetTarget())
            return false;

        // pas de proc sur le bouclier lui-même ni sur des soins sans excédent
        if (healInfo->GetSpellInfo() && (healInfo->GetSpellInfo()->Id == AzGarde::SPELL_SHIELD || healInfo->GetSpellInfo()->Id == AzGarde::SPELL_SHIELD_VALANYR))
            return false;

        return healInfo->GetHeal() > healInfo->GetEffectiveHeal();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        HealInfo* healInfo = eventInfo.GetHealInfo();
        Unit* target = healInfo->GetTarget();
        int32 overheal = int32(healInfo->GetHeal() - healInfo->GetEffectiveHeal());
        if (overheal <= 0 || !target->IsAlive())
            return;

        Unit* caster = GetTarget();
        int32 amount = overheal;

        // Masse Val'anyr Azimov (1002739 / 1002740) : bouclier de la vraie Val'anyr, avec son effet visuel doré sur la cible
        uint32 const shieldId = GetId() == AzGarde::SPELL_GARDE_LUMIERE ? AzGarde::SPELL_SHIELD : AzGarde::SPELL_SHIELD_VALANYR;

        // On additionne au bouclier encore actif posé par ce joueur
        if (AuraEffect const* shield = target->GetAuraEffect(shieldId, EFFECT_0, caster->GetGUID()))
            amount += shield->GetAmount();

        // Plafond : valeur de l'effet 0 du passif si elle est renseignée (masse Val'anyr Azimov : 20 % légendaire,
        // 30 % qualité 8), sinon SHIELD_CAP_PCT (sort 1000112, effet à 0)
        int32 capPct = aurEff->GetAmount() > 0 ? aurEff->GetAmount() : AzGarde::SHIELD_CAP_PCT;
        int32 cap = int32(target->CountPctFromMaxHealth(capPct));
        if (amount > cap)
            amount = cap;

        caster->CastSpell(target, shieldId, CastSpellExtraArgs(aurEff).AddSpellBP0(amount));

        // même durée que l'infobulle (6 s), quelle que soit la durée du sort d'origine
        if (shieldId == AzGarde::SPELL_SHIELD_VALANYR)
            if (Aura* shield = target->GetAura(shieldId, caster->GetGUID()))
            {
                shield->SetMaxDuration(AzGarde::SHIELD_DURATION_MS);
                shield->SetDuration(AzGarde::SHIELD_DURATION_MS);
            }
    }

    void Register() override
    {
        DoCheckProc.Register(&spell_custom_garde_lumiere::CheckProc);
        OnEffectProc.Register(&spell_custom_garde_lumiere::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

void AddSC_custom_garde_lumiere()
{
    RegisterSpellScript(spell_custom_garde_lumiere);
}
