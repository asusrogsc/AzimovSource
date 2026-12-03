/*
 * Azimov Firelands progression helpers.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef AZIMOV_FIRELANDS_PROGRESSION_H
#define AZIMOV_FIRELANDS_PROGRESSION_H

#include <array>
#include <cstdint>
#include <istream>
#include <ostream>
#include <string>

namespace Firelands::Progression
{
inline constexpr std::uint32_t Revision = 0xF1B00001;
// Separate from encounter indices and existing instance data.
inline constexpr std::uint32_t DataRevision = 720100;
inline constexpr std::uint32_t DataReady = 720101;
inline constexpr std::uint32_t DataBegin = 720102;
inline constexpr std::uint32_t DataPrepare = 720103;
inline constexpr std::uint32_t DataBridgeState = 720104;
inline constexpr std::uint32_t DataOrbGuid = 720105;
inline constexpr std::uint32_t DataGateOpen = 720106;

inline constexpr std::uint32_t OrbEntry = 54299;
inline constexpr std::uint32_t StalkerEntry = 42098;
inline constexpr std::uint32_t GateEntry = 209066;
inline constexpr std::uint32_t BridgeEntry = 209251;
inline constexpr std::uint32_t BarrierEntry = 209277;
// Confirmed azworld2 spawn IDs. Never operate on every 209277 barrier.
inline constexpr std::uint32_t OrbSpawn = 317637;
inline constexpr std::uint32_t StalkerSpawn = 317632;
inline constexpr std::uint32_t GateSpawn = 200176;
inline constexpr std::uint32_t BridgeSpawn = 200173;
inline constexpr std::uint32_t BarrierSpawn = 200174;
inline constexpr std::uint32_t GossipMenu = 12953;
inline constexpr std::uint32_t GossipText = 18225;
inline constexpr std::uint32_t Cinematic = 197;
inline constexpr std::uint32_t VisualSpell = 101035;
inline constexpr std::uint32_t VisualSpell2 = 101036;
inline constexpr std::uint32_t FirstSound = 25339;
inline constexpr std::uint32_t SecondSound = 25338;
inline constexpr std::uint32_t DestructibleData = 118;
inline constexpr std::uint32_t AnimatedDisplay = 10628;
inline constexpr std::uint32_t EmptyDisplay = 10630;
inline constexpr std::uint32_t CompleteDisplay = 10734;
// Retained from the repository's bridge-specific cinematic end flags.
// It is not a general definition for other destructible gameobjects.
inline constexpr std::uint32_t BridgeFinalFlag = 0x00100000;
inline constexpr std::uint32_t FormingTime = 22000;
inline constexpr std::uint32_t VisualTime = 6000;
inline constexpr std::uint32_t SecondSoundTime = 12000;

inline constexpr float BridgeX = 250.753f;
inline constexpr float BridgeY = -64.205f;
inline constexpr float StalkerX = 250.753f;
inline constexpr float StalkerY = -64.009f;
inline constexpr float StalkerZ = 66.065f;
inline constexpr float BarrierX = 164.997f;
inline constexpr float BarrierY = -63.356f;
inline constexpr float BarrierZ = 52.004f;

constexpr bool Near(float x, float y, float z, float anchorX, float anchorY, float anchorZ)
{
    return (x-anchorX)*(x-anchorX) + (y-anchorY)*(y-anchorY) + (z-anchorZ)*(z-anchorZ) <= 64.f;
}

enum class BridgeState : std::uint32_t { Waiting = 0, Forming = 1, Complete = 2 };

constexpr bool FirstFiveDone(std::array<std::uint32_t, 5> const& states)
{
    for (std::uint32_t state : states)
        if (state != 3) // EncounterState::DONE, asserted in instance integration.
            return false;
    return true;
}

struct State
{
    bool GateOpen = false;
    BridgeState Bridge = BridgeState::Waiting;

    bool UnlockGate()
    {
        if (GateOpen)
            return false;
        GateOpen = true;
        return true;
    }

    bool Begin(bool firstFiveDone)
    {
        if (!firstFiveDone || Bridge != BridgeState::Waiting)
            return false;
        GateOpen = true;
        Bridge = BridgeState::Forming;
        return true;
    }

    void Finish() { Bridge = BridgeState::Complete; }
    void Cancel() { Bridge = BridgeState::Waiting; }

    void Write(std::ostream& data) const
    {
        data << " FLP1 " << std::uint32_t(GateOpen) << ' ' << std::uint32_t(Bridge) << ' ';
    }

    void Read(std::istream& data, bool legacyGateOpen, bool firstFiveDone, bool legacyBeyondBridge)
    {
        *this = State{};
        GateOpen = legacyGateOpen;
        // Older Shannox saves can finish at EOF with failbit set.
        if (data.fail())
            data.clear();
        std::string tag;
        std::uint32_t gate = 0, bridge = 0;
        if (data >> tag && tag == "FLP1" && data >> gate >> bridge && gate <= 1 && bridge <= 2)
        {
            GateOpen = GateOpen || gate != 0;
            // A saved click survives unload/crash. Never replay a cinematic on
            // login; restore the completed crossing, after rechecking bosses.
            if (firstFiveDone && bridge != 0)
                Bridge = BridgeState::Complete;
        }
        else if (firstFiveDone && legacyBeyondBridge)
            Bridge = BridgeState::Complete;
        if (Bridge == BridgeState::Complete)
            GateOpen = true;
    }
};
}
#endif
