// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <memory>
#include <span>
#include <vector>

namespace musika::hexion
{
inline constexpr int operators = 6, filters = 3, rows = 9, partials = 256;
inline constexpr int maxPoints = 32, tableSize = 2048, tableBands = 9;
inline constexpr std::array factors { 1, 2, 4, 8, 16, 32, 64 };

struct Control
{
    const char* name;
    float min, max, initial, step;
    const char* unit = "";
    const char* choices = nullptr; // Pipe-delimited labels for integer selectors.
};

namespace main { enum { draft, render, hqDraft, hqRender, gibbs, mono, glide, globalPitch, soften,
                        order, pan, volume, detune, sub, phase, env, level, x, y, eqRoute, count }; }
namespace op { enum { ratio, offset, phase, shape, tension, skew, fold, preFilter, noise, global,
                      center, declick, bandLimit, mode, damp, count }; }
namespace filt { enum { type, slope, cut, res, gain, drive, next, volume, count }; }
namespace chorus { enum { order, depth, speed, time, spread, cross, wet, count }; }
namespace delay { enum { time, sync, beats, offset, feedback, mode, tone, wet, count }; }
namespace room { enum { color, low, high, pre, size, diffusion, decay, damping, wet, count }; }
namespace eq { enum { lowHz, lowGain, lowQ, midHz, midGain, midQ, highHz, highGain, highQ, count }; }
namespace art { enum { env, lfo, key, velocity, unison, x, y, random, sources }; }
namespace lfo { enum { speed, tension, skew, width, phase, attack, global, sync, count }; }
namespace target { enum { pan, volume, mod, pitch, phase, damp }; }
namespace filterTarget { enum { cut, res, pan, volume }; }

extern const std::array<Control, main::count> mainControls;
extern const std::array<Control, op::count> opControls;
extern const std::array<Control, filt::count> filterControls;
extern const std::array<Control, chorus::count> chorusControls;
extern const std::array<Control, delay::count> delayControls;
extern const std::array<Control, room::count> roomControls;
extern const std::array<Control, eq::count> eqControls;
extern const std::array<Control, lfo::count> lfoControls;
using PointList = std::vector<struct Point>;

struct Point
{
    float time {}, value {}, tension {};
    int step {};
    bool operator==(const Point&) const = default;
};

struct Curve
{
    PointList points;
    float depth {};
    bool sync {};
    int sustain { -1 }, loopStart { -1 }, loopEnd { -1 };
    bool operator==(const Curve&) const = default;
};

struct Articulation
{
    std::array<Curve, art::sources> curves;
    std::array<float, lfo::count> lfo;
    Articulation();
    bool operator==(const Articulation&) const = default;
};

struct Wavetable
{
    std::array<std::array<float, tableSize + 1>, tableBands> bands {};
    float sample(float phase, float harmonicLimit, bool limited) const noexcept;
};

struct Operator
{
    std::array<float, op::count> values;
    std::array<float, partials> amplitudes {}, phases {};
    std::array<Articulation, 6> articulation;
    bool operator==(const Operator&) const = default;
};

struct Filter
{
    std::array<float, filt::count> values;
    std::array<Articulation, 4> articulation;
    PointList transfer;
    bool operator==(const Filter&) const = default;
};

struct Route
{
    float pan {}, fx {}, out {};
    bool operator==(const Route&) const = default;
};

using OperatorLinks = std::array<std::array<float, operators>, operators>;

struct Patch
{
    Patch();
    bool operator==(const Patch& other) const;

    std::array<float, main::count> global;
    std::array<Operator, operators> osc;
    std::array<Filter, filters> filter;
    OperatorLinks fm {}, rm {};
    std::array<std::array<float, operators>, filters> filterInput {};
    std::array<Route, rows> route;
    std::array<float, chorus::count> chorus;
    std::array<std::array<float, delay::count>, 3> delay;
    std::array<float, room::count> room;
    std::array<float, eq::count> eq;
    bool serialDelay {};
    int preset {};
    uint64_t revision {};
    std::array<std::shared_ptr<const Wavetable>, operators> tables;
    unsigned operatorMask {}, filterMask {};
    std::array<unsigned, operators> fmMask {}, rmMask {}, oscArtMask {};
    std::array<unsigned, filters> filterInputMask {}, filterArtMask {};
};

inline constexpr std::array presetNames {
    "Neuro FM Bass", "Crystal E-Piano / Bell", "Seven-Voice Supersaw", "Acid Saw", "Harp Pluck"
};

Patch factoryPatch(int index);
std::shared_ptr<const Patch> compile(Patch patch, const Patch* previous = nullptr);
juce::var encode(const Patch&);
std::shared_ptr<const Patch> decode(const juce::var&);
float curveValue(std::span<const Point>, float time) noexcept;
float splineValue(std::span<const Point>, float time) noexcept;
float envelopeTime(const Curve&, float age, float releaseAge, bool released) noexcept;
int arpStep(const Curve&, float time) noexcept;
}
