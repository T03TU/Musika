// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Engine.h"
#include "Effects.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <numbers>

namespace musika::hexion
{
namespace
{
constexpr float tau = 2 * std::numbers::pi_v<float>;
constexpr int maxNotes = 16, subvoices = 36, maxHeld = 256, controlPeriod = 24;

void forActive(unsigned mask, auto visit) noexcept
{
    for (; mask != 0; mask &= mask - 1)
        visit(std::countr_zero(mask));
}

float wrap(float phase) noexcept { return phase - std::floor(phase); }
float random(std::uint32_t& seed) noexcept
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed >> 8) * (1.f / 8388608.f) - 1.f;
}

float midiHz(int note) noexcept { return 440.f * std::exp2(static_cast<float>(note - 69) / 12); }

struct ArtTime
{
    double age, beats, releaseAge, releaseBeats, global, globalBeats;
    float key, velocity, unison, x, y, random;
    bool released;
};

float evaluate(const Articulation& a, const ArtTime& time, bool sharedPitch = false, bool pitch = false) noexcept
{
    float result = 0;
    const auto& env = a.curves[art::env];
    if (!env.points.empty() && env.depth != 0)
    {
        const auto age = sharedPitch ? (env.sync ? time.globalBeats : time.global)
                                     : (env.sync ? time.beats : time.age);
        const auto release = env.sync ? time.releaseBeats : time.releaseAge;
        const auto inRelease = time.released && !sharedPitch && env.sustain >= 0;
        const auto t = envelopeTime(env, static_cast<float>(age), static_cast<float>(release),
                                    time.released && !sharedPitch);
        auto value = curveValue(env.points, t);
        if (inRelease)
        {
            const auto sustain = env.points[static_cast<std::size_t>(env.sustain)].time;
            const auto atRelease = envelopeTime(env, static_cast<float>(std::max(0., age - release)), 0, false);
            const auto length = env.points.back().time - sustain;
            const auto correction = curveValue(env.points, atRelease) - curveValue(env.points, sustain);
            value += correction * std::clamp(1.f - static_cast<float>(release) / std::max(.001f, length), 0.f, 1.f);
        }
        result += env.depth * (value + (pitch ? static_cast<float>(arpStep(env, t)) / 12.f : 0.f));
    }

    const auto& l = a.curves[art::lfo];
    if (l.depth != 0)
    {
        const auto& p = a.lfo;
        const auto clock = p[lfo::global] != 0 ? (p[lfo::sync] != 0 ? time.globalBeats : time.global)
                                               : (p[lfo::sync] != 0 ? time.beats : time.age);
        const auto cycles = clock * p[lfo::speed] + p[lfo::phase];
        auto phase = static_cast<float>(cycles - std::floor(cycles));
        const auto midpoint = std::clamp(p[lfo::width] + .42f * p[lfo::skew], .03f, .97f);
        phase = phase < midpoint ? .5f * phase / midpoint : .5f + .5f * (phase - midpoint) / (1 - midpoint);
        auto wave = l.points.empty() ? std::sin(tau * phase) : curveValue(l.points, phase);
        if (p[lfo::tension] != 0 && wave != 0)
            wave = std::copysign(std::pow(std::abs(wave), std::exp2(2 * p[lfo::tension])), wave);
        const auto fade = p[lfo::attack] > 0 ? std::min(1.f, static_cast<float>(time.age) / p[lfo::attack]) : 1.f;
        result += l.depth * wave * fade;
    }

    const std::array inputs { time.key, time.velocity, time.unison, time.x, time.y, time.random };
    for (std::size_t i = 0; i < inputs.size(); ++i)
    {
        const auto& mapping = a.curves[i + art::key];
        if (mapping.depth != 0)
            result += mapping.depth * curveValue(mapping.points, inputs[i]);
    }
    return std::clamp(result, -4.f, 4.f);
}

int sections(float slope) noexcept
{
    return (slope >= 3 ? 2 : static_cast<int>(slope) + 1);
}

float resonance(float res, float slope) noexcept
{
    const auto q = .52f + res * res * 9.f;
    return q * (slope == 3 ? .65f : slope == 4 ? 1.4f : 1.f);
}

float feedbackResonance(float res, float slope) noexcept
{
    return std::min(1.f, res * (slope == 3 ? .65f : slope == 4 ? 1.35f : 1.f));
}

engine::Biquad biquad(int kind, float frequency, float q, float gain, float rate) noexcept
{
    const auto w = tau * std::clamp(frequency, 5.f, .45f * rate) / rate;
    const auto s = std::sin(w), c = std::cos(w);
    const auto a = s / (2 * q);
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1 + a, a1 = -2 * c, a2 = 1 - a;
    switch (kind)
    {
        case 4: b0 = a; b2 = -a; break;
        case 5: b0 = b2 = 1; b1 = -2 * c; break;
        case 6: b0 = b2 = (1 + c) * .5; b1 = -(1 + c); break;
        case 7: b0 = 1 - a; b1 = a1; b2 = 1 + a; break;
        case 8: case 9: case 10:
        {
            engine::EffectParameters values {};
            const auto band = kind - 8;
            values[3 * band] = frequency;
            values[3 * band + 1] = gain;
            values[3 * band + 2] = q;
            return engine::trackEqualizerBand(values, band, rate);
        }
        default: b0 = b2 = (1 - c) * .5; b1 = 1 - c; break;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

struct FilterState
{
    struct Stage { float a {}, b {}; };
    std::array<Stage, 6> stages {};
    engine::Biquad coefficients;
    float frequency {}, q {}, rate {}, gain {}, g {}, r {}, ap {}, phaser {};
    int kind { -1 };

    void update(int type, float hz, float quality, float db, float internalRate) noexcept
    {
        if (kind == type && frequency == hz && q == quality && rate == internalRate && gain == db)
            return;
        if (kind != type) { stages = {}; phaser = 0; }
        kind = type; frequency = hz; q = quality; rate = internalRate; gain = db;
        if (type == 0 || type == 11)
        {
            g = std::tan(.5f * tau * hz / rate);
            r = 1.f / (1 + g * (g + 1 / q));
        }
        else if (type == 1 || type == 2)
            g = 1 - std::exp(-tau * hz / rate);
        else if (type == 12)
        {
            const auto t = std::tan(.5f * tau * hz / rate);
            ap = (1 - t) / (1 + t);
        }
        else
            coefficients = biquad(type, hz, q, db, rate);
    }

    float process(float x, int count, float res) noexcept
    {
        switch (kind)
        {
            case 0: case 11:
                for (int i = 0; i < count; ++i)
                {
                    auto& s = stages[static_cast<std::size_t>(i)];
                    const auto input = kind == 11 ? std::tanh(1.8f * x - res * .36f * (std::tanh(s.b + .1f) - .099668f)) : x;
                    const auto v1 = r * (s.a + g * (input - s.b));
                    const auto v2 = s.b + g * v1;
                    s.a = 2 * v1 - s.a;
                    s.b = 2 * v2 - s.b;
                    x = v2;
                }
                break;
            case 1: case 2:
                for (int i = 0; i < count; ++i)
                {
                    auto& s = stages[static_cast<std::size_t>(i)];
                    const auto input = std::tanh(x - res * 2 * s.b);
                    s.a += g * (input - s.a);
                    s.b += g * (s.a - s.b);
                    x = kind == 1 ? s.b : input - 2 * s.a + s.b;
                }
                break;
            case 12:
            {
                auto y = x + .77f * res * phaser;
                for (int i = 0; i < 2 * count; ++i)
                {
                    auto& s = stages[static_cast<std::size_t>(i)];
                    const auto next = s.a - ap * y;
                    s.a = y + ap * next;
                    y = next;
                }
                phaser = y;
                x = .5f * (x + y);
                break;
            }
            default:
                for (int i = 0; i < count; ++i)
                {
                    auto& s = stages[static_cast<std::size_t>(i)];
                    const auto out = coefficients.b0 * x + s.a;
                    s.a = static_cast<float>(coefficients.b1 * x - coefficients.a1 * out + s.b);
                    s.b = static_cast<float>(coefficients.b2 * x - coefficients.a2 * out);
                    x = static_cast<float>(out);
                }
                break;
        }
        if (!std::isfinite(x) || std::abs(x) > 64)
        {
            stages = {}; phaser = 0;
            return 0;
        }
        return x;
    }
};

class FractionalString
{
public:
    void prepare(int length)
    {
        if (length != size)
        {
            ring = std::make_unique_for_overwrite<float[]>(static_cast<std::size_t>(length));
            size = length;
        }
        reset();
    }
    void reset() noexcept { head = filled = 0; last = next = 0; }

    float render(float frequency, float damp, float hostRate, int slice, int factor, std::uint32_t& seed) noexcept
    {
        if (slice == 0)
        {
            last = next;
            const auto lag = std::clamp(hostRate / std::max(8.f, std::abs(frequency)), 2.f, static_cast<float>(size - 2));
            const auto base = static_cast<int>(lag);
            if (filled < base + 1)
                next = random(seed) * .8f;
            else
            {
                const auto read = [&](int offset)
                {
                    const auto index = head - offset;
                    return ring[static_cast<std::size_t>(index < 0 ? index + size : index)];
                };
                const auto low = read(base), high = read(base + 1);
                const auto fraction = lag - static_cast<float>(base);
                const auto center = std::lerp(low, high, fraction);
                const auto neighbors = .5f * (std::lerp(read(base - 1), low, fraction)
                    + std::lerp(high, filled > base + 1 ? read(base + 2) : high, fraction));
                next = std::lerp(center, neighbors, .65f * damp);
                next *= 1 - (.00035f + .013f * damp * damp);
            }
            ring[static_cast<std::size_t>(head)] = next;
            if (++head == size) head = 0;
            filled = std::min(filled + 1, size);
        }
        return std::lerp(last, next, static_cast<float>(slice + 1) / static_cast<float>(factor));
    }

private:
    std::unique_ptr<float[]> ring;
    int size {}, head {}, filled {};
    float last {}, next {};
};

// Each stage emits on alternate input frames. Symmetric taps cost eight multiplies per output.
struct HalfBand
{
    static constexpr int length = 23;
    std::array<std::array<float, length>, 4> history {};
    int cursor {};
    bool odd {};
    bool push(std::array<float, 4>& buses, const std::array<float, length>& taps) noexcept
    {
        for (std::size_t i = 0; i < buses.size(); ++i)
            history[i][static_cast<std::size_t>(cursor)] = buses[i];
        if (++cursor == length) cursor = 0;
        odd = !odd;
        if (odd) return false;
        for (std::size_t i = 0; i < buses.size(); ++i)
        {
            const auto& h = history[i];
            const auto at = [&](int index) { return h[static_cast<std::size_t>((cursor + index) % length)]; };
            auto value = .5f * at(length / 2);
            for (int tap = 0; tap < length / 2; tap += 2)
                value += taps[static_cast<std::size_t>(tap)] * (at(tap) + at(length - 1 - tap));
            buses[i] = value;
        }
        return true;
    }
};

std::array<float, HalfBand::length> halfBandTaps()
{
    std::array<float, HalfBand::length> taps {};
    constexpr int center = HalfBand::length / 2;
    float sum = 0;
    for (int i = 0; i < center; i += 2)
    {
        const auto distance = static_cast<float>(i - center);
        const auto windowPhase = tau * static_cast<float>(i) / (HalfBand::length - 1);
        const auto sinc = std::sin(.25f * tau * distance) / (.5f * tau * distance);
        taps[static_cast<std::size_t>(i)] = sinc * (.42f - .5f * std::cos(windowPhase) + .08f * std::cos(2 * windowPhase));
        sum += taps[static_cast<std::size_t>(i)];
    }
    for (auto& tap : taps) tap *= .25f / sum;
    return taps;
}

struct Note
{
    NoteEvent event;
    std::array<int, 9> sub {};
    int count {};
    unsigned ageOrder {};
    double age {}, beats {}, release {}, releaseBeats {};
    float currentPitch {}, random {};
    bool releasing {};
};

struct Modulation
{
    std::array<std::array<float, 6>, operators> osc {};
    std::array<std::array<float, 4>, filters> filt {};

    void approach(const Modulation& goal, float fraction, const Patch& patch) noexcept
    {
        forActive(patch.operatorMask, [&](int i)
        {
            forActive(patch.oscArtMask[i], [&](int j) { osc[i][j] = std::lerp(osc[i][j], goal.osc[i][j], fraction); });
        });
        forActive(patch.filterMask, [&](int i)
        {
            forActive(patch.filterArtMask[i], [&](int j) { filt[i][j] = std::lerp(filt[i][j], goal.filt[i][j], fraction); });
        });
    }
};

struct SubVoice
{
    std::array<float, operators> phase {}, previous {}, soften {};
    std::array<FractionalString, operators> string;
    std::array<FilterState, filters> filter;
    Modulation modulation {}, goal {};
    float unison {}, rateScale { 1 }, detune {}, weight {}, pan {};
    float cachedPitch { std::numeric_limits<float>::infinity() }, baseHz {};
    bool active {};
    int untilControl {};
    std::uint32_t seed { 1 };

    void configure(const Patch& patch, float spread, int index, int count) noexcept
    {
        const auto& g = patch.global;
        unison = spread;
        rateScale = 1.f + unison * g[main::env] * .6f;
        const bool subOctave = index % 2 != 0 && g[main::sub] > 0;
        detune = unison * g[main::detune] / 100 - (subOctave ? 12.f : 0.f);
        weight = (1 - .65f * std::abs(unison) * (1 - g[main::volume]))
            * (subOctave ? g[main::sub] : 1) / std::sqrt(static_cast<float>(count));
        pan = unison * g[main::pan];
        cachedPitch = std::numeric_limits<float>::infinity();
        modulation = goal = {};
        untilControl = 0;
    }

    void start(const Patch& patch, float spread, double globalSeconds, float noteHz, std::uint32_t noiseSeed) noexcept
    {
        active = true;
        previous = soften = {};
        filter = {};
        seed = noiseSeed;
        for (int i = 0; i < operators; ++i)
        {
            const auto& p = patch.osc[i].values;
            const auto free = p[op::global] != 0 ? globalSeconds * (noteHz * p[op::ratio] + p[op::offset]) : 0;
            phase[i] = wrap(p[op::phase] + static_cast<float>(free - std::floor(free)) + spread * patch.global[main::phase]);
            string[i].reset();
        }
    }
};

struct Buses
{
    Stereo out, fx;
    void add(float value, float pan, const Route& route) noexcept
    {
        if (route.out == 0 && route.fx == 0) return;
        pan = std::clamp(pan + route.pan, -1.f, 1.f);
        const Stereo stereo { value * (1 - std::max(pan, 0.f)), value * (1 + std::min(pan, 0.f)) };
        out += stereo * route.out;
        fx += stereo * route.fx;
    }
};
}

struct Engine::State
{
    Effects effects;
    std::array<Note, maxNotes> voices {};
    std::array<SubVoice, subvoices> subs {};
    std::array<NoteEvent, maxHeld> held {};
    int heldCount {};
    std::array<HalfBand, 6> decimators {};
    const std::array<float, HalfBand::length> taps = halfBandTaps();
    std::uint32_t seed { 0xe9c4d631u };
    unsigned order {};
    int logFactor {}, factor { 1 };
    int decimatorTail {};
    float hostRate { 48000 }, internalRate { 48000 }, x {}, y {};
    double elapsed {}, elapsedBeats {}, pitchClock {}, pitchBeats {};
    float master {}, masterGoal {};
    float beatIncrement {};
    float releaseLimit { .22f }, softenPole {}, glidePole {}, macroPole {}, levelPole {};
    bool inMono {}, anyVoice {}, hq {}, prepared {};
    uint64_t lastRevision {};
    double lastBpm {};

    static float spread(int index, int count) noexcept
    {
        return count == 1 ? 0 : 2.f * static_cast<float>(index) / static_cast<float>(count - 1) - 1;
    }

    void clear() noexcept
    {
        for (auto& sub : subs) sub.active = false;
        voices = {};
        heldCount = 0;
        decimators = {};
        decimatorTail = 0;
        effects.reset();
        anyVoice = false;
    }

    void remove(Note& note) noexcept
    {
        for (int i = 0; i < note.count; ++i)
            subs[static_cast<std::size_t>(note.sub[i])].active = false;
        note = {};
    }

    Note& victim() noexcept
    {
        return *std::min_element(voices.begin(), voices.end(), [](const Note& a, const Note& b)
        {
            if ((a.count == 0) != (b.count == 0)) return a.count == 0;
            if (a.releasing != b.releasing) return a.releasing;
            return a.ageOrder < b.ageOrder;
        });
    }

    void start(const NoteEvent& event, const Patch& patch) noexcept
    {
        const auto count = static_cast<int>(patch.global[main::order]);
        auto& note = victim();
        remove(note);
        auto available = static_cast<int>(std::count_if(subs.begin(), subs.end(), [](const SubVoice& v) { return !v.active; }));
        while (available < count)
        {
            auto* oldest = static_cast<Note*>(nullptr);
            for (auto& candidate : voices)
                if (candidate.count > 0 && (oldest == nullptr || (candidate.releasing != oldest->releasing
                        ? candidate.releasing : candidate.ageOrder < oldest->ageOrder)))
                    oldest = &candidate;
            if (oldest == nullptr) return;
            available += oldest->count;
            remove(*oldest);
        }
        if (!anyVoice) pitchClock = pitchBeats = 0;
        anyVoice = true;
        note.event = event;
        note.count = count;
        note.ageOrder = ++order;
        note.beats = event.elapsedBeats;
        note.age = beatIncrement > 0 ? note.beats / (beatIncrement * internalRate) : 0;
        note.currentPitch = static_cast<float>(event.pitch);
        note.random = .5f * (random(seed) + 1);
        for (int i = 0, taken = 0; taken < count; ++i)
        {
            auto& sub = subs[static_cast<std::size_t>(i)];
            if (sub.active) continue;
            note.sub[taken] = i;
            random(seed);
            const auto phaseSpread = spread(taken, count) * .5f * static_cast<float>(count - 1) / static_cast<float>(count);
            sub.configure(patch, spread(taken, count), taken, count);
            sub.start(patch, phaseSpread, elapsed, midiHz(event.pitch), seed);
            ++taken;
        }
    }

    void note(const NoteEvent& event, const Patch& patch) noexcept
    {
        const auto end = held.begin() + heldCount;
        const auto found = std::find_if(held.begin(), end, [&](const NoteEvent& n) { return n.id == event.id; });
        if (found != end)
        {
            std::move(found + 1, end, found);
            --heldCount;
        }
        if (event.velocity > 0)
        {
            if (heldCount == maxHeld)
            {
                std::move(held.begin() + 1, held.end(), held.begin());
                --heldCount;
            }
            held[static_cast<std::size_t>(heldCount++)] = event;
        }
        if (inMono)
        {
            const auto active = std::find_if(voices.begin(), voices.end(), [](const Note& n) { return n.count > 0 && !n.releasing; });
            if (heldCount == 0)
            {
                if (active != voices.end()) active->releasing = true;
            }
            else if (active == voices.end())
                start(held[static_cast<std::size_t>(heldCount - 1)], patch);
            else
                active->event = held[static_cast<std::size_t>(heldCount - 1)];
            return;
        }
        for (auto& voice : voices)
            if (voice.count > 0 && voice.event.id == event.id)
                voice.releasing = true;
        if (event.velocity > 0) start(event, patch);
    }

    void configure(const Patch& patch, bool offline, double bpm) noexcept
    {
        const auto quality = static_cast<int>(patch.global[offline ? main::render : main::draft]);
        const auto highQuality = patch.global[offline ? main::hqRender : main::hqDraft] != 0;
        if (lastRevision == patch.revision && lastBpm == bpm && logFactor == quality && hq == highQuality)
            return;
        if (quality != logFactor)
        {
            decimators = {};
            decimatorTail = 0;
        }
        logFactor = quality;
        factor = factors[static_cast<std::size_t>(quality)];
        internalRate = hostRate * static_cast<float>(factor);
        const auto switchedMode = inMono != (patch.global[main::mono] != 0);
        inMono = patch.global[main::mono] != 0;
        beatIncrement = static_cast<float>(bpm / 60) / internalRate;
        hq = highQuality;
        masterGoal = std::pow(10.f, patch.global[main::level] / 20);
        if (lastRevision == 0)
        {
            master = masterGoal;
            x = patch.global[main::x]; y = patch.global[main::y];
        }
        softenPole = 1 - std::exp(-tau * 950.f / internalRate);
        const auto glide = patch.global[main::glide];
        glidePole = glide > 0 && inMono ? 1 - std::exp(-3000.f / (glide * internalRate)) : 1;
        macroPole = 1 - std::exp(-1.f / (.015f * hostRate));
        levelPole = 1 - std::exp(-1.f / (.008f * hostRate));
        releaseLimit = .16f;
        const auto addRelease = [&](const auto& articulations)
        {
            for (const auto& a : articulations)
            {
                const auto& env = a.curves[art::env];
                if (env.depth == 0 || env.sustain < 0) continue;
                const auto length = env.points.back().time - env.points[static_cast<std::size_t>(env.sustain)].time;
                const auto seconds = env.sync ? length * static_cast<float>(60 / bpm) : length;
                releaseLimit = std::max(releaseLimit, seconds + .008f);
            }
        };
        for (const auto& osc : patch.osc) addRelease(osc.articulation);
        for (const auto& filter : patch.filter) addRelease(filter.articulation);
        for (const auto& voice : voices)
            for (int i = 0; i < voice.count; ++i)
                subs[static_cast<std::size_t>(voice.sub[i])].configure(patch, spread(i, voice.count), i, voice.count);
        if (switchedMode && heldCount > 0)
        {
            for (auto& voice : voices) remove(voice);
            const auto first = inMono ? heldCount - 1 : 0;
            for (int i = first; i < heldCount; ++i) start(held[static_cast<std::size_t>(i)], patch);
        }
        lastRevision = patch.revision;
        lastBpm = bpm;
    }

    void controls(Modulation& result, const Patch& patch, ArtTime time) const noexcept
    {
        forActive(patch.operatorMask, [&](int i)
        {
            forActive(patch.oscArtMask[i], [&](int j)
            {
                const bool pitch = j == target::pitch;
                const bool shared = pitch && patch.global[main::globalPitch] != 0;
                if (shared) { time.global = pitchClock; time.globalBeats = pitchBeats; }
                else { time.global = elapsed; time.globalBeats = elapsedBeats; }
                result.osc[i][j] = evaluate(patch.osc[i].articulation[j], time, shared, pitch);
            });
        });
        time.global = elapsed; time.globalBeats = elapsedBeats;
        forActive(patch.filterMask, [&](int i)
        {
            forActive(patch.filterArtMask[i], [&](int j)
            {
                result.filt[i][j] = evaluate(patch.filter[i].articulation[j], time);
            });
        });
    }

    void renderSub(Buses& result, SubVoice& sub, const Note& note, int slice, const Patch& patch) noexcept
    {
        const auto& g = patch.global;
        const auto rateScale = sub.rateScale;
        const ArtTime time { note.age * rateScale, note.beats * rateScale,
            note.release * rateScale, note.releaseBeats * rateScale, elapsed, elapsedBeats,
            static_cast<float>(note.event.pitch) / 127, note.event.velocity, .5f * (sub.unison + 1),
            x, y, note.random, note.releasing };
        if (hq)
            controls(sub.modulation, patch, time);
        else
        {
            if (sub.untilControl == 0)
            {
                auto future = time;
                future.age += rateScale * controlPeriod / internalRate;
                future.beats += rateScale * controlPeriod * beatIncrement;
                future.global += controlPeriod / internalRate;
                future.globalBeats += controlPeriod * beatIncrement;
                if (future.released)
                {
                    future.releaseAge += rateScale * controlPeriod / internalRate;
                    future.releaseBeats += rateScale * controlPeriod * beatIncrement;
                }
                controls(sub.modulation, patch, time);
                controls(sub.goal, patch, future);
                sub.untilControl = controlPeriod;
            }
            sub.modulation.approach(sub.goal, 1.f / static_cast<float>(sub.untilControl--), patch);
        }

        const auto& m = sub.modulation;
        if (note.currentPitch != sub.cachedPitch)
        {
            sub.cachedPitch = note.currentPitch;
            sub.baseHz = 440.f * std::exp2((note.currentPitch + sub.detune - 69.f) / 12);
        }
        const auto pan = note.event.pan + sub.pan;
        const auto releaseGate = note.releasing
            ? std::clamp((releaseLimit - static_cast<float>(note.release)) / .02f, 0.f, 1.f) : 1.f;
        const auto onset = g[main::soften] * std::max(0.f, 1.f - static_cast<float>(note.age) * 38.f);
        std::array<float, operators> base {}, audio {};

        forActive(patch.operatorMask, [&](int i)
        {
            const auto& p = patch.osc[i].values;
            const auto& a = m.osc[i];
            const auto pitch = a[target::pitch] == 0 ? 1.f : std::exp2(a[target::pitch]);
            const auto f = std::clamp(sub.baseHz * pitch * p[op::ratio] + p[op::offset],
                                      -.49f * internalRate, .49f * internalRate);
            if (p[op::mode] == 2)
                base[i] = sub.string[i].render(f, std::clamp(p[op::damp] + a[target::damp], 0.f, 1.f),
                                               hostRate, slice, factor, sub.seed);
            else
            {
                auto phase = sub.phase[i] + a[target::phase] * .5f;
                forActive(patch.fmMask[i], [&](int j)
                {
                    phase += patch.fm[i][j] * std::clamp(1 + m.osc[j][target::mod], 0.f, 2.f) * sub.previous[j];
                });
                sub.phase[i] = wrap(sub.phase[i] + f / internalRate);
                base[i] = patch.tables[i]->sample(phase, .48f * internalRate / std::max(1.f, std::abs(f)),
                                                  p[op::bandLimit] != 0);
            }
            if (p[op::noise] != 0)
                base[i] = std::lerp(base[i], random(sub.seed), p[op::noise]);
        });

        forActive(patch.operatorMask, [&](int i)
        {
            auto signal = base[i];
            forActive(patch.rmMask[i], [&](int j)
            {
                signal *= 1 + patch.rm[i][j] * std::clamp(1 + m.osc[j][target::mod], 0.f, 2.f) * (base[j] - 1);
            });
            const auto declick = patch.osc[i].values[op::declick] != 0 ? std::min(1.f, static_cast<float>(note.age) * 500.f) : 1.f;
            const auto volume = std::clamp(1 + m.osc[i][target::volume], 0.f, 2.f);
            sub.previous[i] = std::clamp(signal, -4.f, 4.f);
            signal = sub.previous[i] * volume * declick * releaseGate * note.event.velocity * sub.weight;
            if (onset > 0)
            {
                sub.soften[i] += softenPole * (signal - sub.soften[i]);
                signal = std::lerp(signal, sub.soften[i], onset);
            }
            audio[i] = signal;
            result.add(signal, pan + m.osc[i][target::pan], patch.route[i]);
        });

        float serial = 0;
        forActive(patch.filterMask, [&](int i)
        {
            auto signal = serial;
            const auto& filter = patch.filter[i];
            const auto& p = filter.values;
            const auto& a = m.filt[i];
            forActive(patch.filterInputMask[i], [&](int j) { signal += patch.filterInput[i][j] * audio[j]; });
            const auto rawCutoff = a[filterTarget::cut] == 0 ? p[filt::cut] : p[filt::cut] * std::exp2(6 * a[filterTarget::cut]);
            const auto cutoff = std::clamp(rawCutoff, 5.f, .45f * internalRate);
            const auto res = std::clamp(p[filt::res] + a[filterTarget::res], 0.f, 1.f);
            const auto stages = sections(p[filt::slope]);
            auto& state = sub.filter[i];
            state.update(static_cast<int>(p[filt::type]), cutoff, resonance(res, p[filt::slope]),
                         p[filt::gain] / static_cast<float>(stages), internalRate);
            signal = state.process(signal, stages, feedbackResonance(res, p[filt::slope]));
            if (p[filt::drive] > 0)
            {
                const auto drive = 1 + 7 * p[filt::drive];
                const auto shaped = splineValue(filter.transfer, std::clamp(.5f * (1 + signal * drive), 0.f, 1.f));
                signal = std::lerp(signal, shaped, p[filt::drive]);
            }
            signal *= p[filt::volume] * std::clamp(1 + a[filterTarget::volume], 0.f, 2.f);
            serial = i + 1 < filters ? signal * p[filt::next] : 0.f;
            result.add(signal, pan + a[filterTarget::pan], patch.route[i + operators]);
        });
    }

    std::array<float, 4> frame(const Patch& patch) noexcept
    {
        std::array<float, 4> buses {};
        if (anyVoice)
            decimatorTail = logFactor != 0 ? HalfBand::length : 0;
        else if (decimatorTail > 0)
            --decimatorTail;
        const int slices = anyVoice || decimatorTail > 0 ? factor : 0;
        for (int slice = 0; slice < slices; ++slice)
        {
            Buses summed;
            anyVoice = false;
            for (auto& note : voices)
            {
                if (note.count == 0) continue;
                anyVoice = true;
                note.currentPitch += glidePole * (static_cast<float>(note.event.pitch) - note.currentPitch);
                for (int i = 0; i < note.count; ++i)
                    renderSub(summed, subs[static_cast<std::size_t>(note.sub[i])], note, slice, patch);
                note.age += 1.f / internalRate;
                note.beats += beatIncrement;
                if (!note.releasing) continue;
                note.release += 1.f / internalRate;
                note.releaseBeats += beatIncrement;
                if (note.release >= releaseLimit) remove(note);
            }
            pitchClock += 1.f / internalRate; pitchBeats += beatIncrement;
            std::array values { summed.out.left, summed.out.right, summed.fx.left, summed.fx.right };
            bool emitted = true;
            for (int s = 0; s < logFactor && emitted; ++s)
                emitted = decimators[static_cast<std::size_t>(s)].push(values, taps);
            if (emitted) buses = values;
        }
        elapsed += 1.f / hostRate;
        elapsedBeats += beatIncrement * static_cast<float>(factor);
        return buses;
    }
};

Engine::Engine() : state(std::make_unique<State>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate)
{
    auto& s = *state;
    s.hostRate = static_cast<float>(sampleRate);
    const auto capacity = 4 + static_cast<int>(std::ceil(sampleRate / 8));
    for (auto& sub : s.subs)
        for (auto& string : sub.string) string.prepare(capacity);
    s.effects.prepare(sampleRate);
    s.clear();
    s.elapsed = s.elapsedBeats = 0;
    s.lastRevision = 0;
    s.prepared = true;
}

bool Engine::sounding() const noexcept
{
    return state->anyVoice || state->decimatorTail > 0 || state->effects.sounding();
}

void Engine::render(float* left, float* right, int frames, double bpm, const Patch& patch, bool offline,
                    std::span<const NoteEvent> notes, bool panic) noexcept
{
    auto& s = *state;
    if (!s.prepared) return;
    if (panic) s.clear();
    s.configure(patch, offline, bpm);
    if (notes.empty() && !sounding())
    {
        s.elapsed += static_cast<float>(frames) / s.hostRate;
        s.elapsedBeats += static_cast<float>(frames * bpm / (60 * s.hostRate));
        return;
    }
    s.effects.configure(patch, bpm);
    std::size_t index = 0;
    for (int i = 0; i < frames; ++i)
    {
        while (index < notes.size() && notes[index].frame <= i)
            s.note(notes[index++], patch);
        s.x += s.macroPole * (patch.global[main::x] - s.x);
        s.y += s.macroPole * (patch.global[main::y] - s.y);
        s.master += s.levelPole * (s.masterGoal - s.master);
        const auto buses = s.frame(patch);
        const auto output = s.effects.process({ buses[0], buses[1] }, { buses[2], buses[3] }, patch) * s.master;
        if (std::isfinite(output.left) && std::isfinite(output.right))
        {
            left[i] += output.left;
            right[i] += output.right;
        }
    }
}

float filterMagnitude(const Filter& filter, float frequency, double sampleRate) noexcept
{
    const auto& p = filter.values;
    const auto type = static_cast<int>(p[filt::type]);
    const auto count = sections(p[filt::slope]);
    const auto rate = static_cast<float>(sampleRate);
    const auto q = resonance(p[filt::res], p[filt::slope]);
    if (type == 1 || type == 2 || type == 12)
    {
        const auto z = std::polar(1.f, -tau * frequency / rate);
        const auto g = 1 - std::exp(-tau * std::min(p[filt::cut], rate * .45f) / rate);
        const auto pole = g / (1.f - (1 - g) * z);
        if (type == 12)
        {
            const auto t = std::tan(.5f * tau * std::min(p[filt::cut], rate * .45f) / rate);
            const auto coefficient = (1 - t) / (1 + t);
            auto ap = std::complex<float> { 1, 0 };
            const auto stage = (z - coefficient) / (1.f - coefficient * z);
            for (int i = 0; i < 2 * count; ++i) ap *= stage;
            return std::abs(.5f * (1.f + ap / (1.f - .77f * feedbackResonance(p[filt::res], p[filt::slope]) * ap)));
        }
        const auto feedback = 1.f + 2 * feedbackResonance(p[filt::res], p[filt::slope]) * pole * pole * z;
        const auto response = type == 1 ? pole * pole / feedback : (1.f - pole) * (1.f - pole) / feedback;
        return std::pow(std::abs(response), static_cast<float>(count));
    }
    const auto coefficients = biquad(type, p[filt::cut], q, p[filt::gain] / static_cast<float>(count), rate);
    if (type == 11)
    {
        const auto z = std::polar(1., -static_cast<double>(tau) * frequency / rate);
        const auto open = coefficients.response(frequency, sampleRate);
        const auto state = (2. * z / (1. + z)) * open;
        const auto feedback = .3564 * feedbackResonance(p[filt::res], p[filt::slope]);
        return static_cast<float>(std::pow(std::abs(1.8 * open / (1. + feedback * state)), count));
    }
    const auto response = coefficients.magnitude(frequency, sampleRate);
    return static_cast<float>(std::pow(response, count));
}
}
