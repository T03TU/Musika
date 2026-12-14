#pragma once

#include "Project.h"
#include "SamplerSettings.h"
#include <memory>

namespace musika::engine
{
/**
 * Stage A offline precomputed cache builder.
 * Returns nullptr when keepOnDisk is enabled or no resampling / precomputed FX /
 * offline stretching transforms are needed (meaning raw Sample can be used directly).
 */
std::shared_ptr<const Sample> rebuildPrecomputedCache(const Sample& raw,
                                                      const SamplerSettings& settings,
                                                      double projectBpm,
                                                      double targetSampleRate);

/**
 * Returns peak amplitude in dBFS (clamped to -96.0 dBFS for silence).
 */
float computeSamplePeakDb(const Sample& sample) noexcept;

/**
 * Estimates the rhythmic 16th-note step length of a sample at the given BPM.
 */
int detectStepLength(const Sample& sample, double bpm) noexcept;
} // namespace musika::engine
