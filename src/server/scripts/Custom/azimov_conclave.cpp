/*
 * L'anneau du conclave (Azimov) - inspiré de la Convention des éléments de Diablo 3
 *
 *   1002638 « Conclave des éléments » (versions niveau 10 à 80, +20 %) et
 *   1002639 « Conclave des éléments » (versions 85, qualité 8 et Forge, +30 %) :
 *     passifs à l'équipement, APPLY_AURA 226 (PERIODIC_DUMMY), période 500 ms.
 *   Cycle fixe de 4 phases de 4 secondes. Chaque phase correspond à une école de la classe
 *   (liste ci-dessous) ; s'il y a moins de 4 écoles, les phases restantes sont vides.
 *   Pendant une phase, buff « Conclave : <école> » : +20 % (1002641-1002647) ou +30 % (1002648-1002654)
 *   aux dégâts de cette école. Ainsi chaque classe a son école principale renforcée 4 s sur 16.
 *
 * Lien : spell_script_names (1002638 et 1002639, 'spell_azimov_conclave').
 */

#include "ScriptMgr.h"
#include "GameTime.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellScript.h"
#include <array>

namespace AzConclave
{
    constexpr uint32 SPELL_PASSIF_20 = 1002638;
    constexpr uint32 SPELL_PASSIF_30 = 1002639;
    constexpr uint32 PHASE_MS = 4000;
    constexpr uint8  PHASES   = 4;

    // ordre des buffs : Physique, Sacré, Feu, Nature, Givre, Ombre, Arcanes
    enum Ecole : uint8 { PHYS, SACRE, FEU, NATURE, GIVRE, OMBRE, ARCANES, AUCUNE = 0xFF };
    constexpr uint32 BUFF_20 = 1002641;
    constexpr uint32 BUFF_30 = 1002648;

    std::array<uint8, PHASES> EcolesDeLaClasse(uint8 classe)
    {
        switch (classe)
        {
            case CLASS_WARRIOR:      return { PHYS, AUCUNE, AUCUNE, AUCUNE };
            case CLASS_PALADIN:      return { SACRE, PHYS, AUCUNE, AUCUNE };
            case CLASS_HUNTER:       return { PHYS, NATURE, ARCANES, FEU };
            case CLASS_ROGUE:        return { PHYS, NATURE, AUCUNE, AUCUNE };
            case CLASS_PRIEST:       return { SACRE, OMBRE, AUCUNE, AUCUNE };
            case CLASS_DEATH_KNIGHT: return { PHYS, GIVRE, OMBRE, AUCUNE };
            case CLASS_SHAMAN:       return { NATURE, FEU, GIVRE, PHYS };
            case CLASS_MAGE:         return { ARCANES, FEU, GIVRE, AUCUNE };
            case CLASS_WARLOCK:      return { OMBRE, FEU, AUCUNE, AUCUNE };
            case CLASS_DEMON_HUNTER: return { PHYS, FEU, OMBRE, AUCUNE };
            case CLASS_DRUID:        return { NATURE, ARCANES, PHYS, AUCUNE };
            default:                 return { PHYS, AUCUNE, AUCUNE, AUCUNE };
        }
    }

    void RetirerBuffs(Unit* unit)
    {
        for (uint32 i = 0; i < 7; ++i)
        {
            unit->RemoveAurasDueToSpell(BUFF_20 + i);
            unit->RemoveAurasDueToSpell(BUFF_30 + i);
        }
    }
}

class spell_azimov_conclave : public AuraScript
{
    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        _debut = GameTime::GetGameTimeMS();
        _phase = 0xFF;
    }

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        using namespace AzConclave;
        Player* player = GetTarget()->ToPlayer();
        if (!player || !player->IsInWorld())
            return;

        // une bague à +30 % (ou sa copie du cube) l'emporte sur une à +20 %
        if (GetId() == SPELL_PASSIF_20 && player->HasAura(SPELL_PASSIF_30))
            return;

        uint32 const ecoule = GameTime::GetGameTimeMS() - _debut;
        uint8 const phase = uint8((ecoule / PHASE_MS) % PHASES);
        if (phase == _phase && player->IsAlive())
            return;
        _phase = phase;

        RetirerBuffs(player);
        if (!player->IsAlive())
            return;

        uint8 const ecole = EcolesDeLaClasse(player->getClass())[phase];
        if (ecole == AUCUNE)
            return;

        uint32 const buff = (GetId() == SPELL_PASSIF_30 ? BUFF_30 : BUFF_20) + ecole;
        player->CastSpell(player, buff, true);
        if (Aura* aura = player->GetAura(buff))
        {
            int32 const reste = int32(PHASE_MS - ecoule % PHASE_MS);
            aura->SetMaxDuration(reste);
            aura->SetDuration(reste);
            aura->SetNeedClientUpdateForTargets();
        }
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        if (!target->HasAura(AzConclave::SPELL_PASSIF_20) && !target->HasAura(AzConclave::SPELL_PASSIF_30))
            AzConclave::RetirerBuffs(target);
    }

    void Register() override
    {
        AfterEffectApply.Register(&spell_azimov_conclave::HandleApply, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
        OnEffectPeriodic.Register(&spell_azimov_conclave::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
        AfterEffectRemove.Register(&spell_azimov_conclave::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }

    uint32 _debut = 0;
    uint8 _phase = 0xFF;
};

void AddSC_azimov_conclave()
{
    RegisterSpellScript(spell_azimov_conclave);
}
