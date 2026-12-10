/*
 * Azimov - L'anneau du temps suspendu : sort passif 1002677 « Temps suspendu »
 *
 * Spell.dbc : aura factice (valeur de l'effet 0 = 500 ms), SpellAuraOptions 1000020 : 100 %, déclenchée par les sorts
 * et techniques qui touchent (mêlée, distance, magie, positifs et négatifs) ; ni les attaques automatiques ni les effets
 * périodiques.
 * Effet : toutes les recharges de sorts en cours du joueur diminuent de 500 ms, au plus une fois par seconde
 * (donc un sort de zone qui touche 10 cibles ne compte qu'une fois).
 * Pas touchées : recharges d'objets, sorts dont la recharge de base dépasse 3 min (résurrection en combat, Héroïsme,
 * pierre de foyer…), sorts Azimov (ID >= 1 000 000 : recharges internes des légendaires, comètes…).
 * ModifyCooldown envoie SMSG_MODIFY_COOLDOWN : la recharge recule aussi sur la barre d'action.
 */

#include "ScriptMgr.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include <vector>

namespace AzTempsSuspendu
{
    constexpr uint32 SPELL_TEMPS_SUSPENDU = 1002677;
    constexpr uint32 RECHARGE_MAX_MS = 180000;   // recharges de base de 3 min ou moins
    constexpr Milliseconds RECHARGE_INTERNE = 1000ms;
}

class spell_azimov_temps_suspendu : public AuraScript
{
    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spell = eventInfo.GetSpellInfo();
        if (!spell || spell->IsPassive() || spell->Id == AzTempsSuspendu::SPELL_TEMPS_SUSPENDU)
            return false;
        Player* player = GetTarget()->ToPlayer();
        return player && !player->GetSpellHistory()->HasCooldown(AzTempsSuspendu::SPELL_TEMPS_SUSPENDU);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        using namespace AzTempsSuspendu;
        PreventDefaultAction();

        Player* player = GetTarget()->ToPlayer();
        if (!player)
            return;
        SpellHistory* history = player->GetSpellHistory();
        history->AddCooldown(SPELL_TEMPS_SUSPENDU, 0, RECHARGE_INTERNE);   // recharge interne (sort Azimov : jamais réduit)

        // Liste des recharges à réduire (ResetCooldowns sert seulement à parcourir : le prédicat renvoie toujours faux)
        std::vector<uint32> sorts;
        history->ResetCooldowns([&sorts](SpellHistory::CooldownStorageType::iterator itr) -> bool
        {
            if (itr->second.ItemId || itr->first >= 1000000)
                return false;
            SpellInfo const* info = sSpellMgr->GetSpellInfo(itr->first);
            if (!info || info->IsPassive())
                return false;
            uint32 const base = std::max(info->RecoveryTime, info->CategoryRecoveryTime);
            if (base == 0 || base > RECHARGE_MAX_MS)
                return false;
            sorts.push_back(itr->first);
            return false;
        }, false);

        int32 const reduction = aurEff->GetAmount() > 0 ? aurEff->GetAmount() : 500;
        for (uint32 spellId : sorts)
            history->ModifyCooldown(spellId, -reduction);
    }

    void Register() override
    {
        DoCheckProc.Register(&spell_azimov_temps_suspendu::CheckProc);
        OnEffectProc.Register(&spell_azimov_temps_suspendu::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

void AddSC_azimov_temps_suspendu()
{
    RegisterSpellScript(spell_azimov_temps_suspendu);
}
