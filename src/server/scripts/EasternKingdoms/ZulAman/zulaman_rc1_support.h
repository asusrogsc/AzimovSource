/* Zul'Aman RC1, GPL-2.0-or-later. Included once by zulaman.cpp.
 * Rescue choreography is deliberately simple: no invented cinematic waypoints.
 * Native chest/group loot distributes items, not a script handing one bear to each player.
 */
#ifndef ZULAMAN_RC1_SUPPORT_H
#define ZULAMAN_RC1_SUPPORT_H
#include "GameObjectAI.h"
#include "Map.h"
#include "LootMgr.h"
#include "TemporarySummon.h"
#include <array>

namespace ZulAman::RC1
{
inline uint32 PrisonerIndex(uint32 entry)
{
    switch (entry)
    {
        case 52941: return 0;
        case 52939: return 1;
        case 52943: return 2;
        case 52945: return 3;
        default: return 4;
    }
}
inline uint32 RewardIndex(uint32 entry)
{
    switch (entry)
    {
        case 187021: return 0;
        case 186648: return 1;
        case 186667: return 2;
        case 186672: return 3;
        default: return 4;
    }
}

struct npc_zulaman_rc1_prisoner : public ScriptedAI
{
    npc_zulaman_rc1_prisoner(Creature* creature) : ScriptedAI(creature) { }
    void JustAppeared() override
    {
        if (InstanceScript* script = me->GetInstanceScript())
            script->SetData(DATA_SYNC_RESCUE_SCENE, 0);
    }
    bool GossipHello(Player* player) override
    {
        CloseGossipMenuFor(player);
        InstanceScript* script = me->GetInstanceScript();
        uint32 index = PrisonerIndex(me->GetEntry());
        if (!script || index >= 4 || !player->IsAlive() || player->IsInCombat()
            || !me->IsWithinDistInMap(player, 5.0f) || !(script->GetData(DATA_RESCUED_MASK) & (1u << index)))
            return true;
        script->SetData(DATA_FREE_PRISONER, index);
        if (!(script->GetData(DATA_FREED_MASK) & (1u << index)))
            return true;
        // Quest29217 requests the four living entries, as in the observed WORLD.
        me->GetMap()->DoOnPlayers([&](Player* member)
        {
            if (member->IsAlive() && !member->IsGameMaster() && me->IsWithinDistInMap(member, 100.0f))
                member->KilledMonsterCredit(me->GetEntry());
        });
        // Safe visual move toward the existing reward. Unlocking is not contingent on navmesh.
        if (GameObject* reward = script->GetGameObject(DATA_REWARD_BASE + index))
        {
            Position destination = reward->GetPosition();
            destination.m_positionX -= 2.0f;
            me->SetWalk(true);
            me->GetMotionMaster()->MovePoint(1, destination);
        }
        return true;
    }
};

struct go_zulaman_rc1_reward : public GameObjectAI
{
    go_zulaman_rc1_reward(GameObject* object) : GameObjectAI(object) { }
    bool Allowed() const
    {
        InstanceScript* script = me->GetInstanceScript();
        uint32 index = RewardIndex(me->GetEntry());
        if (!script || index >= 4 || _exhausted || !(script->GetData(DATA_FREED_MASK) & (1u << index)))
            return false;
        if (_openedHere)
            return me->getLootState() == GO_ACTIVATED;
        if (script->GetData(DATA_REWARD_OPENED_MASK) & (1u << index))
            return false;
        return index != 3 || script->GetData(DATA_BEAR_REWARD_AVAILABLE);
    }
    bool GossipHello(Player* player) override
    {
        // false delegates to Spell::SendLoot/Player::SendLoot and native group rolls.
        return !player->IsAlive() || !me->IsWithinDistInMap(player, 5.0f) || !Allowed();
    }
    void OnLootStateChanged(uint32 state, Unit* /*unit*/) override
    {
        InstanceScript* script = me->GetInstanceScript();
        uint32 index = RewardIndex(me->GetEntry());
        if (!script || index >= 4)
            return;
        if (state == GO_ACTIVATED && !_openedHere)
        {
            if (!Allowed())
            {
                // An early raw loot request must not consume or pre-activate a locked reward.
                me->loot.clear();
                me->SetLootState(GO_READY);
                return;
            }
            _openedHere = true;
            script->SetData(DATA_BEGIN_REWARD, index);
            // Record generation, not each player's loot click. Reload does not regenerate it.
        }
        else if (state == GO_JUST_DEACTIVATED && _openedHere)
        {
            _exhausted = true;
            script->SetData(DATA_END_REWARD, index);
        }
    }
private:
    bool _openedHere = false, _exhausted = false;
};

struct npc_zulaman_rc1_caster : public ScriptedAI
{
    npc_zulaman_rc1_caster(Creature* creature) : ScriptedAI(creature), _summons(creature) { }
    void Reset() override { _events.Reset(); _summons.DespawnAll(); }
    void JustDied(Unit*) override { _events.Reset(); _summons.DespawnAll(); }
    void JustSummoned(Creature* summon) override { _summons.Summon(summon); }
    void SummonedCreatureDespawn(Creature* summon) override { _summons.Despawn(summon); }
    void JustEngagedWith(Unit*) override
    {
        _events.ScheduleEvent(1, 3s);
        _events.ScheduleEvent(2, 8s);
        _events.ScheduleEvent(3, 14s);
    }
    void Heal(uint32 spell)
    {
        Unit* target = DoSelectLowestHpFriendly(40.0f);
        if (!target && !me->IsFullHealth()) target = me;
        if (target) DoCast(target, spell);
    }
    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim()) return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING)) return;
        while (uint32 event = _events.ExecuteEvent())
        {
            switch (me->GetEntry())
            {
                case 23581: // Medicine Man: spell difficulty mapping supplies heroic variants.
                    if (event == 1) { Heal(42477); _events.Repeat(10s); }
                    else if (event == 2) { DoCastSelf(42478); _events.Repeat(35s); }
                    else { DoCastSelf(42376); _events.Repeat(35s); }
                    break;
                case 23596: // Flame Caster
                    if (event == 1) { DoCastAOE(43240); _events.Repeat(8s); }
                    else if (event == 2) { DoCastVictim(43245); _events.Repeat(10s); }
                    else { DoCastSelf(43242); _events.Repeat(35s); }
                    break;
                case 24179: // Wind Walker
                    if (event == 1) { DoCastVictim(43526); _events.Repeat(4s); }
                    else if (event == 2) { Heal(43527); _events.Repeat(12s); }
                    else
                    {
                        if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 40.0f, true))
                            DoCast(target, 43528);
                        _events.Repeat(18s);
                    }
                    break;
                default: break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING)) break;
        }
        DoMeleeAttackIfReady();
    }
private:
    EventMap _events;
    SummonList _summons;
};

struct npc_zulaman_rc1_ward : public ScriptedAI
{
    npc_zulaman_rc1_ward(Creature* creature) : ScriptedAI(creature) { }
    void JustAppeared() override
    {
        me->SetReactState(REACT_PASSIVE);
        if (me->GetEntry() == 23822) DoCastSelf(42480, true);
        else if (me->GetEntry() == 23757) DoCastSelf(42375, true);
    }
};
}
#endif
