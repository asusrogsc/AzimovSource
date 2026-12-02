/*
 * Rhyolith encounter arithmetic and phase thresholds.
 * This file is part of the TrinityCore-compatible AzimovSource scripts.
 * SPDX-License-Identifier: GPL-2.0-or-later
 * See COPYING for the license and NOTICE.md for the scope of this release.
 */
#ifndef AZIMOV_FIRELANDS_RHYOLITH_MECHANICS_H
#define AZIMOV_FIRELANDS_RHYOLITH_MECHANICS_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>

namespace Firelands::RhyolithMechanics
{
    constexpr std::uint8_t BalanceCenter = 25;
    constexpr std::uint8_t BalanceMaximum = 50;
    constexpr std::uint32_t MagmaFlowTicks = 40;

    constexpr std::uint32_t SaturatingAdd(std::uint32_t left, std::uint32_t right)
    {
        std::uint64_t total = std::uint64_t(left) + right;
        return static_cast<std::uint32_t>(std::min(total, std::uint64_t(std::numeric_limits<std::uint32_t>::max())));
    }

    // Preserve the existing steering-credit formula, not a new mitigation model.
    // Bound before converting to uint32; even administrative burst damage is safe.
    inline std::uint32_t SteeringCredit(std::uint32_t damage, float reductionPercent)
    {
        double percent = std::isfinite(reductionPercent) ? std::clamp(double(reductionPercent), 0.0, 100.0) : 0.0;
        double credit = double(damage) * (100.0 + percent) / 100.0;
        double maximum = double(std::numeric_limits<std::uint32_t>::max());
        return static_cast<std::uint32_t>(std::min(credit, maximum));
    }

    constexpr std::uint8_t BalanceForDamage(std::uint32_t left, std::uint32_t right, bool raid25)
    {
        std::uint32_t threshold = raid25 ? 9000 : 3000;
        std::int64_t offset = std::int64_t(right / threshold) - std::int64_t(left / threshold);
        std::int64_t balance = std::int64_t(BalanceCenter) + offset;
        return static_cast<std::uint8_t>(std::clamp<std::int64_t>(balance, 0, BalanceMaximum));
    }

    // All thresholds reached by this damage event, evaluated BEFORE any UpdateEntry.
    // No percentage float rounding, uint32 multiplication overflow or lethal underflow.
    constexpr std::uint8_t TransformationsAfterDamage(std::uint32_t health, std::uint32_t maximum, std::uint32_t damage)
    {
        if (!maximum)
            return 0;

        std::uint64_t remaining = health > damage ? health - damage : 0;
        std::uint8_t count = 0;
        for (std::uint32_t threshold : { 75u, 50u, 25u })
            if (remaining * 100 <= std::uint64_t(maximum) * threshold)
                ++count;
        return count;
    }

    // 2011-08-16 hotfix changes the NORMAL reduction from ten to sixteen stacks.
    constexpr std::uint8_t ObsidianArmorLoss(bool heroic)
    {
        return heroic ? 10 : 16;
    }

    constexpr float MagmaFlowDistance(std::uint32_t tick, bool heroic)
    {
        float length = heroic ? 40.0f : 30.0f;
        return float(std::min(tick, MagmaFlowTicks)) * (length / float(MagmaFlowTicks));
    }
}

#endif
