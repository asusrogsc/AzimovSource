/*
 * Baleroc encounter helpers for AzimovSource / TrinityCore.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef AZIMOV_BALEROC_MECHANICS_H
#define AZIMOV_BALEROC_MECHANICS_H

#include <algorithm>
#include <cstdint>
#include <limits>

namespace Firelands::Baleroc::Mechanics
{
// Keep database tuning in the data. These helpers describe mechanics, not a
// second set of health/damage/haste multipliers layered over the DBC.
constexpr std::uint32_t SparkDivisor(bool heroic, bool twentyFive)
{
    return heroic && twentyFive ? 5u : 3u; // Blizzard, 26 July 2011: 25H only.
}
constexpr std::uint32_t SparkGain(std::uint32_t torment, bool heroic, bool twentyFive, bool penance)
{
    // Complete groups of Torment; the documented Cataclysm Penance exception
    // grants one spark per direct pulse, not one entire spell worth of stacks.
    return torment ? (penance ? 1u : torment / SparkDivisor(heroic, twentyFive)) : 0u;
}
constexpr std::uint32_t SparkCap(std::uint32_t dbcLimit)
{
    return dbcLimit ? dbcLimit : 1u;
}
constexpr std::uint32_t DisplaySparks(std::uint32_t actual)
{
    // Cataclysm's aura packet and this core's Aura stack field are uint8.
    // Keep the full DBC-limited count in encounter state; only the icon clamps.
    return std::min(actual, 255u);
}
constexpr std::uint32_t AddSparks(std::uint32_t current, std::uint32_t added, std::uint32_t dbcLimit)
{
    return std::uint32_t(std::min<std::uint64_t>(std::uint64_t(current) + added, SparkCap(dbcLimit)));
}
constexpr std::int32_t ScaleTorment(std::int32_t adjustedBaseDamage, std::uint32_t appliedStacks)
{
    return adjustedBaseDamage <= 0 ? 0 : std::int32_t(std::min<std::uint64_t>(
        std::uint64_t(adjustedBaseDamage) * appliedStacks, std::numeric_limits<std::int32_t>::max()));
}
constexpr std::int32_t DecimationDamage(std::uint32_t targetMaxHealth, std::int32_t percent, std::int32_t minimum)
{
    std::uint64_t damage = std::uint64_t(targetMaxHealth) * std::uint32_t(std::clamp(percent, 0, 100)) / 100u;
    damage = std::max(damage, std::uint64_t(std::max(minimum, 0)));
    return std::int32_t(std::min(damage, std::uint64_t(std::numeric_limits<std::int32_t>::max())));
}
constexpr bool UseInferno(bool firstBlade, bool randomInferno)
{
    return firstBlade || randomInferno; // Blizzard, 16 August 2011.
}
constexpr std::uint32_t CountPain(std::uint32_t applications)
{
    return std::min(applications, 3u) + 1u; // saturates at the failure threshold
}
}
#endif
