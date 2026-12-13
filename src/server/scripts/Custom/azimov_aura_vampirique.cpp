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

void AddSC_azimov_aura_vampirique()
{
    RegisterSpellScript(spell_azimov_aura_vampirique);
    RegisterSpellScript(spell_azimov_lire_journal);
}
