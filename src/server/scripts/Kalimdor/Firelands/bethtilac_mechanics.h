/*
 * This file is part of the TrinityCore Project. See AUTHORS for copyright.
 * GPL version 2 or (at your option) any later version; see COPYING.
 */
#ifndef AZIMOV_BETHTILAC_MECHANICS_H
#define AZIMOV_BETHTILAC_MECHANICS_H

#include <cstdint>

namespace Firelands::BethMechanics
{
constexpr float WebThreshold = 100.0f;
constexpr float WebZ = 111.0f;
constexpr float GroundZ = 74.05f;
constexpr float CenterX = 41.594f;
constexpr float CenterY = 378.043f;
constexpr float RoomRadius = 125.0f;
constexpr std::uint32_t BossEnergy = 8200;
constexpr std::uint32_t DroneEnergy = 85;
constexpr std::uint32_t SiphonDuration = 20000;
constexpr std::uint32_t FixateDuration = 10000;
constexpr std::uint32_t PoisonDuration = 20000;
constexpr std::uint8_t SpinnerBatches = 3;
constexpr std::uint8_t SpinnersPerBatch(bool raid25) { return raid25 ? 4 : 2; }
constexpr std::uint8_t BroodlingsPerLane(bool heroic) { return heroic ? 4 : 0; }
constexpr std::uint32_t BroodlingSpacing = 6000; // Provisional cadence, not a sniff timestamp.

constexpr bool OnWeb(float z) { return z > WebThreshold; }
constexpr bool InRoom(float x, float y, float z)
{
    float dx = x - CenterX, dy = y - CenterY;
    return dx * dx + dy * dy <= RoomRadius * RoomRadius && z >= 50.0f && z <= 145.0f;
}
constexpr bool SameFloor(float a, float b) { return OnWeb(a) == OnWeb(b); }
constexpr bool CanConsume(float distance2d, float dz)
{
    return distance2d >= 0.0f && distance2d <= 5.0f && dz >= -4.0f && dz <= 4.0f;
}
constexpr std::uint8_t LaneMask(bool raid25, unsigned lane)
{
    return raid25 ? 7 : std::uint8_t(1u << (lane % 3));
}
constexpr std::uint32_t SubtractEnergy(std::uint32_t energy, std::uint64_t amount)
{
    return amount < energy ? energy - std::uint32_t(amount) : 0;
}
// Millisecond remainder is carried over; frame rate does not change energy loss.
inline std::uint32_t ElapsedSeconds(std::uint32_t diff, std::uint32_t& remainder)
{
    std::uint64_t total = std::uint64_t(diff) + remainder;
    remainder = std::uint32_t(total % 1000);
    return std::uint32_t(total / 1000);
}
struct DevastationCycle
{
    std::uint8_t completed = 0;
    bool pending = false;
    void Reset() { completed = 0; pending = false; }
    bool Begin()
    {
        if (pending || completed == 3)
            return false;
        pending = true;
        return true;
    }
    bool Finish(bool success)
    {
        if (!pending)
            return false;
        pending = false;
        if (success)
            ++completed;
        return success;
    }
    bool Done() const { return completed == 3; }
};
struct SingleUse
{
    bool used = false;
    bool Claim(bool eligible)
    {
        if (used || !eligible)
            return false;
        used = true;
        return true;
    }
};
struct DroneAchievement
{
    bool eligible = true;
    std::uint32_t killsOnWeb = 0;
    void Death(bool onCanopy)
    {
        if (onCanopy)
            ++killsOnWeb;
        else
            eligible = false;
    }
};
}
#endif
