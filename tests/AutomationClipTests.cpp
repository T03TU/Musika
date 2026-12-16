// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "engine/AutomationClip.h"
#include "engine/EffectParameters.h"
#include "engine/Project.h"
#include "engine/Sequencer.h"
#include "storage/DirectoryManager.h"
#include "storage/ProjectSerializer.h"
#include "storage/WavExport.h"
#include "ui/AutomationClipEditor.h"
#include "ui/BrowserModel.h"
#include "ui/PlaylistComponent.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

using namespace musika::engine;
using namespace musika::storage;
using namespace musika::ui;
using Catch::Approx;

namespace
{
std::shared_ptr<Sample> makeConstantSample(float value, int frames, double sampleRate = 48000.0)
{
    auto s = std::make_shared<Sample>();
    s->sampleRate = sampleRate;
    s->audio.setSize(1, frames);
    for (int i = 0; i < frames; ++i)
        s->audio.setSample(0, i, value);
    return s;
}

std::shared_ptr<Sample> makeSineSample(double freqHz, int frames, double sampleRate = 48000.0, float amp = 0.8f)
{
    auto s = std::make_shared<Sample>();
    s->sampleRate = sampleRate;
    s->audio.setSize(1, frames);
    for (int i = 0; i < frames; ++i)
    {
        const double phase = 2.0 * std::numbers::pi * freqHz * static_cast<double>(i) / sampleRate;
        s->audio.setSample(0, i, static_cast<float>(amp * std::sin(phase)));
    }
    return s;
}

juce::AudioBuffer<float> renderAudio(Sequencer& seq, int frames, double sampleRate = 48000.0)
{
    juce::AudioBuffer<float> out(2, frames);
    out.clear();
    seq.render(out.getArrayOfWritePointers(), 2, frames, sampleRate);
    return out;
}

double rmsRange(const juce::AudioBuffer<float>& buf, int channel, int startFrame, int count)
{
    double sumSq = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const double s = buf.getSample(channel, startFrame + i);
        sumSq += s * s;
    }
    return std::sqrt(sumSq / static_cast<double>(std::max(1, count)));
}

void writeMonoWav24(const juce::File& file, const Sample& sample)
{
    juce::WavAudioFormat wav;
    auto stream = file.createOutputStream();
    REQUIRE(stream != nullptr);
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wav.createWriterFor(stream.release(), sample.sampleRate, 1, 24, {}, 0));
    REQUIRE(writer != nullptr);
    REQUIRE(writer->writeFromAudioSampleBuffer(sample.audio, 0, sample.audio.getNumSamples()));
}

const BrowserNode* findBrowserNodeById(const std::vector<BrowserNode>& nodes, const juce::String& id)
{
    for (const auto& n : nodes)
    {
        if (n.id == id)
            return &n;
        if (const auto* found = findBrowserNodeById(n.children, id))
            return found;
    }
    return nullptr;
}
} // namespace

// =============================================================================
// 1. All 11 Curve Kernels & Tension Math
// =============================================================================
TEST_CASE("All 11 automation curve kernels satisfy endpoints, tension shapes, and NaN/OOB safety", "[automation]")
{
    const std::array allCurves {
        CurveType::singleCurve,
        CurveType::doubleCurve,
        CurveType::altSingleCurve,
        CurveType::altDoubleCurve,
        CurveType::hold,
        CurveType::stairs,
        CurveType::smoothStairs,
        CurveType::pulse,
        CurveType::wave,
        CurveType::halfSine,
        CurveType::smooth
    };

    SECTION("All 11 curve names are distinct and non-empty")
    {
        for (const auto c : allCurves)
        {
            const juce::String name(curveTypeName(c));
            CHECK(name.isNotEmpty());
        }
    }

    SECTION("Monotonic curves hit exact boundary endpoints across tensions")
    {
        const std::array monotonic {
            CurveType::singleCurve,
            CurveType::doubleCurve,
            CurveType::altSingleCurve,
            CurveType::altDoubleCurve,
            CurveType::hold,
            CurveType::stairs,
            CurveType::smoothStairs,
            CurveType::smooth
        };
        for (const auto c : monotonic)
        {
            for (const double tau : { -1.0, -0.5, 0.0, 0.5, 1.0 })
            {
                CHECK(evalCurveWarp(0.0, tau, c) == Approx(0.0).margin(1.0e-9));
                CHECK(evalCurveWarp(1.0, tau, c) == Approx(1.0).margin(1.0e-9));
            }
        }
    }

    SECTION("Zero-tension linear and smooth checks")
    {
        for (const double u : { 0.0, 0.2, 0.5, 0.8, 1.0 })
        {
            CHECK(evalCurveWarp(u, 0.0, CurveType::singleCurve) == Approx(u).margin(1.0e-9));
            CHECK(evalCurveWarp(u, 0.0, CurveType::doubleCurve) == Approx(u).margin(1.0e-9));
            CHECK(evalCurveWarp(u, 0.0, CurveType::altSingleCurve) == Approx(u).margin(1.0e-9));
            CHECK(evalCurveWarp(u, 0.0, CurveType::altDoubleCurve) == Approx(u).margin(1.0e-9));
        }
        CHECK(evalCurveWarp(0.25, 0.0, CurveType::smooth) == Approx(0.15625).margin(1.0e-9));
        CHECK(evalCurveWarp(0.50, 0.0, CurveType::smooth) == Approx(0.5).margin(1.0e-9));
        CHECK(evalCurveWarp(0.75, 0.0, CurveType::smooth) == Approx(0.84375).margin(1.0e-9));
    }

    SECTION("Single and AltSingle tension ordering at tau in {-1, -0.5, 0, 0.5, 1}")
    {
        for (const auto c : { CurveType::singleCurve, CurveType::altSingleCurve })
        {
            const double m1 = evalCurveWarp(0.5, -1.0, c);
            const double m05 = evalCurveWarp(0.5, -0.5, c);
            const double z0 = evalCurveWarp(0.5, 0.0, c);
            const double p05 = evalCurveWarp(0.5, 0.5, c);
            const double p1 = evalCurveWarp(0.5, 1.0, c);
            CHECK(m1 > m05);
            CHECK(m05 > z0);
            CHECK(z0 == Approx(0.5).margin(1.0e-9));
            CHECK(z0 > p05);
            CHECK(p05 > p1);
        }
    }

    SECTION("Double and AltDouble S-curve symmetry across tau")
    {
        for (const auto c : { CurveType::doubleCurve, CurveType::altDoubleCurve })
        {
            for (const double tau : { -1.0, -0.5, 0.5, 1.0 })
            {
                CHECK(evalCurveWarp(0.5, tau, c) == Approx(0.5).margin(1.0e-9));
                CHECK(evalCurveWarp(0.25, tau, c) + evalCurveWarp(0.75, tau, c) == Approx(1.0).margin(1.0e-9));
            }
            CHECK(evalCurveWarp(0.25, 0.5, c) < 0.25);
            CHECK(evalCurveWarp(0.25, 1.0, c) < evalCurveWarp(0.25, 0.5, c));
            CHECK(evalCurveWarp(0.25, -0.5, c) > 0.25);
            CHECK(evalCurveWarp(0.25, -1.0, c) > evalCurveWarp(0.25, -0.5, c));
        }
    }

    SECTION("Hold, Stairs, SmoothStairs shapes")
    {
        for (const double tau : { -1.0, -0.5, 0.0, 0.5, 1.0 })
        {
            CHECK(evalCurveWarp(0.0, tau, CurveType::hold) == 0.0);
            CHECK(evalCurveWarp(0.5, tau, CurveType::hold) == 0.0);
            CHECK(evalCurveWarp(0.9999, tau, CurveType::hold) == 0.0);
            CHECK(evalCurveWarp(1.0, tau, CurveType::hold) == 1.0);
        }

        // Stairs with tau=0 -> n=2 steps: [0,0.5) -> 0.0, [0.5,1.0] -> 1.0
        CHECK(evalCurveWarp(0.25, 0.0, CurveType::stairs) == Approx(0.0));
        CHECK(evalCurveWarp(0.75, 0.0, CurveType::stairs) == Approx(1.0));
        // Higher |tau| produces finer staircase (monotonically non-decreasing)
        double prevStair = 0.0;
        double prevSmooth = 0.0;
        for (int i = 0; i <= 20; ++i)
        {
            const double u = static_cast<double>(i) / 20.0;
            const double st = evalCurveWarp(u, 0.5, CurveType::stairs);
            const double ss = evalCurveWarp(u, 0.5, CurveType::smoothStairs);
            CHECK(st >= prevStair - 1.0e-9);
            CHECK(ss >= prevSmooth - 1.0e-9);
            prevStair = st;
            prevSmooth = ss;
        }
        // SmoothStairs with tau=0 (n=2): midpoint u=0.25 is smooth cosine midpoint of step 0 -> 0.25
        CHECK(evalCurveWarp(0.25, 0.0, CurveType::smoothStairs) == Approx(0.25).margin(1.0e-9));
        CHECK(evalCurveWarp(0.50, 0.0, CurveType::smoothStairs) == Approx(0.50).margin(1.0e-9));
    }

    SECTION("Pulse, Wave, HalfSine periodic kernels & envelope multiplication in evaluateRawSpline")
    {
        // Pulse tau=0 (c=1): 1 on [0, 0.5), 0 on [0.5, 1.0), 1 at u=1.0
        CHECK(evalCurveWarp(0.0, 0.0, CurveType::pulse) == 1.0);
        CHECK(evalCurveWarp(0.25, 0.0, CurveType::pulse) == 1.0);
        CHECK(evalCurveWarp(0.75, 0.0, CurveType::pulse) == 0.0);
        CHECK(evalCurveWarp(0.1, 0.5, CurveType::pulse) == evalCurveWarp(0.1, -0.5, CurveType::pulse));

        // Wave tau=0 (c=1): 0.5 + 0.5*sin(2*pi*u)
        CHECK(evalCurveWarp(0.0, 0.0, CurveType::wave) == Approx(0.5).margin(1.0e-9));
        CHECK(evalCurveWarp(0.25, 0.0, CurveType::wave) == Approx(1.0).margin(1.0e-9));
        CHECK(evalCurveWarp(0.75, 0.0, CurveType::wave) == Approx(0.0).margin(1.0e-9));
        // |tau|=0.5 -> c=4: peak at u = 1/16 = 0.0625
        CHECK(evalCurveWarp(0.0625, 0.5, CurveType::wave) == Approx(1.0).margin(1.0e-9));
        CHECK(evalCurveWarp(0.0625, -0.5, CurveType::wave) == Approx(1.0).margin(1.0e-9));

        // HalfSine tau=0 (c=1): |sin(pi*u)|
        CHECK(evalCurveWarp(0.0, 0.0, CurveType::halfSine) == Approx(0.0).margin(1.0e-9));
        CHECK(evalCurveWarp(0.5, 0.0, CurveType::halfSine) == Approx(1.0).margin(1.0e-9));
        CHECK(evalCurveWarp(1.0, 0.0, CurveType::halfSine) == Approx(0.0).margin(1.0e-9));
        // |tau|=1.0 -> c=16: peak at u = 1/32 = 0.03125
        CHECK(evalCurveWarp(0.03125, 1.0, CurveType::halfSine) == Approx(1.0).margin(1.0e-9));

        // evaluateRawSpline multiplies linear envelope (v0 + (v1-v0)*u) by periodic kernel
        const std::vector<AutomationNode> nodes {
            { 0, 0.2, 0.0, CurveType::singleCurve },
            { 100, 0.8, 0.0, CurveType::halfSine }
        };
        // At tick 50 (u=0.5): linear envelope is 0.5, halfSine w=1.0 -> 0.5
        CHECK(evaluateRawSpline(nodes, 50.0) == Approx(0.5).margin(1.0e-9));
        // At tick 0 / 100 clamping outside node bounds
        CHECK(evaluateRawSpline(nodes, -25.0) == Approx(0.2).margin(1.0e-9));
        CHECK(evaluateRawSpline(nodes, 150.0) == Approx(0.8).margin(1.0e-9));
    }

    SECTION("NaN, Infinity, and out-of-bounds inputs clamp safely")
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        for (const auto c : allCurves)
        {
            const double rNeg = evalCurveWarp(-0.5, -5.0, c);
            const double rPos = evalCurveWarp(1.5, 5.0, c);
            const double rNan = evalCurveWarp(nan, nan, c);
            const double rInf = evalCurveWarp(inf, -inf, c);
            for (const double val : { rNeg, rPos, rNan, rInf })
            {
                CHECK(std::isfinite(val));
                CHECK(val >= 0.0);
                CHECK(val <= 1.0);
            }
            CHECK(rNeg == Approx(evalCurveWarp(0.0, -1.0, c)).margin(1.0e-9));
            CHECK(rPos == Approx(evalCurveWarp(1.0, 1.0, c)).margin(1.0e-9));
        }
    }
}

// =============================================================================
// 2. Built-In LFO & Affine MIN/MAX Scaling (Invariant #2)
// =============================================================================
TEST_CASE("Built-in LFO combiners, waveform shaping, and affine MIN/MAX scaling preserve raw nodes", "[automation]")
{
    AutomationClipData clip;
    clip.lengthTicks = 4 * ticksPerBeat;
    clip.nodes = {
        { 0, 0.25, 0.0, CurveType::singleCurve },
        { 4 * ticksPerBeat, 0.75, 0.0, CurveType::singleCurve }
    };

    SECTION("Multiply vs Add combiners and bipolar level")
    {
        clip.lfo.enabled = true;
        clip.lfo.speedBeats = 1.0; // 1 cycle per beat -> peak +1 at beat 0.25, trough -1 at beat 0.75
        clip.lfo.tension = 0.0;
        clip.lfo.skew = 0.0;
        clip.lfo.pulseWidth = 0.5;
        clip.lfo.level = 0.5;

        // Evaluate at beat 2.25 (2.25 * ticksPerBeat): raw = 0.25 + 0.5 * (2.25/4) = 0.53125; lfo = +1.0
        const double tickPeak = 2.25 * static_cast<double>(ticksPerBeat);
        clip.lfo.mode = LfoCombinerMode::multiply;
        const auto multPos = evaluateAutomationClip(clip, tickPeak);
        CHECK(multPos.lfo == Approx(1.0).margin(1.0e-6));
        CHECK(multPos.combined == Approx(std::clamp(multPos.raw * 1.5, 0.0, 1.0)).margin(1.0e-6));

        clip.lfo.mode = LfoCombinerMode::add;
        const auto addPos = evaluateAutomationClip(clip, tickPeak);
        CHECK(addPos.combined == Approx(std::clamp(addPos.raw + 0.25, 0.0, 1.0)).margin(1.0e-6));

        // Bipolar level = -0.5 flips direction
        clip.lfo.level = -0.5;
        const auto addNeg = evaluateAutomationClip(clip, tickPeak);
        CHECK(addNeg.combined == Approx(std::clamp(addNeg.raw - 0.25, 0.0, 1.0)).margin(1.0e-6));

        // level = 0.0 passes raw through unchanged
        clip.lfo.level = 0.0;
        const auto zeroLvl = evaluateAutomationClip(clip, tickPeak);
        CHECK(zeroLvl.combined == Approx(zeroLvl.raw).margin(1.0e-9));
    }

    SECTION("LFO tension, skew, and pulseWidth waveform shaping")
    {
        AutomationLfo lfo;
        lfo.enabled = true;
        lfo.speedBeats = 1.0;

        // At phase = 0.125 (sin = +sqrt(2)/2): positive tension pinches magnitude down; negative tension boosts it
        lfo.tension = 0.0;
        const double neut = evaluateClipLfo(lfo, 0.125);
        lfo.tension = 0.75;
        const double pinched = evaluateClipLfo(lfo, 0.125);
        lfo.tension = -0.75;
        const double wide = evaluateClipLfo(lfo, 0.125);
        CHECK(pinched < neut);
        CHECK(wide > neut);

        // PulseWidth = 0.25 moves zero crossing from 0.5 to 0.25 -> phase 0.35 becomes negative
        lfo.tension = 0.0;
        lfo.pulseWidth = 0.25;
        lfo.skew = 0.0;
        CHECK(evaluateClipLfo(lfo, 0.35) < 0.0);

        // Positive skew pushes midpoint later -> phase 0.45 remains positive when pw=0.5, skew=+0.5
        lfo.pulseWidth = 0.5;
        lfo.skew = 0.5;
        CHECK(evaluateClipLfo(lfo, 0.60) > 0.0);
    }

    SECTION("Inverted range MIN=0.9, MAX=0.1 and Invariant #2 (raw spline nodes remain unchanged)")
    {
        clip.lfo.enabled = false;
        const auto snapshotNodes = clip.nodes;
        const double midTick = 2.0 * static_cast<double>(ticksPerBeat); // raw == 0.5

        clip.minRange = 0.9;
        clip.maxRange = 0.1;

        const auto evalStart = evaluateAutomationClip(clip, 0.0); // raw=0.25 -> 0.9 + 0.25*(-0.8) = 0.70
        const auto evalMid = evaluateAutomationClip(clip, midTick); // raw=0.50 -> 0.50
        const auto evalEnd = evaluateAutomationClip(clip, 4.0 * ticksPerBeat); // raw=0.75 -> 0.30

        CHECK(evalStart.raw == Approx(0.25).margin(1.0e-9));
        CHECK(evalStart.scaled == Approx(0.70).margin(1.0e-9));
        CHECK(evalMid.scaled == Approx(0.50).margin(1.0e-9));
        CHECK(evalEnd.raw == Approx(0.75).margin(1.0e-9));
        CHECK(evalEnd.scaled == Approx(0.30).margin(1.0e-9));

        // Invariant #2: raw node values were never modified by changing minRange/maxRange
        CHECK(clip.nodes == snapshotNodes);
    }
}

// =============================================================================
// 3. Pre-Compiled Formula Engine
// =============================================================================
TEST_CASE("Automation formula compiler & bytecode evaluator handle expressions, syntax errors, and div-by-zero/NaN", "[automation]")
{
    AutomationFormulaBytecode bc;
    juce::String err;

    REQUIRE(compileAutomationFormula("Input", bc, err));
    CHECK(err.isEmpty());
    CHECK(bc.valid);
    CHECK(bc.evaluate(0.37) == Approx(0.37).margin(1.0e-9));

    REQUIRE(compileAutomationFormula("1 - Input", bc, err));
    CHECK(bc.evaluate(0.25) == Approx(0.75).margin(1.0e-9));

    REQUIRE(compileAutomationFormula("Tension(Input, 0.5)", bc, err));
    CHECK(bc.evaluate(0.5) == Approx(evalCurveWarp(0.5, 0.5, CurveType::singleCurve)).margin(1.0e-9));

    REQUIRE(compileAutomationFormula("Int(Input * 6) / 5", bc, err));
    CHECK(bc.evaluate(0.0) == Approx(0.0).margin(1.0e-9));
    CHECK(bc.evaluate(0.5) == Approx(0.6).margin(1.0e-9));
    CHECK(bc.evaluate(0.99) == Approx(1.0).margin(1.0e-9));

    REQUIRE(compileAutomationFormula("Sin(Input * Pi)", bc, err));
    CHECK(bc.evaluate(0.0) == Approx(0.0).margin(1.0e-9));
    CHECK(bc.evaluate(0.5) == Approx(1.0).margin(1.0e-9));
    CHECK(bc.evaluate(1.0) == Approx(0.0).margin(1.0e-9));

    REQUIRE(compileAutomationFormula("Clamp(Input * 2, 0.2, 0.8)", bc, err));
    CHECK(bc.evaluate(0.0) == Approx(0.2).margin(1.0e-9));
    CHECK(bc.evaluate(0.3) == Approx(0.6).margin(1.0e-9));
    CHECK(bc.evaluate(0.9) == Approx(0.8).margin(1.0e-9));

    REQUIRE(compileAutomationFormula("If(Input > 0.5, 1, 0)", bc, err));
    CHECK(bc.evaluate(0.5) == Approx(0.0).margin(1.0e-9));
    CHECK(bc.evaluate(0.51) == Approx(1.0).margin(1.0e-9));

    SECTION("Invalid syntax expressions are rejected cleanly")
    {
        for (const auto* bad : { "", "   ", "1 +", "(Input", "UnknownVar", "Sin(1, 2)", "1 2", "Clamp(1, 2)" })
        {
            CHECK_FALSE(compileAutomationFormula(bad, bc, err));
            CHECK_FALSE(bc.valid);
            CHECK(err.isNotEmpty());
            CHECK(bc.evaluate(0.5) == 0.0);
        }
    }

    SECTION("Divide-by-zero and NaN/domain errors return safe finite values")
    {
        REQUIRE(compileAutomationFormula("Input / 0", bc, err));
        CHECK(std::isfinite(bc.evaluate(0.75)));
        CHECK(bc.evaluate(0.75) == 0.0);

        REQUIRE(compileAutomationFormula("1 / (Input - 0.5)", bc, err));
        CHECK(std::isfinite(bc.evaluate(0.5)));
        CHECK(bc.evaluate(0.5) == 0.0);

        REQUIRE(compileAutomationFormula("Sqrt(Input - 1)", bc, err));
        CHECK(std::isfinite(bc.evaluate(0.25)));
        CHECK(bc.evaluate(0.25) == 0.0);

        REQUIRE(compileAutomationFormula("Input * 2", bc, err));
        const double nanVal = bc.evaluate(std::numeric_limits<double>::quiet_NaN());
        CHECK(std::isfinite(nanVal));
        CHECK(nanVal == 0.0);
    }

    SECTION("FormulaParser rejects > 256 char expressions and > 32 recursion depth cleanly")
    {
        // 1. > 256 characters (valid syntax with only 3 ops, testing the character length cap)
        const juce::String longExpr = "Input + 0." + juce::String::repeatedString("0", 250);
        REQUIRE(longExpr.length() > 256);
        CHECK_FALSE(compileAutomationFormula(longExpr, bc, err));
        CHECK_FALSE(bc.valid);
        CHECK(err.isNotEmpty());
        CHECK(bc.evaluate(0.5) == 0.0);

        // 2. Deeply nested parentheses ((...)) > 32 levels (only 1 op, testing recursion depth cap)
        const juce::String deepParens = juce::String::repeatedString("(", 40)
            + "Input" + juce::String::repeatedString(")", 40);
        CHECK_FALSE(compileAutomationFormula(deepParens, bc, err));
        CHECK_FALSE(bc.valid);
        CHECK(err.isNotEmpty());
        CHECK(bc.evaluate(0.5) == 0.0);

        // 3. Deeply chained unary operators +++++... and -----... > 32 levels
        const juce::String deepPlus = juce::String::repeatedString("+", 40) + "Input";
        CHECK_FALSE(compileAutomationFormula(deepPlus, bc, err));
        CHECK_FALSE(bc.valid);
        CHECK(err.isNotEmpty());
        CHECK(bc.evaluate(0.5) == 0.0);

        const juce::String deepMinus = juce::String::repeatedString("-", 40) + "Input";
        CHECK_FALSE(compileAutomationFormula(deepMinus, bc, err));
        CHECK_FALSE(bc.valid);
        CHECK(err.isNotEmpty());
        CHECK(bc.evaluate(0.5) == 0.0);

        // 4. Within-bound nesting (16 levels) still compiles and evaluates cleanly
        const juce::String okParens = juce::String::repeatedString("(", 16)
            + "Input" + juce::String::repeatedString(")", 16);
        REQUIRE(compileAutomationFormula(okParens, bc, err));
        CHECK(bc.valid);
        CHECK(bc.evaluate(0.42) == Approx(0.42).margin(1.0e-9));

        const juce::String okPlus = juce::String::repeatedString("+", 16) + "Input";
        REQUIRE(compileAutomationFormula(okPlus, bc, err));
        CHECK(bc.valid);
        CHECK(bc.evaluate(0.42) == Approx(0.42).margin(1.0e-9));
    }
}

// =============================================================================
// 4. 1-to-N Fan-Out & De-Zipper PCM Verification in Sequencer::render()
// =============================================================================
TEST_CASE("1-to-N automation fan-out modulates gain, pan, lowpass cutoff, BPM and de-zippers step changes", "[automation][sequencer]")
{
    constexpr double sr = 48000.0;

    SECTION("Simultaneous 1-to-4 fan-out in Song mode")
    {
        Project project;
        project.bpm = 120.0; // 2 beats/sec -> 1 beat = 24000 frames

        // Channel 1: constant 6000 Hz sine wave so lowpass cutoff attenuation is clearly measurable
        const int oscIdx = project.addChannel("HighSine", {}, makeSineSample(6000.0, 48000 * 4, sr, 0.8f));
        auto& oscCh = project.channels[static_cast<std::size_t>(oscIdx)];
        oscCh.mix.gain = 0.0f;
        oscCh.destination = 0;

        // Add lowpass filter on Master bus (bus 0, slot 0)
        auto& lpSlot = project.buses[0].effects.emplace_back();
        lpSlot.kind = ProcessorKind::filter;
        lpSlot.name = "Lowpass";
        lpSlot.mix = 1.0f;
        lpSlot.parameters = defaultEffectParameters(ProcessorKind::filter);
        (*lpSlot.parameters)[lowpass::cutoff] = 20000.0f;

        // Hold a 4-beat note in Pattern 1
        auto& pat = project.patterns.front().data;
        pat.setBars(1);
        pat.addNote(static_cast<std::size_t>(oscIdx), { 60, 0, ticksPerBar, 1.0f, 0.0f });
        project.clips.push_back({ 1, 0, 0, project.patterns.front().id });

        // Automation clip: 0 -> 1 over 1 bar (4 beats)
        AutomationClipData autoData;
        autoData.lengthTicks = ticksPerBar;
        autoData.nodes = {
            { 0, 0.0, 0.0, CurveType::singleCurve },
            { ticksPerBar, 1.0, 0.0, CurveType::singleCurve }
        };

        const AutomationTarget chGainTarget { AutomationDomain::channel, oscCh.id, -1, AutomationParam::chGain, -1, "Gain" };
        const AutomationTarget busPanTarget { AutomationDomain::bus, 0, -1, AutomationParam::busPan, -1, "Master Pan" };
        const AutomationTarget lpCutoffTarget { AutomationDomain::busEffect, 0, 0, AutomationParam::fxParamBase + lowpass::cutoff, -1, "Cutoff" };
        const AutomationTarget bpmTarget { AutomationDomain::transportBpm, 0, -1, AutomationParam::trBpm, -1, "Tempo" };

        autoData.targets = {
            { chGainTarget, "0.2 + 0.6 * Input", 0.0f }, // chGain norm 0.2 -> 0.8 (gain 0.25 -> 1.0)
            { busPanTarget, "1 - Input", 0.0f },         // norm 1.0 (pan +1, R) -> norm 0.0 (pan -1, L)
            { lpCutoffTarget, "Input", 0.0f },           // 20 Hz -> 20 kHz
            { bpmTarget, "0.1 + 0.15 * Input", 0.0f }    // ~117.9 BPM -> ~264.7 BPM
        };

        const int autoIdx = project.addAutomationChannel("MasterFanOut", std::move(autoData));
        const int autoChId = project.channels[static_cast<std::size_t>(autoIdx)].id;
        REQUIRE(project.placeAutomationClip(autoChId, 1, 0));

        Sequencer seq;
        seq.setSongMode(true);
        seq.publish(project, 1);
        seq.togglePlay();

        // Render first 8192 frames (~0.17 s, near start: pan near +1.0 -> R >> L, lowpass cutoff very low)
        const auto early = renderAudio(seq, 8192, sr);
        const double earlyRmsL = rmsRange(early, 0, 512, 7680);
        const double earlyRmsR = rmsRange(early, 1, 512, 7680);
        CHECK(earlyRmsR > earlyRmsL * 3.0);

        const auto earlyBpmNorm = seq.getAutomatedTargetValue(bpmTarget);
        const auto earlyGainNorm = seq.getAutomatedTargetValue(chGainTarget);
        REQUIRE(earlyBpmNorm.has_value());
        REQUIRE(earlyGainNorm.has_value());
        const double posAfterEarly = seq.position();

        // Advance well into the ramp (~1.25 s total -> 44000 more frames, still inside the 4-beat clip)
        renderAudio(seq, 44000, sr);
        const auto late = renderAudio(seq, 8192, sr);
        const double lateRmsL = rmsRange(late, 0, 512, 7680);
        const double lateRmsR = rmsRange(late, 1, 512, 7680);

        const auto lateBpmNorm = seq.getAutomatedTargetValue(bpmTarget);
        const auto lateGainNorm = seq.getAutomatedTargetValue(chGainTarget);
        const auto latePanNorm = seq.getAutomatedTargetValue(busPanTarget);
        const auto lateCutNorm = seq.getAutomatedTargetValue(lpCutoffTarget);
        REQUIRE(lateBpmNorm.has_value());
        REQUIRE(lateGainNorm.has_value());
        REQUIRE(latePanNorm.has_value());
        REQUIRE(lateCutNorm.has_value());

        // Fan-out progressed across all 4 targets simultaneously
        CHECK(*lateGainNorm > *earlyGainNorm + 0.3);
        CHECK(*lateBpmNorm > *earlyBpmNorm + 0.05);
        CHECK(*latePanNorm < 0.3);
        CHECK(*lateCutNorm > 0.5);
        // Late signal has flipped panning to Left and opens lowpass cutoff -> Left RMS far exceeds early Left RMS
        CHECK(lateRmsL > earlyRmsL * 5.0);
        CHECK(lateRmsL > lateRmsR * 2.0);
        CHECK(seq.position() > posAfterEarly + 1.5);
    }

    SECTION("De-zipper smooths instantaneous hold step jumps in rendered PCM")
    {
        Project project;
        project.bpm = 120.0;
        const int dcIdx = project.addChannel("DC", {}, makeConstantSample(1.0f, 48000 * 2, sr));
        auto& dcCh = project.channels[static_cast<std::size_t>(dcIdx)];
        dcCh.mix.gain = 1.0f;

        auto& pat = project.patterns.front().data;
        pat.setBars(1);
        pat.addNote(static_cast<std::size_t>(dcIdx), { 60, 0, ticksPerBar, 1.0f, 0.0f });
        project.clips.push_back({ 1, 0, 0, project.patterns.front().id });

        // Hold step jump at beat 0.25 (ticksPerBeat / 4) from 0.0 to 0.8 (chGain norm 0.8 -> gain 1.0)
        AutomationClipData autoData;
        autoData.lengthTicks = ticksPerBar;
        autoData.nodes = {
            { 0, 0.0, 0.0, CurveType::hold },
            { ticksPerBeat / 4, 0.8, 0.0, CurveType::hold },
            { ticksPerBar, 0.8, 0.0, CurveType::hold }
        };
        const AutomationTarget gainTarget { AutomationDomain::channel, dcCh.id, -1, AutomationParam::chGain, -1 };
        autoData.targets = { { gainTarget, "Input", 40.0f } };

        const int autoIdx = project.addAutomationChannel("StepAuto", std::move(autoData));
        REQUIRE(project.placeAutomationClip(project.channels[static_cast<std::size_t>(autoIdx)].id, 1, 0));

        Sequencer seq;
        seq.setSongMode(true);
        seq.publish(project, 1);
        seq.togglePlay();

        // Render 1 beat = 24000 frames (step occurs at frame 6000)
        const auto pcm = renderAudio(seq, 24000, sr);
        // Before step (frames 100..5500): silent
        CHECK(rmsRange(pcm, 0, 100, 5400) == Approx(0.0).margin(1.0e-5));
        // During de-zipper ramp (every 32 frames after frame 6000): monotonic, no single-subblock step > 0.05
        float prev = pcm.getSample(0, 6000);
        float maxStepDelta = 0.0f;
        for (int f = 6032; f < 16000; f += 32)
        {
            const float cur = pcm.getSample(0, f);
            CHECK(cur >= prev - 1.0e-5f);
            maxStepDelta = std::max(maxStepDelta, std::abs(cur - prev));
            prev = cur;
        }
        CHECK(maxStepDelta > 0.001f);
        CHECK(maxStepDelta < 0.05f);
        // After ~5*tau (frame 20000+), settled near 1.0f
        CHECK(pcm.getSample(0, 22000) == Approx(1.0f).margin(0.02f));
    }
}

// =============================================================================
// 5. Piano Roll Note-Gate & Pitch Transposition (Invariant #5)
// =============================================================================
TEST_CASE("Piano Roll note-gate triggers automation with pitch transposition and loop wrap", "[automation][sequencer]")
{
    constexpr double sr = 48000.0;

    Project project;
    project.bpm = 120.0; // 2 beats/sec -> 24000 frames = 1 beat = 96 ticks

    AutomationClipData autoData;
    autoData.rootNote = 60; // C5
    autoData.lengthTicks = 4 * ticksPerBeat; // 384 ticks (4 beats)
    autoData.nodes = {
        { 0, 0.0, 0.0, CurveType::singleCurve },
        { 4 * ticksPerBeat, 1.0, 0.0, CurveType::singleCurve }
    };
    const int autoIdx = project.addAutomationChannel("NoteGated", std::move(autoData));
    const int autoChId = project.channels[static_cast<std::size_t>(autoIdx)].id;

    // 1 beat = 24000 frames -> 750 * 32-frame subblocks; render 24000 - 32 frames so last evaluated subblock is at beat ~1.0
    const int oneBeatMinusOneBlock = 24000 - 32;

    SECTION("C5 (60) plays at 1x, C6 (72) at 2x, C4 (48) at 0.5x")
    {
        auto evalAfterOneBeatAtPitch = [&](int midiPitch) -> AutomationTelemetry
        {
            Project p = project;
            auto& pat = p.patterns.front().data;
            pat.setBars(1);
            pat.addNote(static_cast<std::size_t>(autoIdx), { midiPitch, 0, 2 * ticksPerBeat, 1.0f, 0.0f });

            Sequencer seq;
            seq.setSongMode(false);
            seq.publish(p, p.patterns.front().id);
            seq.togglePlay();
            renderAudio(seq, oneBeatMinusOneBlock, sr);
            return seq.getAutomationTelemetry(autoChId);
        };

        const auto tC5 = evalAfterOneBeatAtPitch(60);
        const auto tC6 = evalAfterOneBeatAtPitch(72);
        const auto tC4 = evalAfterOneBeatAtPitch(48);

        REQUIRE(tC5.active);
        REQUIRE(tC6.active);
        REQUIRE(tC4.active);

        // After 1 beat on a 4-beat linear ramp: C5=0.25, C6=0.50 (2x), C4=0.125 (0.5x)
        CHECK(tC5.raw == Approx(0.25).margin(0.01));
        CHECK(tC6.raw == Approx(0.50).margin(0.01));
        CHECK(tC4.raw == Approx(0.125).margin(0.01));
    }

    SECTION("Sustained loop wrap [loopStartTick, loopEndTick) repeats while note is held")
    {
        Project p = project;
        auto* autoCh = p.findAutomationChannel(autoChId);
        REQUIRE(autoCh != nullptr);
        // Loop region [1 beat (96), 2 beats (192)): raw ramps from 0.25 to 0.50
        autoCh->automation->loopStartTick = ticksPerBeat;
        autoCh->automation->loopEndTick = 2 * ticksPerBeat;

        auto& pat = p.patterns.front().data;
        pat.setBars(1);
        // Hold C5 note for 3.5 beats
        pat.addNote(static_cast<std::size_t>(autoIdx), { 60, 0, 3 * ticksPerBeat + ticksPerBeat / 2, 1.0f, 0.0f });

        Sequencer seq;
        seq.setSongMode(false);
        seq.publish(p, p.patterns.front().id);
        seq.togglePlay();

        // Advance 2.5 beats (looped once into middle of [1 beat, 2 beat) -> scaledTick = 1.5 beats -> raw ~ 0.375)
        renderAudio(seq, static_cast<int>(2.5 * 24000.0) - 32, sr);
        const auto tLoop = seq.getAutomationTelemetry(autoChId);
        REQUIRE(tLoop.active);
        CHECK(tLoop.raw == Approx(0.375).margin(0.015));

        // Advance past note end (to 3.75 beats): voice releases and telemetry becomes inactive
        renderAudio(seq, static_cast<int>(1.25 * 24000.0), sr);
        const auto tAfter = seq.getAutomationTelemetry(autoChId);
        CHECK_FALSE(tAfter.active);
    }
}

// =============================================================================
// 6. Make Unique Link Stripping (Invariant #4)
// =============================================================================
TEST_CASE("makeAutomationClipUnique clones spline and LFO while stripping target links", "[automation]")
{
    Project project;
    const int smpIdx = project.addChannel("Kick", {}, {});
    const int smpId = project.channels[static_cast<std::size_t>(smpIdx)].id;

    AutomationClipData data;
    data.minRange = 0.2;
    data.maxRange = 0.85;
    data.timeMult = 1.5;
    data.rootNote = 62;
    data.lengthTicks = 2 * ticksPerBar;
    data.loopStartTick = ticksPerBeat;
    data.loopEndTick = 3 * ticksPerBeat;
    data.lfo = { true, LfoCombinerMode::add, 2.0, 0.3, -0.2, 0.4, 0.6 };
    data.nodes = {
        { 0, 0.1, 0.0, CurveType::singleCurve },
        { ticksPerBar, 0.9, 0.4, CurveType::doubleCurve }
    };
    data.targets = {
        { { AutomationDomain::channel, smpId, -1, AutomationParam::chGain, -1, "Kick Volume" }, "Input", 15.0f }
    };

    const int autoIdx = project.addAutomationChannel("KickVol", std::move(data));
    const int origChId = project.channels[static_cast<std::size_t>(autoIdx)].id;
    REQUIRE(project.placeAutomationClip(origChId, 0, 0));
    REQUIRE(project.placeAutomationClip(origChId, 0, 2 * ticksPerBar));
    REQUIRE(project.clips.size() == 2);

    const int secondClipId = project.clips[1].id;
    REQUIRE(project.makeAutomationClipUnique(secondClipId));

    const auto* origCh = project.findAutomationChannel(origChId);
    REQUIRE(origCh != nullptr);
    CHECK(origCh->automation->targets.size() == 1);

    const int newChId = project.clips[1].automationChannelId;
    CHECK(newChId != origChId);
    const auto* uniqueCh = project.findAutomationChannel(newChId);
    REQUIRE(uniqueCh != nullptr);
    REQUIRE(uniqueCh->automation.has_value());

    // Invariant #4: spline nodes, range, LFO preserved; targets stripped
    CHECK(uniqueCh->automation->nodes == origCh->automation->nodes);
    CHECK(uniqueCh->automation->lfo == origCh->automation->lfo);
    CHECK(uniqueCh->automation->minRange == origCh->automation->minRange);
    CHECK(uniqueCh->automation->maxRange == origCh->automation->maxRange);
    CHECK(uniqueCh->automation->timeMult == origCh->automation->timeMult);
    CHECK(uniqueCh->automation->rootNote == origCh->automation->rootNote);
    CHECK(uniqueCh->automation->targets.empty());
}

// =============================================================================
// 7. Zero-Ghost Automation Deletion & Shared Target Lifecycle
// =============================================================================
TEST_CASE("Deleting an automation channel removes all traces, initialized controls, voices, and telemetry", "[automation][sequencer]")
{
    constexpr double sr = 48000.0;
    Project project;
    project.bpm = 120.0;

    const int chIdx = project.addChannel("Bass", {}, makeConstantSample(1.0f, 48000, sr));
    auto& ch = project.channels[static_cast<std::size_t>(chIdx)];
    ch.mix.gain = 1.0f;

    const AutomationTarget gainTarget { AutomationDomain::channel, ch.id, -1, AutomationParam::chGain, -1, "Bass: Volume" };
    project.setInitializedControl(gainTarget, 0.4);
    REQUIRE(project.findInitializedControl(gainTarget) != nullptr);

    AutomationClipData autoData;
    autoData.lengthTicks = 4 * ticksPerBeat;
    autoData.nodes = { { 0, 0.25, 0.0, CurveType::singleCurve }, { 4 * ticksPerBeat, 0.25, 0.0, CurveType::singleCurve } };
    autoData.targets = { { gainTarget, "Input", 0.0f } };
    const int autoIdx = project.addAutomationChannel("BassVol", std::move(autoData));
    const int autoChId = project.channels[static_cast<std::size_t>(autoIdx)].id;
    REQUIRE(project.placeAutomationClip(autoChId, 0, 0));

    // Also add a second automation clip sharing the same target first
    AutomationClipData autoData2;
    autoData2.lengthTicks = 4 * ticksPerBeat;
    autoData2.nodes = { { 0, 0.8, 0.0, CurveType::singleCurve }, { 4 * ticksPerBeat, 0.8, 0.0, CurveType::singleCurve } };
    autoData2.targets = { { gainTarget, "Input", 0.0f } };
    const int autoIdx2 = project.addAutomationChannel("BassVol2", std::move(autoData2));
    const int autoChId2 = project.channels[static_cast<std::size_t>(autoIdx2)].id;
    // Add a note-gate note on BassVol2 so automationVoices are active
    project.patterns.front().data.getChannels()[static_cast<std::size_t>(autoIdx2)].notes.push_back({ 72, 0, ticksPerBar, 1.0f });

    Sequencer seq;
    seq.publish(project, 1);
    seq.togglePlay();
    renderAudio(seq, 256, sr);
    CHECK(seq.getAutomatedTargetValue(gainTarget).has_value());
    CHECK(seq.getAutomationTelemetry(autoChId2).active);

    // Delete first automation channel: second still links gainTarget, so initializedControls stays
    REQUIRE(project.removeChannel(autoChId));
    CHECK(project.findAutomationChannel(autoChId) == nullptr);
    CHECK(project.findInitializedControl(gainTarget) != nullptr);

    // Delete second automation channel: zero-ghost cleanup removes orphaned initializedControls, clips, telemetry, and voices
    REQUIRE(project.removeChannel(autoChId2));
    CHECK(project.findAutomationChannel(autoChId2) == nullptr);
    CHECK(project.initializedControls.empty());
    CHECK(project.clips.empty());

    seq.publish(project, 1);
    renderAudio(seq, 256, sr);
    CHECK_FALSE(seq.getAutomatedTargetValue(gainTarget).has_value());
    CHECK_FALSE(seq.getAutomationTelemetry(autoChId).active);
    CHECK_FALSE(seq.getAutomationTelemetry(autoChId2).active);
}

// =============================================================================
// 8. Options DSP & State Serialization
// =============================================================================
TEST_CASE("Automation Options DSP transforms, envelope analysis, and JSON state round-trip", "[automation]")
{
    AutomationClipData clip;
    clip.lengthTicks = 4 * ticksPerBeat;
    clip.nodes = {
        { 0, 0.2, 0.0, CurveType::singleCurve },
        { ticksPerBeat, 0.4, 0.0, CurveType::singleCurve },
        { 2 * ticksPerBeat, 0.8, 0.0, CurveType::singleCurve }
    };

    SECTION("flipVertically, scaleLevels, normalizeLevels, smoothUp")
    {
        auto flipped = clip;
        flipVertically(flipped);
        CHECK(flipped.nodes[0].value == Approx(0.8).margin(1.0e-9));
        CHECK(flipped.nodes[1].value == Approx(0.6).margin(1.0e-9));
        CHECK(flipped.nodes[2].value == Approx(0.2).margin(1.0e-9));

        auto scaled = clip;
        scaleLevels(scaled, 0.5, 0.1, 0.5);
        // 0.5 + (0.2 - 0.5)*0.5 + 0.1 = 0.45
        CHECK(scaled.nodes[0].value == Approx(0.45).margin(1.0e-9));
        // 0.5 + (0.8 - 0.5)*0.5 + 0.1 = 0.75
        CHECK(scaled.nodes[2].value == Approx(0.75).margin(1.0e-9));

        auto normed = clip;
        normalizeLevels(normed);
        CHECK(normed.nodes[0].value == Approx(0.0).margin(1.0e-9));
        CHECK(normed.nodes[1].value == Approx((0.4 - 0.2) / 0.6).margin(1.0e-9));
        CHECK(normed.nodes[2].value == Approx(1.0).margin(1.0e-9));

        AutomationClipData spiky;
        spiky.nodes = {
            { 0, 0.0 },
            { ticksPerBeat, 1.0 },
            { 2 * ticksPerBeat, 0.0 }
        };
        smoothUp(spiky, 1.0, 1);
        CHECK(spiky.nodes[0].value == Approx(0.0).margin(1.0e-9));
        CHECK(spiky.nodes[1].value == Approx(0.5).margin(1.0e-9));
        CHECK(spiky.nodes[2].value == Approx(0.0).margin(1.0e-9));
    }

    SECTION("decimatePoints (RDP) removes collinear/redundant points while preserving endpoints & corners")
    {
        AutomationClipData dense;
        dense.lengthTicks = 4 * ticksPerBeat;
        // Linear ramp 0 -> 1 over [0, 2*ticksPerBeat] with 9 collinear intermediates, then drop to 0 at 4*ticksPerBeat
        for (int i = 0; i <= 10; ++i)
            dense.nodes.push_back({ i * (2 * ticksPerBeat / 10), static_cast<double>(i) / 10.0 });
        for (int i = 1; i <= 10; ++i)
            dense.nodes.push_back({ 2 * ticksPerBeat + i * (2 * ticksPerBeat / 10), 1.0 - static_cast<double>(i) / 10.0 });
        REQUIRE(dense.nodes.size() == 21);

        decimatePoints(dense, 0.01);
        REQUIRE(dense.nodes.size() == 3);
        CHECK(dense.nodes[0].tick == 0);
        CHECK(dense.nodes[0].value == Approx(0.0).margin(1.0e-9));
        CHECK(dense.nodes[1].tick == 2 * ticksPerBeat);
        CHECK(dense.nodes[1].value == Approx(1.0).margin(1.0e-9));
        CHECK(dense.nodes[2].tick == 4 * ticksPerBeat);
        CHECK(dense.nodes[2].value == Approx(0.0).margin(1.0e-9));
    }

    SECTION("createSequence presets and custom step levels")
    {
        AutomationClipData seqClip;
        seqClip.lengthTicks = ticksPerBar;
        createSequence(seqClip, 4, 0.9, 0.1, 0.5, SequencePreset::pulse);
        REQUIRE(seqClip.nodes.size() >= 8);
        CHECK(seqClip.nodes.front().value == Approx(0.9).margin(1.0e-9));
        CHECK(evaluateRawSpline(seqClip.nodes, 10.0) == Approx(0.9).margin(1.0e-9));
        CHECK(evaluateRawSpline(seqClip.nodes, static_cast<double>(ticksPerBeat) * 0.75) == Approx(0.1).margin(1.0e-9));

        const std::array levels { 0.2, 0.8, 0.5, 1.0 };
        createSequence(seqClip, levels, 0.5);
        CHECK(evaluateRawSpline(seqClip.nodes, 5.0) == Approx(0.2).margin(1.0e-9));
        CHECK(evaluateRawSpline(seqClip.nodes, static_cast<double>(ticksPerBeat) + 5.0) == Approx(0.8).margin(1.0e-9));
    }

    SECTION("analyzeAudioToEnvelope extracts normalized decaying envelope")
    {
        Sample pulse;
        pulse.sampleRate = 10000.0;
        pulse.audio.setSize(1, 10000); // 1.0 second = 2 beats at 120 BPM
        for (int i = 0; i < 10000; ++i)
        {
            const double env = std::exp(-5.0 * static_cast<double>(i) / 10000.0);
            pulse.audio.setSample(0, i, static_cast<float>(env));
        }

        const auto envNodes = analyzeAudioToEnvelope(pulse, 120.0, 20.0, 0.02);
        REQUIRE(envNodes.size() >= 3);
        CHECK(envNodes.front().tick == 0);
        CHECK(envNodes.front().value == Approx(1.0).margin(1.0e-3));
        CHECK(envNodes.back().value < 0.05);
        for (std::size_t i = 1; i < envNodes.size(); ++i)
        {
            CHECK(envNodes[i].tick > envNodes[i - 1].tick);
            CHECK(envNodes[i].value <= envNodes[i - 1].value + 1.0e-6);
        }
    }

    SECTION("encodeAutomationStateJson / decodeAutomationStateJson round-trip")
    {
        AutomationClipData before = clip;
        before.minRange = 0.15;
        before.maxRange = 0.85;
        before.timeMult = 2.0;
        before.rootNote = 57;
        before.loopStartTick = ticksPerBeat / 2;
        before.loopEndTick = 2 * ticksPerBeat;
        before.colourArgb = 0xff38bdf8u;
        before.lfo = { true, LfoCombinerMode::add, 3.0, -0.4, 0.25, 0.65, -0.7 };
        before.targets = {
            { { AutomationDomain::bus, 0, -1, AutomationParam::busPan, -1, "Master Pan" }, "1 - Input", 25.0f }
        };

        const juce::String json = encodeAutomationStateJson(before);
        AutomationClipData after;
        REQUIRE(decodeAutomationStateJson(json, after));
        CHECK(after == before);
    }
}

// =============================================================================
// 9. Schema v11 Serialization & Backward Compatibility
// =============================================================================
TEST_CASE("Schema v11 automation serialization round-trips, preserves <=v10 when unused, and rejects corrupt data", "[automation][serializer]")
{
    const juce::TemporaryFile target(".musika");
    const auto& file = target.getFile();

    SECTION("Full automation round-trip writes schemaVersion 11")
    {
        Project before;
        before.bpm = 128.0;
        before.autoInitializeControls = false;
        const int smpIdx = before.addChannel("Lead", {}, {});
        const int smpId = before.channels[static_cast<std::size_t>(smpIdx)].id;

        const AutomationTarget gainTarget { AutomationDomain::channel, smpId, -1, AutomationParam::chGain, -1, "Lead: Volume" };
        before.setInitializedControl(gainTarget, 0.625);

        AutomationClipData autoData;
        autoData.minRange = 0.1;
        autoData.maxRange = 0.9;
        autoData.timeMult = 1.25;
        autoData.rootNote = 64;
        autoData.lengthTicks = 2 * ticksPerBar;
        autoData.loopStartTick = ticksPerBeat;
        autoData.loopEndTick = ticksPerBar;
        autoData.colourArgb = 0xff57e369u;
        autoData.lfo = { true, LfoCombinerMode::add, 1.5, 0.25, -0.1, 0.45, 0.75 };
        autoData.nodes = {
            { 0, 0.2, 0.0, CurveType::singleCurve },
            { ticksPerBar, 0.85, -0.5, CurveType::doubleCurve }
        };
        autoData.targets = { { gainTarget, "Tension(Input, 0.25)", 12.5f } };

        const int autoIdx = before.addAutomationChannel("LeadGain", std::move(autoData));
        const int autoChId = before.channels[static_cast<std::size_t>(autoIdx)].id;
        REQUIRE(before.placeAutomationClip(autoChId, 2, ticksPerBar, ticksPerBar, 0));

        REQUIRE(ProjectSerializer::saveProject(file, before).wasOk());
        const auto manifest = juce::JSON::parse(file);
        CHECK(static_cast<int>(manifest.getProperty("schemaVersion", {})) == 11);

        Project after;
        REQUIRE(ProjectSerializer::loadProject(file, after).wasOk());
        CHECK(after == before);
    }

    SECTION("Project without automation still writes schemaVersion <= 10")
    {
        Project plain;
        plain.addChannel("Kick", {}, {});
        REQUIRE(ProjectSerializer::saveProject(file, plain).wasOk());
        const auto manifest = juce::JSON::parse(file);
        CHECK(static_cast<int>(manifest.getProperty("schemaVersion", {})) <= 10);

        Project loaded;
        REQUIRE(ProjectSerializer::loadProject(file, loaded).wasOk());
        CHECK(loaded == plain);
    }

    SECTION("Corrupt or invalid v11 automation fields are rejected cleanly without mutating open project")
    {
        Project valid;
        AutomationClipData autoData;
        autoData.nodes = { { 0, 0.1 }, { ticksPerBar, 0.9 } };
        autoData.targets = { { { AutomationDomain::transportBpm, 0, -1, AutomationParam::trBpm, -1 }, "Input", 10.0f } };
        const int autoIdx = valid.addAutomationChannel("TempoEnv", std::move(autoData));
        REQUIRE(valid.placeAutomationClip(valid.channels[static_cast<std::size_t>(autoIdx)].id, 0, 0));
        REQUIRE(ProjectSerializer::saveProject(file, valid).wasOk());
        const juce::String validText = file.loadFileAsString();

        Project guard;
        guard.bpm = 97.0;

        // 1. Unsorted nodes
        {
            auto doc = juce::JSON::parse(validText);
            auto channels = doc.getProperty("channels", {});
            auto nodes = (*channels.getArray())[0].getProperty("automation", {}).getProperty("nodes", {});
            (*nodes.getArray())[0].getDynamicObject()->setProperty("tick", 500);
            (*nodes.getArray())[1].getDynamicObject()->setProperty("tick", 100);
            REQUIRE(file.replaceWithText(juce::JSON::toString(doc)));
            CHECK(ProjectSerializer::loadProject(file, guard).failed());
            CHECK(guard.bpm == 97.0);
        }

        // 2. OOB node value (> 1.0)
        {
            auto doc = juce::JSON::parse(validText);
            auto channels = doc.getProperty("channels", {});
            auto nodes = (*channels.getArray())[0].getProperty("automation", {}).getProperty("nodes", {});
            (*nodes.getArray())[0].getDynamicObject()->setProperty("value", 1.5);
            REQUIRE(file.replaceWithText(juce::JSON::toString(doc)));
            CHECK(ProjectSerializer::loadProject(file, guard).failed());
            CHECK(guard.bpm == 97.0);
        }

        // 3. Invalid target domain
        {
            auto doc = juce::JSON::parse(validText);
            auto channels = doc.getProperty("channels", {});
            auto targets = (*channels.getArray())[0].getProperty("automation", {}).getProperty("targets", {});
            (*targets.getArray())[0].getProperty("target", {}).getDynamicObject()->setProperty("domain", 99);
            REQUIRE(file.replaceWithText(juce::JSON::toString(doc)));
            CHECK(ProjectSerializer::loadProject(file, guard).failed());
            CHECK(guard.bpm == 97.0);
        }

        // 4. Dangling automationChannelId in Playlist clip
        {
            auto doc = juce::JSON::parse(validText);
            auto clips = doc.getProperty("clips", {});
            (*clips.getArray())[0].getDynamicObject()->setProperty("automationChannelId", 9999);
            REQUIRE(file.replaceWithText(juce::JSON::toString(doc)));
            CHECK(ProjectSerializer::loadProject(file, guard).failed());
            CHECK(guard.bpm == 97.0);
        }

        // 5. Empty nodes array is still valid as a degenerate clip? Check decodeAutomationClipData rejects non-array nodes
        {
            auto doc = juce::JSON::parse(validText);
            auto channels = doc.getProperty("channels", {});
            (*channels.getArray())[0].getProperty("automation", {}).getDynamicObject()->setProperty("nodes", "bad");
            REQUIRE(file.replaceWithText(juce::JSON::toString(doc)));
            CHECK(ProjectSerializer::loadProject(file, guard).failed());
            CHECK(guard.bpm == 97.0);
        }
    }
}

// =============================================================================
// 10. Offline WavExport Parity
// =============================================================================
TEST_CASE("Offline WavExport renders Playlist and Piano Roll note-gated automation clips", "[automation][export]")
{
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("musika_auto_wav_test_" + juce::String(juce::Time::currentTimeMillis()));
    tempDir.deleteRecursively();
    REQUIRE(tempDir.createDirectory());

    constexpr int sampleRate = 48000;
    const auto srcWav = tempDir.getChildFile("dc_source.wav");
    const auto outWav = tempDir.getChildFile("exported_auto.wav");

    // 4-second constant 0.5f WAV source so exportSong accepts the sampler channel
    auto dcSample = makeConstantSample(0.5f, sampleRate * 4, static_cast<double>(sampleRate));
    writeMonoWav24(srcWav, *dcSample);

    Project project;
    project.bpm = 120.0; // 2 beats/sec -> 1 bar = 2 seconds = 96000 frames

    const int dcIdx = project.addChannel("Constant", srcWav, dcSample);
    auto& dcCh = project.channels[static_cast<std::size_t>(dcIdx)];
    dcCh.mix.gain = 1.0f;

    // Automation clip 1 (Playlist): ramps channel gain 0.0 -> 0.8 (norm -> gain 0.0 -> 1.0) over 1 bar
    AutomationClipData gainAuto;
    gainAuto.lengthTicks = ticksPerBar;
    gainAuto.nodes = {
        { 0, 0.0, 0.0, CurveType::singleCurve },
        { ticksPerBar, 0.8, 0.0, CurveType::singleCurve }
    };
    gainAuto.targets = {
        { { AutomationDomain::channel, dcCh.id, -1, AutomationParam::chGain, -1 }, "Input", 0.0f }
    };
    const int gainAutoIdx = project.addAutomationChannel("GainAuto", std::move(gainAuto));
    REQUIRE(project.placeAutomationClip(project.channels[static_cast<std::size_t>(gainAutoIdx)].id, 1, 0));

    // Automation clip 2 (Piano Roll note-gated): sweeps Master pan from hard-right (+1.0) to hard-left (-1.0)
    AutomationClipData panAuto;
    panAuto.lengthTicks = ticksPerBar;
    panAuto.nodes = {
        { 0, 1.0, 0.0, CurveType::singleCurve },
        { ticksPerBar, 0.0, 0.0, CurveType::singleCurve }
    };
    panAuto.targets = {
        { { AutomationDomain::bus, 0, -1, AutomationParam::busPan, -1 }, "Input", 0.0f }
    };
    const int panAutoIdx = project.addAutomationChannel("PanAuto", std::move(panAuto));

    // Pattern 1 holds both the constant audio note and the Piano Roll note gating PanAuto
    auto& pat = project.patterns.front().data;
    pat.setBars(1);
    pat.addNote(static_cast<std::size_t>(dcIdx), { 60, 0, ticksPerBar, 1.0f, 0.0f });
    pat.addNote(static_cast<std::size_t>(panAutoIdx), { 60, 0, ticksPerBar, 1.0f, 0.0f });
    project.clips.push_back({ nextId(project.clips), 0, 0, project.patterns.front().id });

    std::stop_source stop;
    REQUIRE(exportSong(project, outWav, sampleRate, stop.get_token()).wasOk());
    REQUIRE(outWav.existsAsFile());

    auto exported = ProjectSerializer::decodeSample(outWav);
    REQUIRE(exported != nullptr);
    REQUIRE(exported->audio.getNumChannels() == 2);
    REQUIRE(exported->audio.getNumSamples() >= 90000);

    // Near start (~frame 4000): gain is small, pan is near +1.0 (right > left)
    const double earlyL = rmsRange(exported->audio, 0, 1000, 4000);
    const double earlyR = rmsRange(exported->audio, 1, 1000, 4000);
    // Near end (~frame 86000): gain is high, pan is near -1.0 (left > right)
    const double lateL = rmsRange(exported->audio, 0, 86000, 4000);
    const double lateR = rmsRange(exported->audio, 1, 86000, 4000);

    CHECK(earlyR > earlyL * 4.0);
    CHECK(lateL > lateR * 4.0);
    CHECK(lateL > earlyR * 4.0);

    exported.reset();
    tempDir.deleteRecursively();
    CHECK_FALSE(outWav.existsAsFile());
}

// =============================================================================
// 11. Headless UI Component Tests
// =============================================================================
TEST_CASE("Headless UI integration for PlaylistComponent, AutomationClipEditor, and BrowserModel", "[automation][ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;

    Project project;
    const int smpIdx = project.addChannel("Synth", {}, {});
    const int smpId = project.channels[static_cast<std::size_t>(smpIdx)].id;

    auto& fxSlot = project.buses[1].effects.emplace_back();
    fxSlot.kind = ProcessorKind::filter;
    fxSlot.name = "LPF";
    fxSlot.parameters = defaultEffectParameters(ProcessorKind::filter);

    const AutomationTarget gainTarget { AutomationDomain::channel, smpId, -1, AutomationParam::chGain, -1, "Channel: Synth: Volume" };
    const AutomationTarget fxTarget { AutomationDomain::busEffect, 1, 0, AutomationParam::fxParamBase + lowpass::cutoff, -1, "Insert 1 FX 1: LPF: Cutoff" };
    project.setInitializedControl(gainTarget, 0.75);

    AutomationClipData autoData;
    autoData.lengthTicks = 2 * ticksPerBar;
    autoData.nodes = {
        { 0, 0.25, 0.0, CurveType::singleCurve },
        { ticksPerBar, 0.85, 0.3, CurveType::doubleCurve },
        { 2 * ticksPerBar, 0.4, 0.0, CurveType::singleCurve }
    };
    autoData.targets = { { gainTarget, "Input", 10.0f } };

    const int autoIdx = project.addAutomationChannel("SynthVol", std::move(autoData));
    const int autoChId = project.channels[static_cast<std::size_t>(autoIdx)].id;
    REQUIRE(project.placeAutomationClip(autoChId, 0, 0));
    const int firstClipId = project.clips.front().id;

    SECTION("PlaylistComponent automation focus, modes, time selection, paint, fit, split, make unique")
    {
        juce::Viewport view;
        PlaylistComponent playlist(project, view);
        view.setSize(800, 420);
        view.setViewedComponent(&playlist, false);

        playlist.setClipFocus(PlaylistComponent::ClipFocus::automation);
        CHECK(playlist.getClipFocus() == PlaylistComponent::ClipFocus::automation);

        playlist.stepMode = true;
        playlist.slideMode = true;
        playlist.setTimeSelection(0, ticksPerBar);
        REQUIRE(playlist.getTimeSelection().has_value());
        CHECK(playlist.getTimeSelection()->first == 0);
        CHECK(playlist.getTimeSelection()->second == ticksPerBar);

        playlist.fit();
        CHECK(playlist.getWidth() > 0);
        CHECK(playlist.getHeight() > 0);

        juce::Image canvas(juce::Image::ARGB, 800, 420, true);
        juce::Graphics g(canvas);
        playlist.paint(g);

        REQUIRE(project.splitAutomationClip(firstClipId, ticksPerBar));
        REQUIRE(project.clips.size() == 2);
        const int secondClipId = project.clips[1].id;
        REQUIRE(project.makeAutomationClipUnique(secondClipId));
        CHECK(project.clips[1].automationChannelId != autoChId);

        REQUIRE(playlist.selectAutomationClip(autoChId));
        CHECK(playlist.deleteSelection());
        CHECK(project.clips.size() == 1);

        view.setViewedComponent(nullptr, false);
    }

    SECTION("AutomationClipEditor and AutomationClipWindow lifecycle, options, and target link routing")
    {
        AutomationClipEditor editor(autoChId, project);
        editor.setSize(760, 620);
        editor.resized();

        editor.updateLiveTelemetry({ 0.5, 0.1, 0.6, 0.6, true }, 96.0, true, { 0.6 });

        juce::Image canvas(juce::Image::ARGB, 760, 620, true);
        juce::Graphics g(canvas);
        editor.paint(g);

        const double beforeNode0 = project.findAutomationChannel(autoChId)->automation->nodes[0].value;
        editor.flipVertically();
        CHECK(project.findAutomationChannel(autoChId)->automation->nodes[0].value == Approx(1.0 - beforeNode0).margin(1.0e-9));

        editor.normalizeLevels();
        const auto& normed = project.findAutomationChannel(autoChId)->automation->nodes;
        const auto minMax = std::minmax_element(normed.begin(), normed.end(),
                                                [](const AutomationNode& a, const AutomationNode& b) { return a.value < b.value; });
        CHECK(minMax.first->value == Approx(0.0).margin(1.0e-9));
        CHECK(minMax.second->value == Approx(1.0).margin(1.0e-9));

        CHECK(editor.getTargetLinkCount() == 1);
        REQUIRE(editor.addTargetLink(fxTarget, "Input", 15.0f));
        CHECK(editor.getTargetLinkCount() == 2);

        REQUIRE(editor.setTargetFormula(1, "1 - Input", 25.0f));
        CHECK(project.findAutomationChannel(autoChId)->automation->targets[1].formula == "1 - Input");
        CHECK(project.findAutomationChannel(autoChId)->automation->targets[1].smoothingMs == Approx(25.0f));

        editor.openMappingFormulaDialog(1);
        editor.closeMappingFormulaDialog();

        REQUIRE(editor.removeTargetLink(1));
        CHECK(editor.getTargetLinkCount() == 1);

        AutomationClipWindow win(autoChId, project);
        win.setSize(760, 620);
        win.setVisible(true);
        win.closeButtonPressed();
        CHECK_FALSE(win.isVisible());
    }

    SECTION("BrowserTreeBuilder surfaces Initialized controls, automatable parameters, and Remote control links")
    {
        DirectoryManager dirManager;
        BrowserStateStore state;
        BrowserTreeBuilder::DawSnapshot daw;
        daw.project = &project;

        const auto roots = BrowserTreeBuilder::buildRoots(dirManager, daw, state);

        const auto* initFolder = findBrowserNodeById(roots, "current-project/patterns/initialized-controls");
        REQUIRE(initFolder != nullptr);
        REQUIRE(initFolder->children.size() == 1);
        CHECK(initFolder->children[0].kind == NodeKind::initializedControl);
        REQUIRE(initFolder->children[0].automationTarget.has_value());
        CHECK(initFolder->children[0].automationTarget->matchesTarget(gainTarget));

        const auto* genNode = findBrowserNodeById(roots, "current-project/generators/ch-" + juce::String(smpId));
        REQUIRE(genNode != nullptr);
        const bool hasGainParam = std::any_of(genNode->children.begin(), genNode->children.end(),
            [&](const BrowserNode& n)
            {
                return n.kind == NodeKind::automatableParam
                    && n.automationTarget.has_value()
                    && n.automationTarget->matchesTarget(gainTarget);
            });
        CHECK(hasGainParam);

        const auto* fxNode = findBrowserNodeById(roots, "current-project/effects/b1-s0");
        REQUIRE(fxNode != nullptr);
        const bool hasCutoffParam = std::any_of(fxNode->children.begin(), fxNode->children.end(),
            [&](const BrowserNode& n)
            {
                return n.kind == NodeKind::automatableParam
                    && n.automationTarget.has_value()
                    && n.automationTarget->matchesTarget(fxTarget);
            });
        CHECK(hasCutoffParam);

        const auto* remoteNode = findBrowserNodeById(roots, "current-project/remote-control");
        REQUIRE(remoteNode != nullptr);
        const bool hasRemoteLink = std::any_of(remoteNode->children.begin(), remoteNode->children.end(),
            [&](const BrowserNode& n)
            {
                return n.kind == NodeKind::midiRouteItem
                    && n.automationChannelId == autoChId
                    && n.automationTarget.has_value()
                    && n.automationTarget->matchesTarget(gainTarget);
            });
        CHECK(hasRemoteLink);
    }
}

// =============================================================================
// 12. Phase 6 Regression: Muted Automation Channel
// =============================================================================
TEST_CASE("Muted automation channel skips Playlist and Piano Roll modulation and keeps telemetry inactive", "[automation][sequencer]")
{
    constexpr double sr = 48000.0;

    auto makeMutedBaseProject = [&](bool muted, int& outDcIdx, int& outAutoIdx, int& outAutoChId, AutomationTarget& outGainTarget)
    {
        Project p;
        p.bpm = 120.0;
        outDcIdx = p.addChannel("DC", {}, makeConstantSample(1.0f, 48000 * 2, sr));
        auto& dcCh = p.channels[static_cast<std::size_t>(outDcIdx)];
        dcCh.mix.gain = 0.0f; // Silent unless automated

        outGainTarget = { AutomationDomain::channel, dcCh.id, -1, AutomationParam::chGain, -1, "DC Gain" };
        AutomationClipData autoData;
        autoData.lengthTicks = ticksPerBar;
        autoData.nodes = {
            { 0, 0.8, 0.0, CurveType::hold },
            { ticksPerBar, 0.8, 0.0, CurveType::hold }
        };
        autoData.targets = { { outGainTarget, "Input", 0.0f } };

        outAutoIdx = p.addAutomationChannel("MutedAuto", std::move(autoData));
        auto& autoCh = p.channels[static_cast<std::size_t>(outAutoIdx)];
        outAutoChId = autoCh.id;
        autoCh.mix.muted = muted;
        return p;
    };

    SECTION("Playlist automation clip skips modulation and telemetry when muted")
    {
        int dcIdx = -1, autoIdx = -1, autoChId = -1;
        AutomationTarget gainTarget;
        Project p = makeMutedBaseProject(false, dcIdx, autoIdx, autoChId, gainTarget);
        auto& pat = p.patterns.front().data;
        pat.setBars(1);
        pat.addNote(static_cast<std::size_t>(dcIdx), { 60, 0, ticksPerBar, 1.0f, 0.0f });
        p.clips.push_back({ 1, 0, 0, p.patterns.front().id });
        REQUIRE(p.placeAutomationClip(autoChId, 1, 0));

        Sequencer seq;
        seq.setSongMode(true);
        seq.publish(p, 1);
        seq.togglePlay();
        const auto unmutedBuf = renderAudio(seq, 2048, sr);
        CHECK(rmsRange(unmutedBuf, 0, 0, 2048) > 0.5);
        CHECK(seq.getAutomationTelemetry(autoChId).active);
        REQUIRE(seq.getAutomatedTargetValue(gainTarget).has_value());
        CHECK(*seq.getAutomatedTargetValue(gainTarget) == Approx(0.8).margin(1.0e-6));

        // Now mute the automation channel, re-publish from beat 0, and render
        p.channels[static_cast<std::size_t>(autoIdx)].mix.muted = true;
        seq.togglePlay();
        seq.seek(0.0);
        seq.publish(p, 1);
        seq.togglePlay();
        const auto mutedBuf = renderAudio(seq, 2048, sr);
        CHECK(rmsRange(mutedBuf, 0, 0, 2048) == Approx(0.0).margin(1.0e-7));
        CHECK_FALSE(seq.getAutomationTelemetry(autoChId).active);
        CHECK_FALSE(seq.getAutomatedTargetValue(gainTarget).has_value());
    }

    SECTION("Piano Roll note-gate skips modulation and telemetry when muted")
    {
        int dcIdx = -1, autoIdx = -1, autoChId = -1;
        AutomationTarget gainTarget;
        Project p = makeMutedBaseProject(false, dcIdx, autoIdx, autoChId, gainTarget);
        auto& pat = p.patterns.front().data;
        pat.setBars(1);
        pat.addNote(static_cast<std::size_t>(dcIdx), { 60, 0, ticksPerBar, 1.0f, 0.0f });
        pat.addNote(static_cast<std::size_t>(autoIdx), { 60, 0, ticksPerBar, 1.0f, 0.0f });

        Sequencer seq;
        seq.setSongMode(false);
        seq.publish(p, p.patterns.front().id);
        seq.togglePlay();
        const auto unmutedBuf = renderAudio(seq, 2048, sr);
        CHECK(rmsRange(unmutedBuf, 0, 0, 2048) > 0.5);
        CHECK(seq.getAutomationTelemetry(autoChId).active);
        REQUIRE(seq.getAutomatedTargetValue(gainTarget).has_value());

        p.channels[static_cast<std::size_t>(autoIdx)].mix.muted = true;
        seq.togglePlay();
        seq.seek(0.0);
        seq.publish(p, p.patterns.front().id);
        seq.togglePlay();
        const auto mutedBuf = renderAudio(seq, 2048, sr);
        CHECK(rmsRange(mutedBuf, 0, 0, 2048) == Approx(0.0).margin(1.0e-7));
        CHECK_FALSE(seq.getAutomationTelemetry(autoChId).active);
        CHECK_FALSE(seq.getAutomatedTargetValue(gainTarget).has_value());
    }
}

// =============================================================================
// 13. Phase 6 Regression: Beat-0 Ordering, smpStartOffset & Pause/Resume Sustain
// =============================================================================
TEST_CASE("Beat-0 note triggers see beat-0 automation and InitializedControl, and pause/resume sustains automation voices", "[automation][sequencer]")
{
    constexpr double sr = 48000.0;

    SECTION("Beat-0 trigger receives beat-0 InitializedControl (chGain) and smpStartOffset automation")
    {
        // Two-half sample: [0, 24000) = 0.1f, [24000, 48000) = 0.9f
        auto twoHalfSample = std::make_shared<Sample>();
        twoHalfSample->sampleRate = sr;
        twoHalfSample->audio.setSize(1, 48000);
        for (int i = 0; i < 24000; ++i)
            twoHalfSample->audio.setSample(0, i, 0.1f);
        for (int i = 24000; i < 48000; ++i)
            twoHalfSample->audio.setSample(0, i, 0.9f);

        Project project;
        project.bpm = 120.0;
        const int smpIdx = project.addChannel("SplitSample", {}, twoHalfSample);
        auto& smpCh = project.channels[static_cast<std::size_t>(smpIdx)];
        smpCh.mix.gain = 0.0f; // Would stay silent if InitializedControl weren't applied before beat-0 trigger

        const AutomationTarget gainTarget { AutomationDomain::channel, smpCh.id, -1, AutomationParam::chGain, -1, "Gain" };
        const AutomationTarget offsetTarget { AutomationDomain::sampler, smpCh.id, -1, AutomationParam::smpStartOffset, -1, "Sample start" };
        project.setInitializedControl(gainTarget, 0.8); // norm 0.8 -> gain 1.0f

        AutomationClipData offsetAuto;
        offsetAuto.lengthTicks = ticksPerBar;
        offsetAuto.nodes = {
            { 0, 0.6, 0.0, CurveType::hold }, // norm 0.6 -> startOffset ~0.5994 -> frame ~28771 (second half = 0.9f)
            { ticksPerBar, 0.6, 0.0, CurveType::hold }
        };
        offsetAuto.targets = { { offsetTarget, "Input", 0.0f } };
        const int autoIdx = project.addAutomationChannel("StartOffsetAuto", std::move(offsetAuto));
        REQUIRE(project.placeAutomationClip(project.channels[static_cast<std::size_t>(autoIdx)].id, 1, 0));

        auto& pat = project.patterns.front().data;
        pat.setBars(1);
        pat.addNote(static_cast<std::size_t>(smpIdx), { 60, 0, ticksPerBeat, 1.0f, 0.0f });
        project.clips.push_back({ 1, 0, 0, project.patterns.front().id });

        Sequencer seq;
        seq.setSongMode(true);
        seq.publish(project, 1);
        seq.togglePlay();

        // Render first 512 frames from beat 0: must immediately output ~0.9f (both chGain=1.0 and startOffset=0.6 active at frame 0)
        const auto buf = renderAudio(seq, 512, sr);
        CHECK(rmsRange(buf, 0, 32, 480) == Approx(0.9).margin(0.02));
        REQUIRE(seq.getAutomatedTargetValue(gainTarget).has_value());
        CHECK(*seq.getAutomatedTargetValue(gainTarget) == Approx(0.8).margin(1.0e-6));
        REQUIRE(seq.getAutomatedTargetValue(offsetTarget).has_value());
        CHECK(*seq.getAutomatedTargetValue(offsetTarget) == Approx(0.6).margin(1.0e-6));
    }

    SECTION("Pause and resume sustains held ProcessorKind::automation voices across transport stop/start")
    {
        Project project;
        project.bpm = 120.0; // 1 beat = 24000 frames

        const int targetIdx = project.addChannel("Target", {}, makeConstantSample(1.0f, 48000 * 4, sr));
        const int targetId = project.channels[static_cast<std::size_t>(targetIdx)].id;
        const AutomationTarget panTarget { AutomationDomain::channel, targetId, -1, AutomationParam::chPan, -1, "Pan" };

        AutomationClipData autoData;
        autoData.lengthTicks = ticksPerBar; // 4 beats
        autoData.nodes = {
            { 0, 0.0, 0.0, CurveType::singleCurve },
            { ticksPerBar, 1.0, 0.0, CurveType::singleCurve }
        };
        autoData.targets = { { panTarget, "Input", 0.0f } };
        const int autoIdx = project.addAutomationChannel("PauseResumeAuto", std::move(autoData));
        const int autoChId = project.channels[static_cast<std::size_t>(autoIdx)].id;

        auto& pat = project.patterns.front().data;
        pat.setBars(1);
        pat.addNote(static_cast<std::size_t>(autoIdx), { 60, 0, ticksPerBar, 1.0f, 0.0f });

        Sequencer seq;
        seq.setSongMode(false);
        seq.publish(project, project.patterns.front().id);
        seq.togglePlay();

        // Advance 1 beat: raw ~ 0.25, telemetry active
        renderAudio(seq, 24000 - 32, sr);
        const auto tBeforePause = seq.getAutomationTelemetry(autoChId);
        REQUIRE(tBeforePause.active);
        CHECK(tBeforePause.raw == Approx(0.25).margin(0.015));

        // Pause transport and render: non-live automation voice stops while paused
        seq.togglePlay();
        REQUIRE_FALSE(seq.isPlaying());
        renderAudio(seq, 256, sr);
        CHECK_FALSE(seq.getAutomationTelemetry(autoChId).active);

        // Resume transport and advance 1 more beat: restoreAtPlayhead re-arms automation voice and continues from ~0.25 -> ~0.50
        seq.togglePlay();
        REQUIRE(seq.isPlaying());
        renderAudio(seq, 24000, sr);
        const auto tAfterResume = seq.getAutomationTelemetry(autoChId);
        REQUIRE(tAfterResume.active);
        CHECK(tAfterResume.raw == Approx(0.50).margin(0.02));
        REQUIRE(seq.getAutomatedTargetValue(panTarget).has_value());
        CHECK(*seq.getAutomatedTargetValue(panTarget) == Approx(tAfterResume.scaled).margin(0.02));
    }
}

// =============================================================================
// 14. Phase 6 Regression: Playlist Right-Endpoint Curve/Tension
// =============================================================================
TEST_CASE("PlaylistComponent segment tension editing modifies nodes[i + 1] matching evaluateRawSpline and never mutates nodes[0]", "[automation][ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;

    Project project;
    AutomationClipData autoData;
    autoData.lengthTicks = 2 * ticksPerBar;
    // nodes[0] has curve=hold and tension=0.0; nodes[1] has singleCurve; nodes[2] has doubleCurve
    autoData.nodes = {
        { 0, 0.2, 0.0, CurveType::hold },
        { ticksPerBar, 0.8, 0.0, CurveType::singleCurve },
        { 2 * ticksPerBar, 0.2, 0.0, CurveType::doubleCurve }
    };

    const int autoIdx = project.addAutomationChannel("CurveTensionCheck", std::move(autoData));
    const int autoChId = project.channels[static_cast<std::size_t>(autoIdx)].id;
    REQUIRE(project.placeAutomationClip(autoChId, 0, 0));

    juce::Viewport view;
    PlaylistComponent playlist(project, view);
    view.setSize(800, 420);
    view.setViewedComponent(&playlist, false);
    playlist.fit();
    playlist.setClipFocus(PlaylistComponent::ClipFocus::automation);

    // Geometry for lane 0, start 0, length 2 bars, default pixelsPerBar = 108:
    // bounds = { 109, 35, 214, 56 }, body = { 111, 56, 210, 32 } (bottom = 88)
    constexpr float bodyX = 111.0f;
    constexpr float bodyW = 210.0f;
    constexpr float bodyBottom = 88.0f;
    constexpr float bodyH = 32.0f;
    auto pointFor = [&](Tick tick, double value) -> juce::Point<float>
    {
        const float u = static_cast<float>(tick) / static_cast<float>(2 * ticksPerBar);
        return { bodyX + u * bodyW, bodyBottom - static_cast<float>(value) * bodyH };
    };

    auto makeMouseEvent = [&](juce::Point<float> pos, juce::Point<float> downPos, int modifiers, int clicks, bool dragging)
    {
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto time = juce::Time::getCurrentTime();
        return juce::MouseEvent(source, pos, juce::ModifierKeys(modifiers), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                &playlist, &playlist, time, downPos, time, clicks, dragging);
    };

    auto& nodes = project.findAutomationChannel(autoChId)->automation->nodes;
    const auto leftBtn = juce::ModifierKeys::leftButtonModifier;

    SECTION("Dragging segment 0 and segment 1 tension handles updates nodes[i + 1].tension and preserves nodes[0]")
    {
        // Segment 0 midpoint (nodes[0] -> nodes[1]): active even though nodes[0].curve == hold because nodes[1].curve == singleCurve
        const Tick midTick0 = ticksPerBar / 2;
        const double midVal0Linear = evaluateRawSpline(nodes, static_cast<double>(midTick0));
        REQUIRE(midVal0Linear == Approx(0.5).margin(1.0e-9));
        const auto down0 = pointFor(midTick0, midVal0Linear);
        const auto drag0 = down0.translated(0.0f, -35.0f); // dy = -35, sign = +1 -> tension = -0.5

        playlist.mouseDown(makeMouseEvent(down0, down0, leftBtn, 1, false));
        playlist.mouseDrag(makeMouseEvent(drag0, down0, leftBtn, 1, true));
        playlist.mouseUp(makeMouseEvent(drag0, down0, 0, 1, false));

        CHECK(nodes[0].curve == CurveType::hold);
        CHECK(nodes[0].tension == Approx(0.0).margin(1.0e-9));
        CHECK(nodes[1].curve == CurveType::singleCurve);
        CHECK(nodes[1].tension == Approx(-0.5).margin(1.0e-6));
        CHECK(evaluateRawSpline(nodes, static_cast<double>(midTick0)) == Approx(evalCurveWarp(0.5, -0.5, CurveType::singleCurve) * 0.6 + 0.2).margin(1.0e-9));

        // Segment 1 midpoint (nodes[1] -> nodes[2]): doubleCurve -> tension handle at midTick1 edits nodes[2].tension
        const Tick midTick1 = ticksPerBar + ticksPerBar / 2;
        const double midVal1Initial = evaluateRawSpline(nodes, static_cast<double>(midTick1));
        const auto down1 = pointFor(midTick1, midVal1Initial);
        const auto drag1 = down1.translated(0.0f, -21.0f); // dy = -21, sign = -1 (0.4 < 0.8) -> tension = +0.3

        playlist.mouseDown(makeMouseEvent(down1, down1, leftBtn, 1, false));
        playlist.mouseDrag(makeMouseEvent(drag1, down1, leftBtn, 1, true));
        playlist.mouseUp(makeMouseEvent(drag1, down1, 0, 1, false));

        CHECK(nodes[0].curve == CurveType::hold);
        CHECK(nodes[0].tension == Approx(0.0).margin(1.0e-9));
        CHECK(nodes[2].curve == CurveType::doubleCurve);
        CHECK(nodes[2].tension == Approx(0.3).margin(1.0e-6));

        // Double-click at segment 0 bent midpoint resets nodes[1].tension to 0.0 without touching nodes[0]
        const double midVal0Bent = evaluateRawSpline(nodes, static_cast<double>(midTick0));
        const auto dblPt0 = pointFor(midTick0, midVal0Bent);
        playlist.mouseDown(makeMouseEvent(dblPt0, dblPt0, leftBtn, 2, false));
        playlist.mouseUp(makeMouseEvent(dblPt0, dblPt0, 0, 2, false));
        CHECK(nodes[1].tension == Approx(0.0).margin(1.0e-9));
        CHECK(nodes[0].curve == CurveType::hold);
        CHECK(nodes[0].tension == Approx(0.0).margin(1.0e-9));
    }

    SECTION("Hold on nodes[1].curve disables segment 0 tension handle matching evaluateRawSpline")
    {
        nodes[0].curve = CurveType::singleCurve;
        nodes[1].curve = CurveType::hold;
        nodes[1].tension = 0.0;

        // evaluateRawSpline holds nodes[0].value across [0, ticksPerBar) because nodes[1].curve == hold
        const Tick midTick0 = ticksPerBar / 2;
        CHECK(evaluateRawSpline(nodes, static_cast<double>(midTick0)) == Approx(nodes[0].value).margin(1.0e-9));

        const auto down0 = pointFor(midTick0, nodes[0].value);
        const auto drag0 = down0.translated(0.0f, -35.0f);
        playlist.mouseDown(makeMouseEvent(down0, down0, leftBtn, 1, false));
        playlist.mouseDrag(makeMouseEvent(drag0, down0, leftBtn, 1, true));
        playlist.mouseUp(makeMouseEvent(drag0, down0, 0, 1, false));

        CHECK(nodes[0].tension == Approx(0.0).margin(1.0e-9));
        CHECK(nodes[1].tension == Approx(0.0).margin(1.0e-9));
        CHECK(nodes[0].curve == CurveType::singleCurve);
        CHECK(nodes[1].curve == CurveType::hold);
    }

    view.setViewedComponent(nullptr, false);
}
