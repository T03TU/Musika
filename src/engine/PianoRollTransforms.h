// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "MidiScale.h"
#include "Pattern.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <span>
#include <vector>

namespace musika::engine::transforms
{
inline std::vector<int> effectiveIndices(const std::vector<MidiNoteEvent>& notes,
                                         std::span<const int> selection)
{
    if (!selection.empty())
        return { selection.begin(), selection.end() };
    std::vector<int> all(notes.size());
    std::iota(all.begin(), all.end(), 0);
    return all;
}

struct QuantizeParams
{
    Tick snapTicks { ticksPerStep };
    float strength { 1.0f };
    float swing { 0.0f };
    bool quantizeStart { true };
    bool quantizeDuration { true };
};

inline bool quantize(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                     const QuantizeParams& params, Tick patternLength = ticksPerBar)
{
    if (notes.empty() || params.snapTicks <= 0)
        return false;
    const float k = std::clamp(params.strength, 0.0f, 1.0f);
    const float sw = std::clamp(params.swing, 0.0f, 0.75f);
    bool changed = false;
    for (const int idx : effectiveIndices(notes, selection))
    {
        if (idx < 0 || static_cast<std::size_t>(idx) >= notes.size())
            continue;
        auto& n = notes[static_cast<std::size_t>(idx)];
        Tick nextStart = n.start;
        if (params.quantizeStart)
        {
            const auto gridIdx = std::llround(static_cast<double>(n.start) / params.snapTicks);
            Tick snappedStart = static_cast<Tick>(gridIdx) * params.snapTicks;
            if ((gridIdx & 1) != 0 && sw > 0.0f)
                snappedStart += static_cast<Tick>(std::llround(static_cast<double>(params.snapTicks) * sw * 0.5));
            nextStart = std::clamp(n.start + static_cast<Tick>(std::llround((snappedStart - n.start) * k)),
                                   0, std::max(0, patternLength - 1));
        }
        Tick nextDur = std::min(n.duration, std::max(1, patternLength - nextStart));
        if (params.quantizeDuration)
        {
            const Tick snappedDur = std::max(params.snapTicks,
                static_cast<Tick>(std::llround(static_cast<double>(n.duration) / params.snapTicks)) * params.snapTicks);
            nextDur = std::clamp(n.duration + static_cast<Tick>(std::llround((snappedDur - n.duration) * k)),
                                 1, std::max(1, patternLength - nextStart));
        }
        changed |= (n.start != nextStart || n.duration != nextDur);
        n.start = nextStart;
        n.duration = nextDur;
    }
    return changed;
}

inline bool quantize(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                     Tick snapTicks, float strength = 1.0f, Tick patternLength = ticksPerBar)
{
    return quantize(notes, selection, QuantizeParams { snapTicks, strength, 0.0f, true, true }, patternLength);
}

struct ArpParams
{
    enum class Direction { up, down, upDown, downUp, random };
    enum class Mode { chordTones, triad, seventh, octaves, scale };

    Direction direction { Direction::up };
    Mode mode { Mode::chordTones };
    Tick stepTicks { ticksPerStep };
    int octaveRange { 1 };
    float gate { 0.9f };
    float swing { 0.0f };
    std::uint32_t seed { 42u };
};

inline bool arpeggiate(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                       const ArpParams& params, int scaleRoot, std::uint16_t scaleMask,
                       Tick patternLength)
{
    if (notes.empty() || params.stepTicks <= 0)
        return false;
    auto targets = effectiveIndices(notes, selection);
    std::sort(targets.begin(), targets.end(), [&](int a, int b)
    {
        const auto& na = notes[static_cast<std::size_t>(a)];
        const auto& nb = notes[static_cast<std::size_t>(b)];
        return na.start != nb.start ? na.start < nb.start : na.noteNumber < nb.noteNumber;
    });

    const int octaves = std::clamp(params.octaveRange, 1, 4);
    const float gate = std::clamp(params.gate, 0.1f, 1.0f);
    const float swing = std::clamp(params.swing, 0.0f, 0.75f);
    std::uint32_t rng = params.seed == 0 ? 1u : params.seed;
    auto nextRand = [&rng]() noexcept -> std::uint32_t
    {
        rng = rng * 1664525u + 1013904223u;
        return (rng >> 8) & 0xffffu;
    };

    std::vector<MidiNoteEvent> additions;
    std::vector<int> toRemove;

    std::size_t i = 0;
    while (i < targets.size())
    {
        const auto& first = notes[static_cast<std::size_t>(targets[i])];
        if (first.isSlide())
        {
            ++i;
            continue;
        }
        std::vector<int> group { targets[i] };
        Tick groupEnd = first.start + first.duration;
        std::size_t j = i + 1;
        while (j < targets.size())
        {
            const auto& cand = notes[static_cast<std::size_t>(targets[j])];
            if (!cand.isSlide() && std::abs(cand.start - first.start) <= ticksPerStep / 4)
            {
                group.push_back(targets[j]);
                groupEnd = std::max(groupEnd, cand.start + cand.duration);
                ++j;
            }
            else
                break;
        }
        i = j;

        const Tick span = groupEnd - first.start;
        if (span < params.stepTicks)
            continue;

        // Build base pitch sequence for this chord/note group
        std::vector<int> basePitches;
        if (params.mode == ArpParams::Mode::chordTones && group.size() > 1)
        {
            for (const int idx : group)
                basePitches.push_back(notes[static_cast<std::size_t>(idx)].noteNumber);
        }
        else
        {
            const int root = first.noteNumber;
            std::vector<int> intervals;
            switch (params.mode)
            {
                case ArpParams::Mode::octaves: intervals = { 0, 12 }; break;
                case ArpParams::Mode::seventh: intervals = { 0, 4, 7, 11 }; break;
                case ArpParams::Mode::scale:   intervals = { 0, 2, 4, 5, 7, 9, 11 }; break;
                case ArpParams::Mode::triad:
                case ArpParams::Mode::chordTones:
                default:                       intervals = { 0, 4, 7, 12 }; break;
            }
            for (const int semi : intervals)
            {
                int p = std::clamp(root + semi, 0, 127);
                if (scaleMask != midiScales.front().mask)
                    p = snapMidiPitch(p, scaleRoot, scaleMask);
                basePitches.push_back(p);
            }
        }
        std::sort(basePitches.begin(), basePitches.end());
        basePitches.erase(std::unique(basePitches.begin(), basePitches.end()), basePitches.end());

        std::vector<int> pool;
        for (int oct = 0; oct < octaves; ++oct)
            for (const int p : basePitches)
                if (p + oct * 12 <= 127)
                    pool.push_back(p + oct * 12);
        if (pool.empty())
            continue;

        std::vector<int> sequence;
        switch (params.direction)
        {
            case ArpParams::Direction::down:
                sequence.assign(pool.rbegin(), pool.rend());
                break;
            case ArpParams::Direction::upDown:
                sequence = pool;
                for (int k = static_cast<int>(pool.size()) - 2; k > 0; --k)
                    sequence.push_back(pool[static_cast<std::size_t>(k)]);
                break;
            case ArpParams::Direction::downUp:
                sequence.assign(pool.rbegin(), pool.rend());
                for (std::size_t k = 1; k + 1 < pool.size(); ++k)
                    sequence.push_back(pool[k]);
                break;
            case ArpParams::Direction::random:
            case ArpParams::Direction::up:
            default:
                sequence = pool;
                break;
        }

        const int steps = std::max(1, span / params.stepTicks);
        if (notes.size() + additions.size() + static_cast<std::size_t>(steps) > maxNotesPerChannel)
            break;

        for (const int idx : group)
            toRemove.push_back(idx);

        for (int step = 0; step < steps; ++step)
        {
            const Tick swingShift = ((step & 1) != 0 && swing > 0.0f)
                ? static_cast<Tick>(std::llround(static_cast<double>(params.stepTicks) * swing * 0.5))
                : 0;
            const Tick start = std::min(patternLength - 1, first.start + step * params.stepTicks + swingShift);
            const Tick rawDur = std::max<Tick>(1, static_cast<Tick>(std::llround(params.stepTicks * gate)));
            const Tick dur = std::clamp(rawDur, 1, std::max(1, patternLength - start));
            const int pitch = params.direction == ArpParams::Direction::random
                ? sequence[nextRand() % sequence.size()]
                : sequence[static_cast<std::size_t>(step) % sequence.size()];

            auto n = first;
            n.noteNumber = pitch;
            n.start = start;
            n.duration = dur;
            additions.push_back(n);
        }
    }

    if (toRemove.empty())
        return false;
    std::sort(toRemove.rbegin(), toRemove.rend());
    for (const int idx : toRemove)
        notes.erase(notes.begin() + idx);
    notes.insert(notes.end(), additions.begin(), additions.end());
    return true;
}

inline bool arpeggiate(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                       Tick stepTicks, int octaveRange, int scaleRoot, std::uint16_t scaleMask,
                       Tick patternLength)
{
    ArpParams p;
    p.stepTicks = stepTicks;
    p.octaveRange = octaveRange;
    return arpeggiate(notes, selection, p, scaleRoot, scaleMask, patternLength);
}

struct StrumParams
{
    enum class Direction { up, down, alternate };
    Tick offsetTicks { ticksPerStep / 4 };
    Direction direction { Direction::up };
    float tension { 0.0f };
    float velocityRamp { 0.05f };
    bool preserveEnds { true };
};

inline bool strumize(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                     const StrumParams& params, Tick patternLength)
{
    if (notes.empty() || params.offsetTicks <= 0)
        return false;
    auto targets = effectiveIndices(notes, selection);
    std::sort(targets.begin(), targets.end(), [&](int a, int b)
    {
        const auto& na = notes[static_cast<std::size_t>(a)];
        const auto& nb = notes[static_cast<std::size_t>(b)];
        return na.start != nb.start ? na.start < nb.start : na.noteNumber < nb.noteNumber;
    });
    bool changed = false;
    int chordNum = 0;
    std::size_t i = 0;
    while (i < targets.size())
    {
        const Tick baseStart = notes[static_cast<std::size_t>(targets[i])].start;
        std::size_t j = i + 1;
        while (j < targets.size() && std::abs(notes[static_cast<std::size_t>(targets[j])].start - baseStart) <= ticksPerStep / 4)
            ++j;
        const std::size_t chordCount = j - i;
        if (chordCount > 1)
        {
            const bool reverse = params.direction == StrumParams::Direction::down
                || (params.direction == StrumParams::Direction::alternate && (chordNum & 1) != 0);
            const double totalSpread = static_cast<double>(chordCount - 1) * static_cast<double>(params.offsetTicks);
            const double expPower = std::pow(2.0, std::clamp(static_cast<double>(params.tension), -1.0, 1.0) * 1.5);
            for (std::size_t k = 0; k < chordCount; ++k)
            {
                const std::size_t order = reverse ? (chordCount - 1 - k) : k;
                auto& n = notes[static_cast<std::size_t>(targets[i + k])];
                if (n.isSlide())
                    continue;
                const double t = static_cast<double>(order) / static_cast<double>(chordCount - 1);
                const Tick shift = static_cast<Tick>(std::llround(std::pow(t, expPower) * totalSpread));
                const Tick origEnd = n.start + n.duration;
                const Tick nextStart = std::min(patternLength - 1, n.start + shift);
                const Tick nextDur = params.preserveEnds
                    ? std::max(1, origEnd - nextStart)
                    : std::clamp(n.duration, 1, patternLength - nextStart);
                const float nextVel = std::clamp(n.velocity - params.velocityRamp * static_cast<float>(chordCount - 1 - order), 0.1f, 1.0f);
                changed |= (n.start != nextStart || n.duration != nextDur || n.velocity != nextVel);
                n.start = nextStart;
                n.duration = nextDur;
                n.velocity = nextVel;
            }
            ++chordNum;
        }
        i = j;
    }
    return changed;
}

inline bool strumize(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                     Tick offsetTicks, float velocityRamp, Tick patternLength)
{
    StrumParams p;
    p.offsetTicks = offsetTicks;
    p.velocityRamp = velocityRamp;
    return strumize(notes, selection, p, patternLength);
}

struct ChopParams
{
    Tick sliceTicks { ticksPerStep / 2 };
    float acceleration { 1.0f };
    float gate { 1.0f };
    float velocityRamp { 0.35f };
    float panSpread { 0.25f };
};

inline bool chop(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                 const ChopParams& params)
{
    if (notes.empty() || params.sliceTicks <= 0)
        return false;
    const auto targets = effectiveIndices(notes, selection);
    const float accel = std::clamp(params.acceleration, 0.5f, 2.0f);
    const float gate = std::clamp(params.gate, 0.15f, 1.0f);
    std::vector<MidiNoteEvent> additions;
    std::vector<int> toRemove;
    for (const int idx : targets)
    {
        if (idx < 0 || static_cast<std::size_t>(idx) >= notes.size())
            continue;
        const auto& src = notes[static_cast<std::size_t>(idx)];
        if (src.isSlide() || src.duration < params.sliceTicks * 2)
            continue;
        const int pieces = std::max(2, src.duration / params.sliceTicks);
        if (notes.size() + additions.size() + static_cast<std::size_t>(pieces) > maxNotesPerChannel)
            break;
        toRemove.push_back(idx);
        for (int i = 0; i < pieces; ++i)
        {
            const double t0 = std::pow(static_cast<double>(i) / pieces, static_cast<double>(accel));
            const double t1 = std::pow(static_cast<double>(i + 1) / pieces, static_cast<double>(accel));
            const Tick pStart = src.start + static_cast<Tick>(std::llround(t0 * src.duration));
            const Tick pEnd = src.start + static_cast<Tick>(std::llround(t1 * src.duration));
            const Tick span = std::max<Tick>(1, pEnd - pStart);
            auto piece = src;
            piece.start = pStart;
            piece.duration = std::max<Tick>(1, static_cast<Tick>(std::llround(span * gate)));
            const float progress = pieces > 1 ? static_cast<float>(i) / static_cast<float>(pieces - 1) : 1.0f;
            const float vScale = params.velocityRamp >= 0.0f
                ? ((1.0f - params.velocityRamp) + params.velocityRamp * progress)
                : (1.0f + params.velocityRamp * progress);
            piece.velocity = std::clamp(src.velocity * vScale, 0.08f, 1.0f);
            piece.pan = std::clamp(src.pan + std::sin(static_cast<float>(i) * 1.1f) * params.panSpread, -1.0f, 1.0f);
            additions.push_back(piece);
        }
    }
    if (toRemove.empty())
        return false;
    std::sort(toRemove.rbegin(), toRemove.rend());
    for (const int idx : toRemove)
        notes.erase(notes.begin() + idx);
    notes.insert(notes.end(), additions.begin(), additions.end());
    return true;
}

inline bool chop(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                 Tick sliceTicks, float velocityRamp = 0.35f, float panSpread = 0.25f)
{
    ChopParams p;
    p.sliceTicks = sliceTicks;
    p.velocityRamp = velocityRamp;
    p.panSpread = panSpread;
    return chop(notes, selection, p);
}

struct RandomizeParams
{
    float velocityAmount { 0.15f };
    float panAmount { 0.20f };
    float modXAmount { 0.15f };
    float modYAmount { 0.0f };
    Tick timingJitter { 0 };
    int pitchRange { 0 };
    bool scaleLock { true };
    std::uint32_t seed { 1337u };
};

inline bool randomize(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                      const RandomizeParams& params, int scaleRoot, std::uint16_t scaleMask,
                      Tick patternLength)
{
    if (notes.empty())
        return false;
    std::uint32_t seed = params.seed == 0 ? 1u : params.seed;
    auto nextRand = [&seed]() noexcept -> float
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>((seed >> 8) & 0xffff) / 32767.5f - 1.0f;
    };
    bool changed = false;
    for (const int idx : effectiveIndices(notes, selection))
    {
        if (idx < 0 || static_cast<std::size_t>(idx) >= notes.size())
            continue;
        auto& n = notes[static_cast<std::size_t>(idx)];
        n.velocity = std::clamp(n.velocity + nextRand() * params.velocityAmount, 0.05f, 1.0f);
        n.pan = std::clamp(n.pan + nextRand() * params.panAmount, -1.0f, 1.0f);
        n.modX = std::clamp(n.modX + nextRand() * params.modXAmount, 0.0f, 1.0f);
        n.modY = std::clamp(n.modY + nextRand() * params.modYAmount, 0.0f, 1.0f);
        if (params.timingJitter > 0)
        {
            const Tick delta = static_cast<Tick>(std::llround(nextRand() * params.timingJitter));
            n.start = std::clamp(n.start + delta, 0, std::max(0, patternLength - n.duration));
        }
        if (params.pitchRange > 0)
        {
            const int semi = static_cast<int>(std::lround(nextRand() * params.pitchRange));
            int p = std::clamp(n.noteNumber + semi, 0, 127);
            if (params.scaleLock && scaleMask != midiScales.front().mask)
                p = snapMidiPitch(p, scaleRoot, scaleMask);
            n.noteNumber = p;
        }
        changed = true;
    }
    return changed;
}

inline bool randomize(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                      float velAmount, float panAmount, float modXAmount, std::uint32_t seed = 1337u)
{
    RandomizeParams p;
    p.velocityAmount = velAmount;
    p.panAmount = panAmount;
    p.modXAmount = modXAmount;
    p.seed = seed;
    return randomize(notes, selection, p, 0, midiScales.front().mask, ticksPerBar * maxPatternBars);
}

struct FlipParams
{
    bool vertical { true };
    bool horizontal { false };
    bool preserveScale { true };
    int customPivot { -1 };
};

inline bool flip(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                 const FlipParams& params, int scaleRoot, std::uint16_t scaleMask, Tick patternLength)
{
    const auto targets = effectiveIndices(notes, selection);
    if (targets.empty() || (!params.vertical && !params.horizontal))
        return false;
    int low = 127, high = 0;
    Tick minStart = patternLength, maxEnd = 0;
    for (const int idx : targets)
    {
        if (idx < 0 || static_cast<std::size_t>(idx) >= notes.size())
            continue;
        const auto& n = notes[static_cast<std::size_t>(idx)];
        low = std::min(low, n.noteNumber);
        high = std::max(high, n.noteNumber);
        minStart = std::min(minStart, n.start);
        maxEnd = std::max(maxEnd, n.start + n.duration);
    }
    const int pivot2 = params.customPivot >= 0 ? params.customPivot * 2 : (low + high);
    bool changed = false;
    for (const int idx : targets)
    {
        if (idx < 0 || static_cast<std::size_t>(idx) >= notes.size())
            continue;
        auto& n = notes[static_cast<std::size_t>(idx)];
        if (params.vertical)
        {
            int nextPitch = std::clamp(pivot2 - n.noteNumber, 0, 127);
            if (params.preserveScale && scaleMask != midiScales.front().mask)
                nextPitch = snapMidiPitch(nextPitch, scaleRoot, scaleMask);
            changed |= (n.noteNumber != nextPitch);
            n.noteNumber = nextPitch;
        }
        if (params.horizontal)
        {
            const Tick nextStart = std::clamp(minStart + (maxEnd - (n.start + n.duration)), 0, std::max(0, patternLength - n.duration));
            changed |= (n.start != nextStart);
            n.start = nextStart;
        }
    }
    return changed;
}

inline bool flipVertical(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                         int scaleRoot, std::uint16_t scaleMask)
{
    return flip(notes, selection, FlipParams { true, false, true, -1 }, scaleRoot, scaleMask, ticksPerBar * maxPatternBars);
}

struct LegatoParams
{
    Tick gapTicks { 0 };
    bool preserveChords { true };
    bool extendLastToEnd { false };
};

inline bool legato(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                   const LegatoParams& params, Tick patternLength)
{
    auto targets = effectiveIndices(notes, selection);
    if (targets.empty())
        return false;
    std::sort(targets.begin(), targets.end(), [&](int a, int b)
    {
        return notes[static_cast<std::size_t>(a)].start < notes[static_cast<std::size_t>(b)].start;
    });
    const Tick chordTol = params.preserveChords ? ticksPerStep / 4 : 0;
    bool changed = false;
    for (std::size_t i = 0; i < targets.size(); ++i)
    {
        auto& cur = notes[static_cast<std::size_t>(targets[i])];
        if (cur.isSlide())
            continue;
        Tick nextStart = -1;
        for (std::size_t j = i + 1; j < targets.size(); ++j)
        {
            const auto& cand = notes[static_cast<std::size_t>(targets[j])];
            if (!cand.isSlide() && cand.start > cur.start + chordTol)
            {
                nextStart = cand.start;
                break;
            }
        }
        if (nextStart < 0)
        {
            if (!params.extendLastToEnd)
                continue;
            nextStart = patternLength;
        }
        const Tick targetDur = std::clamp((nextStart - cur.start) - params.gapTicks, 1, patternLength - cur.start);
        changed |= (cur.duration != targetDur);
        cur.duration = targetDur;
    }
    return changed;
}

inline bool legato(std::vector<MidiNoteEvent>& notes, std::span<const int> selection, Tick patternLength)
{
    return legato(notes, selection, LegatoParams { 0, true, false }, patternLength);
}

struct LimitParams
{
    int scaleRoot { 0 };
    std::uint16_t scaleMask { 0xfff };
    int minPitch { 0 };
    int maxPitch { 127 };
    bool wrapOctaves { true };
};

inline bool limitToScale(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                         const LimitParams& params)
{
    if (notes.empty())
        return false;
    const int lo = std::clamp(std::min(params.minPitch, params.maxPitch), 0, 127);
    const int hi = std::clamp(std::max(params.minPitch, params.maxPitch), 0, 127);
    bool changed = false;
    for (const int idx : effectiveIndices(notes, selection))
    {
        if (idx < 0 || static_cast<std::size_t>(idx) >= notes.size())
            continue;
        auto& n = notes[static_cast<std::size_t>(idx)];
        int p = n.noteNumber;
        if (params.wrapOctaves && hi - lo >= 12)
        {
            while (p < lo) p += 12;
            while (p > hi) p -= 12;
        }
        p = std::clamp(p, lo, hi);
        if (params.scaleMask != midiScales.front().mask)
            p = std::clamp(snapMidiPitch(p, params.scaleRoot, params.scaleMask), lo, hi);
        changed |= (n.noteNumber != p);
        n.noteNumber = p;
    }
    return changed;
}

inline bool limitToScale(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                         int scaleRoot, std::uint16_t scaleMask, int minPitch = 0, int maxPitch = 127)
{
    return limitToScale(notes, selection, LimitParams { scaleRoot, scaleMask, minPitch, maxPitch, false });
}

enum class HumanizeDistribution
{
    uniform,
    triangular,
    quasiNormal
};

struct HumanizeParams
{
    HumanizeDistribution distribution { HumanizeDistribution::quasiNormal };
    Tick startTimeRef { ticksPerBeat / 8 }; // default 120 ticks at 960 PPQ
    float timeRange { 0.45f };
    float timeOffset { 0.0f };
    float durRange { 0.25f };
    float durOffset { 0.0f };
    float velRange { 0.30f };
    float velOffset { 0.0f };
    Tick minDuration { 20 };
    float minVelocity { 0.05f };
    bool skipSlides { true };
    std::uint32_t seed { 0x4A9F2Cu };
};

struct HumanizeStats
{
    double avgAbsTimeTicks { 0.0 };
    double avgAbsDurationTicks { 0.0 };
    double avgAbsVelocity { 0.0 };
    int affectedNotes { 0 };
};

inline float nextMulberry32(std::uint32_t& state) noexcept
{
    state += 0x6D2B79F5u;
    std::uint32_t t = state;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    t = t ^ (t >> 14);
    return static_cast<float>(t >> 8) * (1.0f / 16777216.0f);
}

inline float sampleHumanizeDistribution(HumanizeDistribution dist, std::uint32_t& rng) noexcept
{
    const auto u = [&rng]() noexcept -> float
    {
        return nextMulberry32(rng) * 2.0f - 1.0f;
    };
    switch (dist)
    {
        case HumanizeDistribution::uniform:
            return u();
        case HumanizeDistribution::triangular:
            return (u() + u()) * 0.5f;
        case HumanizeDistribution::quasiNormal:
        default:
            return (u() + u() + u()) / 3.0f;
    }
}

inline bool humanize(std::vector<MidiNoteEvent>& notes, std::span<const int> selection,
                     const HumanizeParams& params, Tick patternLength = ticksPerBar,
                     HumanizeStats* outStats = nullptr)
{
    if (outStats != nullptr)
        *outStats = HumanizeStats {};
    if (notes.empty() || patternLength <= 0)
        return false;

    std::uint32_t rng = params.seed;
    auto clampFinite = [](float v, float lo, float hi) noexcept
    {
        return std::isfinite(v) ? std::clamp(v, lo, hi) : 0.0f;
    };
    const float tRng = clampFinite(params.timeRange, 0.0f, 1.0f);
    const float tOff = clampFinite(params.timeOffset, -1.0f, 1.0f);
    const float dRng = clampFinite(params.durRange, 0.0f, 1.0f);
    const float dOff = clampFinite(params.durOffset, -1.0f, 1.0f);
    const float vRng = clampFinite(params.velRange, 0.0f, 1.0f);
    const float vOff = clampFinite(params.velOffset, -1.0f, 1.0f);
    const float minVel = clampFinite(params.minVelocity, 0.0f, 1.0f);
    const Tick refTicks = std::max<Tick>(1, params.startTimeRef);
    const Tick minDur = std::max<Tick>(1, params.minDuration);

    bool changed = false;
    double sumAbsTime = 0.0;
    double sumAbsDur = 0.0;
    double sumAbsVel = 0.0;
    int affected = 0;

    const auto maxStart64 = static_cast<std::int64_t>(std::max<Tick>(0, patternLength - 1));
    for (const int idx : effectiveIndices(notes, selection))
    {
        if (idx < 0 || static_cast<std::size_t>(idx) >= notes.size())
            continue;
        auto& n = notes[static_cast<std::size_t>(idx)];
        if (params.skipSlides && n.isSlide())
            continue;

        const float rTime = sampleHumanizeDistribution(params.distribution, rng);
        const float rDur = sampleHumanizeDistribution(params.distribution, rng);
        const float rVel = sampleHumanizeDistribution(params.distribution, rng);

        const auto dt64 = static_cast<std::int64_t>(std::llround((static_cast<double>(tOff) + static_cast<double>(tRng) * rTime)
                                                                 * static_cast<double>(refTicks)));
        const Tick nextStart = static_cast<Tick>(std::clamp<std::int64_t>(
            static_cast<std::int64_t>(n.start) + dt64, 0, maxStart64));

        const double lenFactor = 1.0 + static_cast<double>(dOff) + static_cast<double>(dRng) * rDur;
        const auto scaledDur64 = static_cast<std::int64_t>(std::llround(static_cast<double>(n.duration) * lenFactor));
        const auto maxDur64 = static_cast<std::int64_t>(std::max<Tick>(1, patternLength - nextStart));
        const Tick nextDur = static_cast<Tick>(std::clamp<std::int64_t>(
            std::max<std::int64_t>(minDur, scaledDur64), 1, maxDur64));

        const float nextVel = std::clamp(n.velocity + vOff + vRng * rVel, minVel, 1.0f);

        sumAbsTime += std::abs(static_cast<double>(nextStart - n.start));
        sumAbsDur += std::abs(static_cast<double>(nextDur - n.duration));
        sumAbsVel += std::abs(static_cast<double>(nextVel - n.velocity));
        ++affected;

        changed |= (n.start != nextStart || n.duration != nextDur || n.velocity != nextVel);
        n.start = nextStart;
        n.duration = nextDur;
        n.velocity = nextVel;
    }

    if (outStats != nullptr && affected > 0)
    {
        const double invCount = 1.0 / static_cast<double>(affected);
        outStats->avgAbsTimeTicks = sumAbsTime * invCount;
        outStats->avgAbsDurationTicks = sumAbsDur * invCount;
        outStats->avgAbsVelocity = sumAbsVel * invCount;
        outStats->affectedNotes = affected;
    }

    return changed;
}
}
