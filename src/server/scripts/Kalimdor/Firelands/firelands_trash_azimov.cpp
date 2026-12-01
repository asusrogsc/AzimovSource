/*
 * Azimov Online : trash des Terres de Feu qui demande plus qu'une SmartAI.
 * Comportement retail (guide Icy Veins) + sorts / seuils d'AshamaneCore (GPL v2).
 *
 * 53167 Pyreseigneur délié : Enflammer (101166) sur sa cible ; à 80 / 60 / 40 / 20 % de vie, il enflamme
 *       un Elémentaire fumant délié encore protégé (99916) qui perd sa Carapace incassable.
 * 53732 Elémentaire fumant délié : Carapace incassable (99913, -50 % de dégâts subis) tant qu'un Pyreseigneur
 *       ne l'a pas enflammé (99916 = aura de transformation en Elémentaire flamboyant délié).
 * 53616 Kar l'Embrasé-éternel : Brûlure d'âme, invoque des Engeances de lave ; à sa mort, 4 Engeances.
 * 53622 Engeance de lave : se scinde (101049 / 101050) toutes les 15-20 s tant qu'elle vit (plafond 16).
 * Sorts : 97549 Déluge de lave (projectiles sur des joueurs), 99693 L'heure du dîner et 99736 Souffle de flammes
 *         (le Chien du Magma reste sur place pendant l'effet).
 */

#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "firelands.h"

#include <list>

namespace Firelands
{
enum AzimovTrashSpells
{
    SPELL_IGNITE                = 101166,
    SPELL_IGNITE_ELEMENTAL      = 99916,
    SPELL_UNBREAKABLE_SHELL     = 99913,
    SPELL_SOUL_BURN             = 99567,
    SPELL_SUMMON_LAVA_SPAWN     = 99575,
    SPELL_SPLIT_1               = 101049,
    SPELL_SPLIT_2               = 101050,
    SPELL_LAVA_SHOWER_MISSILE   = 97551
};

enum AzimovTrashNpcs
{
    NPC_UNBOUND_SMOLDERING_ELEMENTAL = 53732,
    NPC_LAVA_SPAWN                   = 53622
};

enum AzimovTrashEvents
{
    EVENT_IGNITE = 1,
    EVENT_SOUL_BURN,
    EVENT_SUMMON_LAVA,
    EVENT_SPLIT
};

// 53167 - Unbound Pyrelord
struct npc_fl_pyrelord_az final : public ScriptedAI
{
    npc_fl_pyrelord_az(Creature* creature) : ScriptedAI(creature), _ignited(0) { }

    void Reset() override
    {
        _events.Reset();
        _ignited = 0;
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_IGNITE, 7s, 9s);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        static uint8 const thresholds[4] = { 80, 60, 40, 20 };
        while (_ignited < 4 && me->HealthBelowPctDamaged(thresholds[_ignited], damage))
        {
            ++_ignited;
            IgniteOneElemental();
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            if (eventId == EVENT_IGNITE)
            {
                DoCastVictim(SPELL_IGNITE);
                _events.Repeat(10s, 15s);
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    void IgniteOneElemental()
    {
        std::list<Creature*> elementals;
        me->GetCreatureListWithEntryInGrid(elementals, NPC_UNBOUND_SMOLDERING_ELEMENTAL, 60.f);
        elementals.sort([this](Creature* a, Creature* b) { return me->GetDistance(a) < me->GetDistance(b); });
        for (Creature* elemental : elementals)
        {
            if (!elemental->IsAlive() || !elemental->HasAura(SPELL_UNBREAKABLE_SHELL))
                continue;

            DoCast(elemental, SPELL_IGNITE_ELEMENTAL, true);
            elemental->RemoveAurasDueToSpell(SPELL_UNBREAKABLE_SHELL);
            break;
        }
    }

    EventMap _events;
    uint8 _ignited;
};

// 53732 - Unbound Smoldering Elemental
struct npc_fl_smolder_az final : public ScriptedAI
{
    npc_fl_smolder_az(Creature* creature) : ScriptedAI(creature) { }

    void JustAppeared() override
    {
        ApplyShell();
    }

    void Reset() override
    {
        ApplyShell();
    }

    void UpdateAI(uint32 /*diff*/) override
    {
        if (!UpdateVictim())
            return;

        DoMeleeAttackIfReady();
    }

private:
    void ApplyShell()
    {
        me->RemoveAurasDueToSpell(SPELL_IGNITE_ELEMENTAL);
        if (!me->HasAura(SPELL_UNBREAKABLE_SHELL))
            DoCastSelf(SPELL_UNBREAKABLE_SHELL, true);
    }
};

// 53616 - Kar the Everburning
struct npc_fl_kar_az final : public ScriptedAI
{
    npc_fl_kar_az(Creature* creature) : ScriptedAI(creature) { }

    void Reset() override
    {
        _events.Reset();
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_SOUL_BURN, 5s, 9s);
        _events.ScheduleEvent(EVENT_SUMMON_LAVA, 8s, 13s);
    }

    void JustSummoned(Creature* summon) override
    {
        DoZoneInCombat(summon);
    }

    void JustDied(Unit* /*killer*/) override
    {
        for (uint8 i = 0; i < 4; ++i)
            DoCastSelf(SPELL_SUMMON_LAVA_SPAWN, true);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_SOUL_BURN:
                    DoCastVictim(SPELL_SOUL_BURN);
                    _events.Repeat(10s, 15s);
                    break;
                case EVENT_SUMMON_LAVA:
                    DoCastSelf(SPELL_SUMMON_LAVA_SPAWN, true);
                    _events.Repeat(40s, 50s);
                    break;
                default:
                    break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
};

// 53622 - Lava Spawn : se scinde tant qu'on ne la tue pas
struct npc_fl_lavaspawn_az final : public ScriptedAI
{
    npc_fl_lavaspawn_az(Creature* creature) : ScriptedAI(creature) { }

    void Reset() override
    {
        _events.Reset();
    }

    void JustAppeared() override
    {
        DoZoneInCombat();
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_SPLIT, 15s, 20s);
    }

    void JustSummoned(Creature* summon) override
    {
        DoZoneInCombat(summon);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);

        while (uint32 eventId = _events.ExecuteEvent())
        {
            if (eventId == EVENT_SPLIT)
            {
                std::list<Creature*> spawns;
                me->GetCreatureListWithEntryInGrid(spawns, NPC_LAVA_SPAWN, 100.f);
                spawns.remove_if([](Creature* c) { return !c->IsAlive(); });
                if (spawns.size() < 16)
                    DoCastSelf(urand(0, 1) ? SPELL_SPLIT_1 : SPELL_SPLIT_2, true);
                _events.Repeat(15s, 20s);
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
};

// 97549 - Lava Shower : projectiles de lave sur des joueurs au hasard
class spell_fl_lava_shower_az : public AuraScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_LAVA_SHOWER_MISSILE });
    }

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        Unit* caster = GetCaster();
        if (!caster || !caster->IsAIEnabled())
            return;

        if (Unit* target = caster->GetAI()->SelectTarget(SELECT_TARGET_RANDOM, 0, 0.0f, true))
            caster->CastSpell(target, SPELL_LAVA_SHOWER_MISSILE, true);
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_fl_lava_shower_az::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
    }
};

// 99693 - Dinner Time (aura sur la victime) / 99736 - Flame Breath (aura sur le chien) : immobilisé pendant l'effet
class spell_fl_hound_stun_az : public AuraScript
{
public:
    spell_fl_hound_stun_az(AuraType auraType) : _auraType(auraType) { }

    void OnApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->SetControlled(true, UNIT_STATE_STUNNED);
    }

    void OnRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->SetControlled(false, UNIT_STATE_STUNNED);
    }

    void Register() override
    {
        OnEffectApply.Register(&spell_fl_hound_stun_az::OnApply, EFFECT_0, _auraType, AURA_EFFECT_HANDLE_REAL);
        OnEffectRemove.Register(&spell_fl_hound_stun_az::OnRemove, EFFECT_0, _auraType, AURA_EFFECT_HANDLE_REAL);
    }

private:
    AuraType _auraType;
};
} // namespace Firelands

void AddSC_firelands_trash_azimov()
{
    using namespace Firelands;
    RegisterFirelandsCreatureAI(npc_fl_pyrelord_az);
    RegisterFirelandsCreatureAI(npc_fl_smolder_az);
    RegisterFirelandsCreatureAI(npc_fl_kar_az);
    RegisterFirelandsCreatureAI(npc_fl_lavaspawn_az);
    RegisterSpellScript(spell_fl_lava_shower_az);
    RegisterSpellScriptWithArgs(spell_fl_hound_stun_az, "spell_fl_dinner_az", SPELL_AURA_PERIODIC_DAMAGE);
    RegisterSpellScriptWithArgs(spell_fl_hound_stun_az, "spell_fl_breath_az", SPELL_AURA_PERIODIC_TRIGGER_SPELL);
}
