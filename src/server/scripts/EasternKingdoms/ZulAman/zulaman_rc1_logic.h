/* Zul'Aman RC1. GPL-2.0-or-later. Pure, tested encounter-state rules.
 * No database, clock, engine or player inventory access in this header.
 */
#ifndef ZULAMAN_RC1_LOGIC_H
#define ZULAMAN_RC1_LOGIC_H
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <istream>
#include <limits>
#include <ostream>
#include <string>

namespace ZulAman::RC1
{
constexpr std::uint32_t RunNotStarted = 0, RunInProgress = 1, RunFailed = 2, RunDone = 3;
constexpr std::uint32_t AllAvatars = 15;
constexpr std::uint64_t InitialSeconds = 15 * 60, BonusSeconds = 5 * 60, MaxSeconds = 25 * 60;

inline bool UnsignedToken(std::istream& in, std::uint64_t& value)
{
    std::string token;
    if (!(in >> token) || token.empty() || token.front() < '0' || token.front() > '9')
        return false;
    auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
    return error == std::errc() && end == token.data() + token.size();
}

struct SpeedRun
{
    std::uint32_t state = RunNotStarted, rescued = 0, freed = 0;
    std::uint64_t deadline = 0;
    std::uint32_t consumed = 0;

    bool Start(std::uint64_t now, std::uint32_t completedBossMask)
    {
        if (state != RunNotStarted || completedBossMask || now > std::numeric_limits<std::uint64_t>::max() - MaxSeconds)
            return false;
        state = RunInProgress;
        deadline = now + InitialSeconds;
        return true;
    }

    bool Tick(std::uint64_t now)
    {
        if (state != RunInProgress || now < deadline)
            return false;
        state = RunFailed;
        deadline = 0;
        return true;
    }

    bool AvatarDone(std::uint32_t index, std::uint64_t now)
    {
        bool changed = Tick(now); // Equality with the deadline is too late.
        if (state != RunInProgress || index >= 4 || (rescued & (1u << index)))
            return changed;
        rescued |= 1u << index;
        if (index == 0 || index == 1)
            deadline += BonusSeconds;
        if (rescued == AllAvatars)
        {
            state = RunDone;
            deadline = 0;
        }
        return true;
    }

    bool Free(std::uint32_t index)
    {
        if (index >= 4 || !(rescued & (1u << index)) || (freed & (1u << index)))
            return false;
        freed |= 1u << index;
        return true;
    }

    bool RewardAvailable(std::uint32_t index = 3) const
    {
        if (index >= 4 || (index == 3 && (state != RunDone || rescued != AllAvatars)))
            return false;
        std::uint32_t bit = 1u << index;
        return (freed & bit) && !(consumed & bit);
    }

    bool ConsumeReward(std::uint32_t index = 3)
    {
        if (!RewardAvailable(index))
            return false;
        consumed |= 1u << index;
        return true;
    }

    std::uint32_t Minutes(std::uint64_t now) const
    {
        if (state != RunInProgress || now >= deadline)
            return 0;
        std::uint64_t seconds = deadline - now;
        return std::uint32_t(std::min<std::uint64_t>(25, seconds / 60 + (seconds % 60 != 0)));
    }

    void Write(std::ostream& out, std::uint64_t now) const
    {
        // Keep the legacy first two fields, then an explicitly versioned suffix.
        out << state << ' ' << Minutes(now) << " ZA_RC1 " << deadline << ' '
            << rescued << ' ' << freed << ' ' << consumed;
    }

    bool Read(std::istream& in, std::uint32_t doneMask, std::uint64_t now)
    {
        SpeedRun candidate;
        std::uint64_t savedState = 0, legacyMinutes = 0;
        if (!UnsignedToken(in, savedState) || !UnsignedToken(in, legacyMinutes) || savedState > RunDone || legacyMinutes > 25)
            return false;
        candidate.state = std::uint32_t(savedState);
        std::string tag;
        if (!(in >> tag))
        {
            // Old IN_PROGRESS saves have no trustworthy deadline/rescue proof.
            // Never restart a timer, re-award bonus minutes or invent rescued prisoners.
            if (candidate.state != RunNotStarted || doneMask)
                candidate.state = RunFailed;
            *this = candidate;
            return true;
        }
        std::uint64_t rescuedValue = 0, freedValue = 0, consumedValue = 0;
        if (tag != "ZA_RC1" || !UnsignedToken(in, candidate.deadline)
            || !UnsignedToken(in, rescuedValue) || !UnsignedToken(in, freedValue)
            || !UnsignedToken(in, consumedValue) || rescuedValue > AllAvatars
            || freedValue > AllAvatars || consumedValue > AllAvatars || (in >> tag))
            return false;
        candidate.rescued = std::uint32_t(rescuedValue);
        candidate.freed = std::uint32_t(freedValue);
        candidate.consumed = std::uint32_t(consumedValue);
        if ((candidate.rescued & ~doneMask) || (candidate.freed & ~candidate.rescued)
            || ((candidate.consumed & ~candidate.freed) || ((candidate.consumed & 8u) && candidate.state != RunDone))
            || (candidate.state == RunDone && candidate.rescued != AllAvatars)
            || (candidate.state == RunInProgress && candidate.rescued == AllAvatars)
            || (candidate.state != RunInProgress && candidate.deadline)
            || (candidate.state == RunNotStarted && (doneMask || candidate.rescued || candidate.freed))
            || (candidate.state == RunInProgress && (!candidate.deadline
                || (candidate.deadline > now && candidate.deadline - now > MaxSeconds))))
            return false;
        candidate.Tick(now);
        *this = candidate;
        return true;
    }
};

inline bool Prerequisites(std::uint32_t boss, std::uint32_t doneMask)
{
    if (boss >= 6)
        return false;
    if (boss == 4)
        return (doneMask & AllAvatars) == AllAvatars;
    if (boss == 5)
        return (doneMask & 31u) == 31u;
    return true;
}

// Do not let a very large hit skip a mandatory phase or kill a split-phase actor.
inline std::uint32_t ClampToThreshold(std::uint32_t health, std::uint32_t maximum,
    std::uint32_t damage, std::uint32_t percent)
{
    std::uint32_t floor = std::max<std::uint32_t>(1, std::uint32_t(std::uint64_t(maximum) * percent / 100));
    return health > floor ? std::min(damage, health - floor) : 0;
}

inline bool ReachesThreshold(std::uint32_t health, std::uint32_t maximum,
    std::uint32_t damage, std::uint32_t percent)
{
    std::uint32_t floor = std::max<std::uint32_t>(1, std::uint32_t(std::uint64_t(maximum) * percent / 100));
    return health <= floor || damage >= health - floor;
}
}
#endif
