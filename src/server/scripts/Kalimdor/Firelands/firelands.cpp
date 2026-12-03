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

#include "firelands.h"
#include "firelands_progression.h"
#include "Creature.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "WorldSession.h"
#include "InstanceScript.h"
#include "Map.h"
#include "Player.h"
#include "ScriptMgr.h"

namespace Firelands
{
// The Magma Orb is a creature with gossip, not a gameobject.
struct npc_fl_magma_orb_azimov : public ScriptedAI
{
    explicit npc_fl_magma_orb_azimov(Creature* creature) : ScriptedAI(creature) { }

    uint32 GetData(uint32 type) const override
    {
        return type == Progression::DataRevision ? Progression::Revision : 0;
    }

    bool CanUse(Player* player) const
    {
        InstanceScript* instance = me->GetInstanceScript();
        return instance && instance->GetData(Progression::DataRevision) == Progression::Revision &&
            instance->GetGuidData(Progression::DataOrbGuid) == me->GetGUID() && player &&
            player->IsAlive() && !player->IsInCombat() && me->IsAlive() &&
            player->IsInPhase(me) && player->IsWithinDistInMap(me, INTERACTION_DISTANCE);
    }

    bool GossipHello(Player* player) override
    {
        ClearGossipMenuFor(player);
        if (!CanUse(player))
        {
            CloseGossipMenuFor(player);
            return true;
        }
        InstanceScript* instance = me->GetInstanceScript();
        instance->SetData(Progression::DataPrepare, 1);
        InitGossipMenuFor(player, Progression::GossipMenu);
        if (instance->GetData(Progression::DataReady))
            AddGossipItemFor(player, Progression::GossipMenu, 0, GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 1);
        SendGossipMenuFor(player, Progression::GossipText, me->GetGUID());
        return true;
    }

    bool GossipSelect(Player* player, uint32 menuId, uint32 gossipListId) override
    {
        uint32 action = GetGossipActionFor(player, gossipListId);
        CloseGossipMenuFor(player);
        ClearGossipMenuFor(player);
        if (menuId != Progression::GossipMenu || action != GOSSIP_ACTION_INFO_DEF + 1 || !CanUse(player))
            return true;
        InstanceScript* instance = me->GetInstanceScript();
        if (!instance->GetData(Progression::DataReady))
            return true;
        instance->SetData(Progression::DataBegin, 1);
        if (instance->GetData(Progression::DataBridgeState) != uint32(Progression::BridgeState::Forming))
            player->GetSession()->SendNotification("[FL PROG RC1] Activation indisponible. Consulter le journal serveur.");
        return true;
    }

    void Reset() override
    {
        me->SetReactState(REACT_PASSIVE);
        me->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE);
        // Instance owns availability and saved state. Never reset it here.
    }
};

class at_fl_ragnaros_spawn : public OnlyOnceAreaTriggerScript
{
public:
    at_fl_ragnaros_spawn() : OnlyOnceAreaTriggerScript("at_fl_ragnaros_spawn") { }

    bool _OnTrigger(Player* player, AreaTriggerEntry const* /*areaTrigger*/) override
    {
        if (InstanceScript* instance = player->GetInstanceScript())
            if (instance->GetBossState(DATA_RAGNAROS) != DONE && instance->GetGuidData(DATA_RAGNAROS).IsEmpty())
                instance->instance->SpawnGroupSpawn(SPAWN_GROUP_ID_RAGNAROS);

        return true;
    }
};
}

void AddSC_firelands()
{
    using namespace Firelands;
    new at_fl_ragnaros_spawn();
    RegisterFirelandsCreatureAI(npc_fl_magma_orb_azimov);
}
