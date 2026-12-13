/*
 * Azimov - Draeneï sancteforgé (race 14) : traits raciaux
 *   1002666 Jugement de la Lumière   (actif, 2 min 30) : une colonne de Lumière apparaît sous la cible,
 *                                    3 s plus tard 1002667 inflige des dégâts du Sacré à 10 m autour du point
 *   1002668 Rétribution de la Lumière (passif) : à la mort, 1002669 (dégâts) et 1002670 (soins) à 10 m,
 *                                    20 % de la vie maximum du sancteforgé
 *   1002671 Forge de Lumière         (passif, +15 Forge)
 *   1002672 Démonicide               (passif, +5 % de dégâts contre les démons)
 *   1002673 Résistance au Sacré      (passif)
 * Les sorts sont dans Spell.dbc (client + serveur). Ce script les apprend aux sancteforgés
 * à la création et à chaque connexion, et gère les deux effets différés.
 * Étape 3 : monture 1002676 « Elekk sancteforgé » apprise au niveau 20 ;
 *           quête 1001010 « L'appel du Xenedar » : chaque autre quête rendue compte pour l'objectif
 *           (crédit sur l'entrée du capitaine Fareeya 1000151, 3 requis).
 */

#include "ScriptMgr.h"
#include "Creature.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include <algorithm>
#include <array>

namespace AzSancteforge
{
    constexpr uint8 RACE_AZIMOV_LIGHTFORGED = 14;

    constexpr uint32 SPELL_JUGEMENT          = 1002666;
    constexpr uint32 SPELL_JUGEMENT_FRAPPE   = 1002667;
    constexpr uint32 SPELL_RETRIBUTION       = 1002668;
    constexpr uint32 SPELL_RETRIBUTION_DEGATS = 1002669;
    constexpr uint32 SPELL_RETRIBUTION_SOINS = 1002670;

    constexpr std::array<uint32, 5> Raciaux =
    {
        SPELL_JUGEMENT,
        SPELL_RETRIBUTION,
        1002671, // Forge de Lumière
        1002672, // Démonicide
        1002673, // Résistance au Sacré
    };

    // Colonne de Lumière (sort 95660, aura visuelle) portée par un Invisible Stalker pendant l'attente
    constexpr uint32 NPC_INVISIBLE_STALKER   = 15214;
    constexpr uint32 SPELL_COLONNE_LUMIERE   = 95660;
    constexpr Milliseconds DELAI_FRAPPE      = 3000ms;

    // Dégâts du Jugement : 10 × niveau + 150 % de la plus haute puissance (sorts Sacré, attaque, distance)
    constexpr float PART_PUISSANCE           = 1.5f;
    constexpr int32 DEGATS_PAR_NIVEAU        = 10;
    constexpr float PART_VIE_RETRIBUTION     = 0.20f;

    constexpr uint32 SPELL_MONTURE           = 1002676;
    constexpr uint8  NIVEAU_MONTURE          = 20;
    constexpr uint32 QUETE_XENEDAR           = 1001010;
    constexpr uint32 NPC_FAREEYA_CREDIT      = 1000151;

    void ApprendreMonture(Player* player)
    {
        if (player && player->getRace() == RACE_AZIMOV_LIGHTFORGED && player->getLevel() >= NIVEAU_MONTURE
            && !player->HasSpell(SPELL_MONTURE))
            player->LearnSpell(SPELL_MONTURE, false);
    }

    void ApprendreRaciaux(Player* player)
    {
        if (!player || player->getRace() != RACE_AZIMOV_LIGHTFORGED)
            return;

        for (uint32 spellId : Raciaux)
            if (!player->HasSpell(spellId))
                player->LearnSpell(spellId, false);
    }

    void Retribution(Player* mort)
    {
        if (!mort || mort->getRace() != RACE_AZIMOV_LIGHTFORGED || !mort->HasSpell(SPELL_RETRIBUTION))
            return;

        int32 const montant = std::max<int32>(1, int32(mort->GetMaxHealth() * PART_VIE_RETRIBUTION));
        mort->CastSpell(mort, SPELL_RETRIBUTION_DEGATS, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(montant));
        mort->CastSpell(mort, SPELL_RETRIBUTION_SOINS, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(montant));
    }
}

class azimov_sancteforge_player : public PlayerScript
{
public:
    azimov_sancteforge_player() : PlayerScript("azimov_sancteforge_player") { }

    void OnCreate(Player* player) override
    {
        AzSancteforge::ApprendreRaciaux(player);
    }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        AzSancteforge::ApprendreRaciaux(player);
        AzSancteforge::ApprendreMonture(player);
    }

    void OnLevelChanged(Player* player, uint8 /*oldLevel*/) override
    {
        AzSancteforge::ApprendreMonture(player);
    }

    // Toute autre quête rendue compte pour « L'appel du Xenedar »
    void OnQuestStatusChange(Player* player, uint32 questId) override
    {
        using namespace AzSancteforge;
        if (!player || questId == QUETE_XENEDAR || player->GetQuestStatus(QUETE_XENEDAR) != QUEST_STATUS_INCOMPLETE)
            return;
        if (player->GetQuestStatus(questId) != QUEST_STATUS_REWARDED)
            return;
        player->KilledMonsterCredit(NPC_FAREEYA_CREDIT);
    }

    void OnPlayerKilledByCreature(Creature* /*killer*/, Player* killed) override
    {
        AzSancteforge::Retribution(killed);
    }

    void OnPVPKill(Player* /*killer*/, Player* killed) override
    {
        AzSancteforge::Retribution(killed);
    }
};

// 1002666 Jugement de la Lumière
class spell_azimov_jugement_lumiere : public SpellScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ AzSancteforge::SPELL_JUGEMENT_FRAPPE });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        using namespace AzSancteforge;

        Unit* caster = GetCaster();
        Unit* cible = GetHitUnit();
        if (!caster || !cible)
            return;

        Position const point = cible->GetPosition();

        float puissance = float(caster->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_HOLY));
        puissance = std::max(puissance, caster->GetTotalAttackPowerValue(BASE_ATTACK));
        puissance = std::max(puissance, caster->GetTotalAttackPowerValue(RANGED_ATTACK));
        int32 const degats = std::max<int32>(1, int32(caster->getLevel()) * DEGATS_PAR_NIVEAU + int32(puissance * PART_PUISSANCE));

        // Colonne de Lumière sur le point pendant l'attente. C'est ce repère qui lance la frappe 3 s plus tard,
        // depuis le point même : 1002667 a une portée « soi-même » (0 m), et le contrôle de portée des sorts
        // déclenchés la faisait échouer sans bruit quand le joueur la lançait vers un point éloigné.
        TempSummon* repere = caster->SummonCreature(NPC_INVISIBLE_STALKER, point, TEMPSUMMON_TIMED_DESPAWN, uint32(DELAI_FRAPPE.count()) + 2000);
        if (!repere)
            return;

        repere->SetFaction(caster->GetFaction());
        repere->CastSpell(repere, SPELL_COLONNE_LUMIERE, true);

        ObjectGuid const lanceur = caster->GetGUID();
        repere->m_Events.AddEventAtOffset([repere, lanceur, point, degats]()
        {
            Unit* owner = ObjectAccessor::GetUnit(*repere, lanceur);
            if (!owner || !owner->IsInWorld() || owner->GetMap() != repere->GetMap())
                return;
            repere->SetFaction(owner->GetFaction());
            // dégâts attribués au joueur (lanceur d'origine) : combat, butin et crédits pour lui
            repere->CastSpell(point, SPELL_JUGEMENT_FRAPPE,
                CastSpellExtraArgs(TRIGGERED_FULL_MASK).SetOriginalCaster(lanceur).AddSpellBP0(degats));
        }, DELAI_FRAPPE);
    }

    void Register() override
    {
        OnEffectHitTarget.Register(&spell_azimov_jugement_lumiere::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

void AddSC_azimov_sancteforge()
{
    new azimov_sancteforge_player();
    RegisterSpellScript(spell_azimov_jugement_lumiere);
}
