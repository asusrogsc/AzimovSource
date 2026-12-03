/*
 * Copyright (C) 2026 AzimovSource contributors
 * GPL v2 or later; see COPYING.
 * Encounter policy/geometry, independent of engine headers for executable tests.
 */
#ifndef AZIMOV_ALYSRAZOR_MECHANICS_H
#define AZIMOV_ALYSRAZOR_MECHANICS_H
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace Firelands::AlysrazorCombat::Mechanics
{
using Milliseconds = std::uint32_t;
constexpr float Pi = 3.14159265358979323846f;
constexpr float CenterX = -42.06f, CenterY = -276.10f, GroundZ = 54.4f;
constexpr float ArenaRadius = 110.0f, WindRadius = 60.0f;
constexpr float FlightZ = 126.0f;
constexpr Milliseconds TornadoDuration = 33000, TornadoWindup = 3000;
constexpr Milliseconds NoPlayersGrace = 5000, FlightWatchdog = 15000;
// Reconstructed from DBM Cata's combat-log timers, not an original movement sniff.
constexpr Milliseconds AirDuration(bool heroic, bool first)
{
    return heroic ? (first ? 243000u : 225000u) : (first ? 196000u : 179000u);
}
constexpr std::array<Milliseconds, 2> StormTimes(bool first)
{
    return first ? std::array<Milliseconds, 2>{94000, 177000} : std::array<Milliseconds, 2>{70000, 153000};
}
constexpr std::array<Milliseconds, 6> HeraldTimes(bool first)
{
    return first ? std::array<Milliseconds, 6>{30000, 61000, 109000, 140000, 199000, 230000}
                 : std::array<Milliseconds, 6>{18000, 49000, 85000, 116000, 175000, 206000};
}
// Hatch times; mother travel and the ten-second egg warning precede them.
constexpr std::array<Milliseconds, 3> HatchTimes(bool heroic, bool first)
{
    return heroic ? (first ? std::array<Milliseconds, 3>{37000, 115000, 198000}
                           : std::array<Milliseconds, 3>{22000, 91000, 174000})
                  : std::array<Milliseconds, 3>{first ? 47000u : 32000u, 0, 0};
}
constexpr std::array<Milliseconds, 6> InitiateTimes(bool heroic, bool first)
{
    std::array<Milliseconds, 6> a = heroic ? std::array<Milliseconds, 6>{27000, 49000, 112000, 133000, 154000, 194000}
                                         : std::array<Milliseconds, 6>{27000, 58000, 89000, 110000, 131000, 152000};
    if (!first)
        for (auto& t : a)
            t -= 13500;
    return a;
}
// Post-September-2011 feather availability; damage/health stay in the user's DB/DBC.
constexpr unsigned FeatherCount(bool raid25) { return raid25 ? 22u : 9u; }
constexpr unsigned FeathersAtTick(unsigned total, unsigned tick, unsigned ticks = 9)
{
    return ticks && tick >= 1 && tick <= ticks ? total * tick / ticks - total * (tick - 1) / ticks : 0;
}
inline bool Expired(Milliseconds& timer, Milliseconds diff)
{
    if (diff < timer) { timer -= diff; return false; }
    timer = 0;
    return true;
}
inline float Normalize(float angle)
{
    angle = std::fmod(angle, 2.0f * Pi);
    return angle < 0.0f ? angle + 2.0f * Pi : angle;
}
struct Point { float x, y, z; };
inline bool Finite(Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
inline float Distance2DSquared(Point a, Point b)
{
    float const x = a.x - b.x, y = a.y - b.y;
    return x*x + y*y;
}
inline bool InArena(Point p)
{
    return Finite(p) && p.z >= 40.0f && p.z <= 195.0f
        && Distance2DSquared(p, {CenterX, CenterY, GroundZ}) <= ArenaRadius * ArenaRadius;
}
// An owned, dead meteor is a finite obstruction, NOT an infinite 2-D wall.
// Intersect the source->target ray with a vertical cylinder (radius 5, height 8).
// Reject obstacles behind either endpoint and flyers above the rock.
inline bool Sheltered(Point source, Point target, Point rock, float radius = 5.0f, float height = 10.0f)
{
    if (!Finite(source) || !Finite(target) || !Finite(rock) || radius <= 0 || height <= 0)
        return false;
    double const dx = target.x - source.x, dy = target.y - source.y, dz = target.z - source.z;
    double const len2 = dx*dx + dy*dy;
    if (len2 < 0.0001)
        return false;
    double const px = rock.x - source.x, py = rock.y - source.y;
    double const projection = (px*dx + py*dy) / len2;
    if (projection <= 0.0 || projection >= 1.0)
        return false;
    double const perpendicular2 = std::max(0.0, px*px + py*py - projection*projection*len2);
    if (perpendicular2 > double(radius)*radius)
        return false;
    double const delta = std::sqrt((double(radius)*radius - perpendicular2) / len2);
    double const nearT = std::max(0.0, projection - delta), farT = std::min(1.0, projection + delta);
    double const z1 = source.z + nearT*dz, z2 = source.z + farT*dz;
    return std::min(z1,z2) <= rock.z + height && std::max(z1,z2) >= rock.z - 0.5f;
}
inline std::uint32_t ImprintDamage(std::uint32_t damage, std::int32_t percent, bool owner)
{
    if (!owner || percent <= 0)
        return damage;
    std::uint64_t const result = std::uint64_t(damage) * (100u + std::uint64_t(percent)) / 100u;
    return std::uint32_t(std::min(result, std::uint64_t(std::numeric_limits<std::uint32_t>::max())));
}
constexpr unsigned TornadoCount(unsigned lane) { return lane < 4 ? lane + 2 : 0; }
constexpr float TornadoRadius(unsigned lane) { return 17.0f + 11.0f * lane; }
inline Point Orbit(unsigned lane, float angle)
{
    return {CenterX + TornadoRadius(lane)*std::cos(angle), CenterY + TornadoRadius(lane)*std::sin(angle), GroundZ};
}
}
#endif
