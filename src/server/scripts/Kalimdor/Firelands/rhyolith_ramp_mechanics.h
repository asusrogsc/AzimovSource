/*
 * Rhyolith approach helpers for AzimovSource. GPL-2.0-or-later.
 * These are integration/safety constants, NOT a claim of sniffed 2011 timings.
 * Ground reference points: see MECANIQUES_ET_SOURCES.md. No scripted spline.
 */
#ifndef AZIMOV_RHYOLITH_RAMP_MECHANICS_H
#define AZIMOV_RHYOLITH_RAMP_MECHANICS_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace Firelands::RhyolithRamp
{
struct Point { float x, y, z; };

// Existing ground stalker positions in public Firelands world data. The last
// point is Kar's older TDB position, also present in AzimovSource's old SQL.
inline constexpr std::array<Point, 6> GroundAxis = {{
    {-184.212f, -333.351f, 61.6934f},
    {-207.589f, -348.240f, 70.6132f},
    {-233.549f, -368.045f, 84.9193f},
    {-254.681f, -405.505f, 99.2448f},
    {-293.356f, -423.125f, 102.340f},
    {-327.2726f, -410.9826f, 102.9338f}
}};
inline constexpr std::uint32_t PollMs = 500;
inline constexpr std::uint32_t FirstWaveMs = 2000;
inline constexpr std::uint32_t WaveIntervalMs = 10000;
inline constexpr std::uint32_t EmptyGraceMs = 10000;
inline constexpr std::uint32_t WaveSize = 3; // same in 10/25 N/H; no invented heroic scaling
inline constexpr std::uint32_t DeathLavaCount = 4; // retained from the target fork
inline constexpr std::uint32_t MaxPyrelords = 24; // anti-runaway limit, not retail tuning
inline constexpr std::uint32_t MaxLavaSpawns = 64; // includes every generation of one Kar

inline bool InCorridor(Point p, std::size_t first, std::size_t last, float width, float height)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        return false;
    for (std::size_t i = first; i < last; ++i)
    {
        Point const a = GroundAxis[i], b = GroundAxis[i + 1];
        float const dx = b.x - a.x, dy = b.y - a.y;
        float const t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
        float const px = p.x - (a.x + t * dx), py = p.y - (a.y + t * dy);
        if (px * px + py * py <= width * width && std::fabs(p.z - (a.z + t * (b.z - a.z))) <= height)
            return true;
    }
    return false;
}
inline bool OnSlope(Point p) { return InCorridor(p, 0, 3, 18.0f, 12.0f); }
inline bool InEventArea(Point p)
{
    return OnSlope(p) || InCorridor(p, 3, 5, 38.0f, 14.0f);
}
inline bool InLeashArea(Point p)
{
    return InCorridor(p, 0, 3, 38.0f, 18.0f) || InCorridor(p, 3, 5, 50.0f, 18.0f);
}
inline bool Tick(std::uint32_t& remaining, std::uint32_t diff)
{
    if (diff < remaining) { remaining -= diff; return false; }
    remaining = 0;
    return true;
}

inline bool AcceptMissile(bool running, bool alive, std::uint32_t castGeneration,
    std::uint32_t currentGeneration, std::uint32_t living)
{
    return running && alive && castGeneration == currentGeneration && living < MaxPyrelords;
}

// Real controller logic shared by the AI and deterministic tests. No timer
// accumulation while idle, no burst of overdue waves after a long server tick.
class Gauntlet
{
public:
    enum class Step { None, Wave, Wipe };
    void Reset()
    {
        ++_generation;
        _running = false;
        _nextWave = FirstWaveMs;
        _empty = EmptyGraceMs;
    }
    void Start()
    {
        if (_running)
            return;
        _running = true;
        _nextWave = FirstWaveMs;
        _empty = EmptyGraceMs;
    }
    Step Update(std::uint32_t diff, bool havePlayers)
    {
        if (!_running)
            return Step::None;
        if (!havePlayers)
        {
            if (Tick(_empty, diff))
            {
                Reset();
                return Step::Wipe;
            }
            return Step::None; // freeze waves while there is nobody to hit
        }
        _empty = EmptyGraceMs;
        if (Tick(_nextWave, diff))
        {
            _nextWave = WaveIntervalMs;
            return Step::Wave;
        }
        return Step::None;
    }
    bool Running() const { return _running; }
    std::uint32_t Generation() const { return _generation; }
    bool AcceptMissile(std::uint32_t generation, bool alive, std::uint32_t aliveAdds) const
    {
        return RhyolithRamp::AcceptMissile(_running, alive, generation, _generation, aliveAdds);
    }
private:
    bool _running = false;
    std::uint32_t _generation = 0;
    std::uint32_t _nextWave = FirstWaveMs;
    std::uint32_t _empty = EmptyGraceMs;
};

inline std::uint32_t WaveBudget(std::uint32_t living)
{
    return living >= MaxPyrelords ? 0u : std::min(WaveSize, MaxPyrelords - living);
}
inline bool CanSplit(bool alive, bool engaged, bool localPlayers, std::uint32_t living)
{
    return alive && engaged && localPlayers && living < MaxLavaSpawns;
}
} // namespace Firelands::RhyolithRamp
#endif
