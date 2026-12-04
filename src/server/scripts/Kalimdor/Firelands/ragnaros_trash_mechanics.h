/* Ragnaros approach trash RC1. GPL-2.0-or-later.
 * Engineering safeguards and explicitly provisional tuning, not a retail sniff.
 */
#ifndef AZIMOV_RAGNAROS_TRASH_MECHANICS_H
#define AZIMOV_RAGNAROS_TRASH_MECHANICS_H

#include <array>
#include <atomic>
#include <cstdint>

namespace RagnarosTrash
{
constexpr std::uint32_t MapId = 720;
constexpr std::uint32_t Wielder = 53575, Lava = 53585, Spewer = 53545, Erupter = 53617, Eruption = 53621;
constexpr std::uint32_t RaiseLava = 99503, LavaDamage = 99510;
constexpr std::uint32_t SummonEruption = 99572, Eruption10 = 99573, Eruption25 = 100577;
constexpr std::uint32_t MoltenBolt = 99579, EruptionDamage = 99580, EruptionTrigger = 99581;
constexpr std::uint32_t EruptionAura = 99582, ReactionBolt = 99583;
constexpr std::uint32_t Submerge = 99593, Volley = 99611, Blast = 99613, MoltenVisual = 101032;

// Preserved from the reported WORLD SmartAI, not claimed successful cast times.
constexpr std::uint32_t RaiseFirstMin = 10000, RaiseFirstMax = 15000;
constexpr std::uint32_t RaiseRepeatMin = 25000, RaiseRepeatMax = 30000;
constexpr std::uint32_t VolleyFirstMin = 10000, VolleyFirstMax = 15000;
constexpr std::uint32_t VolleyRepeatMin = 30000, VolleyRepeatMax = 35000;
// Provisional PR18058-derived tuning. See SOURCES_ET_LIMITES.md before raid use.
constexpr std::uint32_t LavaTargets = 4;
constexpr std::uint32_t SubmergeFirst = 15000, SubmergeRepeat = 30000, RecoveryMs = 5500;
constexpr std::uint32_t EruptionFirst = 11000, EruptionRepeat = 25500;
constexpr float LocalRange = 100.0f, LeashRange = 120.0f;
struct Point { float x, y, z; };
constexpr std::array<Point, 3> EmergePoints = {{
    {945.757f, -40.2813f, 37.5921f},
    {910.440f, -73.0209f, 37.6081f},
    {909.955f, -44.4906f, 37.6075f}
}};
inline float DistanceSquared(Point a, Point b)
{
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return x*x + y*y + z*z;
}
inline bool SupportedSpewerHome(Point home) { return DistanceSquared(home, EmergePoints[0]) <= 1.0f; }

// Process-wide token avoids reusing generation1 if an AI is reconstructed on respawn.
inline std::atomic<std::uint32_t> EpochSequence{0};
inline std::uint32_t NewEpoch()
{
    std::uint32_t n;
    do { n = EpochSequence.fetch_add(1, std::memory_order_relaxed) + 1; } while (!n);
    return n;
}
enum class Stage { Surface, Submerged, Recovering };
class Lifecycle
{
public:
    void Stop() { _active = false; _epoch = NewEpoch(); _stage = Stage::Surface; _remaining = 0; }
    void Start() { Stop(); _active = true; }
    bool Live(std::uint32_t epoch) const { return _active && epoch && epoch == _epoch; }
    bool Active() const { return _active; }
    std::uint32_t Epoch() const { return _epoch; }
    Stage Phase() const { return _stage; }
    bool BeginSubmerge(std::uint32_t watchdogMs)
    {
        if (!_active || _stage != Stage::Surface || !watchdogMs) return false;
        _stage = Stage::Submerged; _remaining = watchdogMs; return true;
    }
    bool Emerge(bool naturalExpiry)
    {
        if (!_active || _stage != Stage::Submerged || !naturalExpiry) return false;
        _stage = Stage::Recovering; _remaining = RecoveryMs; return true;
    }
    void CancelSubmerge() { _stage = Stage::Surface; _remaining = 0; }
    // A watchdog expiry only restores Surface. It NEVER triggers a teleport.
    bool Advance(std::uint32_t diff)
    {
        if (!_active || _stage == Stage::Surface) return false;
        if (diff < _remaining) { _remaining -= diff; return false; }
        CancelSubmerge(); return true;
    }
private:
    bool _active = false;
    std::uint32_t _epoch = 0, _remaining = 0;
    Stage _stage = Stage::Surface;
};
}
#endif
