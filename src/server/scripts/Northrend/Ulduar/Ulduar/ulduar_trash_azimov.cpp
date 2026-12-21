/*
 * Azimov : monstres d'Ulduar qui ont besoin de C++ (les autres sont en SmartAI, voir ulduar_blizzlike_world.sql).
 * D'apres les scripts d'AzerothCore (GPL v2), adaptes a ce core.
 *   33699 / 33722 Storm Tempered Keeper : duo a tenir proche, orbe chargee, Vengeful Surge a la mort de l'autre
 *   34183 Arachnopod Destroyer : sous 20 % de vie, le mecanicien s'ejecte et la machine devient pilotable
 *   64740 / 64876 Energy Sap : degats periodiques
 */

#include "ScriptMgr.h"
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "ulduar.h"

namespace Ulduar::Trash
{
enum TrashSpells
{
    // Storm Tempered Keeper
    SPELL_FORKED_LIGHTNING      = 63541,
    SPELL_SEPARATION_ANXIETY    = 63539,
    SPELL_VENGEFUL_SURGE        = 63630,
    SPELL_SUMMON_CHARGED_SPHERE = 63527,
    SPELL_SUPERCHARGED          = 63528,

    // Arachnopod Destroyer
    SPELL_FLAME_SPRAY           = 64717,
    SPELL_MACHINE_GUN           = 64776,
    SPELL_CHARGED_LEAP          = 64779,
    SPELL_DAMAGED               = 64770,
    SPELL_ICE_NOVA_TURRET       = 64919,

    // Energy Sap
    SPELL_ENERGY_SAP_10         = 64740,
    SPELL_ENERGY_SAP_DAMAGE_10  = 64747,
    SPELL_ENERGY_SAP_DAMAGE_25  = 64863
};

enum TrashCreatures
{
    NPC_STORM_KEEPER_1          = 33699,
    NPC_STORM_KEEPER_2          = 33722,
    NPC_CHARGED_SPHERE          = 33715,
    NPC_CLOCKWORK_MECHANIC      = 34184
};

enum TrashEvents
{
    EVENT_CHECK_PARTNER = 1,
    EVENT_FORKED_LIGHTNING,
    EVENT_CHARGED_SPHERE,

    EVENT_FLAME_SPRAY,
    EVENT_MACHINE_GUN,
    EVENT_CHARGED_LEAP
};

// 33699, 33722 - Storm Tempered Keeper
struct npc_ulduar_storm_tempered_keeper : public ScriptedAI
{
    npc_ulduar_storm_tempered_keeper(Creature* creature) : ScriptedAI(creature), _summons(creature) { }

    void Reset() override
    {
        _events.Reset();
        _summons.DespawnAll();
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        bool const second = me->GetEntry() == NPC_STORM_KEEPER_2;

        _events.ScheduleEvent(EVENT_CHECK_PARTNER, 2s);
        _events.ScheduleEvent(EVENT_FORKED_LIGHTNING, 5s, 8s);
        _events.ScheduleEvent(EVENT_CHARGED_SPHERE, second ? 20s : 50s);

        if (Creature* partner = me->FindNearestCreature(second ? NPC_STORM_KEEPER_1 : NPC_STORM_KEEPER_2, 30.0f, true))
            _partnerGUID = partner->GetGUID();
        else
        {
            _partnerGUID.Clear();
            DoCastSelf(SPELL_VENGEFUL_SURGE, true);
        }
    }

    void JustDied(Unit* /*killer*/) override
    {
        _summons.DespawnAll();
        if (Creature* partner = ObjectAccessor::GetCreature(*me, _partnerGUID))
            if (partner->IsAlive() && partner->IsInCombat())
                partner->CastSpell(partner, SPELL_VENGEFUL_SURGE, true);
    }

    void JustSummoned(Creature* summon) override
    {
        _summons.Summon(summon);
        if (Creature* partner = ObjectAccessor::GetCreature(*me, _partnerGUID))
            summon->GetMotionMaster()->MoveFollow(partner, 0.0f, 0.0f);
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
                case EVENT_CHECK_PARTNER:
                    if (Creature* partner = ObjectAccessor::GetCreature(*me, _partnerGUID))
                        if (partner->IsAlive() && me->GetExactDist2d(partner) > 45.0f)
                            DoCastSelf(SPELL_SEPARATION_ANXIETY, true);

                    // l'orbe de l'autre gardien nous a atteint
                    if (Creature* sphere = me->FindNearestCreature(NPC_CHARGED_SPHERE, 2.0f, true))
                        if (TempSummon* summon = sphere->ToTempSummon())
                            if (summon->GetSummonerGUID() != me->GetGUID())
                            {
                                DoCastSelf(SPELL_SUPERCHARGED, true);
                                sphere->DespawnOrUnsummon();
                            }
                    _events.Repeat(2s);
                    break;
                case EVENT_FORKED_LIGHTNING:
                    DoCastVictim(SPELL_FORKED_LIGHTNING);
                    _events.Repeat(10s, 14s);
                    break;
                case EVENT_CHARGED_SPHERE:
                    if (!me->HasAura(SPELL_VENGEFUL_SURGE))
                        DoCastSelf(SPELL_SUMMON_CHARGED_SPHERE);
                    _events.Repeat(60s);
                    break;
                default:
                    break;
            }

            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
    SummonList _summons;
    ObjectGuid _partnerGUID;
};

// 34183 - Arachnopod Destroyer
struct npc_ulduar_arachnopod_destroyer : public ScriptedAI
{
    npc_ulduar_arachnopod_destroyer(Creature* creature) : ScriptedAI(creature), _damaged(false)
    {
        // pas de clic droit tant que le mecanicien est a bord
        me->RemoveFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_SPELLCLICK);
        me->ApplySpellImmune(0, IMMUNITY_ID, SPELL_ICE_NOVA_TURRET, true);
    }

    void Reset() override
    {
        _events.Reset();
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_FLAME_SPRAY, 5s, 8s);
        _events.ScheduleEvent(EVENT_MACHINE_GUN, 3s, 6s);
        _events.ScheduleEvent(EVENT_CHARGED_LEAP, 1s);
    }

    void PassengerBoarded(Unit* passenger, int8 /*seatId*/, bool apply) override
    {
        if (!apply || !_damaged)
            return;

        me->SetFaction(passenger->GetFaction());
        me->SetReactState(REACT_PASSIVE);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        if (_damaged || !me->HealthBelowPctDamaged(20, damage))
            return;

        _damaged = true;

        // un coup trop fort ne doit pas detruire la machine avant l'ejection
        if (damage >= me->GetHealth())
            damage = me->GetHealth() - 1;

        Unit* victim = me->GetVictim();
        if (Creature* mechanic = me->SummonCreature(NPC_CLOCKWORK_MECHANIC, me->GetPosition(), TEMPSUMMON_CORPSE_TIMED_DESPAWN, 30000))
            if (victim)
                mechanic->AI()->AttackStart(victim);

        _events.Reset();
        me->InterruptNonMeleeSpells(false);
        me->SetReactState(REACT_PASSIVE);
        me->CombatStop(true);
        me->setRegeneratingHealth(false);
        me->SetFaction(FACTION_PREY);
        me->SetFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_SPELLCLICK);
        DoCastSelf(SPELL_DAMAGED, true);
    }

    void AttackStart(Unit* who) override
    {
        if (!_damaged)
            ScriptedAI::AttackStart(who);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        if (!_damaged)
            ScriptedAI::EnterEvadeMode(why);
    }

    void OnCharmed(bool /*isNew*/) override { }

    void UpdateAI(uint32 diff) override
    {
        if (_damaged)
        {
            // la machine pilotee ne peut pas quitter le couloir
            if (me->IsAlive() && (me->GetExactDist2dSq(2058.0f, 42.0f) < 25.0f * 25.0f
                || me->GetExactDist2dSq(2203.0f, 292.0f) < 25.0f * 25.0f
                || me->GetExactDist2dSq(2125.0f, 170.0f) > 160.0f * 160.0f))
                me->KillSelf();
            return;
        }

        if (!UpdateVictim())
            return;

        _events.Update(diff);

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_FLAME_SPRAY:
                    DoCastVictim(SPELL_FLAME_SPRAY);
                    _events.Repeat(15s, 25s);
                    break;
                case EVENT_MACHINE_GUN:
                    DoCastVictim(SPELL_MACHINE_GUN);
                    _events.Repeat(10s, 15s);
                    break;
                case EVENT_CHARGED_LEAP:
                {
                    float const distance = me->GetVictim() ? me->GetDistance(me->GetVictim()) : 0.0f;
                    if (distance > 10.0f && distance < 40.0f)
                    {
                        DoCastVictim(SPELL_CHARGED_LEAP);
                        _events.Repeat(25s);
                    }
                    else
                        _events.Repeat(3s);
                    break;
                }
                default:
                    break;
            }

            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
    bool _damaged;
};

// 64740, 64876 - Energy Sap
class spell_ulduar_energy_sap : public AuraScript
{
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ENERGY_SAP_DAMAGE_10, SPELL_ENERGY_SAP_DAMAGE_25 });
    }

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        GetTarget()->CastSpell(GetTarget(), GetId() == SPELL_ENERGY_SAP_10 ? SPELL_ENERGY_SAP_DAMAGE_10 : SPELL_ENERGY_SAP_DAMAGE_25, true);
    }

    void Register() override
    {
        OnEffectPeriodic.Register(&spell_ulduar_energy_sap::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};
}

void AddSC_ulduar_trash_azimov()
{
    using namespace Ulduar;
    using namespace Ulduar::Trash;
    RegisterUlduarCreatureAI(npc_ulduar_storm_tempered_keeper);
    RegisterUlduarCreatureAI(npc_ulduar_arachnopod_destroyer);
    RegisterSpellScript(spell_ulduar_energy_sap);
}
