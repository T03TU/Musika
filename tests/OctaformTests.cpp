// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "octaform/Catalog.h"
#include "octaform/Effects.h"
#include "octaform/Engine.h"
#include "octaform/Patch.h"
#include "engine/EffectParameters.h"
#include "engine/Project.h"
#include "engine/Sequencer.h"
#include "plugins/HostedProcessor.h"
#include "storage/ProjectSerializer.h"
#include "storage/WavExport.h"
#include "ui/OctaformEditor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <numbers>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
using namespace musika;
using namespace musika::octaform;
using Catch::Approx;

constexpr int kRate = 48000;

juce::AudioBuffer<float> renderBlock(Engine& engine, const Patch& patch, int frames,
                                     std::initializer_list<NoteEvent> notes = {},
                                     double bpm = 120.0, bool offline = false, bool panic = false)
{
    juce::AudioBuffer<float> audio(2, frames);
    audio.clear();
    engine.render(audio.getWritePointer(0), audio.getWritePointer(1), frames, bpm,
                  patch, offline, { notes.begin(), notes.size() }, panic);
    return audio;
}

void requireAllFinite(const juce::AudioBuffer<float>& audio)
{
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const float* data = audio.getReadPointer(ch);
        for (int i = 0; i < audio.getNumSamples(); ++i)
            REQUIRE(std::isfinite(data[i]));
    }
}

double monoRms(const juce::AudioBuffer<float>& audio, int startSample, int numSamples)
{
    if (numSamples <= 0)
        return 0.0;
    double sumSq = 0.0;
    for (int i = startSample; i < startSample + numSamples; ++i)
    {
        const double m = 0.5 * (static_cast<double>(audio.getSample(0, i))
                                + static_cast<double>(audio.getSample(1, i)));
        sumSq += m * m;
    }
    return std::sqrt(sumSq / static_cast<double>(numSamples));
}

double stereoPeak(const juce::AudioBuffer<float>& audio, int startSample, int numSamples)
{
    double peak = 0.0;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        for (int i = startSample; i < startSample + numSamples; ++i)
            peak = std::max(peak, std::abs(static_cast<double>(audio.getSample(ch, i))));
    }
    return peak;
}

// Single-bin Goertzel / DFT magnitude on mono average of stereo buffer.
double toneMagnitude(const juce::AudioBuffer<float>& audio, int startSample, int numSamples,
                     double freqHz, double sampleRate)
{
    double s = 0.0;
    double c = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        const double x = 0.5 * (static_cast<double>(audio.getSample(0, startSample + i))
                                + static_cast<double>(audio.getSample(1, startSample + i)));
        const double angle = 2.0 * std::numbers::pi * freqHz * static_cast<double>(i) / sampleRate;
        s += x * std::sin(angle);
        c += x * std::cos(angle);
    }
    return 2.0 * std::hypot(s, c) / static_cast<double>(numSamples);
}

// Estimates fundamental frequency via normalized autocorrelation around expectedHz
// with parabolic peak refinement (sub-0.01-sample precision).
double estimatePitchHz(const juce::AudioBuffer<float>& audio, int startSample, int windowSamples,
                       double expectedHz, double sampleRate)
{
    const double expectedLag = sampleRate / expectedHz;
    const int minLag = std::max(8, static_cast<int>(std::floor(expectedLag * 0.85)));
    const int maxLag = std::min(windowSamples / 2, static_cast<int>(std::ceil(expectedLag * 1.15)));
    const int usable = windowSamples - maxLag;
    REQUIRE(usable > 64);

    auto normCorr = [&](int lag) -> double
    {
        double num = 0.0;
        double denA = 0.0;
        double denB = 0.0;
        for (int i = 0; i < usable; ++i)
        {
            const double a = 0.5 * (audio.getSample(0, startSample + i) + audio.getSample(1, startSample + i));
            const double b = 0.5 * (audio.getSample(0, startSample + i + lag) + audio.getSample(1, startSample + i + lag));
            num += a * b;
            denA += a * a;
            denB += b * b;
        }
        const double den = std::sqrt(denA * denB);
        return den > 1e-18 ? num / den : 0.0;
    };

    int bestLag = minLag;
    double bestCorr = -2.0;
    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        const double c = normCorr(lag);
        if (c > bestCorr)
        {
            bestCorr = c;
            bestLag = lag;
        }
    }

    double refinedLag = static_cast<double>(bestLag);
    if (bestLag > minLag && bestLag < maxLag)
    {
        const double y0 = normCorr(bestLag - 1);
        const double y1 = bestCorr;
        const double y2 = normCorr(bestLag + 1);
        const double denom = (y0 - 2.0 * y1 + y2);
        if (std::abs(denom) > 1e-12)
            refinedLag += 0.5 * (y0 - y2) / denom;
    }

    return sampleRate / refinedLag;
}

double centsError(double measuredHz, double targetHz)
{
    return 1200.0 * std::log2(measuredHz / targetHz);
}

Patch dryMelodicPatch(int program1Based)
{
    Patch p = factoryMelodicPatch(program1Based);
    p.cutout.enabled = false;
    p.fx.satEnabled = false;
    p.fx.chorusEnabled = false;
    p.fx.delayEnabled = false;
    p.fx.reverbEnabled = false;
    p.fx.limiterEnabled = false;
    p.fx.masterGain = 0.9f;
    return p;
}

Patch dryDrumPatch(int kitIndex = 0)
{
    Patch p = factoryDrumKitPatch(kitIndex);
    p.cutout.enabled = false;
    p.drum.roomMix = 0.0f;
    p.drum.tapeGlue = 0.0f;
    p.fx.satEnabled = false;
    p.fx.chorusEnabled = false;
    p.fx.delayEnabled = false;
    p.fx.reverbEnabled = false;
    p.fx.limiterEnabled = false;
    p.fx.masterGain = 0.9f;
    return p;
}

Patch dry808Patch(int subIndex = 0)
{
    Patch p = factorySub808Patch(subIndex);
    p.cutout.enabled = false;
    p.fx.satEnabled = false;
    p.fx.chorusEnabled = false;
    p.fx.delayEnabled = false;
    p.fx.reverbEnabled = false;
    p.fx.limiterEnabled = false;
    p.fx.masterGain = 0.9f;
    return p;
}

void addOctaformChannel(engine::Project& project, std::shared_ptr<const Patch> patch, bool live = false)
{
    const int idx = project.addChannel("OCTAFORM", {}, nullptr);
    auto& channel = project.channels[static_cast<std::size_t>(idx)];
    channel.instrument.kind = engine::ProcessorKind::octaform;
    channel.instrument.name = "OCTAFORM";
    channel.instrument.octaformPatch = std::move(patch);
    if (live)
    {
        juce::String error;
        channel.instrument.runtime = plugins::HostedProcessor::create(channel.instrument, nullptr, kRate, false, error);
        REQUIRE(channel.instrument.runtime != nullptr);
    }
}
} // namespace

TEST_CASE("Octaform catalog completeness and lookup invariants", "[octaform]")
{
    CHECK(gmFamilyCount == 16);
    CHECK(gmFamilies.size() == 16);
    CHECK(gmProgramCount == 128);
    CHECK(gmPrograms.size() == 128);
    CHECK(drumKitCount == 8);
    CHECK(drumKits.size() == 8);
    CHECK(gm47Count == 47);
    CHECK(gm47DrumMap.size() == 47);
    CHECK(sub808PresetCount == 12);
    CHECK(sub808Presets.size() == 12);
    CHECK(totalPresetCount == 148);
    CHECK(drumPatternCount == 6);
    CHECK(drumPatterns.size() == 6);
    CHECK(sub808PatternCount == 4);
    CHECK(sub808Patterns.size() == 4);

    // 16 families with non-empty metadata and 8 macro labels each
    for (int f = 0; f < gmFamilyCount; ++f)
    {
        const auto& fam = gmFamily(f);
        CHECK(fam.index == f);
        CHECK(fam.name != nullptr);
        CHECK(fam.modelName != nullptr);
        CHECK(std::string_view(fam.name).size() > 0);
        for (const char* label : fam.macroLabels)
            CHECK(label != nullptr);
    }

    // 128 unique GM1 programs (1..128, wire 0..127)
    std::set<int> seenPrograms;
    std::set<int> seenWires;
    for (int p = 1; p <= gmProgramCount; ++p)
    {
        const auto& info = gmProgram(p);
        CHECK(info.program == p);
        CHECK(info.wire == p - 1);
        CHECK(info.familyIndex >= 0);
        CHECK(info.familyIndex < gmFamilyCount);
        CHECK(info.name != nullptr);
        CHECK(std::string_view(info.name).size() > 0);
        CHECK(gmProgramByWire(p - 1).program == p);
        seenPrograms.insert(info.program);
        seenWires.insert(info.wire);
    }
    CHECK(seenPrograms.size() == 128);
    CHECK(seenWires.size() == 128);

    // 8 Drum Kits
    for (int k = 0; k < drumKitCount; ++k)
    {
        const auto& kit = drumKit(k);
        CHECK(kit.index == k);
        CHECK(kit.id != nullptr);
        CHECK(kit.name != nullptr);
        CHECK(kit.decayScale > 0.0f);
    }

    // 47 GM1 percussion keys (35..81) with exact CH1-CH4 choke groups
    for (int note = gm47MinNote; note <= gm47MaxNote; ++note)
    {
        const DrumKeyInfo* key = findDrumKey(note);
        REQUIRE(key != nullptr);
        CHECK(key->note == note);
        CHECK(key->name != nullptr);
        CHECK(drumChokeGroup(note) == key->chokeGroup);

        ChokeGroup expected = ChokeGroup::none;
        if (note == 42 || note == 44 || note == 46)
            expected = ChokeGroup::hats;
        else if (note == 71 || note == 72)
            expected = ChokeGroup::whistle;
        else if (note == 73 || note == 74)
            expected = ChokeGroup::guiro;
        else if (note == 78 || note == 79)
            expected = ChokeGroup::cuica;

        CHECK(key->chokeGroup == expected);
    }
    CHECK(findDrumKey(34) == nullptr);
    CHECK(findDrumKey(82) == nullptr);

    // 12 808 Sub presets
    for (int s = 0; s < sub808PresetCount; ++s)
    {
        const auto& sub = sub808Preset(s);
        CHECK(sub.index == s);
        CHECK(sub.id != nullptr);
        CHECK(sub.name != nullptr);
        CHECK(sub.decaySec > 0.0f);
        CHECK(satModeName(sub.satMode) != nullptr);
    }

    // 148 unified preset table and lookups
    const auto presets = allPresets();
    REQUIRE(static_cast<int>(presets.size()) == totalPresetCount);
    std::set<std::string_view> seenIds;
    for (int i = 0; i < totalPresetCount; ++i)
    {
        const auto& entry = presetAt(i);
        CHECK(entry.globalIndex == i);
        CHECK(entry.id != nullptr);
        CHECK(entry.name != nullptr);
        CHECK(findPresetById(entry.id) == i);
        seenIds.insert(entry.id);
    }
    CHECK(seenIds.size() == totalPresetCount);
    CHECK(presetIndexForMelodic(1) == 0);
    CHECK(presetIndexForMelodic(128) == 127);
    CHECK(presetIndexForDrumKit(0) == 128);
    CHECK(presetIndexForDrumKit(7) == 135);
    CHECK(presetIndexForSub808(0) == 136);
    CHECK(presetIndexForSub808(11) == 147);
    CHECK(synthModelName(SynthModel::fletcherPiano) != nullptr);
    CHECK(pitchClassName(60) != nullptr);
}

TEST_CASE("Octaform pure Piano Roll pattern conversion helpers", "[octaform]")
{
    SECTION("drumPatternToMidiNotes applies swing, velocities, and valid ticks")
    {
        std::array<std::array<std::uint8_t, seqSteps>, drumSeqLanes> steps {};
        steps[0][0] = 2; // even step, accent
        steps[0][1] = 1; // odd step, normal
        steps[2][15] = 2; // last odd step, accent (must clamp inside bar)

        const auto straight = drumPatternToMidiNotes(steps, defaultDrumLaneNotes(), 0.70f, 0.96f, 0.0f);
        REQUIRE(straight.size() == 3);
        for (const auto& n : straight)
        {
            CHECK(n.start >= 0);
            CHECK(n.start < engine::ticksPerBar);
            CHECK(n.duration == engine::ticksPerStep);
        }

        const auto swung = drumPatternToMidiNotes(steps, defaultDrumLaneNotes(), 0.70f, 0.96f, 0.40f);
        REQUIRE(swung.size() == 3);

        auto findNote = [](const std::vector<engine::MidiNoteEvent>& list, int pitch, float vel) -> const engine::MidiNoteEvent*
        {
            for (const auto& n : list)
                if (n.noteNumber == pitch && std::abs(n.velocity - vel) < 0.01f)
                    return &n;
            return nullptr;
        };

        const auto* straightKick0 = findNote(straight, 36, 0.96f);
        const auto* straightKick1 = findNote(straight, 36, 0.70f);
        const auto* swungKick0 = findNote(swung, 36, 0.96f);
        const auto* swungKick1 = findNote(swung, 36, 0.70f);
        REQUIRE(straightKick0 != nullptr);
        REQUIRE(straightKick1 != nullptr);
        REQUIRE(swungKick0 != nullptr);
        REQUIRE(swungKick1 != nullptr);

        // Even step unaffected by swing; odd step pushed forward
        CHECK(straightKick0->start == 0);
        CHECK(swungKick0->start == 0);
        CHECK(straightKick1->start == engine::ticksPerStep);
        const int expectedOffset = static_cast<int>(std::lround(0.40 * 0.45 * engine::ticksPerStep));
        CHECK(swungKick1->start == engine::ticksPerStep + expectedOffset);

        for (const auto& n : swung)
        {
            CHECK(n.start >= 0);
            CHECK(n.start < engine::ticksPerBar);
        }
    }

    SECTION("sub808PatternToMidiNotes sets slide flags and sustain durations")
    {
        std::array<Sub808Step, seqSteps> steps {};
        steps[0] = { true, 29, false };
        steps[4] = { true, 41, true };
        steps[10] = { true, 32, false };

        const auto autoSustain = sub808PatternToMidiNotes(steps, 0.92f, 0);
        REQUIRE(autoSustain.size() == 3);
        CHECK(autoSustain[0].noteNumber == 29);
        CHECK(autoSustain[0].start == 0);
        CHECK(autoSustain[0].duration == 4 * engine::ticksPerStep);
        CHECK_FALSE(autoSustain[0].isSlide());
        CHECK(autoSustain[0].velocity == Approx(0.92f));

        CHECK(autoSustain[1].noteNumber == 41);
        CHECK(autoSustain[1].start == 4 * engine::ticksPerStep);
        CHECK(autoSustain[1].duration == 6 * engine::ticksPerStep);
        CHECK(autoSustain[1].isSlide());

        CHECK(autoSustain[2].noteNumber == 32);
        CHECK(autoSustain[2].start == 10 * engine::ticksPerStep);
        CHECK(autoSustain[2].duration == 6 * engine::ticksPerStep);
        CHECK_FALSE(autoSustain[2].isSlide());

        // Fixed baseDurationSteps clamped to end of bar
        const auto fixed = sub808PatternToMidiNotes(steps, 0.85f, 8);
        REQUIRE(fixed.size() == 3);
        CHECK(fixed[0].duration == 8 * engine::ticksPerStep);
        CHECK(fixed[1].duration == 8 * engine::ticksPerStep);
        CHECK(fixed[2].duration == 6 * engine::ticksPerStep);
    }
}

TEST_CASE("Octaform Patch codec round-trips, sanitizes, and rejects non-objects", "[octaform]")
{
    SECTION("Round-trip melodic, drum, and 808 patches")
    {
        Patch melodic = factoryMelodicPatch(41);
        melodic.macros = { 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f };
        melodic.volEnv = { 0.025f, 0.060f, 0.420f, 0.55f, 0.750f };
        melodic.fltEnv = { 0.015f, 0.045f, 0.310f, 0.42f, 0.280f };
        melodic.cutout = { false, 10500.0f, 7.5f };
        melodic.fx.chorusEnabled = true;
        melodic.fx.chorusRateHz = 1.6f;
        melodic.fx.delayFeedback = 0.44f;
        melodic.fx.limiterThresholdDb = -6.5f;
        melodic.sustainPedal = true;
        melodic.baseOctave = 4;

        const auto melodicDecoded = decode(encode(melodic));
        REQUIRE(melodicDecoded != nullptr);
        CHECK(*melodicDecoded == melodic);

        Patch drum = factoryDrumKitPatch(3);
        drum.drum.roomMix = 0.52f;
        drum.drum.overheadWidth = 0.65f;
        drum.drum.tapeGlue = 0.48f;
        drum.drum.kitPitchSemi = -2.5f;
        drum.drum.kitDecayScale = 1.35f;
        drum.drum.snareWire = 1.45f;
        const auto drumDecoded = decode(encode(drum));
        REQUIRE(drumDecoded != nullptr);
        CHECK(*drumDecoded == drum);

        Patch sub = factorySub808Patch(6);
        sub.sub808.satMode = SatMode::fold;
        sub.sub808.monoCut4ms = false;
        sub.sub808.subSafeXover90Hz = false;
        sub.sub808.fmGrit = 0.33f;
        const auto subDecoded = decode(encode(sub));
        REQUIRE(subDecoded != nullptr);
        CHECK(*subDecoded == sub);
    }

    SECTION("sanitize clamps out-of-range and NaN/Inf values")
    {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();

        Patch bad;
        bad.program = 999;
        bad.kitIndex = -5;
        bad.subIndex = 42;
        bad.baseOctave = 99;
        bad.macros[0] = nan;
        bad.macros[1] = -3.0f;
        bad.macros[2] = 5.0f;
        bad.volEnv.attackSec = nan;
        bad.volEnv.holdSec = 10.0f;
        bad.volEnv.decaySec = -1.0f;
        bad.volEnv.sustain = inf;
        bad.volEnv.releaseSec = 99.0f;
        bad.cutout.centerHz = 10.0f;
        bad.cutout.qFactor = nan;
        bad.drum.roomMix = 5.0f;
        bad.drum.kitPitchSemi = -100.0f;
        bad.drum.kitDecayScale = 0.0f;
        bad.drum.snareWire = 10.0f;
        bad.sub808.pitchDropSt = 999.0f;
        bad.sub808.punchMs = 0.1f;
        bad.sub808.decaySec = inf;
        bad.sub808.toneHz = 99999.0f;
        bad.sub808.glideMs = -10.0f;
        bad.sub808.fmGrit = 2.0f;
        bad.fx.satDrive = -1.0f;
        bad.fx.delayFeedback = 0.99f;
        bad.fx.limiterThresholdDb = 12.0f;
        bad.fx.masterGain = nan;

        const Patch clean = sanitize(bad);
        CHECK(clean.program >= 1);
        CHECK(clean.program <= gmProgramCount);
        CHECK(clean.kitIndex >= 0);
        CHECK(clean.kitIndex < drumKitCount);
        CHECK(clean.subIndex >= 0);
        CHECK(clean.subIndex < sub808PresetCount);
        CHECK(clean.baseOctave >= 1);
        CHECK(clean.baseOctave <= 5);
        for (float m : clean.macros)
        {
            CHECK(std::isfinite(m));
            CHECK(m >= 0.0f);
            CHECK(m <= 1.0f);
        }
        CHECK(std::isfinite(clean.volEnv.attackSec));
        CHECK(clean.volEnv.holdSec <= 0.5f);
        CHECK(clean.volEnv.decaySec >= 0.03f);
        CHECK(std::isfinite(clean.volEnv.sustain));
        CHECK(clean.volEnv.releaseSec <= 2.5f);
        CHECK(clean.cutout.centerHz >= 2000.0f);
        CHECK(std::isfinite(clean.cutout.qFactor));
        CHECK(clean.drum.roomMix <= 0.8f);
        CHECK(clean.drum.kitPitchSemi >= -12.0f);
        CHECK(clean.drum.kitDecayScale >= 0.25f);
        CHECK(clean.drum.snareWire <= 2.0f);
        CHECK(clean.sub808.pitchDropSt <= 36.0f);
        CHECK(clean.sub808.punchMs >= 8.0f);
        CHECK(std::isfinite(clean.sub808.decaySec));
        CHECK(clean.sub808.toneHz <= 3200.0f);
        CHECK(clean.sub808.glideMs >= 10.0f);
        CHECK(clean.sub808.fmGrit <= 0.6f);
        CHECK(clean.fx.satDrive >= 0.0f);
        CHECK(clean.fx.delayFeedback <= 0.75f);
        CHECK(clean.fx.limiterThresholdDb <= 0.0f);
        CHECK(std::isfinite(clean.fx.masterGain));
    }

    SECTION("decode rejects non-object JSON and safely falls back for malformed fields")
    {
        CHECK(decode(juce::var {}) == nullptr);
        CHECK(decode(juce::var(42)) == nullptr);
        CHECK(decode(juce::var("hello")) == nullptr);
        CHECK(decode(juce::var(true)) == nullptr);
        CHECK(decode(juce::var(juce::Array<juce::var> {})) == nullptr);

        auto* obj = new juce::DynamicObject();
        obj->setProperty("program", "not-a-number");
        obj->setProperty("macros", "corrupt");
        obj->setProperty("volEnv", 123);
        obj->setProperty("sub808", juce::Array<juce::var> {});
        const auto fallback = decode(juce::var(obj));
        REQUIRE(fallback != nullptr);
        CHECK(fallback->program >= 1);
        CHECK(fallback->program <= gmProgramCount);
        for (float m : fallback->macros)
            CHECK(std::isfinite(m));
    }

    SECTION("compile bumps revision only when state changes")
    {
        const auto p1 = compile(factoryMelodicPatch(1));
        const auto p2 = compile(*p1, p1.get());
        CHECK(p2->revision == p1->revision);
        auto modified = *p1;
        modified.macros[0] = 0.25f;
        const auto p3 = compile(modified, p1.get());
        CHECK(p3->revision > p1->revision);
    }
}

TEST_CASE("Octaform Fletcher Piano decays naturally and settles after release", "[octaform]")
{
    Patch p = dryMelodicPatch(1);
    p.volEnv.attackSec = 0.005f;
    p.volEnv.holdSec = 0.010f;
    p.volEnv.decaySec = 0.200f;
    p.volEnv.sustain = 0.35f;
    p.volEnv.releaseSec = 0.040f;
    const auto ready = compile(p);

    Engine engine;
    engine.prepare(kRate);
    const auto attack = renderBlock(engine, *ready, kRate / 2, {{ 1, 60, 0, 0.85f, 0.0f }});
    requireAllFinite(attack);
    CHECK(engine.sounding());

    const double earlyRms = monoRms(attack, 256, 2400);
    const double lateRms = monoRms(attack, kRate / 2 - 2400, 2400);
    CHECK(earlyRms > 0.02);
    CHECK(lateRms < earlyRms);

    // Release and allow generous decay time for 40 ms release tail
    const auto rel = renderBlock(engine, *ready, kRate, {{ 1, 60, 0, 0.0f, 0.0f }});
    requireAllFinite(rel);
    CHECK_FALSE(engine.sounding());
}

TEST_CASE("Octaform Thiran waveguide pitch accuracy and jawari nonlinearity", "[octaform]")
{
    Engine engine;
    engine.prepare(kRate);

    // Check A4 (MIDI 69 = 440 Hz) and E3 (MIDI 52 = 164.8138 Hz) on Nylon Guitar (prog 25)
    const auto guitar = compile(dryMelodicPatch(25));
    for (const auto [midi, hz] : { std::pair { 69, 440.0 }, std::pair { 52, 164.813778 } })
    {
        const auto audio = renderBlock(engine, *guitar, 16384, {{ 10, midi, 0, 0.85f, 0.0f }}, 120.0, false, true);
        requireAllFinite(audio);
        const double measured = estimatePitchHz(audio, 2048, 8192, hz, kRate);
        CHECK(std::abs(centsError(measured, hz)) < 5.0);
    }

    // Compare Sitar (prog 105, jawari nonlinear bridge) vs Nylon Guitar (prog 25) upper harmonic ratio
    const auto sitar = compile(dryMelodicPatch(105));
    const double f0 = Engine::midiToHz(57.0f); // A3 = 220 Hz
    const auto guitarAudio = renderBlock(engine, *guitar, 16384, {{ 1, 57, 0, 0.95f, 0.0f }}, 120.0, false, true);
    const auto sitarAudio = renderBlock(engine, *sitar, 16384, {{ 2, 57, 0, 0.95f, 0.0f }}, 120.0, false, true);
    requireAllFinite(guitarAudio);
    requireAllFinite(sitarAudio);

    auto upperRatio = [&](const juce::AudioBuffer<float>& buf)
    {
        const double fund = std::max(1e-9, toneMagnitude(buf, 2048, 8192, f0, kRate));
        double upper = 0.0;
        for (int h = 5; h <= 12; ++h)
            upper += toneMagnitude(buf, 2048, 8192, f0 * h, kRate);
        return upper / fund;
    };
    CHECK(upperRatio(sitarAudio) > upperRatio(guitarAudio));
}

TEST_CASE("Octaform Helmholtz bowed string and ensemble sustain smoothly", "[octaform]")
{
    Engine engine;
    engine.prepare(kRate);

    for (const int program : { 41, 49 }) // Violin, String Ensemble 1
    {
        const auto patch = compile(dryMelodicPatch(program));
        const auto audio = renderBlock(engine, *patch, kRate / 2, {{ 1, 64, 0, 0.8f, 0.0f }}, 120.0, false, true);
        requireAllFinite(audio);

        const double onsetRms = monoRms(audio, 0, 256);
        const double bodyRms = monoRms(audio, 8000, 4800);
        const double sustainRms = monoRms(audio, 18000, 4800);
        CHECK(bodyRms > 0.01);
        CHECK(sustainRms > 0.008);
        CHECK(onsetRms < bodyRms); // smooth bow/ensemble onset
    }
}

TEST_CASE("Octaform all 128 GM1 melodic programs produce finite non-zero audio", "[octaform]")
{
    Engine engine;
    engine.prepare(kRate);

    for (int prog = 1; prog <= gmProgramCount; ++prog)
    {
        const auto patch = compile(factoryMelodicPatch(prog));
        const auto audio = renderBlock(engine, *patch, 8192, {{ static_cast<std::uint32_t>(prog), 60, 0, 0.85f, 0.0f }},
                                       120.0, false, true);
        requireAllFinite(audio);
        CAPTURE(prog, gmProgram(prog).name);
        CHECK(stereoPeak(audio, 0, 8192) > 1e-4);
    }
}

TEST_CASE("Octaform Bessel drums render all 47 keys and enforce CH1-CH4 chokes", "[octaform]")
{
    Engine engine;
    engine.prepare(kRate);
    const auto drumPatch = compile(dryDrumPatch(0));

    for (int note = gm47MinNote; note <= gm47MaxNote; ++note)
    {
        const auto audio = renderBlock(engine, *drumPatch, 4096,
                                       {{ static_cast<std::uint32_t>(note), note, 0, 0.9f, 0.0f }},
                                       120.0, false, true);
        requireAllFinite(audio);
        CAPTURE(note);
        CHECK(stereoPeak(audio, 0, 4096) > 1e-4);
    }

    // Choke pairs: { openNote, chokeNote, expectedGroup }
    const std::array<std::tuple<int, int, std::uint8_t>, 4> pairs {{
        { 46, 42, 1 }, // CH1: Closed Hat chokes Open Hat
        { 72, 71, 2 }, // CH2: Short Whistle chokes Long Whistle
        { 74, 73, 3 }, // CH3: Short Guiro chokes Long Guiro
        { 79, 78, 4 }  // CH4: Mute Cuica chokes Open Cuica
    }};

    for (const auto& [openNote, chokeNote, group] : pairs)
    {
        Engine freeEng;
        Engine chokeEng;
        freeEng.prepare(kRate);
        chokeEng.prepare(kRate);

        renderBlock(freeEng, *drumPatch, 1200, {{ 1, openNote, 0, 0.95f, 0.0f }});
        renderBlock(chokeEng, *drumPatch, 1200, {{ 1, openNote, 0, 0.95f, 0.0f }});

        const auto freeTail = renderBlock(freeEng, *drumPatch, 4800);
        // Trigger choke voice very softly so attenuation of the open voice is isolated.
        const auto chokedTail = renderBlock(chokeEng, *drumPatch, 4800, {{ 2, chokeNote, 0, 0.02f, 0.0f }});
        requireAllFinite(chokedTail);
        CHECK(chokeEng.telemetry().lastChokeGroup.load() == group);

        const double freeRms = monoRms(freeTail, 2400, 2400);
        const double chokedRms = monoRms(chokedTail, 2400, 2400);
        CAPTURE(openNote, chokeNote, freeRms, chokedRms);
        CHECK(freeRms > 1e-4);
        CHECK(chokedRms < freeRms * 0.35);
    }
}

TEST_CASE("Octaform 808 Sub mono cut, glide, 90 Hz crossover, and all SatModes", "[octaform]")
{
    SECTION("All 5 SatModes produce finite non-zero audio")
    {
        Engine engine;
        engine.prepare(kRate);
        for (const SatMode mode : { SatMode::clean, SatMode::tape, SatMode::tube, SatMode::clip, SatMode::fold })
        {
            Patch p = dry808Patch(0);
            p.sub808.satMode = mode;
            p.sub808.drive = 0.65f;
            const auto ready = compile(p);
            const auto audio = renderBlock(engine, *ready, 8192, {{ 1, 29, 0, 0.92f, 0.0f }}, 120.0, false, true);
            requireAllFinite(audio);
            CAPTURE(satModeName(mode));
            CHECK(monoRms(audio, 256, 4096) > 0.02);
        }
    }

    SECTION("4 ms mono cut-itself silences previous voice quickly on soft retrigger")
    {
        Patch p = dry808Patch(0);
        p.sub808.monoCut4ms = true;
        p.sub808.decaySec = 2.0f;
        const auto ready = compile(p);

        Engine freeEng;
        Engine cutEng;
        freeEng.prepare(kRate);
        cutEng.prepare(kRate);

        renderBlock(freeEng, *ready, 2400, {{ 1, 29, 0, 0.95f, 0.0f }});
        renderBlock(cutEng, *ready, 2400, {{ 1, 29, 0, 0.95f, 0.0f }});

        const auto freeTail = renderBlock(freeEng, *ready, 2400);
        const auto cutTail = renderBlock(cutEng, *ready, 2400, {{ 2, 33, 0, 0.02f, 0.0f }});
        requireAllFinite(cutTail);
        CHECK(cutEng.telemetry().active808.load());
        CHECK(monoRms(cutTail, 600, 1200) < monoRms(freeTail, 600, 1200) * 0.25);
    }

    SECTION("Portamento slide transitions pitch smoothly")
    {
        Patch p = dry808Patch(3); // Drill Glide
        p.sub808.pitchDropSt = 0.0f;
        p.sub808.click = 0.0f;
        p.sub808.glideMs = 80.0f;
        p.sub808.drive = 0.0f;
        p.sub808.satMode = SatMode::clean;
        const auto ready = compile(p);

        Engine engine;
        engine.prepare(kRate);
        renderBlock(engine, *ready, 4800, {{ 1, 29, 0, 0.9f, 0.0f }}); // F1 ~ 43.65 Hz
        const float startHz = engine.telemetry().last808Hz.load();
        NoteEvent slideEvt { 2, 41, 0, 0.9f, 0.0f }; // F2 ~ 87.31 Hz
        slideEvt.isSlide = true;
        slideEvt.isPortamento = true;
        slideEvt.portaFromPitch = 29.0f;
        slideEvt.slideDurationSec = 0.08;
        const auto slid = renderBlock(engine, *ready, 9600, { slideEvt });
        requireAllFinite(slid);
        const float endHz = engine.telemetry().last808Hz.load();
        CHECK(startHz < 55.0f);
        CHECK(endHz > 75.0f);
    }

    SECTION("90 Hz sub-safe crossover preserves sub purity relative to bypassed saturation")
    {
        Patch base = dry808Patch(6); // Wavefold Fuzz
        base.sub808.pitchDropSt = 0.0f;
        base.sub808.click = 0.0f;
        base.sub808.fmGrit = 0.0f;
        base.sub808.drive = 0.85f;
        base.sub808.toneHz = 2600.0f;
        base.sub808.satMode = SatMode::fold;

        Patch xoverPatch = base;
        xoverPatch.sub808.subSafeXover90Hz = true;
        Patch rawPatch = base;
        rawPatch.sub808.subSafeXover90Hz = false;

        Engine engXover;
        Engine engRaw;
        engXover.prepare(kRate);
        engRaw.prepare(kRate);

        const auto audioXover = renderBlock(engXover, *compile(xoverPatch), 16384, {{ 1, 29, 0, 0.95f, 0.0f }});
        const auto audioRaw = renderBlock(engRaw, *compile(rawPatch), 16384, {{ 1, 29, 0, 0.95f, 0.0f }});
        requireAllFinite(audioXover);
        requireAllFinite(audioRaw);

        const double f0 = Engine::midiToHz(29.0f);
        auto purity = [&](const juce::AudioBuffer<float>& buf)
        {
            const double fund = toneMagnitude(buf, 4096, 8192, f0, kRate);
            const double totalRms = std::max(1e-9, monoRms(buf, 4096, 8192) * std::numbers::sqrt2);
            return fund / totalRms;
        };
        CHECK(purity(audioXover) > purity(audioRaw));
    }
}

TEST_CASE("Octaform GM 11 kHz Cutout attenuates 11 kHz vs 1 kHz when enabled", "[octaform]")
{
    const Cutout11kParams enabled { true, 11000.0f, 9.5f };
    const Cutout11kParams disabled { false, 11000.0f, 9.5f };

    // Analytic magnitude check
    CHECK(cutoutMagnitude(enabled, 11000.0f, kRate) < 0.05f);
    CHECK(cutoutMagnitude(enabled, 1000.0f, kRate) > 0.95f);
    CHECK(cutoutMagnitude(disabled, 11000.0f, kRate) == Approx(1.0f).margin(0.001f));
    CHECK(cutoutMagnitude(disabled, 1000.0f, kRate) == Approx(1.0f).margin(0.001f));

    // Rendered sine wave check through Effects
    auto measureSineGain = [&](bool cutoutOn, double freqHz) -> double
    {
        Patch p = dryMelodicPatch(1);
        p.cutout.enabled = cutoutOn;
        p.cutout.centerHz = 11000.0f;
        p.cutout.qFactor = 9.5f;
        p.fx.masterGain = 1.0f;

        Effects fx;
        fx.prepare(kRate);
        fx.configure(p, 120.0);

        constexpr int total = 4096;
        juce::AudioBuffer<float> buf(2, total);
        for (int i = 0; i < total; ++i)
        {
            const float s = 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * freqHz * i / kRate));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        fx.processBlock(buf.getWritePointer(0), buf.getWritePointer(1), total, p);
        return monoRms(buf, 1024, 2048) / (0.5 / std::numbers::sqrt2);
    };

    const double gain1kOn = measureSineGain(true, 1000.0);
    const double gain11kOn = measureSineGain(true, 11000.0);
    const double gain11kOff = measureSineGain(false, 11000.0);
    CHECK(gain1kOn > 0.90);
    CHECK(gain11kOn < 0.15);
    CHECK(gain11kOff > 0.90);
}

TEST_CASE("Octaform panic clears voices and ScopeRingBuffer preserves ordering on wrap-around", "[octaform]")
{
    Engine engine;
    engine.prepare(kRate);
    const auto patch = compile(factoryMelodicPatch(1));
    renderBlock(engine, *patch, 1024, {{ 1, 60, 0, 0.9f, 0.0f }});
    REQUIRE(engine.sounding());

    const auto panicked = renderBlock(engine, *patch, 256, {}, 120.0, false, true);
    CHECK(stereoPeak(panicked, 0, 256) == 0.0);
    CHECK_FALSE(engine.sounding());

    // ScopeRingBuffer wrap-around & oldest-to-newest ordering
    ScopeRingBuffer scope;
    scope.clear();
    const int totalPush = scopeCapacity + 350;
    for (int i = 0; i < totalPush; ++i)
        scope.push(static_cast<float>(i), static_cast<float>(-i));

    std::vector<float> outL(scopeCapacity, 0.0f);
    std::vector<float> outR(scopeCapacity, 0.0f);
    const int copied = scope.copyLatest(outL.data(), outR.data(), scopeCapacity);
    REQUIRE(copied == scopeCapacity);
    CHECK(outL.front() == Approx(350.0f));
    CHECK(outR.front() == Approx(-350.0f));
    CHECK(outL.back() == Approx(static_cast<float>(totalPush - 1)));
    CHECK(outR.back() == Approx(-static_cast<float>(totalPush - 1)));

    // Partial latest read
    std::array<float, 16> tailL {};
    std::array<float, 16> tailR {};
    CHECK(scope.copyLatest(tailL.data(), tailR.data(), 16) == 16);
    CHECK(tailL[0] == Approx(static_cast<float>(totalPush - 16)));
    CHECK(tailL[15] == Approx(static_cast<float>(totalPush - 1)));
}

TEST_CASE("Octaform host integration, Sequencer render, and 24-bit WAV export", "[octaform]")
{
    juce::ScopedJuceInitialiser_GUI juce;

    engine::Project project;
    project.bpm = 120.0;
    addOctaformChannel(project, compile(factoryMelodicPatch(1)), true);
    project.patterns.front().data.addNote(0, { 60, 0, engine::ticksPerBeat, 0.85f, 0.0f });
    project.clips.push_back({ 1, 0, 0, 1 });

    // Direct HostedProcessor API check
    auto& runtime = *project.channels[0].instrument.runtime;
    runtime.prepare(kRate);
    REQUIRE(runtime.beginMidi(true));
    runtime.note(64, 0.9f, 0, 77);
    juce::AudioBuffer<float> procBuf(2, 1024);
    procBuf.clear();
    runtime.process(procBuf.getWritePointer(0), procBuf.getWritePointer(1), 1024,
                    kRate, 120.0, 0.0, true, project.channels[0].instrument, true);
    requireAllFinite(procBuf);
    CHECK(stereoPeak(procBuf, 0, 1024) > 1e-3);

    std::array<float, 256> scopeL {};
    std::array<float, 256> scopeR {};
    CHECK(runtime.copyOctaformScope(scopeL.data(), scopeR.data(), scopeL.size()) > 0);
    CHECK(runtime.octaformTelemetry() != nullptr);

    // Sequencer live render
    engine::Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    juce::AudioBuffer<float> seqBuf(2, 2048);
    seqBuf.clear();
    sequencer.render(seqBuf.getArrayOfWritePointers(), 2, 2048, kRate, nullptr);
    requireAllFinite(seqBuf);
    CHECK(stereoPeak(seqBuf, 0, 2048) > 1e-3);
    sequencer.stop();

    // Offline 24-bit WAV export
    const juce::TemporaryFile wavFile(".wav");
    REQUIRE(storage::exportSong(project, wavFile.getFile(), kRate).wasOk());
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(
        wav.createReaderFor(wavFile.getFile().createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    CHECK(reader->bitsPerSample == 24);
    CHECK(reader->numChannels == 2);
    CHECK(reader->lengthInSamples == kRate * 2);
    juce::AudioBuffer<float> exported(2, 8192);
    REQUIRE(reader->read(&exported, 0, 8192, 0, true, true));
    CHECK(stereoPeak(exported, 0, 8192) > 0.01);
}

TEST_CASE("Octaform ProjectSerializer schema versioning and error handling", "[octaform]")
{
    SECTION("Non-Octaform project saves at schemaVersion <= 12")
    {
        engine::Project plain;
        plain.addChannel("Sampler", {}, nullptr);
        const juce::TemporaryFile file(".musika");
        REQUIRE(storage::ProjectSerializer::saveProject(file.getFile(), plain).wasOk());
        const auto json = juce::JSON::parse(file.getFile().loadFileAsString());
        REQUIRE(json.isObject());
        CHECK(static_cast<int>(json.getProperty("schemaVersion", 0)) <= 12);
    }

    SECTION("Octaform project saves at schemaVersion == 13, round-trips, and rejects malformed patch")
    {
        engine::Project project;
        addOctaformChannel(project, compile(factoryMelodicPatch(41)));
        addOctaformChannel(project, compile(factoryDrumKitPatch(2)));
        addOctaformChannel(project, compile(factorySub808Patch(3)));

        const juce::TemporaryFile file(".musika");
        REQUIRE(storage::ProjectSerializer::saveProject(file.getFile(), project).wasOk());

        auto json = juce::JSON::parse(file.getFile().loadFileAsString());
        REQUIRE(json.isObject());
        CHECK(static_cast<int>(json.getProperty("schemaVersion", 0)) == 13);

        engine::Project loaded;
        REQUIRE(storage::ProjectSerializer::loadProject(file.getFile(), loaded).wasOk());
        CHECK(loaded == project);

        // Corrupt the first channel's octaformPatch into a non-object value
        const auto channels = json.getProperty("channels", {});
        REQUIRE(channels.isArray());
        auto* firstInstr = (*channels.getArray())[0].getProperty("instrument", {}).getDynamicObject();
        REQUIRE(firstInstr != nullptr);
        firstInstr->setProperty("octaformPatch", "corrupted-payload");
        REQUIRE(file.getFile().replaceWithText(juce::JSON::toString(json)));

        engine::Project before = loaded;
        CHECK(storage::ProjectSerializer::loadProject(file.getFile(), loaded).failed());
        CHECK(loaded == before);
    }
}

TEST_CASE("OctaformEditor smoke test constructs, resizes, interacts, and invokes onEdit", "[octaform]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    int editCount = 0;
    std::shared_ptr<const Patch> lastPatch;

    {
        ui::OctaformEditor editor(compile(factoryMelodicPatch(1)), kRate);
        editor.onEdit = [&](std::shared_ptr<const Patch> p, bool /*commit*/)
        {
            ++editCount;
            lastPatch = std::move(p);
        };

        editor.setSize(1180, 820);
        editor.resized();
        editor.setSize(800, 600);
        editor.resized();
        editor.setSize(1180, 820);
        editor.resized();

        // Traverse real child controls to exercise tab switching, cutout toggle, and preset ComboBox
        std::vector<juce::TextButton*> buttons;
        std::vector<juce::ToggleButton*> toggles;
        std::vector<juce::ComboBox*> combos;
        const auto collect = [&](auto&& self, juce::Component& root) -> void
        {
            if (auto* b = dynamic_cast<juce::TextButton*>(&root))
                buttons.push_back(b);
            if (auto* t = dynamic_cast<juce::ToggleButton*>(&root))
                toggles.push_back(t);
            if (auto* c = dynamic_cast<juce::ComboBox*>(&root))
                combos.push_back(c);
            for (auto* child : root.getChildren())
                self(self, *child);
        };
        collect(collect, editor);

        // Click top view tabs (matching known tab labels)
        for (const juce::String& tabName : { "GM1 Bank", "Drums", "808 Sub", "Architecture", "Workstation" })
        {
            for (auto* b : buttons)
            {
                if (b->getButtonText().containsIgnoreCase(tabName))
                {
                    b->triggerClick();
                    editor.resized();
                    break;
                }
            }
        }

        // Toggle GM 11 kHz Cutout control if exposed as a ToggleButton or TextButton
        bool toggledCutout = false;
        for (auto* t : toggles)
        {
            if (t->getButtonText().containsIgnoreCase("11 kHz") || t->getButtonText().containsIgnoreCase("Cutout"))
            {
                t->setToggleState(!t->getToggleState(), juce::sendNotificationSync);
                toggledCutout = true;
                break;
            }
        }
        if (!toggledCutout)
        {
            for (auto* b : buttons)
            {
                if (b->getButtonText().containsIgnoreCase("11 kHz") || b->getButtonText().containsIgnoreCase("Cutout"))
                {
                    b->triggerClick();
                    toggledCutout = true;
                    break;
                }
            }
        }

        // Select another preset from the 148-preset ComboBox
        for (auto* c : combos)
        {
            if (c->getNumItems() >= totalPresetCount)
            {
                c->setSelectedItemIndex(40, juce::sendNotificationSync);
                break;
            }
        }

        editor.finishGesture();
        editor.releaseKeys();
        CHECK_FALSE(editor.isEditing());
        CHECK(editCount > 0);
        CHECK(lastPatch != nullptr);
    }
}

TEST_CASE("OctaformEditor performance monitor updates CPU, RAM, active voices, and alert colors", "[octaform]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    EngineTelemetry telemetry;
    telemetry.activeMelodicVoices.store(12);
    telemetry.activeDrumVoices.store(0);
    telemetry.active808.store(false);

    double mockLoad = 0.78;
    std::size_t mockBytes = 192ull * 1024ull * 1024ull;
    int perfCalls = 0;

    ui::OctaformEditor editor(compile(factoryMelodicPatch(1)), kRate);
    editor.readTelemetry = [&]() -> const EngineTelemetry* { return &telemetry; };
    editor.readPerformance = [&]() -> ui::OctaformEditor::Performance
    {
        ++perfCalls;
        return { mockLoad, mockBytes };
    };
    editor.setSize(1180, 820);
    editor.resized();

    auto findPerfLabel = [&]() -> juce::Label*
    {
        for (auto* child : editor.getChildren())
            if (auto* l = dynamic_cast<juce::Label*>(child); l && l->getText().startsWith("CPU "))
                return l;
        return nullptr;
    };

    bool firstPhaseChecked = false;
    juce::Colour warnColour;
    juce::Label* label = nullptr;

    auto* mm = juce::MessageManager::getInstance();
    // Phase 1: after first 30 Hz timer tick, verify warning tier (78% CPU >= 0.70), then flip to critical.
    juce::Timer::callAfterDelay(120, [&]
    {
        label = findPerfLabel();
        if (label != nullptr)
        {
            CHECK(label->getText().contains("78%"));
            CHECK(label->getText().contains("192 MB"));
            CHECK(label->getText().contains("12v"));
            warnColour = label->findColour(juce::Label::textColourId);
        }
        firstPhaseChecked = true;
        mockLoad = 0.95;
        telemetry.activeMelodicVoices.store(28);
    });
    // Phase 2: well past the 500 ms poll throttle, stop the single dispatch loop.
    juce::Timer::callAfterDelay(820, [mm] { mm->stopDispatchLoop(); });
    mm->runDispatchLoop();

    REQUIRE(firstPhaseChecked);
    REQUIRE(label != nullptr);
    CHECK(perfCalls >= 2);
    CHECK(label->getText().contains("95%"));
    CHECK(label->getText().contains("28v"));
    const auto alertColour = label->findColour(juce::Label::textColourId);
    CHECK(alertColour != warnColour);
}

TEST_CASE("Octaform multi-key 32-voice chord stress stays finite, fast, and auto-culls", "[octaform]")
{
    for (const int program : { 1, 25 }) // Fletcher Piano & Nylon Guitar Thiran waveguide
    {
        Patch p = dryMelodicPatch(program);
        p.volEnv.attackSec = 0.004f;
        p.volEnv.holdSec = 0.005f;
        p.volEnv.decaySec = 0.120f;
        p.volEnv.sustain = 0.30f;
        p.volEnv.releaseSec = 0.030f;
        const auto ready = compile(p);

        Engine engine;
        engine.prepare(kRate, 1024);

        // Trigger 32 simultaneous voices + rapid re-triggers (stealing)
        std::vector<NoteEvent> onEvents;
        onEvents.reserve(32);
        for (int i = 0; i < 32; ++i)
            onEvents.push_back({ static_cast<std::uint32_t>(i + 1), 36 + (i % 48), (i % 8) * 16, 0.72f, 0.0f });

        juce::AudioBuffer<float> audio(2, 1024);
        const auto t0 = std::chrono::steady_clock::now();

        engine.render(audio.getWritePointer(0), audio.getWritePointer(1), 1024, 120.0, *ready, false, onEvents, false);
        requireAllFinite(audio);
        CHECK(engine.sounding());
        CHECK(engine.telemetry().activeMelodicVoices.load() == maxMelodicVoices);

        // Rapidly re-trigger 16 overlapping voices to exercise voice stealing
        std::vector<NoteEvent> stealEvents;
        stealEvents.reserve(16);
        for (int i = 0; i < 16; ++i)
            stealEvents.push_back({ static_cast<std::uint32_t>(100 + i), 48 + i, i * 32, 0.80f, 0.0f });
        engine.render(audio.getWritePointer(0), audio.getWritePointer(1), 1024, 120.0, *ready, false, stealEvents, false);
        requireAllFinite(audio);

        // Release all active voices (id 1..32 and 100..115)
        std::vector<NoteEvent> offEvents;
        offEvents.reserve(48);
        for (int i = 0; i < 32; ++i)
            offEvents.push_back({ static_cast<std::uint32_t>(i + 1), 36 + (i % 48), 0, 0.0f, 0.0f });
        for (int i = 0; i < 16; ++i)
            offEvents.push_back({ static_cast<std::uint32_t>(100 + i), 48 + i, 0, 0.0f, 0.0f });

        engine.render(audio.getWritePointer(0), audio.getWritePointer(1), 1024, 120.0, *ready, false, offEvents, false);
        requireAllFinite(audio);

        // Render tail until voices auto-cull (up to 1.5s)
        bool culled = false;
        for (int b = 0; b < 72; ++b)
        {
            engine.render(audio.getWritePointer(0), audio.getWritePointer(1), 1024, 120.0, *ready, false, {}, false);
            requireAllFinite(audio);
            if (!engine.sounding())
            {
                culled = true;
                break;
            }
        }
        const double elapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        CAPTURE(program, elapsedMs);
        CHECK(culled);
        CHECK_FALSE(engine.sounding());
        // Debug mode should still finish well under 5 seconds for ~1.5s of 32-voice audio
        CHECK(elapsedMs < 5000.0);
    }
}
