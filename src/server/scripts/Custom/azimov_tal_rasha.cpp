/*
 * Azimov - légendaires « élémentaires » (inspirés du Tal Rasha de Diablo 3)
 *
 *   Amulette, sort passif 1002618 « Convergence des éléments » :
 *     chaque sort lancé par le joueur (pas un effet déclenché, pas un passif) d'une école magique
 *     (Feu, Givre, Nature, Arcane, Ombre, Sacré) pose ou rafraîchit la charge de cette école :
 *     1002619-1002624, +5 % de dégâts chacune, 8 s. 4 charges au maximum : une 5e école remplace
 *     la charge qui expire le plus tôt.
 *
 *   Cape, sort passif 1002625 « Pluie de comètes » :
 *     au premier sort d'une école sur une cible hostile, une comète de cette école tombe sur la cible :
 *     visuel tout de suite (1002632-1002637 : météorite + cratère, chute de 1 s dans le modèle), puis
 *     dégâts à l'impact, 1 s après (1002626-1002631) aux ennemis à 10 m : 150 % de la puissance des sorts
 *     de l'école ou de la puissance d'attaque (la plus haute). Une recharge de 10 s par école.
 *
 *   Casque, sort passif 1002655 « Pluie de comètes torrentielle » (avec la cape) :
 *     5 comètes au lieu d'une, chacune à 30 % des dégâts de base +20 % (soit 1,8 fois une comète),
 *     une toutes les 0,4 s, la 1re sur la cible et les autres au hasard à 6 m autour.
 *
 *   Bâton, sort passif 1002656 « Bâton des comètes » (avec la cape) : recharge des comètes 7,5 s au lieu
 *     de 10 s (-25 %), dégâts des comètes +30 % (s'additionne aux +20 % du casque).
 *
 * Les sorts lancés par ce script sont déclenchés : ils ne comptent pas eux-mêmes (pas de boucle).
 */

#include "ScriptMgr.h"
#include "Player.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include <array>
#include <chrono>

namespace AzTalRasha
{
    constexpr uint32 SPELL_CONVERGENCE   = 1002618;
    constexpr uint32 SPELL_COMETES       = 1002625;
    constexpr uint32 PREMIER_SORT_AZIMOV = 1002612;   // sorts des légendaires Azimov : ignorés
    constexpr uint32 DERNIER_SORT_AZIMOV = 1002640;
    constexpr int32  DUREE_CHARGE_MS     = 8000;
    constexpr uint8  CHARGES_MAX         = 4;
    constexpr float  COEF_COMETE         = 1.5f;
    constexpr uint32 RECHARGE_COMETE_S   = 10;

    constexpr uint32 SPELL_CASQUE        = 1002655;
    constexpr uint8  COMETES_CASQUE      = 5;
    constexpr float  PART_CASQUE         = 0.30f;  // chaque comète du casque = 30 % de l'effet de base
    constexpr float  BONUS_CASQUE        = 0.20f;  // +20 % de dégâts
    constexpr uint32 SPELL_BATON         = 1002656;
    constexpr float  BONUS_BATON         = 0.30f;  // +30 % de dégâts (additif avec le casque)
    constexpr Milliseconds RECHARGE_BATON = 7500ms; // 10 s - 25 %
    constexpr float  RAYON_PLUIE         = 6.0f;
    constexpr Milliseconds ECART_PLUIE   = 400ms;
    constexpr uint32 DECALAGE_VISUEL     = 6;      // visuel de la comète = sort de dégâts + 6
    constexpr Milliseconds CHUTE         = 1000ms; // durée de la chute dans l'animation du cratère

    struct Ecole { SpellSchoolMask mask; uint32 charge; uint32 comete; };
    // Feu, Givre, Nature, Arcane, Ombre, Sacré
    constexpr std::array<Ecole, 6> ECOLES = {{
        { SPELL_SCHOOL_MASK_FIRE,   1002619, 1002626 },
        { SPELL_SCHOOL_MASK_FROST,  1002620, 1002627 },
        { SPELL_SCHOOL_MASK_NATURE, 1002621, 1002628 },
        { SPELL_SCHOOL_MASK_ARCANE, 1002622, 1002629 },
        { SPELL_SCHOOL_MASK_SHADOW, 1002623, 1002630 },
        { SPELL_SCHOOL_MASK_HOLY,   1002624, 1002631 },
    }};

    void Charger(Player* player, Ecole const& ecole)
    {
        if (Aura* aura = player->GetAura(ecole.charge))
        {
            aura->SetMaxDuration(DUREE_CHARGE_MS);
            aura->SetDuration(DUREE_CHARGE_MS);
            aura->SetNeedClientUpdateForTargets();
            return;
        }

        // 4 charges déjà actives : on retire celle qui expire le plus tôt
        uint8 actives = 0;
        Aura* plusAncienne = nullptr;
        for (Ecole const& e : ECOLES)
            if (Aura* a = player->GetAura(e.charge))
            {
                ++actives;
                if (!plusAncienne || a->GetDuration() < plusAncienne->GetDuration())
                    plusAncienne = a;
            }
        if (actives >= CHARGES_MAX && plusAncienne)
            plusAncienne->Remove();

        player->CastSpell(player, ecole.charge, true);
        if (Aura* aura = player->GetAura(ecole.charge))
        {
            aura->SetMaxDuration(DUREE_CHARGE_MS);
            aura->SetDuration(DUREE_CHARGE_MS);
            aura->SetNeedClientUpdateForTargets();
        }
    }

    void Comete(Player* player, Unit* cible, Ecole const& ecole)
    {
        if (player->GetSpellHistory()->HasCooldown(ecole.comete))
            return;

        float puissance = float(player->SpellBaseDamageBonusDone(ecole.mask));
        puissance = std::max(puissance, player->GetTotalAttackPowerValue(BASE_ATTACK));
        puissance = std::max(puissance, player->GetTotalAttackPowerValue(RANGED_ATTACK));
        int32 degats = std::max<int32>(int32(puissance * COEF_COMETE), int32(player->getLevel()) * 3);

        uint32 const comete = ecole.comete;
        bool const pluie = player->HasAura(SPELL_CASQUE);
        bool const baton = player->HasAura(SPELL_BATON);
        uint8 const nombre = pluie ? COMETES_CASQUE : 1;
        float const bonus = 1.0f + (pluie ? BONUS_CASQUE : 0.0f) + (baton ? BONUS_BATON : 0.0f);
        degats = std::max<int32>(1, int32(degats * (pluie ? PART_CASQUE : 1.0f) * bonus));

        for (uint8 i = 0; i < nombre; ++i)
        {
            Position const point = i == 0 ? cible->GetPosition() : cible->GetRandomNearPosition(RAYON_PLUIE);
            Milliseconds const depart = ECART_PLUIE * i;
            // visuel au départ de la chute, dégâts à l'impact (les événements disparaissent avec le joueur)
            auto chute = [player, point, comete, degats]()
            {
                if (!player->IsInWorld())
                    return;
                player->CastSpell(point, comete + DECALAGE_VISUEL, true);
                player->m_Events.AddEventAtOffset([player, point, comete, degats]()
                {
                    if (player->IsInWorld())
                        player->CastSpell(point, comete, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(degats));
                }, CHUTE);
            };
            if (i == 0)
                chute();
            else
                player->m_Events.AddEventAtOffset(decltype(chute)(chute), depart);
        }
        player->GetSpellHistory()->AddCooldown(ecole.comete, 0, baton ? RECHARGE_BATON : Milliseconds(std::chrono::seconds(RECHARGE_COMETE_S)));
    }
}

class azimov_tal_rasha_player : public PlayerScript
{
public:
    azimov_tal_rasha_player() : PlayerScript("azimov_tal_rasha_player") { }

    void OnSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        using namespace AzTalRasha;
        SpellInfo const* info = spell->GetSpellInfo();
        if (!info || spell->IsTriggered() || info->IsPassive())
            return;
        if (info->Id >= PREMIER_SORT_AZIMOV && info->Id <= DERNIER_SORT_AZIMOV)
            return;

        bool convergence = player->HasAura(SPELL_CONVERGENCE);
        bool cometes = player->HasAura(SPELL_COMETES);
        if (!convergence && !cometes)
            return;

        uint32 const ecoles = uint32(info->GetSchoolMask());
        Unit* cible = nullptr;
        if (cometes)
        {
            cible = spell->m_targets.GetUnitTarget();
            if (!cible || !player->IsValidAttackTarget(cible))
                cible = player->GetSelectedUnit();
            if (cible && (!cible->IsAlive() || !player->IsValidAttackTarget(cible)))
                cible = nullptr;
        }

        for (Ecole const& ecole : ECOLES)
        {
            if (!(ecoles & ecole.mask))
                continue;
            if (convergence)
                Charger(player, ecole);
            if (cible)
                Comete(player, cible, ecole);
        }
    }
};

void AddSC_azimov_tal_rasha()
{
    new azimov_tal_rasha_player();
}
