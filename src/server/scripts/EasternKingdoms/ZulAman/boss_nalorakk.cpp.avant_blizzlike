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

#include "ScriptMgr.h"
#include "InstanceScript.h"
#include "ScriptedCreature.h"
#include "zulaman.h"

namespace ZulAman::Nalorakk
{
enum Spells : uint32
{
    SPELL_BEAR_FORM = 42377,
    SPELL_BRUTAL_STRIKE = 42384,
    SPELL_SURGE = 42402,
    SPELL_LACERATING_SLASH = 42395,
    SPELL_REND_FLESH = 42397,
    SPELL_DEAFENING_ROAR = 42398
};
enum Events : uint32 { EVENT_BRUTAL = 1, EVENT_SURGE, EVENT_BEAR, EVENT_SLASH, EVENT_REND, EVENT_ROAR, EVENT_TROLL };
enum Groups : uint32 { GROUP_TROLL = 1, GROUP_BEAR = 2 };

// ZUL_AMAN_RC1: Cataclysm rotation, three farthest-player surges per troll phase.
// Old numeric spell IDs are intentional: the PIN remaps heroic DBC variants.
struct boss_nalorakk : public BossAI
{
    boss_nalorakk(Creature* creature) : BossAI(creature, DATA_NALORAKK) { }

    void Reset() override
    {
        _Reset();
        _surges = 0;
        me->RemoveAurasDueToSpell(SPELL_BEAR_FORM);
        me->SetImmuneToPC(false);
        me->SetImmuneToNPC(false);
        me->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_NON_ATTACKABLE);
    }

    void TrollPhase()
    {
        events.CancelEventGroup(GROUP_BEAR);
        me->RemoveAurasDueToSpell(SPELL_BEAR_FORM);
        _surges = 0;
        events.ScheduleEvent(EVENT_BRUTAL, 6s, GROUP_TROLL);
        events.ScheduleEvent(EVENT_SURGE, 8s, GROUP_TROLL);
        events.ScheduleEvent(EVENT_BEAR, 30s, GROUP_TROLL);
    }

    void JustEngagedWith(Unit* who) override
    {
        BossAI::JustEngagedWith(who);
        if (instance->GetBossState(DATA_NALORAKK) == IN_PROGRESS)
            TrollPhase();
    }

    void JustDied(Unit* /*killer*/) override { _JustDied(); }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;
        events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;
        while (uint32 eventId = events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_BRUTAL:
                    DoCastVictim(SPELL_BRUTAL_STRIKE);
                    events.Repeat(8s);
                    break;
                case EVENT_SURGE:
                    if (Unit* target = SelectTarget(SELECT_TARGET_MAXDISTANCE, 0, 100.0f, true))
                        DoCast(target, SPELL_SURGE);
                    if (++_surges < 3)
                        events.Repeat(8s);
                    break;
                case EVENT_BEAR:
                    events.CancelEventGroup(GROUP_TROLL);
                    DoCastSelf(SPELL_BEAR_FORM, true);
                    events.ScheduleEvent(EVENT_SLASH, 3s, GROUP_BEAR);
                    events.ScheduleEvent(EVENT_REND, 10s, GROUP_BEAR);
                    events.ScheduleEvent(EVENT_ROAR, 6s, GROUP_BEAR);
                    events.ScheduleEvent(EVENT_TROLL, 30s, GROUP_BEAR);
                    break;
                case EVENT_SLASH:
                    DoCastVictim(SPELL_LACERATING_SLASH);
                    events.Repeat(20s);
                    break;
                case EVENT_REND:
                    DoCastVictim(SPELL_REND_FLESH);
                    events.Repeat(12s);
                    break;
                case EVENT_ROAR:
                    DoCastAOE(SPELL_DEAFENING_ROAR);
                    events.Repeat(10s);
                    break;
                case EVENT_TROLL:
                    TrollPhase();
                    break;
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                break;
        }
        DoMeleeAttackIfReady();
    }
private:
    uint32 _surges = 0;
};
}

void AddSC_boss_nalorakk()
{
    using namespace ZulAman;
    using namespace ZulAman::Nalorakk;
    RegisterZulAamanCreatureAI(boss_nalorakk);
}
