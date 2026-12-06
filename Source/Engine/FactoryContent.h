#pragma once
#include <array>

namespace uz
{
struct SampleSlot;
struct Pattern;

namespace factory
{
// Synthesises the factory samples (bank A) and the demo pattern (pattern A-1).
// Everything is generated procedurally, so no third-party audio is shipped.
void build (std::array<SampleSlot, 32>& slots, std::array<Pattern, 32>& patterns, double& patternBpm);
}
} // namespace uz
