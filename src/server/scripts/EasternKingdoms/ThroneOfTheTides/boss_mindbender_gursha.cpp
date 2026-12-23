/*
* This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*
* This program is distributed in the hope that it will be useful, but WITHOUT
* ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
* FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
* more details.
*
* You should have received a copy of the GNU General Public License along
* with this program. If not, see <http://www.gnu.org/licenses/>.
*/

/*
 * Azimov (22/12/2026) : Erunak Parlepierre et Mande-esprit Ghur'sha (Trône des marées), absent du fork (fichier vide).
 * Rencontre 4.3.4 :
 *  - Phase 1 : Erunak Parlepierre (40825), possédé par Ghur'sha (40788) assis sur sa tête.
 *    Éclats de terre 84931, Frappe de braise 76165 (tank), Trait de lave 76171 / 91412, Projection de magma 76170.
 *  - À 50 % de vie d'Erunak, Ghur'sha le quitte : Erunak redevient amical (à genoux), Ghur'sha combat.
 *  - Phase 2 : Ghur'sha. Asservir 76207 / 91413 (contrôle un joueur et monte sur sa tête : le groupe doit
 *    descendre ce joueur à 50 % de vie pour le libérer ; en héroïque, il meurt si le contrôle va à son terme),
 *    Absorption de magie 76307 / 91492, Brouillard de l'esprit 76234 (PNJ 40861), Agonie implacable 76339.
 *  - Mort de Ghur'sha : rencontre terminée (DATA_MINDBENDER_GURSHA), Erunak reste amical.
 * Le joueur asservi est joué par l'IA des joueurs contrôlés du cœur (SimpleCharmedPlayerAI).
 * Textes : dits seulement s'ils existent dans creature_text.
 */

#include "ScriptMgr.h"
#include "throne_of_the_tides.h"
#include "CreatureTextMgr.h"
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "Vehicle.h"

namespace ThroneOfTheTides::MindbenderGursha
{
enum Creatures
{
    NPC_ERUNAK_STONESPEAKER = 40825,
    NPC_MIND_FOG            = 40861,
    NPC_EARTH_SHARDS        = 45469
};

enum Spells
{
    // Erunak Parlepierre
    SPELL_EARTH_SHARDS          = 84931,
    SPELL_EARTH_SHARDS_AURA     = 84935,
    SPELL_EMBERSTRIKE           = 76165,
    SPELL_MAGMA_SPLASH          = 76170,

    // Mande-esprit Ghur'sha
    SPELL_ENSLAVE_VEHICLE       = 76206,    // le joueur devient un véhicule (Ghur'sha s'assoit sur sa tête)
    SPELL_ENSLAVE_BUFF          = 76213,    // dégâts / soins du joueur asservi augmentés
    SPELL_MIND_FOG_SUMMON       = 76234,
    SPELL_MIND_FOG_AURA         = 76230,
    SPELL_MIND_FOG_VISUAL       = 76231,
    SPELL_UNRELENTING_AGONY     = 76339
};

#define SPELL_LAVA_BOLT     RAID_MODE<uint32>(76171, 91412)
#define SPELL_ENSLAVE       RAID_MODE<uint32>(76207, 91413)
#define SPELL_ABSORB_MAGIC  RAID_MODE<uint32>(76307, 91492)

enum Texts
{
    // Ghur'sha
    SAY_GURSHA_FREED        = 0,
    SAY_GURSHA_ENSLAVE      = 2,
    SAY_GURSHA_MIND_FOG     = 5,
    SAY_GURSHA_DEATH        = 6,
    SAY_GURSHA_SLAY         = 8,
    // Erunak
    SAY_ERUNAK_FREED        = 1,
    SAY_ERUNAK_THANKS       = 7
};

enum Events
{
    // Erunak
    EVENT_EARTH_SHARDS = 1,
    EVENT_EMBERSTRIKE,
    EVENT_LAVA_BOLT,
    EVENT_MAGMA_SPLASH,
    EVENT_MOUNT_CHECK,

    // Ghur'sha
    EVENT_ENSLAVE,
    EVENT_ABSORB_MAGIC,
    EVENT_MIND_FOG,
    EVENT_UNRELENTING_AGONY,
    EVENT_ENSLAVE_CHECK
};

enum Actions
{
    ACTION_RELEASED_FROM_ERUNAK = 1,
    ACTION_ENSLAVE_ENDED
};

uint32 const FACTION_HOSTILE  = 16;
uint32 const FACTION_FRIENDLY = 35;

static void SafeTalk(Creature* creature, uint8 group)
{
    if (creature && sCreatureTextMgr->TextExist(creature->GetEntry(), group))
        creature->AI()->Talk(group);
}

static void SetSelectable(Creature* creature, bool selectable)
{
    if (selectable)
        creature->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_NON_ATTACKABLE);
    else
        creature->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_NON_ATTACKABLE);
}

// 40825 - Erunak Parlepierre
struct boss_erunak_stonespeaker : public ScriptedAI
{
    boss_erunak_stonespeaker(Creature* creature) : ScriptedAI(creature), _instance(creature->GetInstanceScript()) { }

    void Reset() override
    {
        _events.Reset();
        _freed = _instance && _instance->GetBossState(DATA_MINDBENDER_GURSHA) == DONE;
        if (_freed)
        {
            BecomeFriendly();
            return;
        }

        me->SetFaction(FACTION_HOSTILE);
        me->SetReactState(REACT_AGGRESSIVE);
        me->SetStandState(UNIT_STAND_STATE_STAND);
        SetSelectable(me, true);
        _events.ScheduleEvent(EVENT_MOUNT_CHECK, 1s);
    }

    Creature* Gursha() const
    {
        return _instance ? _instance->GetCreature(DATA_MINDBENDER_GURSHA) : nullptr;
    }

    // Ghur'sha est assis sur la tête d'Erunak (véhicule s'il existe, sinon caché sur lui)
    void MountGursha()
    {
        Creature* gursha = Gursha();
        if (!gursha || !gursha->IsAlive() || gursha->IsInCombat())
            return;
        if (gursha->GetVehicleBase() == me)
            return;

        SetSelectable(gursha, false);
        gursha->SetReactState(REACT_PASSIVE);
        if (me->GetVehicleKit())
            gursha->EnterVehicle(me);
        else
        {
            gursha->NearTeleportTo(me->GetPositionX(), me->GetPositionY(), me->GetPositionZ() + 3.0f, me->GetOrientation());
            gursha->SetVisible(false);
        }
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        if (_freed)
            return;

        if (_instance)
        {
            _instance->SetBossState(DATA_MINDBENDER_GURSHA, IN_PROGRESS);
            _instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me, 1);
        }
        if (Creature* gursha = Gursha())
            if (gursha->IsAIEnabled())
                gursha->AI()->DoZoneInCombat();

        _events.CancelEvent(EVENT_MOUNT_CHECK);
        _events.ScheduleEvent(EVENT_MAGMA_SPLASH, 6s);
        _events.ScheduleEvent(EVENT_EARTH_SHARDS, 8s);
        _events.ScheduleEvent(EVENT_EMBERSTRIKE, 11s);
        _events.ScheduleEvent(EVENT_LAVA_BOLT, 13s);
    }

    // Erunak ne meurt pas : à 50 % Ghur'sha le libère
    void DamageTaken(Unit* /*attacker*/, uint32& damage) override
    {
        if (_freed)
        {
            damage = 0;
            return;
        }

        if (me->HealthBelowPctDamaged(50, damage))
        {
            if (me->GetHealth() > 1 && damage >= me->GetHealth())
                damage = me->GetHealth() - 1;
            ReleaseFromGursha();
        }
    }

    void ReleaseFromGursha()
    {
        if (_freed)
            return;
        _freed = true;
        _events.Reset();

        if (_instance)
            _instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);

        if (Creature* gursha = Gursha())
        {
            gursha->SetVisible(true);
            if (gursha->GetVehicleBase() == me)
                gursha->ExitVehicle();
            gursha->AI()->DoAction(ACTION_RELEASED_FROM_ERUNAK);
        }

        SafeTalk(me, SAY_ERUNAK_FREED);
        BecomeFriendly();
    }

    void BecomeFriendly()
    {
        me->InterruptNonMeleeSpells(true);
        me->RemoveAllAuras();
        me->AttackStop();
        me->CombatStop(true);
        me->GetThreatManager().ClearAllThreat();
        me->SetReactState(REACT_PASSIVE);
        me->SetFaction(FACTION_FRIENDLY);
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
        me->SetStandState(_instance && _instance->GetBossState(DATA_MINDBENDER_GURSHA) == DONE ? UNIT_STAND_STATE_STAND : UNIT_STAND_STATE_KNEEL);
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_ENSLAVE_ENDED)     // Ghur'sha mort : Erunak se relève et remercie
        {
            me->SetStandState(UNIT_STAND_STATE_STAND);
            SafeTalk(me, SAY_ERUNAK_THANKS);
        }
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        if (_freed)
            return;

        // échec en phase 1 : Ghur'sha retourne sur Erunak
        if (_instance)
        {
            _instance->SetBossState(DATA_MINDBENDER_GURSHA, FAIL);
            _instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        }
        ScriptedAI::EnterEvadeMode(why);
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);

        if (!me->IsInCombat())
        {
            while (uint32 eventId = _events.ExecuteEvent())
                if (eventId == EVENT_MOUNT_CHECK && !_freed)
                {
                    MountGursha();
                    _events.Repeat(2s);
                }
            return;
        }

        if (_freed || !UpdateVictim())
            return;

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_EARTH_SHARDS:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 50.0f, true))
                        DoCast(target, SPELL_EARTH_SHARDS);
                    _events.Repeat(20s);
                    break;
                case EVENT_EMBERSTRIKE:
                    DoCastVictim(SPELL_EMBERSTRIKE);
                    _events.Repeat(11s);
                    break;
                case EVENT_LAVA_BOLT:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 50.0f, true))
                        DoCast(target, SPELL_LAVA_BOLT);
                    _events.Repeat(14s);
                    break;
                case EVENT_MAGMA_SPLASH:
                    DoCastSelf(SPELL_MAGMA_SPLASH);
                    _events.Repeat(13s);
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
    InstanceScript* _instance;
    EventMap _events;
    bool _freed = false;
};

// 40788 - Mande-esprit Ghur'sha
struct boss_mindbender_gursha : public BossAI
{
    boss_mindbender_gursha(Creature* creature) : BossAI(creature, DATA_MINDBENDER_GURSHA) { }

    void Reset() override
    {
        _Reset();
        _released = false;
        _enslaved.Clear();
        me->SetVisible(true);
        me->SetReactState(REACT_PASSIVE);
        SetSelectable(me, false);
    }

    Creature* Erunak() const
    {
        return me->FindNearestCreature(NPC_ERUNAK_STONESPEAKER, 200.0f, true);
    }

    void DoAction(int32 action) override
    {
        switch (action)
        {
            case ACTION_RELEASED_FROM_ERUNAK:
                if (_released)
                    return;
                _released = true;
                SetSelectable(me, true);
                me->SetReactState(REACT_AGGRESSIVE);
                SafeTalk(me, SAY_GURSHA_FREED);
                if (Creature* erunak = Erunak())
                    me->GetMotionMaster()->MoveJump(erunak->GetPositionX() + 4.0f * std::cos(erunak->GetOrientation()),
                        erunak->GetPositionY() + 4.0f * std::sin(erunak->GetOrientation()), erunak->GetPositionZ(), erunak->GetOrientation(), 15.0f, 10.0f);
                DoZoneInCombat();
                events.ScheduleEvent(EVENT_ENSLAVE, 13s);
                events.ScheduleEvent(EVENT_ABSORB_MAGIC, 20s);
                events.ScheduleEvent(EVENT_MIND_FOG, 6s, 12s);
                events.ScheduleEvent(EVENT_UNRELENTING_AGONY, 10s);
                instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE, me);
                break;
            case ACTION_ENSLAVE_ENDED:
                EndEnslave();
                break;
            default:
                break;
        }
    }

    void JustEngagedWith(Unit* who) override
    {
        BossAI::JustEngagedWith(who);
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->GetTypeId() == TYPEID_PLAYER)
            SafeTalk(me, SAY_GURSHA_SLAY);
    }

    void JustSummoned(Creature* summon) override
    {
        summons.Summon(summon);
        if (summon->GetEntry() == NPC_MIND_FOG)
            summon->DespawnOrUnsummon(20s);
    }

    Player* EnslavedPlayer() const
    {
        return _enslaved.IsEmpty() ? nullptr : ObjectAccessor::GetPlayer(*me, _enslaved);
    }

    void StartEnslave()
    {
        // une cible au hasard, pas le tank s'il y a quelqu'un d'autre
        Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 1, 60.0f, true);
        if (!target)
            target = SelectTarget(SELECT_TARGET_RANDOM, 0, 60.0f, true);
        Player* player = target ? target->ToPlayer() : nullptr;
        if (!player)
            return;

        SafeTalk(me, SAY_GURSHA_ENSLAVE);
        _enslaved = player->GetGUID();
        player->CastSpell(player, SPELL_ENSLAVE_VEHICLE, true);
        me->InterruptNonMeleeSpells(false);
        DoCast(player, SPELL_ENSLAVE, true);
        player->CastSpell(player, SPELL_ENSLAVE_BUFF, true);
        SetSelectable(me, false);
        me->AttackStop();
        events.ScheduleEvent(EVENT_ENSLAVE_CHECK, 500ms);
    }

    // fin de l'asservissement (joueur à 50 %, contrôle terminé, joueur mort ou parti)
    void EndEnslave()
    {
        ObjectGuid const guid = _enslaved;
        if (guid.IsEmpty())
            return;
        _enslaved.Clear();
        events.CancelEvent(EVENT_ENSLAVE_CHECK);

        if (Player* player = ObjectAccessor::GetPlayer(*me, guid))
        {
            player->RemoveAurasDueToSpell(SPELL_ENSLAVE, me->GetGUID());
            player->RemoveAurasDueToSpell(SPELL_ENSLAVE_BUFF);
            player->RemoveAurasDueToSpell(SPELL_ENSLAVE_VEHICLE);
        }
        if (me->GetVehicleBase())
            me->ExitVehicle();

        SetSelectable(me, true);
        me->SetReactState(REACT_AGGRESSIVE);
        events.ScheduleEvent(EVENT_ENSLAVE, 30s, 35s);
        if (Unit* target = SelectTarget(SELECT_TARGET_MAXTHREAT, 0, 0.0f, true))
            AttackStart(target);
    }

    bool AnyFreePlayerAlive() const
    {
        for (MapReference const& ref : me->GetMap()->GetPlayers())
            if (Player* player = ref.GetSource())
                if (player->IsAlive() && !player->IsGameMaster() && player->GetGUID() != _enslaved && player->IsWithinDistInMap(me, 100.0f))
                    return true;
        return false;
    }

    void EnterEvadeMode(EvadeReason /*why*/) override
    {
        if (!_released)
            return;     // phase 1 : c'est Erunak qui gère l'échec

        EndEnslave();
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        summons.DespawnAll();
        if (Creature* erunak = Erunak())
        {
            erunak->Respawn(true);
        }
        _DespawnAtEvade(30s);
    }

    void JustDied(Unit* /*killer*/) override
    {
        EndEnslave();
        _JustDied();
        SafeTalk(me, SAY_GURSHA_DEATH);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE, me);
        if (Creature* erunak = Erunak())
            erunak->AI()->DoAction(ACTION_ENSLAVE_ENDED);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!_released)
        {
            // phase 1 : assis sur Erunak ; si Erunak a quitté le combat (échec), Ghur'sha aussi
            if (me->IsInCombat())
                if (Creature* erunak = Erunak())
                    if (!erunak->IsInCombat())
                    {
                        me->CombatStop(true);
                        me->GetThreatManager().ClearAllThreat();
                    }
            return;
        }

        events.Update(diff);

        // monté sur un joueur : pas de cible propre, on surveille seulement la fin de l'asservissement et le wipe
        if (!_enslaved.IsEmpty())
        {
            while (uint32 eventId = events.ExecuteEvent())
            {
                if (eventId != EVENT_ENSLAVE_CHECK)
                    continue;
                Player* player = EnslavedPlayer();
                if (!player || !player->IsAlive() || player->HealthBelowPct(51) || !player->HasAura(SPELL_ENSLAVE, me->GetGUID()))
                {
                    EndEnslave();
                    return;
                }
                if (!AnyFreePlayerAlive())
                {
                    EnterEvadeMode(EVADE_REASON_NO_HOSTILES);
                    return;
                }
                events.Repeat(500ms);
            }
            return;
        }

        if (!UpdateVictim())
            return;

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_ENSLAVE:
                    StartEnslave();
                    if (!_enslaved.IsEmpty())
                        return;
                    events.Repeat(5s);
                    break;
                case EVENT_ABSORB_MAGIC:
                    DoCastSelf(SPELL_ABSORB_MAGIC);
                    events.Repeat(15s, 20s);
                    break;
                case EVENT_MIND_FOG:
                    SafeTalk(me, SAY_GURSHA_MIND_FOG);
                    DoCastSelf(SPELL_MIND_FOG_SUMMON);
                    events.Repeat(18s);
                    break;
                case EVENT_UNRELENTING_AGONY:
                    DoCastSelf(SPELL_UNRELENTING_AGONY);
                    events.Repeat(20s);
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
    bool _released = false;
    ObjectGuid _enslaved;
};

// 40861 - Brouillard de l'esprit
struct npc_gursha_mind_fog : public ScriptedAI
{
    npc_gursha_mind_fog(Creature* creature) : ScriptedAI(creature) { }

    void UpdateAI(uint32 /*diff*/) override { }

    void JustAppeared() override
    {
        me->SetReactState(REACT_PASSIVE);
        SetSelectable(me, false);
        DoCastSelf(SPELL_MIND_FOG_AURA, true);
        DoCastSelf(SPELL_MIND_FOG_VISUAL, true);
    }
};

// 45469 - Éclats de terre
struct npc_erunak_earth_shards : public ScriptedAI
{
    npc_erunak_earth_shards(Creature* creature) : ScriptedAI(creature) { }

    void UpdateAI(uint32 /*diff*/) override { }

    void JustAppeared() override
    {
        me->SetReactState(REACT_PASSIVE);
        SetSelectable(me, false);
        DoCastSelf(SPELL_EARTH_SHARDS_AURA, true);
        me->DespawnOrUnsummon(6s);
    }
};

// 76207, 91413 - Asservir
// Si le joueur asservi perd l'aura (dissipée, tué, 50 %…), Ghur'sha redescend.
// Héroïque : si le contrôle va à son terme, le joueur meurt.
class spell_gursha_enslave : public AuraScript
{
    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetTarget();
        if (!caster || !caster->IsCreature() || !caster->IsAlive())
            return;

        if (GetId() == 91413 && GetTargetApplication() && GetTargetApplication()->GetRemoveMode().HasFlag(AuraRemoveFlags::Expired) && target->IsAlive())
            Unit::Kill(caster, target);

        caster->ToCreature()->AI()->DoAction(ACTION_ENSLAVE_ENDED);
    }

    void Register() override
    {
        AfterEffectRemove.Register(&spell_gursha_enslave::HandleRemove, EFFECT_1, SPELL_AURA_MOD_CHARM, AURA_EFFECT_HANDLE_REAL);
    }
};
}

void AddSC_boss_mindbender_gursha()
{
    using namespace ThroneOfTheTides;
    using namespace ThroneOfTheTides::MindbenderGursha;
    RegisterThroneOfTheTidesCreatureAI(boss_erunak_stonespeaker);
    RegisterThroneOfTheTidesCreatureAI(boss_mindbender_gursha);
    RegisterThroneOfTheTidesCreatureAI(npc_gursha_mind_fog);
    RegisterThroneOfTheTidesCreatureAI(npc_erunak_earth_shards);
    RegisterSpellScript(spell_gursha_enslave);
}
