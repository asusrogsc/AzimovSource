/*
 * Azimov - Aura vampirique (20810), sort des Colliers Azimov (héritage)
 * À l'origine 20810 était un simple soin de 45 points de vie, lancé une seule fois quand on équipe le collier.
 * Dans Spell.dbc (client + serveur), 20810 est devenu un passif qui se déclenche sur les attaques de mêlée
 * (coups automatiques + techniques de mêlée) ; ce script rend 5 % (valeur de l'effet 0) des dégâts infligés
 * avec le sort de soin 1002674.
 */

#include "ScriptMgr.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "Unit.h"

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

void AddSC_azimov_aura_vampirique()
{
    RegisterSpellScript(spell_azimov_aura_vampirique);
}
