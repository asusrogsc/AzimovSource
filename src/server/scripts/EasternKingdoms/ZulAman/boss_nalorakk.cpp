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
 * Azimov - Nalorakk blizzlike (15/12/2026).
 * Port du script TrinityCore cata_classic (#31490 + #31882, données sniffées) sur ce fork :
 *   - 4 vagues de gardes (positions sniffées), invoquées par le script au lieu des spawn groups ;
 *   - Nalorakk crie, lâche la vague quand on approche (50 / 40 / 40 / 60 m), et quand la vague est
 *     morte : « Mua-ha-ha ! », vague suivante, puis il court au point suivant (chemins sniffés) ;
 *   - insensible à tout pendant l'événement, attaquable après la 4e vague ;
 *   - combat : Balayage brutal, Afflux, Forme d'ours 30 s toutes les 75 s (1re à 45 s), Lacération,
 *     Déchirure, Rugissement assourdissant, Berserk à 10 min ; textes creature_text 0-13.
 */

#include "ScriptMgr.h"
#include "InstanceScript.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellMgr.h"
#include "TemporarySummon.h"
#include "zulaman.h"
#include <array>

namespace ZulAman::Nalorakk
{
enum Texts : uint8
{
    SAY_WAVE_1      = 0,
    SAY_WAVE_2      = 1,
    SAY_WAVE_3      = 2,
    SAY_WAVE_4      = 3,
    SAY_WAVE_DONE   = 4,
    SAY_AGGRO       = 5,
    SAY_SURGE       = 6,
    SAY_TO_BEAR     = 7,
    SAY_TO_TROLL    = 8,
    SAY_BERSERK     = 9,
    SAY_SLAY        = 10,
    SAY_DEATH       = 11,
    SAY_EVENT       = 12,
    EMOTE_TRANSFORM = 13
};

enum Spells : uint32
{
    SPELL_BRUTAL_SWIPE      = 42384,
    SPELL_SURGE_CHARGE      = 42402,
    SPELL_SURGE_HASTE       = 44960,
    SPELL_LACERATING_SLASH  = 42395,
    SPELL_REND_FLESH        = 42397,
    SPELL_DEAFENING_ROAR    = 42398,
    SPELL_SHAPE_OF_THE_BEAR = 42377,
    SPELL_BERSERK           = 45078
};

enum Events : uint32
{
    EVENT_MOVE_1 = 1, EVENT_MOVE_2, EVENT_MOVE_3, EVENT_WAVES_OVER,
    EVENT_BRUTAL_SWIPE, EVENT_SURGE, EVENT_LACERATING_SLASH, EVENT_REND_FLESH, EVENT_DEAFENING_ROAR,
    EVENT_SHAPESHIFT, EVENT_BERSERK
};

// Amani'shi Tribesman 23582, Axe Thrower 23542, Medicine Man 23581, Warbringer 23580
struct WaveSpawn { uint32 entry; Position pos; };
std::array<WaveSpawn, 3> const Wave1 = { {
    { 23582, {  19.0948f, 1420.57f, 11.9730f, 5.82940f } },
    { 23542, {  17.3455f, 1418.60f, 11.9475f, 6.02139f } },
    { 23582, {  14.5413f, 1411.64f, 11.9820f, 0.01745f } } } };
std::array<WaveSpawn, 4> const Wave2 = { {
    { 23581, { -50.7096f, 1423.47f, 27.4899f, 6.17846f } },
    { 23582, { -53.3283f, 1416.59f, 27.3666f, 0.01745f } },
    { 23542, { -53.3900f, 1422.76f, 27.3670f, 6.17846f } },
    { 23582, { -50.7764f, 1415.72f, 27.4538f, 0.0f } } } };
std::array<WaveSpawn, 2> const Wave3 = { {
    { 23580, { -84.7330f, 1375.83f, 40.8849f, 1.41372f } },
    { 23580, { -76.1125f, 1375.98f, 40.8471f, 1.67552f } } } };
std::array<WaveSpawn, 4> const Wave4 = { {
    { 23580, { -84.5659f, 1315.04f, 41.2010f, 4.85202f } },
    { 23581, { -71.6538f, 1315.07f, 41.3016f, 4.48550f } },
    { 23581, { -88.9147f, 1314.97f, 41.1013f, 4.97419f } },
    { 23580, { -75.9265f, 1315.24f, 41.3016f, 4.60767f } } } };

// chemins sniffés (le dernier point donne l'orientation)
std::array<Position, 3> const Path1 = { { { 6.854601f, 1420.587f, 11.948586f }, { -17.603733f, 1420.2533f, 12.702607f }, { -52.46344f, 1419.6982f, 27.29911f, 0.0f } } };
std::array<Position, 4> const Path2 = { { { -55.543488f, 1419.3763f, 27.303112f }, { -78.06857f, 1419.0736f, 27.302307f }, { -80.584625f, 1395.3932f, 27.132534f }, { -80.22266f, 1375.8348f, 40.75975f, 1.5707964f } } };
std::array<Position, 2> const Path3 = { { { -80.03189f, 1315.3905f, 41.195145f }, { -79.59927f, 1300.4309f, 48.532497f, 1.5707964f } } };

float const TriggerRange[4] = { 50.0f, 40.0f, 40.0f, 60.0f };
uint32 const WaveSize[4] = { 3, 4, 2, 4 };

struct boss_nalorakk : public BossAI
{
    boss_nalorakk(Creature* creature) : BossAI(creature, DATA_NALORAKK) { }

    void InitializeAI() override
    {
        // l'événement n'a lieu que si Nalorakk part de son point de départ
        _waveEventInProgress = instance->GetBossState(DATA_NALORAKK) != DONE
            && me->GetHomePosition().GetExactDist2d(Path3.back().GetPositionX(), Path3.back().GetPositionY()) > 10.0f;
        BossAI::InitializeAI();
    }

    void Reset() override
    {
        _Reset();
        SetEquipmentSlots(true);
        me->RemoveAurasDueToSpell(SPELL_SHAPE_OF_THE_BEAR);
        _bear = false;

        if (_waveEventInProgress)
        {
            me->SetImmuneToAll(true);
            me->SetReactState(REACT_PASSIVE);
            _wave = 0;
            _waveKilled = 0;
            _waiting = false;
            _moving = false;
            SpawnWave(0);
        }
        else
        {
            me->SetImmuneToAll(false);
            me->SetReactState(REACT_AGGRESSIVE);
        }
    }

    // ---------------- vagues ----------------
    template <std::size_t N>
    void SummonWave(std::array<WaveSpawn, N> const& wave)
    {
        for (WaveSpawn const& spawn : wave)
            if (Creature* guard = me->SummonCreature(spawn.entry, spawn.pos, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 300 * IN_MILLISECONDS))
            {
                guard->SetImmuneToAll(true);
                guard->SetReactState(REACT_PASSIVE);
                _waveGuards.push_back(guard->GetGUID());
            }
    }

    void SpawnWave(uint8 wave)
    {
        _waveGuards.clear();
        _waveKilled = 0;
        switch (wave)
        {
            case 0: SummonWave(Wave1); break;
            case 1: SummonWave(Wave2); break;
            case 2: SummonWave(Wave3); break;
            case 3: SummonWave(Wave4); break;
            default: break;
        }
    }

    void JustSummoned(Creature* summon) override
    {
        summons.Summon(summon);   // pas de mise en combat automatique
    }

    void HandleWave(Unit* who)
    {
        Talk(SAY_WAVE_1 + _wave);
        for (ObjectGuid const& guid : _waveGuards)
            if (Creature* guard = ObjectAccessor::GetCreature(*me, guid))
                if (guard->IsAlive())
                {
                    guard->SetImmuneToAll(false);
                    guard->SetReactState(REACT_AGGRESSIVE);
                    guard->AI()->AttackStart(who);
                }
        _waiting = true;
    }

    void MoveInLineOfSight(Unit* who) override
    {
        // Azimov : réplique d'approche (une seule fois, à 70 m, avant la 1re vague)
        if (!_introDone && _waveEventInProgress && _wave == 0 && !_waiting && who && who->GetTypeId() == TYPEID_PLAYER
            && who->IsAlive() && !who->ToPlayer()->IsGameMaster() && me->IsWithinDistInMap(who, 70.0f))
        {
            _introDone = true;
            Talk(SAY_EVENT);
        }

        if (!_waveEventInProgress)
        {
            BossAI::MoveInLineOfSight(who);
            return;
        }

        if (_moving || _waiting || _wave > 3 || !who || !who->IsAlive() || !me->IsHostileTo(who))
            return;

        Player* player = who->GetCharmerOrOwnerPlayerOrPlayerItself();
        if (!player || player->IsGameMaster())
            return;

        if (me->IsWithinDistInMap(who, TriggerRange[_wave]))
            HandleWave(who);
    }

    void SummonedCreatureDies(Creature* summon, Unit* /*killer*/) override
    {
        if (std::find(_waveGuards.begin(), _waveGuards.end(), summon->GetGUID()) == _waveGuards.end())
            return;

        summons.Despawn(summon);  // le corps reste (butin), il n'est plus suivi par le boss
        if (++_waveKilled < WaveSize[_wave] && _waveKilled < _waveGuards.size())
            return;

        _waiting = false;
        uint8 const done = _wave++;
        if (done == 3)
        {
            events.ScheduleEvent(EVENT_WAVES_OVER, 1ms);
            return;
        }

        Talk(SAY_WAVE_DONE);
        _moving = true;
        SpawnWave(done + 1);
        events.ScheduleEvent(EVENT_MOVE_1 + done, 2s);
    }

    void StartPath(uint8 path)
    {
        _path = path;
        _node = 0;
        me->SetWalk(false);
        MoveNode();
    }

    Position const& Node(uint8 path, uint8 node) const
    {
        switch (path)
        {
            case 0: return Path1[node];
            case 1: return Path2[node];
            default: return Path3[node];
        }
    }

    uint8 PathSize(uint8 path) const
    {
        return path == 0 ? uint8(Path1.size()) : path == 1 ? uint8(Path2.size()) : uint8(Path3.size());
    }

    void MoveNode()
    {
        me->GetMotionMaster()->MovePoint(100 + _node, Node(_path, _node));
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != POINT_MOTION_TYPE || !_moving || id != 100u + _node)
            return;

        if (++_node < PathSize(_path))
        {
            MoveNode();
            return;
        }

        Position const& last = Node(_path, PathSize(_path) - 1);
        me->SetHomePosition(last.GetPositionX(), last.GetPositionY(), last.GetPositionZ(), last.GetOrientation());
        me->SetFacingTo(last.GetOrientation());
        _moving = false;
    }

    // ---------------- combat ----------------
    void JustEngagedWith(Unit* who) override
    {
        BossAI::JustEngagedWith(who);
        Talk(SAY_AGGRO);
        TrollEvents();
        events.ScheduleEvent(EVENT_SHAPESHIFT, 45s);
        events.ScheduleEvent(EVENT_BERSERK, 10min);
    }

    void TrollEvents()
    {
        events.ScheduleEvent(EVENT_BRUTAL_SWIPE, 10s, 20s);
        events.ScheduleEvent(EVENT_SURGE, 20s, 25s);
    }

    void ToBear()
    {
        _bear = true;
        Talk(SAY_TO_BEAR);
        Talk(EMOTE_TRANSFORM);
        SetEquipmentSlots(false, EQUIP_NO_CHANGE, EQUIP_UNEQUIP, EQUIP_NO_CHANGE);
        events.CancelEvent(EVENT_BRUTAL_SWIPE);
        events.CancelEvent(EVENT_SURGE);
        events.ScheduleEvent(EVENT_LACERATING_SLASH, 5s, 10s);
        events.ScheduleEvent(EVENT_REND_FLESH, 10s, 20s);
        events.ScheduleEvent(EVENT_DEAFENING_ROAR, 15s, 20s);
    }

    void ToTroll()
    {
        _bear = false;
        Talk(SAY_TO_TROLL);
        SetEquipmentSlots(true);
        events.CancelEvent(EVENT_LACERATING_SLASH);
        events.CancelEvent(EVENT_REND_FLESH);
        events.CancelEvent(EVENT_DEAFENING_ROAR);
        TrollEvents();
    }

    void KilledUnit(Unit* victim) override
    {
        if (victim->GetTypeId() == TYPEID_PLAYER)
            Talk(SAY_SLAY);
    }

    void JustDied(Unit* /*killer*/) override
    {
        _JustDied();
        Talk(SAY_DEATH);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
        {
            if (!_waveEventInProgress)
                return;

            events.Update(diff);
            while (uint32 eventId = events.ExecuteEvent())
            {
                switch (eventId)
                {
                    case EVENT_MOVE_1: StartPath(0); break;
                    case EVENT_MOVE_2: StartPath(1); break;
                    case EVENT_MOVE_3: StartPath(2); break;
                    case EVENT_WAVES_OVER:
                        _waveEventInProgress = false;
                        me->SetImmuneToAll(false);
                        me->SetReactState(REACT_AGGRESSIVE);
                        break;
                    default:
                        break;
                }
            }
            return;
        }

        events.Update(diff);

        // fin de la forme d'ours (aura de 30 s expirée)
        if (_bear && !me->HasAura(SPELL_SHAPE_OF_THE_BEAR))
            ToTroll();

        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_BRUTAL_SWIPE:
                    DoCastVictim(SPELL_BRUTAL_SWIPE);
                    events.Repeat(10s, 20s);
                    break;
                case EVENT_SURGE:
                    if (Unit* target = SelectTarget(SELECT_TARGET_RANDOM, 0, 100.0f, true))
                    {
                        Talk(SAY_SURGE);
                        DoCast(target, SPELL_SURGE_CHARGE, true);
                        if (sSpellMgr->GetSpellInfo(SPELL_SURGE_HASTE))
                            DoCastSelf(SPELL_SURGE_HASTE, true);
                    }
                    events.Repeat(15s, 20s);
                    break;
                case EVENT_LACERATING_SLASH:
                    DoCastVictim(SPELL_LACERATING_SLASH);
                    events.Repeat(20s, 30s);
                    break;
                case EVENT_REND_FLESH:
                    DoCastVictim(SPELL_REND_FLESH);
                    events.Repeat(10s, 15s);
                    break;
                case EVENT_DEAFENING_ROAR:
                    DoCastSelf(SPELL_DEAFENING_ROAR);
                    events.Repeat(10s, 15s);
                    break;
                case EVENT_SHAPESHIFT:
                    DoCastSelf(SPELL_SHAPE_OF_THE_BEAR, true);
                    if (me->HasAura(SPELL_SHAPE_OF_THE_BEAR))
                        ToBear();
                    events.Repeat(75s);
                    break;
                case EVENT_BERSERK:
                    Talk(SAY_BERSERK);
                    DoCastSelf(SPELL_BERSERK, true);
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
    bool _waveEventInProgress = false;
    bool _introDone = false;
    bool _waiting = false;
    bool _moving = false;
    bool _bear = false;
    uint8 _wave = 0;
    uint32 _waveKilled = 0;
    uint8 _path = 0;
    uint8 _node = 0;
    GuidVector _waveGuards;
};
}

void AddSC_boss_nalorakk()
{
    using namespace ZulAman;
    using namespace ZulAman::Nalorakk;
    RegisterZulAamanCreatureAI(boss_nalorakk);
}
