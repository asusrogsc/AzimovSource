/* Copyright (C) 2026 AzimovSource contributors. GPL v2 or later; see COPYING. */
#ifndef AZIMOV_ALYSRAZOR_COMBAT_H
#define AZIMOV_ALYSRAZOR_COMBAT_H
#include "alysrazor_intro.h"
#include "alysrazor_mechanics.h"
#include "AzimovLootBeam.h"
#include "GameObject.h"
#include "Chat.h"
#include "ObjectMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "ThreatManager.h"
#include <algorithm>
#include <array>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace Firelands::AlysrazorCombat
{
namespace M = Mechanics;
namespace Intro = AlysrazorIntro;
enum Entries : uint32
{
    Boss = 52530, Feather = 53089, PowerRing = 53554, Cloud = 53541,
    Worm = 53520, Mother = 53680, Egg = 53681, Hatchling = 53509,
    Initiate = 53369, Brushfire = 53372, Clawshaper = 53734,
    Vortex = 53693, Tornado = 53698, Herald = 53375, Meteor = 53489,
    Volcano = 53158, MeteorRock = 208966
};
enum Spells : uint32
{
    OpeningFirestorm = 99605, HeroicFirestorm = 100744, HeroicFirestormDamage = 100745,
    Molting = 99464, BlazingClaw = 99843, BlazingClawDamage = 99844,
    FeatherBuff = 97128, FeatherBar = 101410, WingsLaunch = 98624, Wings = 98619,
    PowerVisual = 99462, PowerBuff = 99461, Razor = 100029,
    CloudVisual = 99426, Burnout = 99432, Spark = 99921, Ignited = 99922,
    Ignition = 99919, FullPower = 99925, ZeroRegen = 99905,
    BrushfireCast = 98868, BrushfireVisual = 98884, Fieroblast = 101223, FireItUp = 100093,
    Imprinted = 99389, Satiated = 99359, Hungry = 99361, Tantrum = 99362,
    GushingWound = 99308, LavaSpew = 99335, EggExplosion = 99943,
    VortexVisual = 99793, TornadoVisual = 99817, HarshWinds = 100640,
    BlazingShield = 101484, Cataclysm = 102111, Ritual = 99199,
    MeteorImpact = 99558, MeteorVisual = 99215, BoulderVisual = 99265, VolcanicFire = 98462,
    MotherVisual = 99734, FirehawkForm = 99550, RemoveFirehawkForm = 99924,
    Berserk = 26662, FallSafety = 130
};
enum Data : uint32
{
    RoleQuery = Intro::RoleQuery, AddRole = 0xA174, PhaseQuery = 0xA175,
    OwnedByBoss = 0xA176, Side = 0xA177, Lane = 0xA178, OrbitIndex = 0xA179,
    SmallMeteor = 0xA17A, WormConsumed = 0xA17B, Claimed = 0xA17C,
    ImprintTarget = 0xA17D, RetryTarget = 0xA17E, RingClaim = 0xA17F
};
enum Actions : int32 { ConsumeWorm = 1, ShieldOn = 2, ShieldOff = 3, Leave = 4, Restart = 5, ClaimFeather = 6 };
enum class Phase : uint32 { Ready, Arrival, Air, StormWarning, Storm, Tornadoes, Landing, Burnout, Ignited, Dead };
enum Events : uint32
{
    EvVortex = 1, EvRings, EvWormCheck, EvLowPass, EvStormCast, EvStormEnd,
    EvTornadoSpawn, EvLanding, EvClawshapers, EvFullPower, EvRemoveFlight,
    EvMother0 = 20, EvMother1, EvMother2,
    EvInitiate0 = 30, EvInitiate1, EvInitiate2, EvInitiate3, EvInitiate4, EvInitiate5,
    EvHerald0 = 40, EvHerald1, EvHerald2, EvHerald3, EvHerald4, EvHerald5,
    EvStorm0 = 50, EvStorm1
};
enum Points : uint32 { ArrivalPoint = 5253100, FlightPoint, SweepStart, SweepEnd, StormPoint, TornadoPoint, LandingPoint, AddPoint };
inline Position const Center = { M::CenterX, M::CenterY, M::GroundZ, 0.0f };
inline Position const StormPosition = { 25.0f, -276.10f, 68.0f, M::Pi };
inline std::array<Position, 7> const FlightPath = {{
    {9.6f,-310.3f,M::FlightZ,0}, {-47.6f,-352.1f,M::FlightZ,0},
    {-90.9f,-318.5f,M::FlightZ,0}, {-81.5f,-284.8f,M::FlightZ,0},
    {-61.7f,-216.6f,M::FlightZ,0}, {18.9f,-230.8f,M::FlightZ,0},
    {35.0f,-270.0f,M::FlightZ,0}
}};
inline std::array<Position, 4> const WormPositions = {{
    {-24.18f,-311.19f,53.12f,1.0f}, {-75.95f,-296.17f,55.57f,4.0f},
    {-71.02f,-255.20f,55.80f,0.2f}, {-17.18f,-257.64f,55.15f,2.0f}
}};
inline std::array<Position, 4> const InitiatePositions = {{
    {-17.45f,-260.86f,55.1f,3.7f}, {-38.51f,-320.45f,54.0f,1.67f},
    {-67.34f,-304.72f,55.4f,0.94f}, {-71.76f,-256.38f,55.9f,5.72f}
}};
inline std::array<Position, 2> const EggPositions = {{ {-28.71f,-280.05f,53.8f,0}, {-48.13f,-307.21f,54.8f,0} }};
inline std::array<Position, 11> const GatePositions = {{
    {5.38f,-336.38f,51.63f,0}, {9.48f,-331.56f,51.39f,0}, {16.25f,-323.36f,51.45f,0},
    {19.87f,-320.85f,51.96f,0}, {22.06f,-315.53f,51.96f,0}, {28.06f,-307.90f,51.96f,0},
    {32.53f,-300.60f,51.97f,0}, {-103.03f,-294.84f,56.16f,0}, {-103.87f,-286.84f,56.51f,0},
    {-103.59f,-280.86f,56.53f,0}, {-104.59f,-274.39f,56.53f,0}
}};
inline M::Point PointOf(Position const& p) { return {p.GetPositionX(),p.GetPositionY(),p.GetPositionZ()}; }
inline bool InArena(WorldObject const* object) { return object && M::InArena(PointOf(object->GetPosition())); }
inline bool Eligible(Creature const* source, Player const* p, bool ground = false)
{
    return p && p->IsInWorld() && p->IsAlive() && !p->IsGameMaster() && InArena(p)
        && p->GetMap() == source->GetMap() && source->IsInPhase(p)
        && (!ground || (p->GetPositionZ() < 75.0f && !p->HasAura(Wings)));
}
inline Player* PickPlayer(Creature* source, bool nearest = false, bool ground = false)
{
    std::vector<Player*> candidates;
    for (auto const& r : source->GetMap()->GetPlayers())
        if (Player* p = r.GetSource())
            if (Eligible(source, p, ground))
                candidates.push_back(p);
    if (candidates.empty())
        return nullptr;
    if (!nearest)
        return candidates[urand(0, uint32(candidates.size()-1))];
    return *std::min_element(candidates.begin(), candidates.end(), [source](Player* a, Player* b)
        { return source->GetExactDist(a) < source->GetExactDist(b); });
}
inline uint32 DifficultySpell(WorldObject const* source, uint32 id) { return sSpellMgr->GetSpellIdForDifficulty(id, source); }
inline void RemoveSpell(Unit* unit, uint32 id)
{
    unit->RemoveAurasDueToSpell(id);
    uint32 const actual = DifficultySpell(unit,id);
    if (actual != id)
        unit->RemoveAurasDueToSpell(actual);
}
inline uint32 ClassFeather(uint8 classId)
{
    switch (classId)
    {
        case CLASS_WARRIOR: return 98762; case CLASS_PALADIN: return 98769;
        case CLASS_HUNTER: return 98768; case CLASS_ROGUE: return 98767;
        case CLASS_PRIEST: return 98765; case CLASS_DEATH_KNIGHT: return 98771;
        case CLASS_SHAMAN: return 98770; case CLASS_MAGE: return 98761;
        case CLASS_WARLOCK: return 98764; case CLASS_DRUID: return 98766;
        default: return 0;
    }
}
inline void ClearFeathers(Player* p, bool safeFall)
{
    bool const wasFlying = p->HasAura(Wings) || p->HasAura(WingsLaunch);
    if (!wasFlying && !p->HasAura(FeatherBuff) && !p->HasAura(FeatherBar)
        && (!ClassFeather(p->getClass()) || !p->HasAura(ClassFeather(p->getClass())))) return;
    for (uint32 id : {uint32(WingsLaunch),uint32(Wings),uint32(FeatherBuff),uint32(FeatherBar),
        98762u,98769u,98768u,98767u,98765u,98771u,98770u,98761u,98764u,98766u})
        p->RemoveAurasDueToSpell(id);
    p->SetPower(POWER_ALTERNATE_POWER, 0);
    // Bounded transition safety, not permanent flight, GM flags or a teleport.
    if (safeFall && wasFlying && p->IsAlive() && InArena(p) && !p->HasAura(FallSafety))
        if (Aura* aura = p->AddAura(FallSafety,p))
        {
            aura->SetMaxDuration(10000);
            aura->SetDuration(10000);
        }
}
inline void ClearEncounterAuras(Player* p)
{
    // Explicit families survive logout/login or leaving to a map whose
    // difficulty resolver differs. Never remove unrelated class auras.
    for (uint32 id : {uint32(PowerBuff),uint32(Razor),uint32(Imprinted),100359u,
        uint32(GushingWound),100718u,100719u,100720u,
        uint32(BlazingClawDamage),101729u,101730u,101731u,uint32(HarshWinds),
        uint32(Fieroblast),101294u,101295u,101296u,uint32(OpeningFirestorm)})
        RemoveSpell(p,id);
}
inline void Announce(Creature* actor, uint8 group, char const* text)
{
    if (sCreatureTextMgr->TextExist(actor->GetEntry(),group))
        sCreatureTextMgr->SendChat(actor,group,nullptr,CHAT_MSG_RAID_BOSS_EMOTE,LANG_UNIVERSAL,TEXT_RANGE_MAP);
    else actor->TextEmote(text,nullptr,true);
}
inline void SetFlying(Creature* actor, bool flying)
{
    actor->SetCanFly(flying);
    actor->SetDisableGravity(flying);
}
inline void Passive(Creature* actor, bool selectable = false)
{
    actor->SetReactState(REACT_PASSIVE);
    actor->SetFlag(UNIT_FIELD_FLAGS, Intro::ProtectedFlags | (selectable ? 0u : uint32(UNIT_FLAG_NOT_SELECTABLE)));
}
inline void EnsureHostileFaction(Creature* actor)
{
    if (!actor) return;
    CreatureTemplate const* baseTemplate = sObjectMgr->GetCreatureTemplate(actor->GetEntry());
    uint32 const current = actor->GetFaction();
    if (current == 35 || current == 0)
    {
        uint32 const fallback = (baseTemplate && baseTemplate->faction && baseTemplate->faction != 35)
            ? baseTemplate->faction : 14u;
        actor->SetFaction(fallback);
    }
}
inline void Attackable(Creature* actor)
{
    EnsureHostileFaction(actor);
    actor->RemoveFlag(UNIT_FIELD_FLAGS, Intro::ProtectedFlags | UNIT_FLAG_NOT_SELECTABLE);
}
inline void Uncontrollable(Creature* actor)
{
    actor->ApplySpellImmune(0,IMMUNITY_EFFECT,SPELL_EFFECT_KNOCK_BACK,true);
    for (uint32 mechanic : {uint32(MECHANIC_CHARM),uint32(MECHANIC_FEAR),uint32(MECHANIC_ROOT),
        uint32(MECHANIC_STUN),uint32(MECHANIC_POLYMORPH),uint32(MECHANIC_SLEEP),uint32(MECHANIC_GRIP)})
        actor->ApplySpellImmune(0,IMMUNITY_MECHANIC,mechanic,true);
}
inline bool AddEntry(uint32 entry)
{
    switch (entry)
    {
        case Feather: case PowerRing: case Cloud: case Worm: case Mother: case Egg: case Hatchling:
        case Initiate: case Brushfire: case Clawshaper: case Vortex: case Tornado: case Herald: case Meteor: return true;
        default: return false;
    }
}
inline Creature* FindBoss(WorldObject const* source)
{
    InstanceScript* instance = source ? source->GetInstanceScript() : nullptr;
    Creature* boss = instance ? instance->GetCreature(DATA_ALYSRAZOR) : nullptr;
    return boss && boss->AI() && boss->AI()->GetData(RoleQuery) == Intro::CombatRole ? boss : nullptr;
}
inline bool HookReady(WorldObject const* source, uint32 id, char const* name)
{
    uint32 const script = sObjectMgr->GetScriptId(name);
    if (!script) return false;
    uint32 const diffSpell = DifficultySpell(source,id);
    auto range = sObjectMgr->GetSpellScriptsBounds(diffSpell);
    if (range.first == range.second)
    {
        uint32 const baseSpell = sSpellMgr->GetSpellIdForDifficulty(diffSpell,REGULAR_DIFFICULTY);
        if (baseSpell != diffSpell)
            range = sObjectMgr->GetSpellScriptsBounds(baseSpell);
        if (range.first == range.second && id != diffSpell && id != baseSpell)
            range = sObjectMgr->GetSpellScriptsBounds(id);
    }
    for (auto it = range.first; it != range.second; ++it)
        if (it->second.first == script && it->second.second)
            return true;
    return false;
}

struct boss_alysrazor_combat : public BossAI
{
    friend struct npc_alysrazor_combat_add;
    explicit boss_alysrazor_combat(Creature* actor) : BossAI(actor, DATA_ALYSRAZOR) { }
    Phase phase = Phase::Ready;
    bool running = false;
    ObjectGuid controller;
    std::vector<ObjectGuid> rocks;
    uint32 movePoint = 0, moveWatch = 0;
    Position moveDestination;
    uint32 poll = 500, noPlayers = M::NoPlayersGrace, retry = 0, berserk = 900000;
    uint32 powerWatch = 0, lastPower = 0, airRingWaves = 0;
    uint8 flightIndex = 0, wormBatches = 0, airCycles = 0, normalPasses = 0, sweepFeathers = 0;
    bool firstAir = true, sweeping = false, cleaning = false;
    ObjectGuid restartPlayer;
    // RC1.1 diagnostic: no dependence on the server's logger routing.
    ObjectGuid diagnosticPlayer;
    std::string resetCause;
    std::vector<std::string> startupIssues;

    static char const* PhaseName(Phase value)
    {
        switch (value)
        {
            case Phase::Ready: return "Ready"; case Phase::Arrival: return "Arrival";
            case Phase::Air: return "Air"; case Phase::StormWarning: return "StormWarning";
            case Phase::Storm: return "Storm"; case Phase::Tornadoes: return "Tornadoes";
            case Phase::Landing: return "Landing"; case Phase::Burnout: return "Burnout";
            case Phase::Ignited: return "Ignited"; case Phase::Dead: return "Dead";
        }
        return "Unknown";
    }
    static char const* EvadeName(EvadeReason why)
    {
        switch (why)
        {
            case EVADE_REASON_NO_HOSTILES: return "NO_HOSTILES";
            case EVADE_REASON_BOUNDARY: return "BOUNDARY";
            case EVADE_REASON_NO_PATH: return "NO_PATH";
            case EVADE_REASON_SEQUENCE_BREAK: return "SEQUENCE_BREAK";
            case EVADE_REASON_OTHER: return "OTHER";
        }
        return "UNKNOWN";
    }
    bool DiagnosticRecipient(Player* p) const
    {
        if (!p || !p->IsInWorld() || !p->GetSession() || p->GetMap() != me->GetMap())
            return false;
        // Keep the initiator informed even if death/phasing caused eligibility
        // to be lost. Other encounters get no global/world chat broadcast.
        if (p->GetGUID() == diagnosticPlayer) return true;
        if (!me->IsInPhase(p)) return false;
        if (InArena(p)) return true;
        Creature* intro = ObjectAccessor::GetCreature(*me,controller);
        return intro && p->GetExactDist(&intro->GetHomePosition()) <= Intro::AudienceRadius;
    }
    void Diagnostic(std::string const& text) const
    {
        for (auto const& reference : me->GetMap()->GetPlayers())
            if (Player* p = reference.GetSource())
                if (DiagnosticRecipient(p)) ChatHandler(p->GetSession()).SendSysMessage(text.c_str(),true);
    }
    void ReportReset(EvadeReason why) const
    {
        unsigned eligible = 0, present = 0;
        for (auto const& reference : me->GetMap()->GetPlayers())
            if (Player* p = reference.GetSource())
                if (p->IsInWorld()) { ++present; if (Eligible(me,p)) ++eligible; }
        std::ostringstream line;
        line << "[ALYS RC1.1] RESET cause=" << (resetCause.empty() ? "core_or_unspecified" : resetCause)
             << " evade=" << EvadeName(why) << " phase=" << PhaseName(phase)
             << " mode=" << (me->GetMap()->Is25ManRaid() ? "25" : "10") << (IsHeroic() ? "H" : "N")
             << " running=" << running << " players=" << eligible << '/' << present
             << " energy=" << me->GetPower(POWER_MANA);
        Diagnostic(line.str());
        TC_LOG_ERROR("scripts","%s",line.str().c_str());
        line.str(""); line.clear();
        line << "[ALYS RC1.1] POSITION=" << me->GetPositionX() << ',' << me->GetPositionY() << ',' << me->GetPositionZ()
             << " point=" << movePoint << " watchdog_ms=" << moveWatch;
        if (movePoint)
            line << " destination=" << moveDestination.GetPositionX() << ',' << moveDestination.GetPositionY() << ',' << moveDestination.GetPositionZ();
        Diagnostic(line.str());
        TC_LOG_ERROR("scripts","%s",line.str().c_str());
        if (why == EVADE_REASON_NO_HOSTILES)
            for (auto const& reference : me->GetMap()->GetPlayers())
                if (Player* p = reference.GetSource())
                    if (DiagnosticRecipient(p))
                    {
                        std::ostringstream self;
                        self << "[ALYS RC1.1] SELF alive=" << p->IsAlive() << " gm=" << p->IsGameMaster()
                             << " arena=" << InArena(p) << " same_phase=" << me->IsInPhase(p)
                             << " position=" << p->GetPositionX() << ',' << p->GetPositionY() << ',' << p->GetPositionZ();
                        ChatHandler(p->GetSession()).SendSysMessage(self.str().c_str(),true);
                    }
        // Report every failed startup check in one attempt, not just the first.
        for (std::string const& issue : startupIssues)
        {
            std::string const text = "[ALYS RC1.1] CHECK " + issue;
            Diagnostic(text);
            TC_LOG_ERROR("scripts","%s",text.c_str());
        }
    }
    void Abort(EvadeReason why, std::string const& cause)
    {
        if (phase == Phase::Dead || cleaning) return;
        resetCause = cause;
        EnterEvadeMode(why);
    }

    uint32 GetData(uint32 id) const override
    {
        if (id == RoleQuery) return Intro::CombatRole;
        if (id == PhaseQuery) return uint32(phase);
        return 0;
    }
    void JustAppeared() override { }
    void MoveInLineOfSight(Unit*) override { }
    void AttackStart(Unit* target) override
    {
        if (phase == Phase::Ignited)
            BossAI::AttackStart(target);
    }
    void DamageTaken(Unit*, uint32& damage) override
    {
        if (!running)
            damage = 0;
    }
    void StopFlight()
    {
        movePoint = moveWatch = 0;
        me->StopMoving();
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
    }
    void Move(uint32 point, Position const& destination, float speed)
    {
        StopFlight();
        moveDestination = destination;
        movePoint = point;
        moveWatch = M::FlightWatchdog;
        me->GetMotionMaster()->MovePoint(point,destination,false,speed);
    }
    void CleanupPlayers(bool all)
    {
        for (auto const& reference : me->GetMap()->GetPlayers())
            if (Player* p = reference.GetSource())
            {
                // Encounter spell IDs only. No blanket remove-all-auras/combat reset.
                if (all) ClearFeathers(p,true);
                else if (p->HasAura(Wings) || p->HasAura(WingsLaunch) || p->GetAuraCount(FeatherBuff) >= 3)
                    ClearFeathers(p,false); // ground healers retain their one/two feathers
                if (all) ClearEncounterAuras(p);
            }
    }
    void DeleteRocks()
    {
        for (ObjectGuid const& guid : rocks)
            if (GameObject* go = ObjectAccessor::GetGameObject(*me,guid))
                go->Delete();
        rocks.clear();
    }
    void Cleanup()
    {
        cleaning = true;
        events.Reset();
        DeleteRocks();
        summons.DespawnAll();
        CleanupPlayers(true);
        cleaning = false;
    }
    void Reset() override
    {
        resetCause.clear();
        startupIssues.clear();
        diagnosticPlayer.Clear();
        running = false;
        phase = Phase::Ready;
        StopFlight();
        Cleanup();
        _Reset();
        Uncontrollable(me);
        me->SetPowerType(POWER_MANA);
        me->SetMaxPower(POWER_MANA,100);
        me->SetPower(POWER_MANA,100);
        EnsureHostileFaction(me);
        me->SetReactState(REACT_PASSIVE);
        Passive(me);
        sweepFeathers = 0;
        SetCombatMovement(false);
        SetFlying(me,true);
        me->SetVisible(true);
        noPlayers = M::NoPlayersGrace;
        retry = 0;
        berserk = 900000;
        sweeping = false;
        firstAir = true;
        if (instance)
            instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE,me);
    }
    bool ContractsReady()
    {
        startupIssues.clear();
        for (uint32 id : {uint32(OpeningFirestorm),uint32(HeroicFirestorm),uint32(Molting),uint32(BlazingClaw),
            uint32(FeatherBuff),uint32(FeatherBar),uint32(Wings),uint32(WingsLaunch),uint32(PowerVisual),uint32(PowerBuff),
            uint32(Razor),uint32(CloudVisual),uint32(Burnout),uint32(Spark),uint32(Ignited),uint32(Ignition),uint32(FullPower),
            uint32(ZeroRegen),99433u,99565u,99923u,99550u,99924u,99734u,99199u,
            98762u,98769u,98768u,98767u,98765u,98771u,98770u,98761u,98764u,98766u,uint32(BrushfireCast),uint32(BrushfireVisual),uint32(Fieroblast),uint32(FireItUp),
            uint32(Imprinted),uint32(Satiated),uint32(Hungry),uint32(Tantrum),uint32(GushingWound),uint32(LavaSpew),
            uint32(EggExplosion),uint32(VortexVisual),uint32(TornadoVisual),uint32(HarshWinds),uint32(BlazingShield),
            uint32(Cataclysm),uint32(MeteorImpact),uint32(MeteorVisual),uint32(BoulderVisual),uint32(VolcanicFire),uint32(Berserk),uint32(FallSafety)})
            if (!sSpellMgr->GetSpellInfo(id) || !sSpellMgr->GetSpellInfo(DifficultySpell(me,id)))
            {
                startupIssues.push_back("SPELL_MISSING base=" + std::to_string(id)
                    + " difficulty=" + std::to_string(DifficultySpell(me,id)));
            }
        uint32 const addScript = sObjectMgr->GetScriptId("npc_alysrazor_combat_add");
        if (!addScript) startupIssues.push_back("SCRIPT_ID_MISSING npc_alysrazor_combat_add");
        for (uint32 id : {uint32(Feather),uint32(PowerRing),uint32(Cloud),uint32(Worm),uint32(Mother),uint32(Egg),
            uint32(Hatchling),uint32(Initiate),uint32(Brushfire),uint32(Clawshaper),uint32(Vortex),uint32(Tornado),
            uint32(Herald),uint32(Meteor),uint32(Volcano)})
        {
            CreatureTemplate const* ct = sObjectMgr->GetCreatureTemplate(id);
            if (!ct || (id == Volcano ? (ct->ScriptID != 0 || !ct->AIName.empty())
                : ct->ScriptID != addScript))
            {
                startupIssues.push_back("ADD_BINDING entry=" + std::to_string(id)
                    + " actualScriptId=" + (ct ? std::to_string(ct->ScriptID) : "MISSING_TEMPLATE")
                    + " expectedScriptId=" + std::to_string(id == Volcano ? 0u : addScript)
                    + " AIName=" + (ct ? ct->AIName : "MISSING_TEMPLATE"));
            }
        }
        if (!sObjectMgr->GetGameObjectTemplate(MeteorRock))
            startupIssues.push_back("GO_TEMPLATE_MISSING entry=" + std::to_string(MeteorRock));
        for (auto const& hook : std::array<std::pair<uint32,char const*>,10>{{
            {HeroicFirestormDamage,"spell_alys_combat_firestorm"}, {Molting,"spell_alys_combat_molting"},
            {PowerBuff,"spell_alys_combat_power"}, {GushingWound,"spell_alys_combat_wound"},
            {BrushfireCast,"spell_alys_combat_brushfire"}, {Cataclysm,"spell_alys_combat_cataclysm"},
            {Fieroblast,"spell_alysrazor_fieroblast"}, {Burnout,"spell_alys_combat_burnout"},
            {FeatherBuff,"spell_alys_combat_feather_cleanup"}, {Wings,"spell_alys_combat_wings_cleanup"}}})
            if (!HookReady(me,hook.first,hook.second))
            {
                startupIssues.push_back("HOOK_MISSING_OR_DISABLED spell=" + std::to_string(DifficultySpell(me,hook.first))
                    + " base=" + std::to_string(hook.first) + " script=" + hook.second);
            }
        for (uint32 id : {98463u,99558u,99274u,99275u,99427u,99336u,99816u,99794u,98885u})
            if (!HookReady(me,id,"spell_alys_combat_hazard_targets"))
            {
                startupIssues.push_back("HOOK_MISSING_OR_DISABLED spell=" + std::to_string(DifficultySpell(me,id))
                    + " base=" + std::to_string(id) + " script=spell_alys_combat_hazard_targets");
            }
        return startupIssues.empty();
    }
    void IsSummonedBy(Unit* summoner) override
    {
        Creature* owner = summoner ? summoner->ToCreature() : nullptr;
        if (!owner || owner->GetEntry() != Intro::StaghelmEntry || !owner->AI()
            || owner->AI()->GetData(RoleQuery) != Intro::StaghelmRole || !instance
            || instance->GetBossState(DATA_ALYSRAZOR) == DONE)
        {
            me->DespawnOrUnsummon();
            return;
        }
        EnsureHostileFaction(me);
        controller = owner->GetGUID();
        if (Player* p = PickPlayer(me,true)) diagnosticPlayer = p->GetGUID();
        me->setActive(true);
        phase = Phase::Arrival;
        Intro::SayLine(me,240,"I serve a new master now, mortals!",24426);
        Position p = Center;
        p.m_positionZ = 70.0f;
        Move(ArrivalPoint,p,24.0f);
        Diagnostic("[ALYS RC1.1] ARRIVEE initiale lancee. Version de diagnostic active.");
    }
    void SetGUID(ObjectGuid const& guid, int32 id) override
    {
        if (id == RetryTarget) restartPlayer = guid;
    }
    void DoAction(int32 action) override
    {
        if (action != Restart || phase != Phase::Ready || running || retry)
            return;
        if (Player* p = ObjectAccessor::GetPlayer(*me,restartPlayer))
            if (Eligible(me,p) && !p->IsInCombat())
            {
                phase = Phase::Arrival;
                diagnosticPlayer = p->GetGUID();
                // Configure the hidden actor first. Do not reveal its old
                // grounded reset position before teleport/flight packets.
                me->SetVisible(false);
                SetFlying(me,true);
                me->NearTeleportTo(Intro::EmergencePosition);
                Position pnt = Center;
                pnt.m_positionZ = 70.0f;
                Move(ArrivalPoint,pnt,24.0f);
                summons.DespawnEntry(Feather);
                me->SetVisible(true); // RC1.1: reveal only after retry preparation
                Diagnostic("[ALYS RC1.1] RELANCE preparee : position et vol avant affichage.");
            }
        restartPlayer.Clear();
    }
    void Begin(Player* player)
    {
        if (!player || running || !instance || instance->GetBossState(DATA_ALYSRAZOR) == DONE)
            return;
        diagnosticPlayer = player->GetGUID();
        if (!ContractsReady())
        {
            Abort(EVADE_REASON_OTHER,"startup_contracts");
            return;
        }
        Attackable(me);
        me->EngageWithTarget(player); // invokes the fork's JustEngagedWith, not obsolete EnterCombat.
    }
    void JustEngagedWith(Unit* who) override
    {
        if (running || phase != Phase::Arrival || !who)
            return;
        running = true;
        _JustEngagedWith(who);
        if (!running || !instance || instance->GetBossState(DATA_ALYSRAZOR) != IN_PROGRESS)
            return;
        Diagnostic("[ALYS RC1.1] COMBAT engage. Ouverture Firestorm puis calendrier aerien.");
        CleanupPlayers(true);
        instance->SendEncounterUnit(ENCOUNTER_FRAME_ENGAGE,me);
        me->CastSpell(me,ZeroRegen,true);
        me->SetPower(POWER_MANA,100);
        me->CastSpell(me,OpeningFirestorm,true);
        for (Position const& p : GatePositions)
            if (!Spawn(Volcano,p)) return;
        berserk = 900000;
        airCycles = 0;
        StartAir(true);
    }
    void JustSummoned(Creature* summon) override
    {
        // Deliberately no BossAI::JustSummoned: passive hazards must NOT engage
        // the raid before their IsSummonedBy has configured their role.
        summons.Summon(summon);
    }
    Creature* Spawn(uint32 entry, Position const& p, uint32 lifetime = 0)
    {
        if (!running && (phase != Phase::Ready || entry != Feather)) return nullptr;
        Creature* summon = me->SummonCreature(entry,p,lifetime ? TEMPSUMMON_TIMED_DESPAWN : TEMPSUMMON_MANUAL_DESPAWN,lifetime);
        if (summon && entry == Volcano)
        {
            // 53158 also has static scenery spawns. Do NOT rebind its template.
            Passive(summon);
            summon->CastSpell(summon,VolcanicFire,true);
            return summon;
        }
        if (summon && (!summon->AI() || summon->AI()->GetData(RoleQuery) != AddRole))
        {
            summon->DespawnOrUnsummon();
            summon = nullptr;
        }
        if (!summon)
        {
            TC_LOG_ERROR("scripts","Alysrazor Combat RC1: failed add %u; check templates/bindings.",entry);
            if (running) Abort(EVADE_REASON_OTHER,"add_spawn_failed entry=" + std::to_string(entry));
        }
        return summon;
    }
    void EnterEvadeMode(EvadeReason why) override
    {
        if (phase == Phase::Dead || cleaning)
            return;
        ReportReset(why); // snapshot BEFORE Ready/teleport erase the failing state
        resetCause.clear();
        startupIssues.clear();
        running = false; // latch BEFORE despawns/cancelled casts can callback
        phase = Phase::Ready;
        me->SetVisible(false); // RC1.1: hide BEFORE grounded reset teleport
        StopFlight();
        _EnterEvadeMode(why);
        Cleanup();
        _Reset();
        if (instance && instance->GetBossState(DATA_ALYSRAZOR) != DONE)
            instance->SetBossState(DATA_ALYSRAZOR,FAIL);
        if (instance) instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE,me);
        me->InterruptNonMeleeSpells(true);
        me->RemoveAllAuras(); // boss only; never players
        me->SetFullHealth();
        me->ResetPlayerDamageReq();
        me->SetPower(POWER_MANA,100);
        me->NearTeleportTo(Center);
        Passive(me);
        SetFlying(me,false);
        SetCombatMovement(false);
        me->setActive(true);
        retry = 2000; // allow queued UnSummon removals before replacement feather
        noPlayers = M::NoPlayersGrace;
        firstAir = true;
        sweeping = false;
        sweepFeathers = 0;
    }
    void DropFeathers(unsigned count, bool alongBoss)
    {
        if (alongBoss) sweepFeathers = uint8(std::min<unsigned>(255u, unsigned(sweepFeathers) + count));
        for (unsigned i = 0; i < count; ++i)
        {
            if (!running) return;
            Position p = alongBoss ? me->GetPosition() : Center;
            float const angle = float(i) * 2.399963f;
            float const radius = alongBoss ? 2.0f : 4.0f + 0.7f * float(i % 8);
            p.m_positionX += std::cos(angle)*radius;
            p.m_positionY += std::sin(angle)*radius;
            p.m_positionZ = GroundHeight(p);
            Spawn(Feather,p,35000);
        }
    }
    float GroundHeight(Position const& p) const
    {
        float const z = me->GetMap()->GetHeight(me->GetPhaseShift(),p.GetPositionX(),p.GetPositionY(),70.0f,true,40.0f);
        return std::isfinite(z) && z >= 48.0f && z <= 65.0f ? z + 0.1f : M::GroundZ;
    }
    void FlyNext()
    {
        if (phase != Phase::Air || sweeping)
            return;
        Move(FlightPoint,FlightPath[flightIndex++ % FlightPath.size()],18.0f);
    }
    void StartAir(bool first)
    {
        if (!running) return;
        phase = Phase::Air;
        ++airCycles;
        firstAir = first;
        sweeping = false;
        wormBatches = 0;
        airRingWaves = 0;
        normalPasses = 0;
        events.Reset();
        SetCombatMovement(false);
        me->AttackStop();
        me->SetReactState(REACT_PASSIVE);
        SetFlying(me,true);
        me->SetPower(POWER_MANA,100);
        events.ScheduleEvent(EvVortex,M::AirDuration(IsHeroic(),first));
        events.ScheduleEvent(EvRings,10000);
        events.ScheduleEvent(EvWormCheck,1000);
        auto hatch = M::HatchTimes(IsHeroic(),first);
        for (unsigned i = 0; i < hatch.size(); ++i)
            if (hatch[i]) events.ScheduleEvent(EvMother0+i,hatch[i]-16000);
        auto initiate = M::InitiateTimes(IsHeroic(),first);
        for (unsigned i = 0; i < initiate.size(); ++i)
            events.ScheduleEvent(EvInitiate0+i,initiate[i]);
        if (IsHeroic())
        {
            auto storm = M::StormTimes(first);
            for (unsigned i = 0; i < storm.size(); ++i)
                events.ScheduleEvent(EvStorm0+i,storm[i]-6000);
            auto herald = M::HeraldTimes(first);
            for (unsigned i = 0; i < herald.size(); ++i)
                events.ScheduleEvent(EvHerald0+i,herald[i]);
            DropFeathers(M::FeatherCount(me->GetMap()->Is25ManRaid()),false);
        }
        else
        {
            events.ScheduleEvent(EvLowPass,first ? 1000 : 60000);
            if (!first) DropFeathers(M::FeatherCount(me->GetMap()->Is25ManRaid()),false);
        }
        flightIndex = 0;
        FlyNext();
    }
    void StartTornadoes()
    {
        phase = Phase::Tornadoes;
        sweeping = false;
        events.Reset();
        StopFlight();
        RemoveSpell(me,Molting);
        RemoveSpell(me,BlazingClaw);
        DeleteRocks();
        for (uint32 e : {uint32(Feather),uint32(PowerRing),uint32(Cloud),uint32(Mother),uint32(Egg),uint32(Worm),uint32(Herald),uint32(Meteor)})
            summons.DespawnEntry(e);
        events.ScheduleEvent(EvRemoveFlight,5000);
        events.ScheduleEvent(EvRings,4000);
        Intro::SayLine(me,241,"These skies are MINE!",24434);
        Announce(me,247,"The harsh winds form a |Hspell:99794|h[Fiery Vortex]|h!");
        if (!Spawn(Vortex,Center)) return;
        Position p = Center;
        p.m_positionZ = 100.0f;
        Move(TornadoPoint,p,25.0f);
        events.ScheduleEvent(EvTornadoSpawn,M::TornadoWindup);
        events.ScheduleEvent(EvLanding,M::TornadoDuration);
    }
    void StartBurnout()
    {
        phase = Phase::Burnout;
        SetFlying(me,false);
        StopFlight();
        me->SetPower(POWER_MANA,0);
        me->CastSpell(me,Burnout,true);
        Announce(me,248,"Alysrazor's fire |Hspell:99432|h[Burns Out]|h!");
        me->CastSpell(me,Spark,true);
        Intro::SayLine(me,242,"Fire...fire...",24436);
        powerWatch = 35000;
        lastPower = 0;
        events.ScheduleEvent(EvClawshapers,4000);
    }
    void StartIgnited()
    {
        phase = Phase::Ignited;
        me->SetPower(POWER_MANA,50);
        RemoveSpell(me,Burnout);
        RemoveSpell(me,Spark);
        RemoveSpell(me,Ignition);
        me->CastSpell(me,Ignited,true);
        Intro::SayLine(me,246,"Reborn in flame!",24437);
        Announce(me,249,"Alysrazor's fiery core |Hspell:99922|h[Re-Ignites]|h!");
        me->CastSpell(me,BlazingClaw,true);
        std::vector<ObjectGuid> copy(summons.begin(),summons.end());
        for (auto const& guid : copy)
            if (Creature* add = ObjectAccessor::GetCreature(*me,guid))
                if (add->GetEntry() == Clawshaper && add->AI()) add->AI()->DoAction(Leave);
        SetCombatMovement(true);
        me->SetReactState(REACT_AGGRESSIVE);
        if (Unit* victim = me->GetThreatManager().GetCurrentVictim()) AttackStart(victim);
        else if (Player* p = PickPlayer(me,true,true)) AttackStart(p);
        powerWatch = 15000;
        lastPower = 50;
    }
    bool IsSheltered(Unit const* target) const
    {
        if (phase != Phase::Storm || !target || !InArena(target))
            return false;
        for (auto const& guid : rocks)
            if (GameObject* go = ObjectAccessor::GetGameObject(*me,guid))
                if (M::Sheltered(PointOf(me->GetPosition()),PointOf(target->GetPosition()),PointOf(go->GetPosition())))
                    return true;
        return false;
    }
    void LeaveRock(Position const& at)
    {
        if (!running || (phase != Phase::Air && phase != Phase::StormWarning && phase != Phase::Storm))
            return;
        Position p = at;
        p.m_positionZ = GroundHeight(p);
        // Owner is the boss, not a corpse about to despawn. Track exact GUIDs.
        if (GameObject* go = me->SummonGameObject(MeteorRock,p,QuaternionData(),300))
            rocks.push_back(go->GetGUID());
        else
        {
            TC_LOG_ERROR("scripts","Alysrazor Combat RC1: meteor cover GO 208966 unavailable; reset rather than unblockable Firestorm.");
            Abort(EVADE_REASON_OTHER,"meteor_cover_summon_failed entry=208966");
        }
    }
    void MovementInform(uint32 type, uint32 point) override
    {
        if (type != POINT_MOTION_TYPE || !movePoint || point != movePoint || me->GetExactDist(&moveDestination) > 3.0f)
            return;
        movePoint = moveWatch = 0;
        switch (point)
        {
            case ArrivalPoint:
                if (phase == Phase::Arrival)
                {
                    if (Player* p = PickPlayer(me,true)) Begin(p);
                    else Abort(EVADE_REASON_NO_HOSTILES,"no_eligible_player_at_arrival");
                }
                break;
            case FlightPoint: FlyNext(); break;
            case SweepStart:
                if (phase == Phase::Air && sweeping)
                {
                    sweepFeathers = 0;
                    me->CastSpell(me,Molting,true);
                    me->CastSpell(me,BlazingClaw,true);
                    Move(SweepEnd,Position{-81.54f,-284.82f,61.0f,3.12f},10.3f);
                }
                break;
            case SweepEnd:
            {
                unsigned const expected = M::FeatherCount(me->GetMap()->Is25ManRaid());
                if (sweepFeathers < expected)
                    DropFeathers(expected - sweepFeathers,true);
                sweeping = false;
                RemoveSpell(me,Molting);
                RemoveSpell(me,BlazingClaw);
                FlyNext();
                break;
            }
            case StormPoint: me->SetFacingToPoint(Center); break;
            case LandingPoint:
                if (phase == Phase::Landing) StartBurnout();
                break;
            default: break;
        }
    }
    unsigned LivingWorms() const
    {
        unsigned count = 0;
        for (auto const& guid : summons)
            if (Creature* add = ObjectAccessor::GetCreature(*me,guid))
                if (add->GetEntry() == Worm && add->IsAlive() && add->AI() && !add->AI()->GetData(Claimed)) ++count;
        return count;
    }
    void ExecuteEvent(uint32 id) override
    {
        if (id >= EvMother0 && id <= EvMother2)
        {
            if (phase == Phase::StormWarning || phase == Phase::Storm)
            {
                events.ScheduleEvent(id,1000); // do not lose a hatchling wave on the last Firestorm tick
                return;
            }
            if (phase != Phase::Air) return;
            // Each heroic wave has four worms; normal has a second batch only
            // after all four initial worms were consumed. Never infinite food.
            if (IsHeroic()) summons.DespawnEntry(Worm);
            for (Position const& p : WormPositions) Spawn(Worm,p);
            ++wormBatches;
            for (unsigned side = 0; side < 2; ++side)
            {
                Position p = EggPositions[side];
                p.m_positionX += side ? -75.0f : 75.0f;
                p.m_positionZ = 90.0f;
                if (Creature* add = Spawn(Mother,p,20000)) add->AI()->SetData(Side,side);
            }
            return;
        }
        if (id >= EvInitiate0 && id <= EvInitiate5)
        {
            if (phase != Phase::Air) return;
            unsigned wave = id-EvInitiate0;
            for (unsigned j = 0; j < (wave < 2 ? 2u : 1u); ++j)
            {
                unsigned side = wave < 2 ? j : wave % 2;
                unsigned spot = side + 2 * urand(0,1);
                Position p = InitiatePositions[spot];
                p.m_positionX += side ? -30.0f : 30.0f;
                p.m_positionZ = 90.0f;
                if (Creature* add = Spawn(Initiate,p)) add->AI()->SetData(Side,spot);
            }
            return;
        }
        if (id >= EvHerald0 && id <= EvHerald5)
        {
            if (phase == Phase::Air && IsHeroic()) Spawn(Herald,Center,15000);
            return;
        }
        if (id == EvStorm0 || id == EvStorm1)
        {
            if (!IsHeroic() || phase != Phase::Air) return;
            phase = Phase::StormWarning;
            summons.DespawnEntry(PowerRing);
            summons.DespawnEntry(Cloud);
            Intro::SayLine(me,243,"I will burn you from the sky!",24435);
            Move(StormPoint,StormPosition,30.0f);
            events.ScheduleEvent(EvStormCast,6000);
            return;
        }
        switch (id)
        {
            case EvVortex: StartTornadoes(); break;
            case EvLowPass:
                if (phase == Phase::Air)
                {
                    sweeping = true;
                    Move(SweepStart,Position{9.61f,-310.33f,61.6f,2.96f},25.0f);
                    // Opening pass + two further passes; later cycles start
                    // with Full Power feathers and have two subsequent passes.
                    if (++normalPasses < (firstAir ? 3u : 2u))
                        events.ScheduleEvent(EvLowPass,60000);
                }
                break;
            case EvRings:
                if (phase == Phase::Air && !sweeping && me->GetPositionZ() > 90.0f)
                {
                    Position p = me->GetPosition();
                    Spawn(PowerRing,p,3000);
                    unsigned const clouds = IsHeroic() ? 3u : 1 + std::min(2u,airRingWaves++/15);
                    for (unsigned n = 0; n < clouds; ++n)
                    {
                        Position cloud = p;
                        float const a = me->GetOrientation() + (urand(0,1) ? M::Pi/2 : -M::Pi/2) + float(n)*0.7f;
                        cloud.m_positionX += (8.0f+3.0f*n)*std::cos(a);
                        cloud.m_positionY += (8.0f+3.0f*n)*std::sin(a);
                        Spawn(Cloud,cloud,3000);
                    }
                }
                else if (phase == Phase::Tornadoes)
                {
                    float const a = frand(0.0f,2.0f*M::Pi);
                    for (unsigned i = 0; i < 2; ++i)
                    {
                        float const angle = a + float(i)*M::Pi;
                        Position p = {M::CenterX+36.0f*std::cos(angle),M::CenterY+36.0f*std::sin(angle),M::GroundZ,0};
                        p.m_positionZ = GroundHeight(p)+2.0f;
                        Spawn(PowerRing,p,4500);
                    }
                }
                if (phase == Phase::Air || phase == Phase::StormWarning || phase == Phase::Storm || phase == Phase::Tornadoes)
                    events.ScheduleEvent(EvRings,4000);
                break;
            case EvWormCheck:
                if (!IsHeroic() && phase == Phase::Air && wormBatches == 1 && LivingWorms() == 0)
                {
                    ++wormBatches;
                    for (Position const& p : WormPositions) Spawn(Worm,p);
                }
                if (phase == Phase::Air || phase == Phase::StormWarning || phase == Phase::Storm)
                    events.ScheduleEvent(EvWormCheck,1000);
                break;
            case EvStormCast:
                if (phase != Phase::StormWarning) break;
                if (me->GetExactDist(&StormPosition) > 3.0f) { Abort(EVADE_REASON_NO_PATH,"storm_position_not_reached"); break; }
                StopFlight();
                phase = Phase::Storm;
                for (auto const& guid : summons)
                    if (Creature* add = ObjectAccessor::GetCreature(*me,guid))
                        if (add->GetEntry() == Initiate && add->AI()) add->AI()->DoAction(ShieldOn);
                me->CastSpell(me,HeroicFirestorm,false);
                events.ScheduleEvent(EvStormEnd,5500);
                break;
            case EvStormEnd:
                if (phase != Phase::Storm) break;
                me->InterruptNonMeleeSpells(true);
                RemoveSpell(me,HeroicFirestorm);
                DeleteRocks();
                for (auto const& guid : summons)
                    if (Creature* add = ObjectAccessor::GetCreature(*me,guid))
                        if (add->GetEntry() == Initiate && add->AI()) add->AI()->DoAction(ShieldOff);
                CleanupPlayers(false);
                DropFeathers(M::FeatherCount(me->GetMap()->Is25ManRaid()),false);
                if (!running) return; // a failed feather summon has already reset the encounter
                phase = Phase::Air;
                FlyNext();
                break;
            case EvTornadoSpawn:
                for (unsigned lane = 0; lane < 4; ++lane)
                    for (unsigned n = 0; n < M::TornadoCount(lane); ++n)
                    {
                        float const angle = 2.0f*M::Pi*float(n)/float(M::TornadoCount(lane));
                        M::Point p = M::Orbit(lane,angle);
                        if (Creature* add = Spawn(Tornado,Position{p.x,p.y,GroundHeight(Position{p.x,p.y,p.z,0}),angle}))
                        {
                            add->AI()->SetData(Lane,lane);
                            add->AI()->SetData(OrbitIndex,n);
                        }
                    }
                break;
            case EvRemoveFlight: CleanupPlayers(false); break;
            case EvLanding:
                summons.DespawnEntry(PowerRing);
                phase = Phase::Landing;
                events.Reset();
                summons.DespawnEntry(Tornado);
                summons.DespawnEntry(Vortex);
                me->SetHover(false); // clear template hover before choosing the landing Z
                Move(LandingPoint,Center,25.0f);
                break;
            case EvClawshapers:
                if (phase != Phase::Burnout) break;
                for (unsigned side = 0; side < 2; ++side)
                {
                    Position p = InitiatePositions[side];
                    p.m_positionZ = 90.0f;
                    if (Creature* add = Spawn(Clawshaper,p)) add->AI()->SetData(Side,side);
                }
                break;
            default: break;
        }
    }
    void UpdateAI(uint32 diff) override
    {
        if (phase == Phase::Dead || !me->IsAlive()) return;
        if (phase == Phase::Ready)
        {
            if (retry && M::Expired(retry,diff))
                if (!Spawn(Feather,Center)) retry = 5000;
            return;
        }
        if (movePoint && M::Expired(moveWatch,diff))
        {
            TC_LOG_ERROR("scripts","Alysrazor Combat RC1: movement %u timed out; safe reset.",movePoint);
            Abort(EVADE_REASON_NO_PATH,"boss_movement_timeout");
            return;
        }
        if (PickPlayer(me)) noPlayers = M::NoPlayersGrace;
        else if (M::Expired(noPlayers,diff)) { Abort(EVADE_REASON_NO_HOSTILES,"no_eligible_player_5s"); return; }
        if (!running) return;
        if (berserk && M::Expired(berserk,diff)) me->CastSpell(me,Berserk,true);
        if (phase == Phase::Burnout || phase == Phase::Ignited)
        {
            uint32 const energy = me->GetPower(POWER_MANA);
            if (phase == Phase::Burnout && energy >= 50) StartIgnited();
            else if (phase == Phase::Ignited && energy >= 100 && airCycles < 3)
            {
                RemoveSpell(me,Ignited);
                RemoveSpell(me,BlazingClaw);
                me->CastSpell(me,FullPower,true);
                Announce(me,250,"Alysrazor is at |Hspell:99925|h[Full Power]|h!");
                summons.DespawnEntry(Clawshaper);
                StartAir(false);
            }
            else if (phase == Phase::Ignited && airCycles >= 3 && energy >= 100)
                powerWatch = 10000; // third burnout: grounded soft enrage, no fourth air phase
            else if (energy != lastPower) { lastPower = energy; powerWatch = (phase == Phase::Burnout) ? 35000 : 15000; }
            else if (M::Expired(powerWatch,diff))
            {
                TC_LOG_ERROR("scripts","Alysrazor Combat RC1: native power aura did not advance; check DBC, refusing fabricated energy.");
                Abort(EVADE_REASON_OTHER,"native_power_stalled");
                return;
            }
        }
        events.Update(diff);
        while (uint32 id = events.ExecuteEvent())
        {
            ExecuteEvent(id);
            if (!running) return;
        }
        if (phase == Phase::Ignited && UpdateVictim()) DoMeleeAttackIfReady();
    }
    void KilledUnit(Unit* who) override
    {
        if (who && who->ToPlayer()) Intro::SayLine(me,244,"BURN!",24430);
    }
    void JustDied(Unit*) override
    {
        bool const earned = running;
        running = false;
        phase = Phase::Dead;
        StopFlight();
        SetFlying(me,false);
        me->SetHover(false);
        Cleanup();
        // Same real corpse and already-generated loot, not a summoned loot proxy.
        AzimovLootBeam::Remove(me);
        me->NearTeleportTo(Center);
        AzimovLootBeam::OnLootGenerated(me);
        if (earned)
        {
            _JustDied();
            Intro::SayLine(me,245,"The light...mustn't burn out...",24429);
        }
        if (instance) instance->SendEncounterUnit(ENCOUNTER_FRAME_DISENGAGE,me);
    }
};

inline boss_alysrazor_combat* BossAIFor(WorldObject const* source)
{
    Creature* boss = FindBoss(source);
    return boss ? static_cast<boss_alysrazor_combat*>(boss->AI()) : nullptr;
}

struct npc_alysrazor_combat_add : public ScriptedAI
{
    explicit npc_alysrazor_combat_add(Creature* actor) : ScriptedAI(actor) { }
    ObjectGuid bossGuid, imprint, castTarget;
    std::set<ObjectGuid> ringPlayers;
    bool initialized = false, claimed = false, small = false, moving = false, leaving = false, shielded = false;
    uint32 start = 100, timer = 0, poll = 250, moveWatch = 0, wound = 15000;
    uint32 side = 0, lane = 0, orbitIndex = 0, step = 0;
    Position destination;
    float angle = 0;
    bool nextBrushfire = true;

    boss_alysrazor_combat* Owner() const
    {
        Creature* boss = bossGuid.IsEmpty() ? nullptr : ObjectAccessor::GetCreature(*me,bossGuid);
        return boss && boss->AI() && boss->AI()->GetData(RoleQuery) == Intro::CombatRole
            ? static_cast<boss_alysrazor_combat*>(boss->AI()) : nullptr;
    }
    Creature* OwnerCreature() const { return bossGuid.IsEmpty() ? nullptr : ObjectAccessor::GetCreature(*me,bossGuid); }
    uint32 GetData(uint32 id) const override
    {
        if (id == RoleQuery) return AddRole;
        if (id == Claimed) return claimed;
        return 0;
    }
    ObjectGuid GetGUID(int32 id) const override
    {
        if (id == OwnedByBoss) return bossGuid;
        if (id == ImprintTarget) return imprint;
        return ObjectGuid::Empty;
    }
    void SetData(uint32 id, uint32 value) override
    {
        if (id == Side) side = value;
        if (id == Lane) lane = std::min(value,3u);
        if (id == OrbitIndex) orbitIndex = value;
        if (id == SmallMeteor) small = value != 0;
    }
    void SetGUID(ObjectGuid const& guid, int32 id) override
    {
        if (id == RetryTarget) castTarget = guid;
    }
    void JustAppeared() override { }
    void MoveInLineOfSight(Unit*) override { }
    void Reset() override
    {
        Passive(me,me->GetEntry() == Feather);
        SetCombatMovement(false);
        initialized = claimed = small = moving = leaving = shielded = false;
        start = 100; poll = 250; timer = moveWatch = step = 0;
        bossGuid.Clear(); imprint.Clear(); castTarget.Clear(); ringPlayers.clear();
        nextBrushfire = true;
        if (me->GetEntry() == Feather)
        {
            // No npc_spellclick_spells cast: the AI claims atomically, THEN grants.
            me->RemoveFlag(UNIT_NPC_FLAGS,UNIT_NPC_FLAG_GOSSIP);
            me->SetFlag(UNIT_NPC_FLAGS,UNIT_NPC_FLAG_SPELLCLICK);
        }
    }
    void IsSummonedBy(Unit* summoner) override
    {
        Creature* boss = summoner ? summoner->ToCreature() : nullptr;
        if (!boss || !boss->AI() || boss->AI()->GetData(RoleQuery) != Intro::CombatRole)
        {
            me->DespawnOrUnsummon();
            return;
        }
        bossGuid = boss->GetGUID();
        me->setActive(true);
    }
    void EnterEvadeMode(EvadeReason) override
    {
        // Adds have no independent respawn/progression; the boss owns the wipe.
        if (boss_alysrazor_combat* boss = Owner())
            if (boss->running) return;
        ReleaseImprint();
        me->DespawnOrUnsummon();
    }
    void ReleaseImprint()
    {
        if (Player* p = ObjectAccessor::GetPlayer(*me,imprint))
            p->RemoveAurasDueToSpell(DifficultySpell(me,Imprinted),me->GetGUID());
        imprint.Clear();
        me->GetThreatManager().ClearFixate();
    }
    void Imprint()
    {
        ReleaseImprint();
        Player* p = nullptr;
        uint32 const diffImprinted = DifficultySpell(me,Imprinted);
        std::vector<Player*> unimprinted;
        for (auto const& r : me->GetMap()->GetPlayers())
            if (Player* candidate = r.GetSource())
                if (Eligible(me,candidate,true) && !candidate->HasAura(Imprinted) && !candidate->HasAura(diffImprinted))
                    unimprinted.push_back(candidate);
        if (!unimprinted.empty())
            p = *std::min_element(unimprinted.begin(),unimprinted.end(),[this](Player* a, Player* b)
                { return me->GetExactDist(a) < me->GetExactDist(b); });
        else
            p = PickPlayer(me,true,true);
        if (p)
        {
            imprint = p->GetGUID();
            me->CastSpell(p,Imprinted,true);
            // Do not set the global aura-state 22: that would buff BOTH tanks
            // against BOTH birds. The matching owner's bonus is applied below.
            me->ModifyAuraState(AURA_STATE_UNKNOWN22,false);
            me->EngageWithTarget(p); // creates the reference required by ThreatManager::FixateTarget
            me->GetThreatManager().FixateTarget(p);
            ScriptedAI::AttackStart(p);
        }
    }
    void Feed()
    {
        RemoveSpell(me,Hungry);
        RemoveSpell(me,Tantrum);
        me->CastSpell(me,Satiated,true); // native difficulty mapping includes 10s heroic
    }
    void DamageTaken(Unit* attacker, uint32& damage) override
    {
        bool const damageable = me->GetEntry() == Hatchling || me->GetEntry() == Initiate
            || me->GetEntry() == Clawshaper || (me->GetEntry() == Meteor && !small);
        if (!damageable || leaving || shielded || !initialized)
        {
            damage = 0;
            return;
        }
        if (me->GetEntry() == Hatchling && attacker)
        {
            Player* p = attacker->GetCharmerOrOwnerPlayerOrPlayerItself();
            if (SpellInfo const* spell = sSpellMgr->GetSpellInfo(DifficultySpell(me,Imprinted)))
                damage = M::ImprintDamage(damage,spell->Effects[EFFECT_0].CalcValue(me),p && p->GetGUID() == imprint);
        }
    }
    void JustDied(Unit*) override
    {
        moving = false;
        if (me->GetEntry() == Hatchling) ReleaseImprint();
        if (me->GetEntry() == Meteor && !small)
            if (boss_alysrazor_combat* boss = Owner()) boss->LeaveRock(me->GetPosition());
        if (me->GetEntry() == Meteor) me->DespawnOrUnsummon(1000);
    }
    void Move(Position const& p, float speed, uint32 watchdog = 15000)
    {
        moving = false;
        me->StopMoving();
        me->GetMotionMaster()->Clear();
        destination = p;
        moving = true;
        moveWatch = watchdog;
        me->GetMotionMaster()->MovePoint(AddPoint,p,false,speed);
    }
    void NextOrbit()
    {
        float const direction = lane % 2 ? -1.0f : 1.0f;
        angle = M::Normalize(angle + direction*2.0f*M::Pi/48.0f);
        M::Point p = M::Orbit(lane,angle);
        Position target = {p.x,p.y,p.z,angle};
        if (boss_alysrazor_combat* boss = Owner()) target.m_positionZ = boss->GroundHeight(target);
        Move(target,8.0f,5000);
    }
    void StartMovingMeteor()
    {
        Uncontrollable(me);
        me->CastSpell(me,small ? BoulderVisual : MeteorVisual,true);
        if (small)
        {
            Passive(me);
            me->SetObjectScale(me->GetObjectScale()*0.35f);
        }
        else
        {
            Attackable(me);
            me->CastSpell(me,MeteorImpact,true);
        }
        float a = small ? me->GetOrientation() : float(urand(0,7))*M::Pi/4.0f;
        Position p = {M::CenterX+65.0f*std::cos(a),M::CenterY+65.0f*std::sin(a),M::GroundZ,a};
        if (boss_alysrazor_combat* boss = Owner()) p.m_positionZ = boss->GroundHeight(p);
        Move(p,small ? 9.0f : 2.4f,small ? 20000 : 40000);
    }
    void InitializeAdd()
    {
        initialized = true;
        boss_alysrazor_combat* boss = Owner();
        if (!boss) { me->DespawnOrUnsummon(); return; }
        switch (me->GetEntry())
        {
            case Feather: break;
            case PowerRing: SetFlying(me,true); me->CastSpell(me,PowerVisual,true); break;
            case Cloud: SetFlying(me,true); me->CastSpell(me,CloudVisual,true); break;
            case Volcano: me->CastSpell(me,VolcanicFire,true); break;
            case Vortex: me->CastSpell(me,VortexVisual,true); timer = 1000; break;
            case Tornado:
                angle = 2.0f*M::Pi*float(orbitIndex)/float(M::TornadoCount(lane));
                me->CastSpell(me,TornadoVisual,true);
                NextOrbit();
                break;
            case Worm:
                me->CastSpell(me,LavaSpew,false);
                angle = me->GetOrientation();
                break;
            case Mother:
            {
                SetFlying(me,true);
                me->CastSpell(me,MotherVisual,true);
                Position p = EggPositions[side % 2];
                p.m_positionZ = 72.0f;
                Move(p,13.0f);
                break;
            }
            case Egg: timer = 5000; break; // 5s warning + 5s Egg Explosion cast
            case Hatchling:
                Uncontrollable(me);
                Attackable(me);
                SetCombatMovement(true);
                me->SetReactState(REACT_AGGRESSIVE);
                Feed();
                Imprint();
                wound = 15000;
                break;
            case Initiate:
            case Clawshaper:
                SetFlying(me,true);
                // Entry models are their initial bird form; native transform on landing.
                Move(InitiatePositions[side % 4],16.0f);
                break;
            case Brushfire:
            {
                me->CastSpell(me,BrushfireVisual,true);
                if (Player* p = ObjectAccessor::GetPlayer(*me,castTarget)) me->SetFacingToObject(p);
                Position to = me->GetPosition();
                to.m_positionX += std::cos(me->GetOrientation())*110.0f;
                to.m_positionY += std::sin(me->GetOrientation())*110.0f;
                to.m_positionZ = boss->GroundHeight(to);
                Move(to,2.2f,60000);
                break;
            }
            case Herald:
                me->CastSpell(me,Ritual,true);
                timer = 100;
                break;
            case Meteor: StartMovingMeteor(); break;
            default: break;
        }
    }
    void MovementInform(uint32 type, uint32 point) override
    {
        if (type != POINT_MOTION_TYPE || point != AddPoint || !moving || me->GetExactDist(&destination) > 3.0f)
            return;
        moving = false;
        moveWatch = 0;
        boss_alysrazor_combat* boss = Owner();
        if (!boss) { me->DespawnOrUnsummon(); return; }
        if (leaving) { me->DespawnOrUnsummon(); return; }
        switch (me->GetEntry())
        {
            case Mother:
            {
                boss->Spawn(Egg,EggPositions[side % 2],25000);
                leaving = true;
                Position to = me->GetPosition();
                to.m_positionX += side ? -100.0f : 100.0f;
                to.m_positionZ = 120.0f;
                Move(to,22.0f);
                break;
            }
            case Initiate:
            case Clawshaper:
                SetFlying(me,false);
                Attackable(me);
                me->CastSpell(me,me->GetEntry() == Clawshaper ? 99923u : uint32(FirehawkForm),true);
                timer = 500;
                break;
            case Tornado: NextOrbit(); break;
            case Meteor:
                if (!small)
                {
                    float const towardCenter = me->GetAngle(&Center);
                    for (int i = -1; i <= 1; ++i)
                    {
                        Position p = me->GetPosition();
                        p.SetOrientation(towardCenter+float(i)*0.5f);
                        if (Creature* child = boss->Spawn(Meteor,p,20000)) child->AI()->SetData(SmallMeteor,1);
                    }
                }
                claimed = true;
                me->DespawnOrUnsummon();
                break;
            case Brushfire: me->DespawnOrUnsummon(); break;
            default: break;
        }
    }
    bool GrantFeather(Player* p)
    {
        if (p->HasAura(Wings) || p->HasAura(WingsLaunch)) return false;
        uint8 count = p->GetAuraCount(FeatherBuff);
        if (count >= 3 || !ClassFeather(p->getClass())) return false;
        // AddAura is intentional: do not also execute 97128's 98734 power chain.
        if (!p->HasAura(FeatherBar)) p->AddAura(FeatherBar,p);
        if (Aura* aura = p->AddAura(FeatherBuff,p))
        {
            aura->SetStackAmount(++count);
            p->AddAura(ClassFeather(p->getClass()),p);
            p->SetPower(POWER_ALTERNATE_POWER,count);
            if (count == 3) p->CastSpell(p,WingsLaunch,true);
            return true;
        }
        return false;
    }
    void OnSpellClick(Unit* who, bool& result) override
    {
        result = false;
        Player* p = who ? who->ToPlayer() : nullptr;
        boss_alysrazor_combat* boss = Owner();
        if (me->GetEntry() != Feather || !initialized || claimed || !boss || !Eligible(me,p)
            || me->GetExactDist(p) > 5.0f || !me->IsWithinLOSInMap(p)) return;
        if (boss->phase == Phase::Ready)
        {
            if (p->IsInCombat() || boss->retry) return;
            // Re-pull, not a buff outside combat; the feather belongs to this boss.
            claimed = true;
            boss->SetGUID(p->GetGUID(),RetryTarget);
            boss->DoAction(Restart);
            if (boss->phase != Phase::Arrival) { claimed = false; return; }
        }
        else
        {
            if (!boss->running || boss->phase != Phase::Air) return;
            claimed = true;
            if (!GrantFeather(p)) { claimed = false; return; }
        }
        result = true;
        me->RemoveFlag(UNIT_NPC_FLAGS,UNIT_NPC_FLAG_SPELLCLICK);
        me->DespawnOrUnsummon();
    }
    void DoAction(int32 action) override
    {
        if (action == ConsumeWorm && me->GetEntry() == Worm && !claimed)
        {
            claimed = true; // UnSummon is deferred: prevent two birds eating one worm.
            me->InterruptNonMeleeSpells(true);
            me->RemoveAllAuras();
            me->DespawnOrUnsummon();
        }
        if (action == ShieldOn && me->GetEntry() == Initiate)
        {
            shielded = true;
            me->InterruptNonMeleeSpells(true);
            me->CastSpell(me,BlazingShield,true);
        }
        if (action == ShieldOff && me->GetEntry() == Initiate)
        {
            me->InterruptNonMeleeSpells(true);
            RemoveSpell(me,BlazingShield);
            shielded = false;
            timer = 1000;
        }
        if (action == Leave && me->GetEntry() == Clawshaper && !leaving)
        {
            leaving = true;
            me->InterruptNonMeleeSpells(true);
            if (Creature* boss = OwnerCreature()) boss->RemoveAurasDueToSpell(Ignition,me->GetGUID());
            Passive(me);
            me->CastSpell(me,RemoveFirehawkForm,true);
            SetFlying(me,true);
            Position to = me->GetPosition();
            to.m_positionZ = 120.0f;
            to.m_positionX += side ? -100.0f : 100.0f;
            Move(to,20.0f);
        }
    }
    void OnSpellCastFinished(SpellInfo const* spell, SpellFinishReason reason) override
    {
        boss_alysrazor_combat* boss = Owner();
        if (!boss || !boss->running || reason != SPELL_FINISHED_SUCCESSFUL_CAST) return;
        if (me->GetEntry() == Egg && (spell->Id == EggExplosion || spell->Id == DifficultySpell(me,EggExplosion)) && !claimed)
        {
            claimed = true;
            boss->Spawn(Hatchling,me->GetPosition());
            me->DespawnOrUnsummon();
        }
        if (me->GetEntry() == Herald && (spell->Id == Cataclysm || spell->Id == DifficultySpell(me,Cataclysm)) && !claimed)
        {
            claimed = true;
            boss->Spawn(Meteor,me->GetPosition(),45000);
            me->DespawnOrUnsummon();
        }
        if (me->GetEntry() == Initiate && (spell->Id == BrushfireCast || spell->Id == DifficultySpell(me,BrushfireCast)))
            if (Creature* fire = boss->Spawn(Brushfire,me->GetPosition(),60000))
                fire->AI()->SetGUID(castTarget,RetryTarget);
    }
    void UpdateAI(uint32 diff) override
    {
        if (!me->IsAlive() || claimed) return;
        boss_alysrazor_combat* boss = Owner();
        if (!boss || boss->phase == Phase::Dead || (!boss->running && me->GetEntry() != Feather))
        {
            ReleaseImprint();
            me->DespawnOrUnsummon();
            return;
        }
        if (!initialized)
        {
            if (M::Expired(start,diff)) InitializeAdd();
            return;
        }
        if (moving && M::Expired(moveWatch,diff))
        {
            // Interrupted spline callbacks are not arrivals; no egg/split shortcut.
            moving = false;
            TC_LOG_ERROR("scripts","Alysrazor Combat RC1: add %u movement failed.",me->GetEntry());
            if (me->GetEntry() == Mother || me->GetEntry() == Tornado)
                boss->Abort(EVADE_REASON_NO_PATH,"add_movement_timeout entry=" + std::to_string(me->GetEntry()));
            else { ReleaseImprint(); me->DespawnOrUnsummon(); }
            return;
        }
        if (leaving) return;
        if (me->GetEntry() == Hatchling)
        {
            Player* target = ObjectAccessor::GetPlayer(*me,imprint);
            if (!Eligible(me,target,true)) Imprint();
            if (M::Expired(poll,diff))
            {
                poll = 250;
                if (!me->HasAura(DifficultySpell(me,Satiated)))
                {
                    if (!me->HasAura(DifficultySpell(me,Hungry))) me->CastSpell(me,Hungry,true);
                    for (auto const& guid : boss->summons)
                        if (Creature* worm = ObjectAccessor::GetCreature(*me,guid))
                            if (worm->GetEntry() == Worm && worm->IsAlive() && worm->AI() && !worm->AI()->GetData(Claimed)
                                && me->GetExactDist(worm) <= 5.0f)
                            {
                                worm->AI()->DoAction(ConsumeWorm);
                                Feed();
                                break;
                            }
                }
            }
            if (M::Expired(wound,diff))
            {
                if (Unit* victim = me->GetVictim()) me->CastSpell(victim,GushingWound,true);
                wound = urand(25000,35000);
            }
            if (UpdateVictim()) DoMeleeAttackIfReady();
            return;
        }
        if (me->GetEntry() == Worm && M::Expired(poll,diff))
        {
            poll = 250;
            angle = M::Normalize(angle+0.05f);
            me->SetFacingTo(angle);
            if (!me->HasUnitState(UNIT_STATE_CASTING)) me->CastSpell(me,LavaSpew,false);
        }
        if (me->GetEntry() == Clawshaper && boss->phase != Phase::Burnout) { DoAction(Leave); return; }
        if (moving || shielded || !timer || !M::Expired(timer,diff)) return;
        switch (me->GetEntry())
        {
            case Egg:
                if (step++ == 0) { me->CastSpell(me,EggExplosion,false); timer = 8000; }
                else boss->Abort(EVADE_REASON_OTHER,"egg_cast_timeout");
                break;
            case Herald:
                if (step++ == 0) { me->CastSpell(me,Cataclysm,false); timer = 8000; }
                else boss->Abort(EVADE_REASON_OTHER,"herald_cast_timeout");
                break;
            case Initiate:
                if (me->HasUnitState(UNIT_STATE_CASTING)) { timer = 300; break; }
                if (Player* p = PickPlayer(me,false,true))
                {
                    castTarget = p->GetGUID();
                    me->SetFacingToObject(p);
                    me->ApplySpellImmune(0,IMMUNITY_EFFECT,SPELL_EFFECT_INTERRUPT_CAST,nextBrushfire);
                    me->CastSpell(p,nextBrushfire ? BrushfireCast : Fieroblast,false);
                    nextBrushfire = !nextBrushfire;
                }
                timer = 4500;
                break;
            case Clawshaper:
                if (!me->HasUnitState(UNIT_STATE_CASTING))
                    if (Creature* owner = OwnerCreature()) me->CastSpell(owner,Ignition,false);
                timer = 2000; // interrupted casts can be delayed repeatedly by the raid
                break;
            case Vortex:
                for (auto const& r : me->GetMap()->GetPlayers())
                    if (Player* p = r.GetSource())
                        if (Eligible(me,p) && p->GetExactDist2d(&Center) > M::WindRadius)
                            me->CastSpell(p,HarshWinds,true);
                timer = 1000;
                break;
            default: break;
        }
    }
};

class alysrazor_combat_script : public CreatureScript
{
public:
    alysrazor_combat_script() : CreatureScript("boss_alysrazor_combat") { }
    CreatureAI* GetAI(Creature* actor) const override
    {
        return Intro::CorrectActor(actor,Boss) ? GetFirelandsAI<boss_alysrazor_combat>(actor) : nullptr;
    }
};
class alysrazor_combat_add_script : public CreatureScript
{
public:
    alysrazor_combat_add_script() : CreatureScript("npc_alysrazor_combat_add") { }
    CreatureAI* GetAI(Creature* actor) const override
    {
        return actor->GetMapId() == 720 && actor->GetInstanceScript() && actor->IsSummon() && AddEntry(actor->GetEntry())
            ? GetFirelandsAI<npc_alysrazor_combat_add>(actor) : nullptr;
    }
};
class alysrazor_combat_player_cleanup : public PlayerScript
{
public:
    alysrazor_combat_player_cleanup() : PlayerScript("alysrazor_combat_player_cleanup") { }
    void Clean(Player* p)
    {
        ClearFeathers(p,true);
        ClearEncounterAuras(p);
    }
    void OnLogout(Player* p) override { Clean(p); }
    void OnLogin(Player* p, bool) override { Clean(p); }
    void OnMapChanged(Player* p) override
    {
        boss_alysrazor_combat* boss = p->GetMapId() == 720 ? BossAIFor(p) : nullptr;
        if (!boss || !boss->running) Clean(p);
    }
};
inline void RegisterCombatScripts()
{
    new alysrazor_combat_script();
    new alysrazor_combat_add_script();
    new alysrazor_combat_player_cleanup();
}
}
#endif
