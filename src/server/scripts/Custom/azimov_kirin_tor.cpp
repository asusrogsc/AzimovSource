/*
 * Azimov : Bâton de la faille temporelle (Kirin Tor) — 21/12/2026
 *
 * Passif de l'arme (ou du cube) : 1002823 (8 %, légendaire) / 1002824 (12 %, qualité 8, cumulable 2 fois).
 * Chaque sort de la classe lancé (non déclenché) a ces chances de donner « Faille temporelle » : le prochain sort avec
 * un temps d'incantation de moins de 10 s devient instantané (15 s).
 * Les modificateurs de sorts ne touchent que les sorts de la même famille : un buff par classe (copies de Présence
 * spirituelle 12043). La charge est retirée par le système de procs (spell_proc, PROC_ATTR_REQ_SPELLMOD) seulement
 * quand le sort a vraiment été rendu instantané.
 */

#include "ScriptMgr.h"
#include "Player.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"

namespace AzKirinTor
{
    constexpr uint32 SPELL_LEGENDAIRE = 1002823;
    constexpr uint32 SPELL_QUALITE8   = 1002824;
    constexpr uint8  CHARGES_MAX_Q8   = 2;

    struct BuffClasse { uint8 classe; uint32 famille; uint32 buff; };
    constexpr BuffClasse BUFFS[] =
    {
        { CLASS_MAGE,    SPELLFAMILY_MAGE,    1002825 },
        { CLASS_WARLOCK, SPELLFAMILY_WARLOCK, 1002826 },
        { CLASS_PRIEST,  SPELLFAMILY_PRIEST,  1002827 },
        { CLASS_DRUID,   SPELLFAMILY_DRUID,   1002828 },
        { CLASS_SHAMAN,  SPELLFAMILY_SHAMAN,  1002829 },
    };

    BuffClasse const* PourClasse(uint8 classe)
    {
        for (BuffClasse const& b : BUFFS)
            if (b.classe == classe)
                return &b;
        return nullptr;
    }
}

class azimov_kirin_tor_player : public PlayerScript
{
public:
    azimov_kirin_tor_player() : PlayerScript("azimov_kirin_tor_player") { }

    void OnSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        using namespace AzKirinTor;
        BuffClasse const* classe = PourClasse(player->getClass());
        if (!classe)
            return;

        SpellInfo const* info = spell->GetSpellInfo();
        if (spell->IsTriggered() || info->IsPassive() || info->SpellFamilyName != classe->famille || info->Id == classe->buff)
            return;

        // porté + cube : la meilleure chance, sans cumul ; la qualité 8 permet 2 charges
        int32 chance = 0;
        bool qualite8 = false;
        for (uint32 id : { SPELL_LEGENDAIRE, SPELL_QUALITE8 })
            if (AuraEffect const* effet = player->GetAuraEffect(id, EFFECT_0))
                if (effet->GetAmount() > chance)
                {
                    chance = effet->GetAmount();
                    qualite8 = id == SPELL_QUALITE8;
                }
        if (chance <= 0)
            return;

        Aura* faille = player->GetAura(classe->buff);
        // ce sort vient de consommer la faille : pas de nouveau déclenchement sur le même lancement
        if (faille && spell->m_appliedMods.count(faille))
            return;

        if (!roll_chance_i(chance))
            return;

        if (faille)
        {
            if (qualite8 && faille->GetCharges() < CHARGES_MAX_Q8)
                faille->SetCharges(faille->GetCharges() + 1);
            faille->RefreshDuration();
        }
        else
            player->AddAura(classe->buff, player);
    }
};

void AddSC_azimov_kirin_tor()
{
    new azimov_kirin_tor_player();
}
