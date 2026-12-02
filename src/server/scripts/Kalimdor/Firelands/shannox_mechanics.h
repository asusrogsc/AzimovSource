/*
 * Shannox encounter helpers for AzimovSource / TrinityCore.
 * SPDX-License-Identifier: GPL-2.0-or-later
 * See COPYING and AUTHORS in the distribution.
 */
#ifndef AZIMOV_SHANNOX_MECHANICS_H
#define AZIMOV_SHANNOX_MECHANICS_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <istream>
#include <limits>
#include <ostream>
#include <string>

namespace Firelands::Shannox
{
// Compatibility tuning, NOT a sniffed Blizzard kill counter. The repository
// used 20 kills. Keep its unlock point and add three evenly spaced warnings.
inline constexpr std::array<std::uint32_t, 3> HornThresholds = { 7, 14, 20 };
inline constexpr std::uint32_t TrashRequired = HornThresholds.back();
inline constexpr std::uint32_t ControllerEntry = 53910;
inline constexpr std::uint32_t HornSound = 6423; // SoundEntries, NOT FileDataID.
inline constexpr std::int32_t AnnounceSpawnAction = 1001;
inline constexpr float NormalSeparationDistance = 60.0f;
inline constexpr float HeroicSeparationDistance = 80.0f;
inline constexpr std::uint32_t TrapArmTime = 2000;
inline constexpr std::uint32_t RiplimbResurrectionTime = 30000;

// Documented approximation: growth is historical, its exact post-hotfix
// coefficient is not established. +10% of the initial DBC amount per later
// tick is a conservative, linear tuning, not an asserted retail coefficient.
inline constexpr std::uint32_t FaceRageGrowthPercentPerTick = 10;

// Technical GO proxies for native rogue Disarm Trap (1842). Reserved by SQL.
// The encounter's original creature models remain visible at their position.
inline constexpr std::uint32_t ImmolationDisarmObject = 9007201;
inline constexpr std::uint32_t CrystalDisarmObject = 9007202;

constexpr std::uint8_t HornStageForKills(std::uint32_t kills)
{
    std::uint8_t stage = 0;
    for (auto threshold : HornThresholds)
        if (kills >= threshold)
            ++stage;
    return stage;
}

struct UnlockState
{
    std::uint32_t Kills = 0;
    std::uint8_t HornsPlayed = 0;
    bool IntroPlayed = false;

    bool RecordKill()
    {
        if (Kills >= TrashRequired)
            return false;
        ++Kills;
        return true;
    }

    void Read(std::istream& data)
    {
        *this = UnlockState{};
        std::uint32_t kills = 0;
        if (!(data >> kills))
            return;
        Kills = std::min(kills, TrashRequired);
        // Legacy saves contain only the kill count: do not replay old warnings.
        HornsPlayed = HornStageForKills(Kills);
        IntroPlayed = Kills >= TrashRequired;
        std::string version;
        std::uint32_t horns = 0, intro = 0;
        if (data >> version && version == "SHX2" && data >> horns >> intro)
        {
            HornsPlayed = std::uint8_t(std::min<std::uint32_t>(horns, HornStageForKills(Kills)));
            IntroPlayed = intro != 0 && Kills >= TrashRequired;
        }
    }

    void Write(std::ostream& data) const
    {
        // Keep the legacy counter first; the old core ignores the extension.
        data << Kills << " SHX2 " << std::uint32_t(HornsPlayed) << ' '
            << std::uint32_t(IntroPlayed) << ' ';
    }
};

enum class RiplimbState : std::uint8_t { Fighting, Fetching, Returning, Collapsed };

constexpr bool CanTriggerTrap(RiplimbState state)
{
    return state != RiplimbState::Collapsed && state != RiplimbState::Returning;
}

constexpr std::uint32_t BreakFaceRageDamage(bool twentyFivePlayers)
{
    return twentyFivePlayers ? 45000 : 30000;
}

constexpr std::int32_t FaceRageTickAmount(std::int32_t initialAmount, std::uint32_t tick)
{
    if (initialAmount <= 0)
        return 0;
    // The native channel has 60 ticks. Cap malformed tick numbers as well.
    std::uint64_t laterTicks = std::min<std::uint32_t>(tick ? tick - 1 : 0, 59);
    std::uint64_t amount = std::uint64_t(initialAmount) *
        (100 + laterTicks * FaceRageGrowthPercentPerTick) / 100;
    return std::int32_t(std::min<std::uint64_t>(amount, std::numeric_limits<std::int32_t>::max()));
}

constexpr std::uint32_t CrystalDecayDamage(std::uint32_t maximumHealth)
{
    return std::max<std::uint32_t>(1, maximumHealth / 10 + (maximumHealth % 10 != 0));
}

// Used by Riplimb, independently of victim selection, movement and casting.
class ResurrectionTimer
{
public:
    void Start() { _remaining = RiplimbResurrectionTime; }
    void Reset() { _remaining = 0; }
    std::uint32_t Remaining() const { return _remaining; }
    bool Update(std::uint32_t diff)
    {
        if (!_remaining)
            return false;
        if (diff < _remaining)
        {
            _remaining -= diff;
            return false;
        }
        _remaining = 0;
        return true;
    }
private:
    std::uint32_t _remaining = 0;
};
}
#endif
