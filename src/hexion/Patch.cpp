// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Patch.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <atomic>
#include <complex>
#include <numbers>

namespace musika::hexion
{
const std::array<Control, main::count> mainControls {{
    { "Draft oversampling", 0, 6, 1, 1, "", "1\xc3\x97|2\xc3\x97|4\xc3\x97|8\xc3\x97|16\xc3\x97|32\xc3\x97|64\xc3\x97" },
    { "Render oversampling", 0, 6, 3, 1, "", "1\xc3\x97|2\xc3\x97|4\xc3\x97|8\xc3\x97|16\xc3\x97|32\xc3\x97|64\xc3\x97" },
    { "HQ Draft envelopes", 0, 1, 0, 1 }, { "HQ Render envelopes", 0, 1, 1, 1 },
    { "Gibbs Off", 0, 1, 1, 1 }, { "Mono legato", 0, 1, 0, 1 },
    { "Portamento", 0, 2000, 0, 1, " ms" }, { "Global pitch envelope", 0, 1, 0, 1 },
    { "Soften", 0, 1, 0, .01f }, { "Unison voices", 1, 9, 1, 1 },
    { "Unison pan", 0, 1, .65f, .01f }, { "Unison volume balance", 0, 1, .80f, .01f },
    { "Unison detune", 0, 100, 28, .1f, " ct" }, { "Unison sub mix", 0, 1, 0, .01f },
    { "Unison phase", 0, 1, 1, .01f }, { "Unison envelope spread", 0, 1, .10f, .01f },
    { "Master level", -60, 12, -9, .1f, " dB" }, { "Mod X", 0, 1, .5f, .01f },
    { "Mod Y", 0, 1, .5f, .01f }, { "EQ routing", 0, 3, 0, 1, "", "Off|OUT + FX|OUT|FX" }
}};
const std::array<Control, op::count> opControls {{
    { "Ratio", .03125f, 32, 1, .0001f, "\xc3\x97" }, { "Offset", -20000, 20000, 0, .1f, " Hz" },
    { "Initial phase", 0, 1, 0, .001f }, { "SH \xc2\xb7 Shape", 0, 1, 0, .001f },
    { "TN \xc2\xb7 Tension", -1, 1, 0, .001f }, { "SK \xc2\xb7 Skew", -1, 1, 0, .001f },
    { "SN \xc2\xb7 Sine shaper", 0, 1, 0, .001f }, { "FL \xc2\xb7 Pre-filter", 0, 1, 1, .001f },
    { "NS \xc2\xb7 Noise", 0, 1, 0, .001f }, { "Global phase", 0, 1, 0, 1 },
    { "Center DC", 0, 1, 1, 1 }, { "Declick", 0, 1, 1, 1 }, { "Band limit", 0, 1, 1, 1 },
    { "Synthesis mode", 0, 2, 0, 1, "", "Morph|Additive|Pluck" }, { "Pluck damping", 0, 1, .28f, .001f }
}};
const std::array<Control, filt::count> filterControls {{
    { "Topology", 0, 12, 3, 1, "", "Chocolate SVF|Lime LP|Lime HP|Vanilla LP|Vanilla BP|Vanilla Notch|Vanilla HP|Vanilla All Pass|Vanilla Low Shelf|Vanilla Peak|Vanilla High Shelf|Mango LP|Cherry Phaser" },
    { "Slope / resonance", 0, 4, 1, 1, "", "12 dB/oct|24 dB/oct|36 dB/oct|24 dB/oct Alt A|24 dB/oct Alt B" },
    { "Cutoff", 20, 20000, 2400, 1, " Hz" }, { "Resonance", 0, 1, .2f, .001f },
    { "Shelf / peak gain", -18, 18, 0, .1f, " dB" }, { "Waveshaper drive", 0, 1, 0, .001f },
    { "NEXT", 0, 1, 0, .001f }, { "Output level", 0, 1, 1, .001f }
}};
const std::array<Control, chorus::count> chorusControls {{
    { "Voices", 1, 9, 4, 1 }, { "Depth", 0, 20, 2.5f, .1f, " ms" },
    { "Speed", .05f, 8, .3f, .01f, " Hz" }, { "Base delay", 1, 40, 13, .1f, " ms" },
    { "Spread", 0, 1, .75f, .01f }, { "Cross-mix", 0, 1, .2f, .01f }, { "Wet level", 0, 1, 0, .01f }
}};
const std::array<Control, delay::count> delayControls {{
    { "Time", 1, 4000, 375, 1, " ms" }, { "Tempo sync", 0, 1, 0, 1 },
    { "Time in beats", .0625f, 4, .75f, .0001f, " beats" },
    { "L/R offset", -100, 100, 0, .1f, " ms" }, { "Feedback", 0, .94f, .35f, .01f },
    { "Mode", 0, 2, 0, 1, "", "Normal|Invert|Ping-pong" },
    { "Feedback low-pass", 200, 20000, 9500, 1, " Hz" }, { "Wet level", 0, 1, 0, .01f }
}};
const std::array<Control, room::count> roomControls {{
    { "Color", -1, 1, 0, .01f }, { "Low cut", 20, 2000, 100, 1, " Hz" },
    { "High cut", 500, 20000, 15000, 1, " Hz" }, { "Pre-delay", 0, 200, 18, .1f, " ms" },
    { "Size", 0, 1, .7f, .01f }, { "Diffusion", 0, 1, .7f, .01f },
    { "Decay", .1f, 12, 2.4f, .01f, " s" }, { "High damping", 500, 20000, 6500, 1, " Hz" },
    { "Wet level", 0, 1, 0, .01f }
}};
const std::array<Control, eq::count> eqControls {{
    { "Low shelf frequency", 20, 20000, 100, 1, " Hz" }, { "Low shelf gain", -18, 18, 0, .1f, " dB" },
    { "Low shelf Q", .2f, 12, .8f, .01f },
    { "Bell frequency", 20, 20000, 1000, 1, " Hz" }, { "Bell gain", -18, 18, 0, .1f, " dB" },
    { "Bell Q", .2f, 12, 1, .01f },
    { "High shelf frequency", 20, 20000, 8000, 1, " Hz" }, { "High shelf gain", -18, 18, 0, .1f, " dB" },
    { "High shelf Q", .2f, 12, .8f, .01f }
}};
const std::array<Control, lfo::count> lfoControls {{
    { "Speed", .025f, 40, 1, .001f, " Hz / cycles per beat" }, { "Tension", -1, 1, 0, .01f },
    { "Skew", -1, 1, 0, .01f }, { "Pulse width", .05f, .95f, .5f, .01f },
    { "Phase", 0, 1, 0, .001f }, { "Attack", 0, 10, 0, .01f, " s" },
    { "Global LFO", 0, 1, 0, 1 }, { "Tempo sync", 0, 1, 0, 1 }
}};

namespace
{
constexpr float tau = 2 * std::numbers::pi_v<float>;
using JsonArray = juce::Array<juce::var>;

template <std::size_t N>
std::array<float, N> defaults(const std::array<Control, N>& controls)
{
    std::array<float, N> result;
    std::transform(controls.begin(), controls.end(), result.begin(), [](const auto& c) { return c.initial; });
    return result;
}

Curve amplitude(float attack, float decay, float sustain, float release)
{
    return { {{ 0, -1 }, { attack, 0, -.15f }, { attack + decay, sustain - 1, .3f },
              { attack + decay + release, -1, .3f }}, 1, false, 2 };
}

float morph(const Operator& osc, float phase)
{
    const auto& p = osc.values;
    const auto pivot = .5f + .45f * p[op::skew];
    phase = phase < pivot ? .5f * phase / pivot : .5f + .5f * (phase - pivot) / (1.f - pivot);
    const std::array wave { std::sin(tau * phase), 1.f - 4.f * std::abs(phase - .5f),
                            2.f * phase - 1.f, phase < .5f ? 1.f : -1.f, phase < .15f ? 1.f : -1.f };
    const auto shape = 4 * p[op::shape];
    const auto index = std::min(3, static_cast<int>(shape));
    auto value = std::lerp(wave[index], wave[index + 1], shape - static_cast<float>(index));
    if (p[op::tension] != 0)
        value = std::copysign(std::pow(std::abs(value), std::exp2(2 * p[op::tension])), value);
    if (p[op::fold] != 0)
        value = std::lerp(value, std::sin(.25f * tau * value + 2 * p[op::fold] * std::sin(.5f * tau * value)), p[op::fold]);
    return value;
}

std::shared_ptr<const Wavetable> buildTable(const Operator& osc, bool gibbs)
{
    using Complex = std::complex<float>;
    juce::dsp::FFT fft(11);
    std::array<Complex, tableSize> input {}, spectrum {}, filtered {}, output {};
    if (osc.values[op::mode] == 1)
        for (int k = 1; k <= partials; ++k)
        {
            const auto phase = tau * osc.phases[k - 1] - .25f * tau;
            spectrum[k] = std::polar(.5f * tableSize * osc.amplitudes[k - 1], phase);
            spectrum[tableSize - k] = std::conj(spectrum[k]);
        }
    else
    {
        for (int i = 0; i < tableSize; ++i)
            input[i] = morph(osc, static_cast<float>(i) / tableSize);
        fft.perform(input.data(), spectrum.data(), false);
    }
    const auto rollOff = osc.values[op::preFilter];
    const auto cutoff = std::exp2(10.f * rollOff);
    const auto removeDC = osc.values[op::center] != 0;
    auto table = std::make_shared<Wavetable>();
    for (int band = 0; band < tableBands; ++band)
    {
        filtered.fill({});
        filtered[0] = removeDC ? Complex {} : spectrum[0];
        const auto limit = 1 << band;
        for (int k = 1; k <= limit; ++k)
        {
            const auto normalized = static_cast<float>(k) / cutoff;
            auto gain = rollOff >= 1 ? 1.f : 1.f / (1.f + normalized * normalized * normalized * normalized);
            if (gibbs && osc.values[op::mode] == 1)
            {
                const auto angle = std::numbers::pi_v<float> * static_cast<float>(k) / partials;
                gain *= std::sin(angle) / angle;
            }
            filtered[k] = spectrum[k] * gain;
            filtered[tableSize - k] = std::conj(filtered[k]);
        }
        fft.perform(filtered.data(), output.data(), true);
        auto& data = table->bands[band];
        for (int i = 0; i < tableSize; ++i)
            data[i] = output[i].real();
        data.back() = data.front();
    }
    return table;
}

bool sameWave(const Operator& a, const Operator& b)
{
    const auto& x = a.values;
    const auto& y = b.values;
    return std::equal(x.begin() + op::shape, x.begin() + op::noise, y.begin() + op::shape)
        && x[op::mode] == y[op::mode] && x[op::center] == y[op::center]
        && a.amplitudes == b.amplitudes && a.phases == b.phases;
}

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto result = std::make_unique<juce::DynamicObject>();
    for (const auto& [name, value] : fields)
        result->setProperty(name, value);
    return juce::var(result.release());
}

template <typename Range, typename Convert>
juce::var list(const Range& range, Convert convert)
{
    JsonArray result;
    for (const auto& value : range)
        result.add(convert(value));
    return juce::var(std::move(result));
}

template <std::size_t N>
juce::var numbers(const std::array<float, N>& values)
{
    return list(values, [](float value) { return juce::var(static_cast<double>(value)); });
}

bool number(const juce::var& value, float low, float high, float& output)
{
    if (!(value.isDouble() || value.isInt() || value.isInt64()))
        return false;
    const auto n = static_cast<double>(value);
    const auto rounded = static_cast<float>(n);
    if (!std::isfinite(rounded) || rounded < low || rounded > high)
        return false;
    output = rounded;
    return true;
}

bool integer(const juce::var& value, int low, int high, int& output)
{
    float n;
    if (!number(value, static_cast<float>(low), static_cast<float>(high), n)
        || static_cast<double>(value) != std::floor(static_cast<double>(value)))
        return false;
    output = static_cast<int>(n);
    return true;
}

template <std::size_t N, typename T, typename Read>
bool readList(const juce::var& value, std::array<T, N>& output, Read read)
{
    const auto* items = value.getArray();
    if (items == nullptr || items->size() != static_cast<int>(N))
        return false;
    for (std::size_t i = 0; i < N; ++i)
        if (!read(items->getReference(static_cast<int>(i)), output[i], i))
            return false;
    return true;
}

template <std::size_t N>
bool readNumbers(const juce::var& value, std::array<float, N>& output, float low, float high)
{
    return readList(value, output, [&](const auto& item, float& result, auto) { return number(item, low, high, result); });
}

template <std::size_t N>
bool readControls(const juce::var& value, std::array<float, N>& output, const std::array<Control, N>& controls)
{
    return readList(value, output, [&](const auto& item, float& result, auto i)
    {
        const auto& c = controls[i];
        return number(item, c.min, c.max, result) && (c.step != 1 || std::floor(result) == result);
    });
}

juce::var encodePoints(const PointList& points)
{
    return list(points, [](const Point& point)
    {
        return numbers(std::array { point.time, point.value, point.tension, static_cast<float>(point.step) });
    });
}

bool readPoints(const juce::var& value, PointList& points, float limit)
{
    const auto* items = value.getArray();
    if (items == nullptr || items->size() > maxPoints)
        return false;
    for (const auto& item : *items)
    {
        const auto* p = item.getArray();
        Point point;
        if (p == nullptr || p->size() != 4 || !number((*p)[0], 0, limit, point.time)
            || !number((*p)[1], -1, 1, point.value) || !number((*p)[2], -1, 1, point.tension)
            || !integer((*p)[3], -1, 1, point.step) || (!points.empty() && point.time <= points.back().time))
            return false;
        points.push_back(point);
    }
    return true;
}

juce::var encodeArt(const Articulation& art)
{
    return object({ { "lfo", numbers(art.lfo) }, { "curves", list(art.curves, [](const Curve& curve)
    {
        return object({ { "points", encodePoints(curve.points) }, { "depth", curve.depth }, { "sync", curve.sync },
                        { "sustain", curve.sustain }, { "loopStart", curve.loopStart }, { "loopEnd", curve.loopEnd } });
    }) } });
}

bool readArt(const juce::var& value, Articulation& art)
{
    return readControls(value.getProperty("lfo", {}), art.lfo, lfoControls)
        && readList(value.getProperty("curves", {}), art.curves, [](const juce::var& item, Curve& curve, auto index)
        {
            const auto sync = item.getProperty("sync", {});
            curve.points.clear();
            if (!sync.isBool() || !number(item.getProperty("depth", {}), -1, 1, curve.depth)
                || !readPoints(item.getProperty("points", {}), curve.points, index == art::env ? 32.f : 1.f))
                return false;
            curve.sync = static_cast<bool>(sync);
            const auto last = static_cast<int>(curve.points.size()) - 1;
            return integer(item.getProperty("sustain", {}), -1, last, curve.sustain)
                && integer(item.getProperty("loopStart", {}), -1, last, curve.loopStart)
                && integer(item.getProperty("loopEnd", {}), -1, last, curve.loopEnd)
                && (curve.loopStart == -1 || curve.loopEnd == -1 || curve.loopStart < curve.loopEnd);
        });
}
}

Articulation::Articulation() : lfo(defaults(lfoControls)) {}

Patch::Patch() : global(defaults(mainControls)), chorus(defaults(chorusControls)),
                 room(defaults(roomControls)), eq(defaults(eqControls))
{
    preset = -1;
    for (auto& voice : osc)
    {
        voice.values = defaults(opControls);
        voice.amplitudes.front() = 1;
        voice.articulation[target::volume].curves[art::env] = amplitude(.006f, .11f, .78f, .22f);
    }
    for (auto& stage : filter)
    {
        stage.values = defaults(filterControls);
        stage.transfer = {{ 0, -1 }, { .5f, 0 }, { 1, 1 }};
    }
    delay.fill(defaults(delayControls));
    route[0].out = 1;
}

bool Patch::operator==(const Patch& other) const
{
    return global == other.global && osc == other.osc && filter == other.filter && fm == other.fm && rm == other.rm
        && filterInput == other.filterInput && route == other.route && chorus == other.chorus && delay == other.delay
        && room == other.room && eq == other.eq && serialDelay == other.serialDelay && preset == other.preset;
}

Patch factoryPatch(int index)
{
    Patch patch;
    patch.preset = std::clamp(index, 0, static_cast<int>(presetNames.size()) - 1);
    auto& a = patch.osc[0];
    auto& b = patch.osc[1];
    auto& f = patch.filter[0].values;
    auto& vol = a.articulation[target::volume].curves[art::env];
    switch (patch.preset)
    {
        case 0:
            b.values[op::ratio] = 2; b.values[op::shape] = .25f;
            patch.fm[0][1] = .75f; patch.fm[1][1] = .25f;
            b.articulation[target::mod].curves[art::env] = amplitude(.004f, .21f, .53f, .12f);
            vol = amplitude(.004f, .16f, .76f, .12f);
            break;
        case 1:
            b.values[op::ratio] = 7; patch.fm[0][1] = .85f;
            b.articulation[target::mod].curves[art::env] = amplitude(.002f, .22f, .11f, .42f);
            vol = amplitude(.003f, 1.1f, .2f, .65f);
            patch.route[0].fx = .65f; patch.room[room::wet] = .36f;
            break;
        case 2:
            a.values[op::shape] = .5f; patch.global[main::order] = 7; patch.global[main::detune] = 24;
            patch.global[main::pan] = .85f; patch.global[main::level] = -12;
            vol = amplitude(.026f, .24f, .87f, .4f);
            patch.filterInput[0][0] = 1; f[filt::cut] = 6500;
            patch.route[0] = {}; patch.route[6] = { 0, .45f, 1 };
            patch.chorus[chorus::wet] = .28f; patch.room[room::wet] = .15f;
            break;
        case 3:
            a.values[op::shape] = .5f; a.values[op::tension] = .35f;
            patch.global[main::mono] = 1; patch.global[main::glide] = 55;
            patch.filterInput[0][0] = 1; f[filt::type] = 11; f[filt::cut] = 520; f[filt::res] = .78f;
            f[filt::drive] = .18f;
            patch.filter[0].articulation[filterTarget::cut].curves[art::env] =
                { {{ 0, .81f }, { .22f, .08f, .6f }, { .34f, 0 }}, 1, false, 1 };
            patch.route[0] = {}; patch.route[6] = { 0, .3f, 1 }; patch.delay[0][delay::wet] = .22f;
            break;
        case 4:
            a.values[op::mode] = 2; a.values[op::damp] = .36f;
            vol = amplitude(.003f, .84f, .35f, .52f);
            patch.route[0].fx = .6f; patch.room[room::wet] = .34f;
            break;
    }
    return patch;
}

std::shared_ptr<const Patch> compile(Patch patch, const Patch* previous)
{
    static std::atomic<uint64_t> revisions {};
    patch.revision = ++revisions;
    for (int i = 0; i < operators; ++i)
    {
        if (previous != nullptr && previous->tables[i]
            && patch.global[main::gibbs] == previous->global[main::gibbs] && sameWave(patch.osc[i], previous->osc[i]))
        {
            patch.tables[i] = previous->tables[i];
            continue;
        }
        const auto first = patch.osc.begin();
        const auto match = std::find_if(first, first + i, [&](const auto& osc) { return sameWave(osc, patch.osc[i]); });
        patch.tables[i] = match != first + i ? patch.tables[static_cast<std::size_t>(match - first)]
                                            : buildTable(patch.osc[i], patch.global[main::gibbs] != 0);
    }
    std::array<bool, filters> activeFilter {};
    std::array<bool, operators> activeOsc {};
    for (int f = filters - 1; f >= 0; --f)
        activeFilter[f] = patch.route[operators + f].out != 0 || patch.route[operators + f].fx != 0
            || (f + 1 < filters && activeFilter[f + 1] && patch.filter[f].values[filt::next] != 0);
    for (int i = 0; i < operators; ++i)
    {
        activeOsc[i] = patch.route[i].fx != 0 || patch.route[i].out != 0;
        for (int f = 0; f < filters; ++f)
            activeOsc[i] |= activeFilter[f] && patch.filterInput[f][i] != 0;
    }
    for (int pass = 0; pass < operators; ++pass)
        for (int receiver = 0; receiver < operators; ++receiver)
            if (activeOsc[receiver])
                for (int source = 0; source < operators; ++source)
                    activeOsc[source] |= patch.rm[receiver][source] != 0
                        || (patch.osc[receiver].values[op::mode] != 2 && patch.fm[receiver][source] != 0);
    const auto mask = [](const auto& items, auto enabled)
    {
        unsigned result = 0, bit = 1;
        for (const auto& item : items)
        {
            if (enabled(item)) result |= bit;
            bit <<= 1;
        }
        return result;
    };
    const auto nonzero = [](auto value) { return value != 0; };
    const auto modulated = [](const Articulation& a)
    {
        for (unsigned i = 0; i < a.curves.size(); ++i)
            if (a.curves[i].depth != 0 && (i == art::lfo || !a.curves[i].points.empty()))
                return true;
        return false;
    };
    patch.operatorMask = mask(activeOsc, nonzero);
    patch.filterMask = mask(activeFilter, nonzero);
    patch.activeOpCount = 0;
    patch.activeFilterCount = 0;
    patch.hasDirectOut = false;
    patch.hasFxSend = false;
    patch.anyFmOrRm = false;
    patch.anyPluck = false;
    patch.anyNoise = false;

    const auto splitArtMasks = [](const Articulation& a, unsigned& staticMask, unsigned& xyMask, unsigned& dynMask, unsigned bit)
    {
        if (a.curves[art::env].depth != 0 && !a.curves[art::env].points.empty())
            dynMask |= bit;
        if (a.curves[art::lfo].depth != 0)
            dynMask |= bit;
        if ((a.curves[art::x].depth != 0 && !a.curves[art::x].points.empty())
            || (a.curves[art::y].depth != 0 && !a.curves[art::y].points.empty()))
            xyMask |= bit;
        for (int s : { art::key, art::velocity, art::unison, art::random })
            if (a.curves[static_cast<std::size_t>(s)].depth != 0 && !a.curves[static_cast<std::size_t>(s)].points.empty())
            {
                staticMask |= bit;
                break;
            }
    };

    for (int i = 0; i < operators; ++i)
    {
        patch.fmMask[i] = mask(patch.fm[i], nonzero);
        patch.rmMask[i] = mask(patch.rm[i], nonzero);
        patch.oscArtMask[i] = mask(patch.osc[i].articulation, modulated);
        patch.oscStaticArtMask[i] = 0;
        patch.oscXyArtMask[i] = 0;
        patch.oscDynamicArtMask[i] = 0;
        for (unsigned target = 0; target < patch.osc[i].articulation.size(); ++target)
            splitArtMasks(patch.osc[i].articulation[target], patch.oscStaticArtMask[i],
                          patch.oscXyArtMask[i], patch.oscDynamicArtMask[i], 1u << target);

        patch.activeFmCount[i] = 0;
        patch.activeRmCount[i] = 0;
        for (int j = 0; j < operators; ++j)
        {
            if (patch.fm[i][j] != 0)
                patch.activeFm[i][patch.activeFmCount[i]++] = static_cast<std::uint8_t>(j);
            if (patch.rm[i][j] != 0)
                patch.activeRm[i][patch.activeRmCount[i]++] = static_cast<std::uint8_t>(j);
        }

        if (activeOsc[i])
        {
            patch.activeOps[patch.activeOpCount++] = static_cast<std::uint8_t>(i);
            patch.hasDirectOut |= patch.route[i].out != 0;
            patch.hasFxSend |= patch.route[i].fx != 0;
            patch.anyFmOrRm |= (patch.activeFmCount[i] > 0 || patch.activeRmCount[i] > 0);
            patch.anyPluck |= (patch.osc[i].values[op::mode] == 2);
            patch.anyNoise |= (patch.osc[i].values[op::noise] != 0);
        }
    }
    for (int i = 0; i < filters; ++i)
    {
        patch.filterInputMask[i] = mask(patch.filterInput[i], nonzero);
        patch.filterArtMask[i] = mask(patch.filter[i].articulation, modulated);
        patch.filterStaticArtMask[i] = 0;
        patch.filterXyArtMask[i] = 0;
        patch.filterDynamicArtMask[i] = 0;
        for (unsigned target = 0; target < patch.filter[i].articulation.size(); ++target)
            splitArtMasks(patch.filter[i].articulation[target], patch.filterStaticArtMask[i],
                          patch.filterXyArtMask[i], patch.filterDynamicArtMask[i], 1u << target);

        patch.activeFiltInCount[i] = 0;
        for (int j = 0; j < operators; ++j)
            if (patch.filterInput[i][j] != 0)
                patch.activeFiltIn[i][patch.activeFiltInCount[i]++] = static_cast<std::uint8_t>(j);

        if (activeFilter[i])
        {
            patch.activeFilters[patch.activeFilterCount++] = static_cast<std::uint8_t>(i);
            patch.hasDirectOut |= patch.route[operators + i].out != 0;
            patch.hasFxSend |= patch.route[operators + i].fx != 0;
        }

        if (previous != nullptr && previous->transferLut[i] && patch.filter[i].transfer == previous->filter[i].transfer)
        {
            patch.transferLut[i] = previous->transferLut[i];
        }
        else
        {
            auto lut = std::make_shared<TransferLut>();
            for (int k = 0; k <= transferLutSize; ++k)
                (*lut)[static_cast<std::size_t>(k)] = splineValue(patch.filter[i].transfer,
                                                                   static_cast<float>(k) / static_cast<float>(transferLutSize));
            (*lut)[transferLutSize + 1] = (*lut)[transferLutSize];
            patch.transferLut[i] = std::move(lut);
        }
    }
    return std::make_shared<const Patch>(std::move(patch));
}

float curveValue(std::span<const Point> points, float time) noexcept
{
    if (points.empty()) return 0;
    const auto next = std::upper_bound(points.begin(), points.end(), time,
        [](float t, const Point& point) { return t < point.time; });
    if (next == points.begin()) return next->value;
    const auto& before = *std::prev(next);
    if (next == points.end()) return before.value;
    const auto uLinear = (time - before.time) / (next->time - before.time);
    if (uLinear <= 0.f) return before.value;
    if (uLinear >= 1.f) return next->value;
    auto u = uLinear;
    if (next->tension != 0)
        u = next->tension > 0 ? std::pow(u, 1 + 4 * next->tension)
                              : 1 - std::pow(1 - u, 1 - 4 * next->tension);
    return std::lerp(before.value, next->value, u);
}

float envelopeTime(const Curve& curve, float age, float releaseAge, bool released) noexcept
{
    const auto sustain = curve.sustain >= 0 ? curve.points[static_cast<std::size_t>(curve.sustain)].time
                                            : std::numeric_limits<float>::infinity();
    const auto heldTime = [&](float time)
    {
        if (curve.loopStart >= 0 && curve.loopEnd > curve.loopStart)
        {
            const auto start = curve.points[static_cast<std::size_t>(curve.loopStart)].time;
            const auto end = curve.points[static_cast<std::size_t>(curve.loopEnd)].time;
            if (end <= sustain && time > end) return start + std::fmod(time - start, end - start);
        }
        return std::min(time, sustain);
    };
    if (released)
        return (curve.sustain >= 0 ? sustain : heldTime(std::max(0.f, age - releaseAge))) + releaseAge;
    return heldTime(age);
}

float splineValue(std::span<const Point> points, float time) noexcept
{
    if (points.empty()) return 0;
    const auto next = std::upper_bound(points.begin(), points.end(), time,
        [](float t, const Point& point) { return t < point.time; });
    if (next == points.begin()) return next->value;
    const auto before = std::prev(next);
    if (next == points.end()) return before->value;
    const auto slope = [](const Point& a, const Point& b) { return (b.value - a.value) / (b.time - a.time); };
    const auto monotone = [](float a, float b)
    {
        return a * b > 0 ? (2 * a * b) / (a + b) : 0.f;
    };
    const auto width = next->time - before->time;
    const auto secant = slope(*before, *next);
    const auto left = (before == points.begin() ? secant : monotone(slope(*std::prev(before), *before), secant))
        * (1 - before->tension);
    const auto right = (std::next(next) == points.end() ? secant : monotone(secant, slope(*next, *std::next(next))))
        * (1 - next->tension);
    const auto t = (time - before->time) / width;
    const auto u = 1 - t;
    const auto v = u * u * (1 + 2 * t) * before->value + t * t * (3 - 2 * t) * next->value
        + width * t * u * (left * u - right * t);
    return std::clamp(v, -1.f, 1.f);
}

int arpStep(const Curve& curve, float time) noexcept
{
    int steps = 0;
    for (const auto& point : curve.points)
    {
        if (point.time > time)
            break;
        steps += point.step;
    }
    return steps;
}

juce::var encode(const Patch& patch)
{
    return object({
        { "version", 1 }, { "preset", patch.preset }, { "global", numbers(patch.global) },
        { "operators", list(patch.osc, [](const Operator& osc)
        {
            return object({ { "controls", numbers(osc.values) }, { "amplitudes", numbers(osc.amplitudes) },
                { "phases", numbers(osc.phases) }, { "articulation", list(osc.articulation, encodeArt) } });
        }) },
        { "filters", list(patch.filter, [](const Filter& filter)
        {
            return object({ { "controls", numbers(filter.values) }, { "transfer", encodePoints(filter.transfer) },
                            { "articulation", list(filter.articulation, encodeArt) } });
        }) },
        { "fm", list(patch.fm, numbers<operators>) }, { "rm", list(patch.rm, numbers<operators>) },
        { "filterInputs", list(patch.filterInput, numbers<operators>) },
        { "routes", list(patch.route, [](const Route& r) { return numbers(std::array { r.pan, r.fx, r.out }); }) },
        { "chorus", numbers(patch.chorus) }, { "delays", list(patch.delay, numbers<delay::count>) },
        { "serialDelay", patch.serialDelay }, { "reverb", numbers(patch.room) }, { "eq", numbers(patch.eq) }
    });
}

std::shared_ptr<const Patch> decode(const juce::var& state)
{
    Patch p;
    int version;
    const auto serial = state.getProperty("serialDelay", {});
    const auto readOperator = [](const juce::var& value, Operator& osc, auto)
    {
        return readControls(value.getProperty("controls", {}), osc.values, opControls)
            && readNumbers(value.getProperty("amplitudes", {}), osc.amplitudes, 0, 1)
            && readNumbers(value.getProperty("phases", {}), osc.phases, -1, 1)
            && readList(value.getProperty("articulation", {}), osc.articulation,
                        [](const auto& item, auto& target, auto) { return readArt(item, target); });
    };
    const auto readFilter = [](const juce::var& value, Filter& filter, auto)
    {
        filter.transfer.clear();
        return readControls(value.getProperty("controls", {}), filter.values, filterControls)
            && readPoints(value.getProperty("transfer", {}), filter.transfer, 1) && filter.transfer.size() >= 2
            && readList(value.getProperty("articulation", {}), filter.articulation,
                        [](const auto& item, auto& target, auto) { return readArt(item, target); });
    };
    const auto readRoute = [](const juce::var& value, Route& route, auto)
    {
        std::array<float, 3> fields;
        if (!readNumbers(value, fields, -1, 1) || fields[1] < 0 || fields[2] < 0)
            return false;
        route = { fields[0], fields[1], fields[2] };
        return true;
    };
    const auto readMod = [](const auto& item, auto& row, auto) { return readNumbers(item, row, -1, 1); };
    if (!integer(state.getProperty("version", {}), 1, 1, version)
        || !integer(state.getProperty("preset", {}), -1, static_cast<int>(presetNames.size()) - 1, p.preset)
        || !readControls(state.getProperty("global", {}), p.global, mainControls)
        || !readList(state.getProperty("operators", {}), p.osc, readOperator)
        || !readList(state.getProperty("filters", {}), p.filter, readFilter)
        || !readList(state.getProperty("fm", {}), p.fm, readMod) || !readList(state.getProperty("rm", {}), p.rm, readMod)
        || !readList(state.getProperty("filterInputs", {}), p.filterInput,
                     [](const auto& item, auto& row, auto) { return readNumbers(item, row, 0, 1); })
        || !readList(state.getProperty("routes", {}), p.route, readRoute)
        || !readControls(state.getProperty("chorus", {}), p.chorus, chorusControls)
        || !readList(state.getProperty("delays", {}), p.delay,
                     [](const auto& item, auto& row, auto) { return readControls(item, row, delayControls); })
        || !readControls(state.getProperty("reverb", {}), p.room, roomControls)
        || !readControls(state.getProperty("eq", {}), p.eq, eqControls) || !serial.isBool())
        return {};
    p.serialDelay = static_cast<bool>(serial);
    return compile(std::move(p));
}
}
