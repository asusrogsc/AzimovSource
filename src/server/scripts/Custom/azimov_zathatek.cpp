/*
 * Azimov - Zatha'tek, souffle de corruption (dague légendaire) et Pierre marine de Mande-vagues (bijou légendaire)
 *
 *   Dague, version Agilité, sort passif 1002657 « Souffle de corruption » (Nature) :
 *     attaques automatiques de mêlée, techniques et sorts lancés : 25 % de chances (recharge interne 1 s)
 *     d'infliger 1002659 = 40 % de la puissance d'attaque en dégâts de Nature, puis de poser une charge de
 *     Déchirure nécrotique (1002661) sur la cible.
 *   Dague, version Intelligence, sort passif 1002658 « Souffle de corruption » (Ombre) :
 *     sorts lancés : 50 % de chances (recharge interne 1 s) d'infliger 1002660 = 80 % de la puissance des sorts
 *     (Ombre) en dégâts d'Ombre, puis une charge de Déchirure nécrotique.
 *   Déchirure nécrotique (1002661) : affaiblissement du lanceur sur la cible, jusqu'à sa mort, 10 charges max.
 *     Chaque charge : +5 % aux dégâts du Souffle de ce joueur sur cette cible (calculés avant la nouvelle charge).
 *     Mort de la cible : la déchirure saute sur l'ennemi le plus proche (15 m) avec la moitié de ses charges
 *     (au moins 1), ajoutées à celles qu'il a déjà (10 max).
 *
 *   Bijou, sort passif 1002662 « Clairvoyance des marées » :
 *     sorts et techniques lancés : 50 % de chances (recharge interne 1 s) de faire évoluer le buff :
 *     cycle montant 1 -> 6 charges, puis descendant 6 -> 0, puis nouveau cycle. Buff de la statistique principale
 *     la plus élevée au début du cycle : 1002663 Force / 1002664 Agilité / 1002665 Intelligence, 30 s, rafraîchi.
 *     Valeur par charge = Hâte du bijou porté × 0,2322 (300 pour la version 85, ~342 pour la qualité 8) ;
 *     copie du cube (pas de bijou porté) : barème selon le niveau.
 *
 * Les sorts lancés par ce script sont déclenchés : ils ne déclenchent rien eux-mêmes (pas de boucle).
 */

#include "ScriptMgr.h"
#include "CellImpl.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "Stats.h"
#include <algorithm>
#include <mutex>
#include <unordered_map>

namespace AzZathatek
{
    constexpr uint32 SPELL_ZATHATEK_AGI  = 1002657;
    constexpr uint32 SPELL_ZATHATEK_INT  = 1002658;
    constexpr uint32 SPELL_SOUFFLE_NAT   = 1002659;
    constexpr uint32 SPELL_SOUFFLE_OMBRE = 1002660;
    constexpr uint32 SPELL_DECHIRURE     = 1002661;
    constexpr uint32 SPELL_PIERRE        = 1002662;
    constexpr uint32 SPELL_BUFF_FORCE    = 1002663;
    constexpr uint32 SPELL_BUFF_AGI      = 1002664;
    constexpr uint32 SPELL_BUFF_INT      = 1002665;

    constexpr uint32 CHANCE_AGI    = 25;
    constexpr uint32 CHANCE_INT    = 50;
    constexpr float  COEF_PA       = 0.40f;
    constexpr float  COEF_PS       = 0.80f;
    constexpr float  BONUS_CHARGE  = 0.05f;
    constexpr uint8  CHARGES_MAX   = 10;
    constexpr float  RAYON_PROPAGATION = 15.0f;
    constexpr Milliseconds RECHARGE_INTERNE = 1000ms;

    constexpr uint32 CHANCE_PIERRE = 50;
    constexpr uint8  CHARGES_PIERRE = 6;
    constexpr int32  DUREE_BUFF_MS = 30000;
    constexpr float  COEF_HATE_CHARGE = 0.2322f;   // 1292 Hâte (version 85) -> 300 par charge

    // ---------------- Souffle de corruption ----------------

    // Cible du proc : la cible du sort si elle est hostile, sinon la cible sélectionnée / en mêlée
    Unit* CibleHostile(Player* player, Unit* proposee)
    {
        if (proposee && proposee != player && proposee->IsAlive() && player->IsValidAttackTarget(proposee))
            return proposee;
        Unit* sel = player->GetSelectedUnit();
        if (sel && sel != player && sel->IsAlive() && player->IsValidAttackTarget(sel))
            return sel;
        Unit* victime = player->GetVictim();
        if (victime && victime->IsAlive() && player->IsValidAttackTarget(victime))
            return victime;
        return nullptr;
    }

    void Souffle(Player* player, Unit* cible, bool nature)
    {
        uint32 const degatsId = nature ? SPELL_SOUFFLE_NAT : SPELL_SOUFFLE_OMBRE;
        if (player->GetSpellHistory()->HasCooldown(degatsId))
            return;
        if (!roll_chance_i(nature ? CHANCE_AGI : CHANCE_INT))
            return;
        player->GetSpellHistory()->AddCooldown(degatsId, 0, RECHARGE_INTERNE);

        // Différé : l'appel peut venir du calcul d'un coup de mêlée (la cible ne doit pas mourir en plein calcul)
        ObjectGuid const guid = cible->GetGUID();
        player->m_Events.AddEventAtOffset([player, guid, nature, degatsId]()
        {
            if (!player->IsInWorld() || !player->IsAlive())
                return;
            Unit* cible = ObjectAccessor::GetUnit(*player, guid);
            if (!cible || !cible->IsAlive() || !player->IsValidAttackTarget(cible))
                return;

            float puissance = nature
                ? std::max(player->GetTotalAttackPowerValue(BASE_ATTACK), player->GetTotalAttackPowerValue(RANGED_ATTACK)) * COEF_PA
                : float(player->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_SHADOW)) * COEF_PS;
            uint8 charges = 0;
            if (Aura* aura = cible->GetAura(SPELL_DECHIRURE, player->GetGUID()))
                charges = aura->GetStackAmount();
            int32 degats = std::max<int32>(int32(player->getLevel()) * 3, int32(puissance * (1.0f + BONUS_CHARGE * charges)));

            player->CastSpell(cible, degatsId, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(degats));
            if (cible->IsAlive())
                player->CastSpell(cible, SPELL_DECHIRURE, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        }, 1ms);
    }

    // ---------------- Clairvoyance des marées ----------------

    std::mutex sLock;
    std::unordered_map<ObjectGuid::LowType, bool> sDescente;   // cycle descendant en cours

    int32 MontantParCharge(Player* player)
    {
        int32 hate = 0;
        for (uint8 slot : { EQUIPMENT_SLOT_TRINKET1, EQUIPMENT_SLOT_TRINKET2 })
        {
            Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item || item->IsBroken())
                continue;
            ItemTemplate const* proto = item->GetTemplate();
            bool pierre = false;
            for (ItemEffect const& effect : proto->Effects)
                if (effect.SpellID == SPELL_PIERRE && effect.Trigger == ITEM_SPELLTRIGGER_ON_EQUIP)
                    pierre = true;
            if (!pierre)
                continue;
            for (uint32 k = 0; k < MAX_ITEM_PROTO_STATS; ++k)
                if (proto->GetItemStatType(k) == ITEM_MOD_HASTE_RATING)
                    hate = std::max(hate, proto->GetItemStatValue(k));
        }
        if (hate > 0)
            return std::max<int32>(1, int32(float(hate) * COEF_HATE_CHARGE + 0.5f));

        // Copie du cube : valeur des versions par tranche (10, 20 … 80, puis 85)
        uint8 const niveau = player->getLevel();
        if (niveau >= 85)
            return 300;
        static constexpr int32 TRANCHES[9] = { 5, 5, 8, 10, 12, 14, 18, 31, 84 };
        return TRANCHES[std::min<uint8>(niveau / 10, 8)];
    }

    uint32 BuffStatPrincipale(Player* player)
    {
        int32 const force = player->GetStat(StatType::Strength);
        int32 const agi = player->GetStat(StatType::Agility);
        int32 const intel = player->GetStat(StatType::Intellect);
        if (force >= agi && force >= intel)
            return SPELL_BUFF_FORCE;
        if (agi >= intel)
            return SPELL_BUFF_AGI;
        return SPELL_BUFF_INT;
    }

    void Rafraichir(Aura* aura)
    {
        aura->SetMaxDuration(DUREE_BUFF_MS);
        aura->SetDuration(DUREE_BUFF_MS);
        aura->SetNeedClientUpdateForTargets();
    }

    void Clairvoyance(Player* player)
    {
        // Recharge interne posée sur un buff (lancé déclenché : la recharge ne le bloque pas)
        if (player->GetSpellHistory()->HasCooldown(SPELL_BUFF_FORCE))
            return;
        if (!roll_chance_i(CHANCE_PIERRE))
            return;
        player->GetSpellHistory()->AddCooldown(SPELL_BUFF_FORCE, 0, RECHARGE_INTERNE);

        Aura* aura = nullptr;
        for (uint32 id : { SPELL_BUFF_FORCE, SPELL_BUFF_AGI, SPELL_BUFF_INT })
            if ((aura = player->GetAura(id, player->GetGUID())))
                break;

        ObjectGuid::LowType const cle = player->GetGUID().GetCounter();
        std::lock_guard<std::mutex> guard(sLock);
        bool& descente = sDescente[cle];

        if (!aura)
        {
            // Début de cycle (ou buff expiré) : statistique principale la plus élevée à cet instant
            descente = false;
            uint32 const buff = BuffStatPrincipale(player);
            player->CastSpell(player, buff, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(MontantParCharge(player)));
            if (Aura* nouvelle = player->GetAura(buff, player->GetGUID()))
                Rafraichir(nouvelle);
            return;
        }

        if (!descente)
        {
            if (aura->GetStackAmount() < CHARGES_PIERRE)
                aura->ModStackAmount(1);
            if (aura->GetStackAmount() >= CHARGES_PIERRE)
                descente = true;
            Rafraichir(aura);
            return;
        }

        if (aura->GetStackAmount() <= 1)
        {
            aura->Remove();
            descente = false;   // le prochain déclenchement entame un nouveau cycle
            return;
        }
        aura->ModStackAmount(-1);
        Rafraichir(aura);
    }
}

class azimov_zathatek_player : public PlayerScript
{
public:
    azimov_zathatek_player() : PlayerScript("azimov_zathatek_player") { }

    void OnSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        using namespace AzZathatek;
        SpellInfo const* info = spell->GetSpellInfo();
        if (!info || spell->IsTriggered() || info->IsPassive())
            return;

        bool const agi = player->HasAura(SPELL_ZATHATEK_AGI);
        bool const intel = player->HasAura(SPELL_ZATHATEK_INT);
        if (agi || intel)
            if (Unit* cible = CibleHostile(player, spell->m_targets.GetUnitTarget()))
            {
                if (agi)
                    Souffle(player, cible, true);
                if (intel)
                    Souffle(player, cible, false);
            }

        if (player->HasAura(SPELL_PIERRE))
            Clairvoyance(player);
    }

    void OnLogout(Player* player) override
    {
        std::lock_guard<std::mutex> guard(AzZathatek::sLock);
        AzZathatek::sDescente.erase(player->GetGUID().GetCounter());
    }
};

// Attaques automatiques de mêlée (version Agilité)
class azimov_zathatek_melee : public UnitScript
{
public:
    azimov_zathatek_melee() : UnitScript("azimov_zathatek_melee") { }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& /*damage*/) override
    {
        Player* player = attacker ? attacker->ToPlayer() : nullptr;
        if (!player || !target || target == attacker || !player->HasAura(AzZathatek::SPELL_ZATHATEK_AGI))
            return;
        if (target->IsAlive() && player->IsValidAttackTarget(target))
            AzZathatek::Souffle(player, target, true);
    }
};

// Déchirure nécrotique : à la mort de la cible, la moitié des charges passe à l'ennemi le plus proche
class spell_azimov_dechirure_necrotique : public AuraScript
{
    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        using namespace AzZathatek;
        if (!GetTargetApplication()->GetRemoveMode().HasFlag(AuraRemoveFlags::ByDeath))
            return;
        Player* lanceur = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        Unit* mort = GetTarget();
        if (!lanceur || !lanceur->IsInWorld() || !lanceur->IsAlive() || lanceur->GetMap() != mort->GetMap())
            return;

        Unit* proche = nullptr;
        Trinity::NearestAttackableUnitInObjectRangeCheck check(mort, lanceur, RAYON_PROPAGATION);
        Trinity::UnitLastSearcher<Trinity::NearestAttackableUnitInObjectRangeCheck> searcher(mort, proche, check);
        Cell::VisitAllObjects(mort, searcher, RAYON_PROPAGATION);
        if (!proche || proche == mort || !proche->IsAlive())
            return;

        uint8 const transmises = std::max<uint8>(1, GetStackAmount() / 2);
        ObjectGuid const guid = proche->GetGUID();
        // Différé : on est dans la mort de la cible (retrait de toutes ses auras)
        lanceur->m_Events.AddEventAtOffset([lanceur, guid, transmises]()
        {
            if (!lanceur->IsInWorld() || !lanceur->IsAlive())
                return;
            Unit* cible = ObjectAccessor::GetUnit(*lanceur, guid);
            if (!cible || !cible->IsAlive() || !lanceur->IsValidAttackTarget(cible))
                return;
            uint8 avant = 0;
            if (Aura* aura = cible->GetAura(SPELL_DECHIRURE, lanceur->GetGUID()))
                avant = aura->GetStackAmount();
            lanceur->CastSpell(cible, SPELL_DECHIRURE, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
            if (Aura* aura = cible->GetAura(SPELL_DECHIRURE, lanceur->GetGUID()))
                aura->SetStackAmount(std::min<uint8>(CHARGES_MAX, uint8(avant + transmises)));
        }, 1ms);
    }

    void Register() override
    {
        AfterEffectRemove.Register(&spell_azimov_dechirure_necrotique::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

void AddSC_azimov_zathatek()
{
    new azimov_zathatek_player();
    new azimov_zathatek_melee();
    RegisterSpellScript(spell_azimov_dechirure_necrotique);
}
