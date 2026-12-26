// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "engine/Sequencer.h"
#include "plugins/HostedProcessor.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace musika::perf_diag
{
using namespace musika;

constexpr double kDiagSampleRate = 48000.0;
constexpr int kTotalBars = 100;

inline const char* buildConfigName() noexcept
{
#ifdef NDEBUG
    return "RELEASE";
#else
    return "DEBUG";
#endif
}

struct SectionDef
{
    const char* name;
    int firstBar; // 1-based inclusive
    int lastBar;  // 1-based inclusive
};

inline constexpr std::array<SectionDef, 9> kSections {{
    { "Intro (1-4)",        1,   4 },
    { "Head A1 (5-16)",     5,  16 },
    { "Head A2 (17-28)",   17,  28 },
    { "Bridge (29-44)",    29,  44 },
    { "TenorSolo (45-56)", 45,  56 },
    { "MutedTpt (57-68)",  57,  68 },
    { "ShoutCh (69-80)",   69,  80 },
    { "Coda (81-92)",      81,  92 },
    { "Finale (93-100)",   93, 100 },
}};

inline void prepareRealtimeProject(engine::Project& proj, double sampleRate,
                                   const std::set<int>* onlyChannels = nullptr,
                                   bool enableMixerFx = true,
                                   bool enableAutomation = true,
                                   bool enableOctaformFx = true)
{
    if (!enableAutomation)
    {
        proj.initializedControls.clear();
        std::set<int> autoIds;
        for (auto& ch : proj.channels)
        {
            if (ch.isAutomation())
                autoIds.insert(ch.id);
        }
        proj.clips.erase(std::remove_if(proj.clips.begin(), proj.clips.end(),
                                        [&](const engine::Clip& c) {
                                            return c.isAutomation() || autoIds.contains(c.automationChannelId);
                                        }),
                         proj.clips.end());
        for (auto& ch : proj.channels)
        {
            if (ch.isAutomation())
            {
                ch.instrument.kind = engine::ProcessorKind::none;
                ch.automation.reset();
            }
        }
    }

    for (std::size_t i = 0; i < proj.channels.size(); ++i)
    {
        auto& ch = proj.channels[i];
        const bool keep = (onlyChannels == nullptr) || onlyChannels->contains(static_cast<int>(i));
        if (!keep)
        {
            ch.instrument.runtime.reset();
            if (ch.instrument.kind == engine::ProcessorKind::octaform
                || ch.instrument.kind == engine::ProcessorKind::hexion)
            {
                ch.instrument.kind = engine::ProcessorKind::none;
                ch.instrument.octaformPatch.reset();
                ch.instrument.hexionPatch.reset();
            }
            for (auto& pat : proj.patterns)
            {
                auto& rows = pat.data.getChannels();
                if (i < rows.size())
                {
                    rows[i].notes.clear();
                    rows[i].steps.fill(false);
                }
            }
            continue;
        }

        if (ch.instrument.kind == engine::ProcessorKind::octaform && ch.instrument.octaformPatch)
        {
            if (!enableOctaformFx)
            {
                auto p = std::make_shared<octaform::Patch>(*ch.instrument.octaformPatch);
                p->cutout.enabled = false;
                p->fx.satEnabled = false;
                p->fx.chorusEnabled = false;
                p->fx.delayEnabled = false;
                p->fx.reverbEnabled = false;
                p->fx.limiterEnabled = false;
                ch.instrument.octaformPatch = p;
            }
            juce::String err;
            ch.instrument.runtime = plugins::HostedProcessor::create(ch.instrument, nullptr, sampleRate, false, err);
            REQUIRE(ch.instrument.runtime != nullptr);
        }
    }

    for (auto& bus : proj.buses)
    {
        if (!enableMixerFx)
        {
            bus.effects.clear();
            bus.trackEQ.reset();
            bus.bypassEffects = true;
            continue;
        }
        for (auto& slot : bus.effects)
        {
            if (bus.bypassEffects || slot.bypass)
            {
                slot.runtime.reset();
                continue;
            }
            if (slot.kind != engine::ProcessorKind::vst3)
            {
                juce::String err;
                slot.runtime = plugins::HostedProcessor::create(slot, nullptr, sampleRate, false, err);
                REQUIRE(slot.runtime != nullptr);
            }
        }
    }
}

struct TimingStats
{
    std::size_t blocks { 0 };
    double meanMs { 0.0 };
    double p50Ms { 0.0 };
    double p95Ms { 0.0 };
    double p99Ms { 0.0 };
    double maxMs { 0.0 };
    double totalMs { 0.0 };
    std::size_t xruns { 0 };
    double xrunPct { 0.0 };
    double worstBeat { 0.0 };
};

inline TimingStats summarizeTimings(const std::vector<double>& timesMs,
                                    const std::vector<double>& beats,
                                    double deadlineMs)
{
    TimingStats s;
    s.blocks = timesMs.size();
    if (timesMs.empty())
        return s;

    std::size_t maxIdx = 0;
    for (std::size_t i = 0; i < timesMs.size(); ++i)
    {
        const double t = timesMs[i];
        s.totalMs += t;
        if (t > s.maxMs)
        {
            s.maxMs = t;
            maxIdx = i;
        }
        if (t > deadlineMs)
            ++s.xruns;
    }
    s.meanMs = s.totalMs / static_cast<double>(timesMs.size());
    s.xrunPct = 100.0 * static_cast<double>(s.xruns) / static_cast<double>(timesMs.size());
    if (maxIdx < beats.size())
        s.worstBeat = beats[maxIdx];

    auto sorted = timesMs;
    std::sort(sorted.begin(), sorted.end());
    auto pct = [&](double q) -> double {
        const std::size_t idx = std::min(sorted.size() - 1,
                                         static_cast<std::size_t>(std::floor(q * static_cast<double>(sorted.size() - 1))));
        return sorted[idx];
    };
    s.p50Ms = pct(0.50);
    s.p95Ms = pct(0.95);
    s.p99Ms = pct(0.99);
    return s;
}

inline void printStatsRow(const std::string& label, const TimingStats& st, double deadlineMs)
{
    const double meanCpu = 100.0 * st.meanMs / deadlineMs;
    const double p99Cpu = 100.0 * st.p99Ms / deadlineMs;
    const double maxCpu = 100.0 * st.maxMs / deadlineMs;
    const int worstBar = static_cast<int>(st.worstBeat / 4.0) + 1;
    std::cout << std::left << std::setw(28) << label
              << std::right << std::fixed << std::setprecision(3)
              << " | blks=" << std::setw(6) << st.blocks
              << " | mean=" << std::setw(6) << st.meanMs << "ms (" << std::setw(5) << std::setprecision(1) << meanCpu << "%)"
              << std::setprecision(3)
              << " | p50=" << std::setw(6) << st.p50Ms
              << " | p95=" << std::setw(6) << st.p95Ms
              << " | p99=" << std::setw(6) << st.p99Ms << " (" << std::setw(5) << std::setprecision(1) << p99Cpu << "%)"
              << std::setprecision(3)
              << " | max=" << std::setw(6) << st.maxMs << " (" << std::setw(5) << std::setprecision(1) << maxCpu << "% @bar " << std::setw(3) << worstBar << ")"
              << " | xruns=" << std::setw(5) << st.xruns << " (" << std::setw(5) << std::setprecision(2) << st.xrunPct << "%)\n";
}

inline TimingStats measureRange(engine::Project proj, double sampleRate, int blockSize,
                                double warmupStartBeat, double measureStartBeat, double measureEndBeat,
                                int* outMaxMelodicVoices = nullptr,
                                int* outMaxDrumVoices = nullptr,
                                float* outMaxLimiterGrDb = nullptr)
{
    engine::Sequencer seq;
    seq.setRenderMode(false);
    seq.publish(proj, proj.patterns.front().id);
    seq.setSongMode(true);
    seq.seek(warmupStartBeat, true);
    seq.togglePlay();

    juce::AudioBuffer<float> audio(2, blockSize);
    const double beatsPerFrame = proj.bpm / (60.0 * sampleRate);
    const double deadlineMs = 1000.0 * static_cast<double>(blockSize) / sampleRate;

    std::vector<double> timesMs;
    std::vector<double> beats;
    const std::size_t estBlocks = static_cast<std::size_t>(
        std::ceil((measureEndBeat - measureStartBeat) / (beatsPerFrame * blockSize))) + 16;
    timesMs.reserve(estBlocks);
    beats.reserve(estBlocks);

    int maxMelVoices = 0;
    int maxDrumVoices = 0;
    float maxLimGr = 0.0f;

    double curBeat = warmupStartBeat;
    while (curBeat < measureEndBeat)
    {
        const auto t0 = std::chrono::steady_clock::now();
        seq.render(audio.getArrayOfWritePointers(), 2, blockSize, sampleRate);
        const auto t1 = std::chrono::steady_clock::now();

        if (curBeat >= measureStartBeat)
        {
            const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            timesMs.push_back(ms);
            beats.push_back(curBeat);

            int melNow = 0;
            int drumNow = 0;
            for (const auto& ch : proj.channels)
            {
                if (ch.instrument.runtime)
                {
                    if (const auto* tel = ch.instrument.runtime->octaformTelemetry())
                    {
                        melNow += tel->activeMelodicVoices.load(std::memory_order_relaxed);
                        drumNow += tel->activeDrumVoices.load(std::memory_order_relaxed);
                        maxLimGr = std::max(maxLimGr, tel->limiterGainReductionDb.load(std::memory_order_relaxed));
                    }
                }
            }
            maxMelVoices = std::max(maxMelVoices, melNow);
            maxDrumVoices = std::max(maxDrumVoices, drumNow);
        }
        curBeat += beatsPerFrame * static_cast<double>(blockSize);
    }

    if (outMaxMelodicVoices) *outMaxMelodicVoices = maxMelVoices;
    if (outMaxDrumVoices) *outMaxDrumVoices = maxDrumVoices;
    if (outMaxLimiterGrDb) *outMaxLimiterGrDb = maxLimGr;

    return summarizeTimings(timesMs, beats, deadlineMs);
}

struct GlitchEvent
{
    std::int64_t globalFrame {};
    int blockIdx {};
    int frameInBlock {};
    int channel {}; // 0=L, 1=R
    double beat {};
    int bar {};
    float prevSample {};
    float curSample {};
    float delta {};
    int activeDrumVoices {};
    int activeMelodicVoices {};
};

struct GlitchReport
{
    std::int64_t totalFrames {};
    std::int64_t nonFiniteCount {};
    std::int64_t clipGe1Count {};
    std::int64_t clipGe099Count {};
    float maxAbsSample {};
    float maxDelta {};
    std::int64_t deltaGt010 {};
    std::int64_t deltaGt020 {};
    std::int64_t deltaGt035 {};
    std::int64_t deltaGt050 {};
    std::int64_t boundaryDeltaGt015 {};
    std::int64_t sub32DeltaGt015 {};
    std::int64_t unexpectedZeroBlocks {};
    int maxDrumVoices {};
    int maxMelodicVoices {};
    int drumVoiceSatBlocks {}; // activeDrumVoices >= 30
    int melVoiceSatBlocks {};  // any single channel >= 30
    std::vector<GlitchEvent> topDeltas;
    std::vector<int> zeroBlockBars;
};

inline GlitchReport scanAudioGlitches(engine::Project proj, double sampleRate, int blockSize,
                                      double startBeat, double endBeat, bool offlineMode = false)
{
    engine::Sequencer seq;
    seq.setRenderMode(offlineMode);
    seq.publish(proj, proj.patterns.front().id);
    seq.setSongMode(true);
    seq.seek(startBeat, true);
    seq.togglePlay();

    juce::AudioBuffer<float> audio(2, blockSize);
    const double beatsPerFrame = proj.bpm / (60.0 * sampleRate);

    GlitchReport rep;
    float prevL = 0.0f;
    float prevR = 0.0f;
    bool havePrev = false;

    double prevBlockRms = 0.0;
    double prevPrevBlockRms = 0.0;
    int blockIdx = 0;

    double curBeat = startBeat;
    while (curBeat < endBeat)
    {
        seq.render(audio.getArrayOfWritePointers(), 2, blockSize, sampleRate);

        int melNow = 0;
        int drumNow = 0;
        bool anyMelSat = false;
        for (const auto& ch : proj.channels)
        {
            if (ch.instrument.runtime)
            {
                if (const auto* tel = ch.instrument.runtime->octaformTelemetry())
                {
                    const int mv = tel->activeMelodicVoices.load(std::memory_order_relaxed);
                    const int dv = tel->activeDrumVoices.load(std::memory_order_relaxed);
                    melNow += mv;
                    drumNow += dv;
                    if (mv >= 30) anyMelSat = true;
                }
            }
        }
        rep.maxMelodicVoices = std::max(rep.maxMelodicVoices, melNow);
        rep.maxDrumVoices = std::max(rep.maxDrumVoices, drumNow);
        if (drumNow >= 30) ++rep.drumVoiceSatBlocks;
        if (anyMelSat) ++rep.melVoiceSatBlocks;

        const float* l = audio.getReadPointer(0);
        const float* r = audio.getReadPointer(1);
        double blockSumSq = 0.0;

        for (int i = 0; i < blockSize; ++i)
        {
            const float sl = l[i];
            const float sr = r[i];
            if (!std::isfinite(sl) || !std::isfinite(sr))
            {
                ++rep.nonFiniteCount;
                continue;
            }

            const float al = std::abs(sl);
            const float ar = std::abs(sr);
            const float amax = std::max(al, ar);
            rep.maxAbsSample = std::max(rep.maxAbsSample, amax);
            if (amax >= 1.0f) ++rep.clipGe1Count;
            if (amax >= 0.99f) ++rep.clipGe099Count;
            blockSumSq += 0.5 * (static_cast<double>(sl) * sl + static_cast<double>(sr) * sr);

            if (havePrev)
            {
                const float dl = std::abs(sl - prevL);
                const float dr = std::abs(sr - prevR);
                const float d = std::max(dl, dr);
                const int ch = (dl >= dr) ? 0 : 1;
                if (d > rep.maxDelta) rep.maxDelta = d;
                if (d > 0.10f) ++rep.deltaGt010;
                if (d > 0.20f) ++rep.deltaGt020;
                if (d > 0.35f) ++rep.deltaGt035;
                if (d > 0.50f) ++rep.deltaGt050;
                if (d > 0.15f)
                {
                    if (i == 0) ++rep.boundaryDeltaGt015;
                    if ((i % 32) == 0) ++rep.sub32DeltaGt015;
                }

                if (d > 0.12f)
                {
                    const double frameBeat = curBeat + beatsPerFrame * i;
                    GlitchEvent ev {
                        rep.totalFrames,
                        blockIdx,
                        i,
                        ch,
                        frameBeat,
                        static_cast<int>(frameBeat / 4.0) + 1,
                        ch == 0 ? prevL : prevR,
                        ch == 0 ? sl : sr,
                        d,
                        drumNow,
                        melNow
                    };
                    if (rep.topDeltas.size() < 25)
                    {
                        rep.topDeltas.push_back(ev);
                        std::sort(rep.topDeltas.begin(), rep.topDeltas.end(),
                                  [](const GlitchEvent& a, const GlitchEvent& b) { return a.delta > b.delta; });
                    }
                    else if (d > rep.topDeltas.back().delta)
                    {
                        rep.topDeltas.back() = ev;
                        std::sort(rep.topDeltas.begin(), rep.topDeltas.end(),
                                  [](const GlitchEvent& a, const GlitchEvent& b) { return a.delta > b.delta; });
                    }
                }
            }

            prevL = sl;
            prevR = sr;
            havePrev = true;
            ++rep.totalFrames;
        }

        const double curBlockRms = std::sqrt(blockSumSq / static_cast<double>(blockSize));
        // Detect isolated zero-block dropout sandwiched between audible blocks
        if (blockIdx >= 2 && prevBlockRms < 1.0e-7 && prevPrevBlockRms > 0.005 && curBlockRms > 0.005)
        {
            ++rep.unexpectedZeroBlocks;
            if (rep.zeroBlockBars.size() < 20)
                rep.zeroBlockBars.push_back(static_cast<int>(curBeat / 4.0) + 1);
        }
        prevPrevBlockRms = prevBlockRms;
        prevBlockRms = curBlockRms;

        curBeat += beatsPerFrame * static_cast<double>(blockSize);
        ++blockIdx;
    }

    return rep;
}

inline void printGlitchReport(const std::string& label, int blockSize, const GlitchReport& rep)
{
    std::cout << "\n--- GLITCH SCAN: " << label << " (block=" << blockSize << ", SR=48000) ---\n";
    std::cout << "  frames=" << rep.totalFrames
              << " nonFinite=" << rep.nonFiniteCount
              << " maxAbs=" << std::fixed << std::setprecision(4) << rep.maxAbsSample
              << " clip>=1.0=" << rep.clipGe1Count
              << " clip>=0.99=" << rep.clipGe099Count
              << " zeroBlockDropouts=" << rep.unexpectedZeroBlocks << "\n";
    std::cout << "  maxDelta=" << std::setprecision(4) << rep.maxDelta
              << " | d>0.10: " << rep.deltaGt010
              << " | d>0.20: " << rep.deltaGt020
              << " | d>0.35: " << rep.deltaGt035
              << " | d>0.50: " << rep.deltaGt050
              << " | blockBnd(d>0.15): " << rep.boundaryDeltaGt015
              << " | sub32Bnd(d>0.15): " << rep.sub32DeltaGt015 << "\n";
    std::cout << "  maxDrumVoices=" << rep.maxDrumVoices
              << " (sat>=30 blks=" << rep.drumVoiceSatBlocks << ")"
              << " | maxTotalMelVoices=" << rep.maxMelodicVoices
              << " (anyCh>=30 blks=" << rep.melVoiceSatBlocks << ")\n";
    if (!rep.topDeltas.empty())
    {
        std::cout << "  Top discontinuities (up to 15):\n";
        const std::size_t n = std::min<std::size_t>(15, rep.topDeltas.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto& e = rep.topDeltas[i];
            std::cout << "    #" << std::setw(2) << (i + 1)
                      << " delta=" << std::fixed << std::setprecision(4) << e.delta
                      << " (" << std::showpos << e.prevSample << " -> " << e.curSample << std::noshowpos << ")"
                      << " ch=" << (e.channel == 0 ? "L" : "R")
                      << " bar=" << std::setw(3) << e.bar
                      << " beat=" << std::setprecision(3) << std::setw(7) << e.beat
                      << " blk=" << std::setw(5) << e.blockIdx
                      << " frmInBlk=" << std::setw(3) << e.frameInBlock
                      << " (mod32=" << std::setw(2) << (e.frameInBlock % 32) << ")"
                      << " drumV=" << e.activeDrumVoices
                      << " melV=" << e.activeMelodicVoices << "\n";
        }
    }
}
} // namespace musika::perf_diag

TEST_CASE("Real-time per-block timing profile across full 100 bars of Midnight Ballroom", "[.perf-diag][perf-timing]")
{
    using namespace musika::perf_diag;
    const auto baseProject = loadSampleProject();

    std::cout << "\n========================================================================================\n";
    std::cout << "DIAGNOSTIC 1: FULL 100-BAR REAL-TIME TIMING PROFILE [" << buildConfigName() << "] @ 48000 Hz\n";
    std::cout << "========================================================================================\n";

    for (const int blockSize : { 128, 256, 512 })
    {
        auto proj = baseProject;
        prepareRealtimeProject(proj, kDiagSampleRate);

        const double deadlineMs = 1000.0 * static_cast<double>(blockSize) / kDiagSampleRate;
        const double beatsPerFrame = proj.bpm / (60.0 * kDiagSampleRate);

        engine::Sequencer seq;
        seq.setRenderMode(false);
        seq.publish(proj, proj.patterns.front().id);
        seq.setSongMode(true);
        seq.seek(0.0, true);
        seq.togglePlay();

        juce::AudioBuffer<float> audio(2, blockSize);
        std::vector<double> allTimes;
        std::vector<double> allBeats;
        std::array<std::vector<double>, kSections.size()> secTimes;
        std::array<std::vector<double>, kSections.size()> secBeats;

        allTimes.reserve(60000);
        allBeats.reserve(60000);

        int maxMelVoices = 0;
        int maxDrumVoices = 0;
        float maxLimGr = 0.0f;

        double curBeat = 0.0;
        while (curBeat < 400.0)
        {
            const auto t0 = std::chrono::steady_clock::now();
            seq.render(audio.getArrayOfWritePointers(), 2, blockSize, kDiagSampleRate);
            const auto t1 = std::chrono::steady_clock::now();

            const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            allTimes.push_back(ms);
            allBeats.push_back(curBeat);

            const int bar1 = static_cast<int>(curBeat / 4.0) + 1;
            for (std::size_t s = 0; s < kSections.size(); ++s)
            {
                if (bar1 >= kSections[s].firstBar && bar1 <= kSections[s].lastBar)
                {
                    secTimes[s].push_back(ms);
                    secBeats[s].push_back(curBeat);
                    break;
                }
            }

            int melNow = 0;
            int drumNow = 0;
            for (const auto& ch : proj.channels)
            {
                if (ch.instrument.runtime)
                {
                    if (const auto* tel = ch.instrument.runtime->octaformTelemetry())
                    {
                        melNow += tel->activeMelodicVoices.load(std::memory_order_relaxed);
                        drumNow += tel->activeDrumVoices.load(std::memory_order_relaxed);
                        maxLimGr = std::max(maxLimGr, tel->limiterGainReductionDb.load(std::memory_order_relaxed));
                    }
                }
            }
            maxMelVoices = std::max(maxMelVoices, melNow);
            maxDrumVoices = std::max(maxDrumVoices, drumNow);

            curBeat += beatsPerFrame * static_cast<double>(blockSize);
        }

        std::cout << "\n--- Block Size: " << blockSize << " frames (deadline = "
                  << std::fixed << std::setprecision(3) << deadlineMs << " ms) | "
                  << "maxTotalMelV=" << maxMelVoices << " maxDrumV=" << maxDrumVoices
                  << " maxLimGR=" << std::setprecision(2) << maxLimGr << " dB ---\n";
        printStatsRow("FULL SONG (Bars 1-100)", summarizeTimings(allTimes, allBeats, deadlineMs), deadlineMs);
        for (std::size_t s = 0; s < kSections.size(); ++s)
            printStatsRow(kSections[s].name, summarizeTimings(secTimes[s], secBeats[s], deadlineMs), deadlineMs);
    }

    CHECK(true);
}

TEST_CASE("Per-component CPU attribution over Shout Chorus (Bars 69-80) and Coda", "[.perf-diag][perf-attrib]")
{
    using namespace musika::perf_diag;
    const auto baseProject = loadSampleProject();

    static constexpr double kWarmupBeat = 268.0; // Bar 68
    static constexpr double kStartBeat = 272.0;  // Bar 69
    static constexpr double kEndBeat = 320.0;    // End of Bar 80
    static constexpr int kBlockSize = 256;
    const double deadlineMs = 1000.0 * static_cast<double>(kBlockSize) / kDiagSampleRate;

    std::cout << "\n========================================================================================\n";
    std::cout << "DIAGNOSTIC 2: PER-COMPONENT CPU ATTRIBUTION [" << buildConfigName()
              << "] Shout Chorus (Bars 69-80), block=" << kBlockSize << " (deadline=" << std::fixed << std::setprecision(3) << deadlineMs << " ms)\n";
    std::cout << "========================================================================================\n";

    auto runCase = [&](const std::string& label,
                       const std::set<int>* onlyCh,
                       bool mixerFx, bool automation, bool octaFx,
                       double warm = kWarmupBeat, double start = kStartBeat, double end = kEndBeat,
                       int blk = kBlockSize) {
        auto proj = baseProject;
        prepareRealtimeProject(proj, kDiagSampleRate, onlyCh, mixerFx, automation, octaFx);
        int melV = 0, drumV = 0;
        float limGr = 0.0f;
        const double dl = 1000.0 * static_cast<double>(blk) / kDiagSampleRate;
        const auto st = measureRange(std::move(proj), kDiagSampleRate, blk, warm, start, end, &melV, &drumV, &limGr);
        printStatsRow(label, st, dl);
        if (onlyCh != nullptr && onlyCh->size() == 1)
        {
            std::cout << "    (maxMelV=" << melV << ", maxDrumV=" << drumV << ", maxLimGR=" << std::fixed << std::setprecision(2) << limGr << " dB)\n";
        }
        return st;
    };

    // Baseline & global toggles
    runCase("FULL MIX (all ON)", nullptr, true, true, true);
    runCase("FULL MIX - No Automation", nullptr, true, false, true);
    runCase("FULL MIX - No Mixer FX/EQ", nullptr, false, true, true);
    runCase("FULL MIX - No Auto & No MxFX", nullptr, false, false, true);
    runCase("FULL MIX - No OCTAFORM FX", nullptr, true, true, false);
    runCase("FULL MIX - No Auto/MxFX/OFX", nullptr, false, false, false);

    // Check automation sub-block impact at block=512 (where 512 vs 32/64 sub-blocks amplifies overhead!)
    std::cout << "\n--- Automation & MixerFX impact at block=512 (Shout Chorus Bars 69-80) ---\n";
    runCase("FULL MIX (blk=512, Auto ON)", nullptr, true, true, true, kWarmupBeat, kStartBeat, kEndBeat, 512);
    runCase("FULL MIX (blk=512, Auto OFF)", nullptr, true, false, true, kWarmupBeat, kStartBeat, kEndBeat, 512);
    runCase("FULL MIX (blk=512, No MxFX)", nullptr, false, true, true, kWarmupBeat, kStartBeat, kEndBeat, 512);

    // Check during Coda (Bars 81-92) where automation clip is actively modulating
    std::cout << "\n--- Coda (Bars 81-92) Auto ON vs OFF at block=256 ---\n";
    runCase("CODA (81-92) Auto ON", nullptr, true, true, true, 316.0, 320.0, 368.0, 256);
    runCase("CODA (81-92) Auto OFF", nullptr, true, false, true, 316.0, 320.0, 368.0, 256);

    // Empty / Idle baseline (0 channels, with vs without Mixer FX)
    std::cout << "\n--- Idle Mixer & Individual Mixer FX cost (0 synth channels, Shout Chorus, blk=256) ---\n";
    const std::set<int> emptySet {};
    runCase("IDLE (0 ch, Auto+MxFX ON)", &emptySet, true, true, true);
    runCase("IDLE (0 ch, Auto OFF, MxFX)", &emptySet, true, false, true);
    runCase("IDLE (0 ch, Auto OFF, NoFX)", &emptySet, false, false, true);

    // Individual mixer effect toggles on Full Mix (Auto OFF to isolate FX cleanly)
    {
        auto testSelectiveMxFx = [&](const std::string& label, bool keepReverb, bool keepComp, bool keepEq) {
            auto proj = baseProject;
            prepareRealtimeProject(proj, kDiagSampleRate, nullptr, false, false, true);
            for (std::size_t b = 0; b < baseProject.buses.size(); ++b)
            {
                auto& dstBus = proj.buses[b];
                const auto& srcBus = baseProject.buses[b];
                dstBus.bypassEffects = false;
                if (keepEq)
                    dstBus.trackEQ = srcBus.trackEQ;
                for (const auto& fx : srcBus.effects)
                {
                    const bool isRev = fx.kind == engine::ProcessorKind::reverb;
                    const bool isComp = fx.kind == engine::ProcessorKind::compressor;
                    if ((isRev && keepReverb) || (isComp && keepComp))
                    {
                        auto slot = fx;
                        juce::String err;
                        slot.runtime = plugins::HostedProcessor::create(slot, nullptr, kDiagSampleRate, false, err);
                        dstBus.effects.push_back(std::move(slot));
                    }
                }
            }
            const auto st = measureRange(std::move(proj), kDiagSampleRate, kBlockSize, kWarmupBeat, kStartBeat, kEndBeat);
            printStatsRow(label, st, deadlineMs);
        };
        testSelectiveMxFx("FULL - ONLY Ballroom Reverb", true, false, false);
        testSelectiveMxFx("FULL - ONLY Compressors", false, true, false);
        testSelectiveMxFx("FULL - ONLY Track EQs", false, false, true);
    }

    // Per-channel solo isolation (Mixer FX OFF, Auto OFF -> pure OCTAFORM channel cost!)
    std::cout << "\n--- Pure Per-Channel Isolation (Auto OFF, Mixer FX OFF, blk=256, Shout Chorus 69-80) ---\n";
    for (int i = 0; i < 11; ++i)
    {
        const std::set<int> solo { i };
        const std::string lbl = "CH[" + std::to_string(i) + "] " + baseProject.channels[static_cast<std::size_t>(i)].name.toStdString();
        runCase(lbl, &solo, false, false, true);
    }

    // Also test Jazz Drums soloed WITH and WITHOUT OCTAFORM internal FX & WITH Auto ON
    std::cout << "\n--- Jazz Drums (CH[10]) Deep Isolation (Shout Chorus 69-80, blk=256) ---\n";
    {
        const std::set<int> drumsOnly { 10 };
        runCase("Drums (All FX+Auto ON)", &drumsOnly, true, true, true);
        runCase("Drums (Auto OFF, OFX ON)", &drumsOnly, false, false, true);
        runCase("Drums (Auto OFF, OFX OFF)", &drumsOnly, false, false, false);
    }

    // Section groups (pure OCTAFORM)
    std::cout << "\n--- Section Group Isolation (Auto OFF, Mixer FX OFF, blk=256, Shout Chorus 69-80) ---\n";
    const std::set<int> reedsSet { 0, 1, 2, 3 };
    const std::set<int> brassSet { 4, 5, 6 };
    const std::set<int> rhythmSet { 7, 8, 9 };
    const std::set<int> drumsSet { 10 };
    runCase("GROUP: Reeds (CH 0-3)", &reedsSet, false, false, true);
    runCase("GROUP: Brass (CH 4-6)", &brassSet, false, false, true);
    runCase("GROUP: Piano+Gtr+Bass (7-9)", &rhythmSet, false, false, true);
    runCase("GROUP: Jazz Drums (CH 10)", &drumsSet, false, false, true);

    CHECK(true);
}

TEST_CASE("Quick 2-bar Shout Chorus timing spot-check (Debug vs Release)", "[.perf-diag][perf-debug-spot]")
{
    using namespace musika::perf_diag;
    const auto baseProject = loadSampleProject();
    constexpr double kWarm = 270.0;  // half-bar warmup
    constexpr double kStart = 272.0; // Bar 69
    constexpr double kEnd = 280.0;   // End of Bar 70 (2 bars = 2.857s)
    constexpr int kBlk = 256;
    const double dl = 1000.0 * static_cast<double>(kBlk) / kDiagSampleRate;

    std::cout << "\n--- 2-BAR SHOUT CHORUS SPOT-CHECK [" << buildConfigName() << "] blk=256 (dl="
              << std::fixed << std::setprecision(3) << dl << " ms) ---\n";
    auto runOne = [&](const std::string& lbl, const std::set<int>* ch, bool mfx, bool au, bool ofx) {
        auto proj = baseProject;
        prepareRealtimeProject(proj, kDiagSampleRate, ch, mfx, au, ofx);
        const auto st = measureRange(std::move(proj), kDiagSampleRate, kBlk, kWarm, kStart, kEnd);
        printStatsRow(lbl, st, dl);
    };
    const std::set<int> drums { 10 };
    const std::set<int> piano { 7 };
    runOne("FULL MIX (all ON)", nullptr, true, true, true);
    runOne("FULL MIX (No OFX)", nullptr, true, true, false);
    runOne("CH[10] Jazz Drums SOLO", &drums, false, false, true);
    runOne("CH[7] Grand Piano SOLO", &piano, false, false, true);
    CHECK(true);
}

TEST_CASE("Audio glitch, click, discontinuity, and voice saturation scanner", "[.perf-diag][perf-glitch]")
{
    using namespace musika::perf_diag;
    const auto baseProject = loadSampleProject();

    std::cout << "\n========================================================================================\n";
    std::cout << "DIAGNOSTIC 3: AUDIO GLITCH / CLICK / DISCONTINUITY SCANNER [" << buildConfigName() << "] @ 48000 Hz\n";
    std::cout << "========================================================================================\n";

    // 1. Jazz Drums soloed across FULL 100 bars at block sizes 128, 256, 512
    const std::set<int> drumsOnly { 10 };
    for (const int blk : { 128, 256, 512 })
    {
        auto proj = baseProject;
        prepareRealtimeProject(proj, kDiagSampleRate, &drumsOnly, true, true, true);
        const auto rep = scanAudioGlitches(std::move(proj), kDiagSampleRate, blk, 0.0, 400.0, false);
        printGlitchReport("Jazz Drums SOLO (Full 100 bars, MxFX+Auto ON)", blk, rep);
    }

    // 2. Jazz Drums soloed with NO OCTAFORM FX & NO Mixer FX (isolates raw drum synthesis clicks!)
    {
        auto proj = baseProject;
        prepareRealtimeProject(proj, kDiagSampleRate, &drumsOnly, false, false, false);
        const auto rep = scanAudioGlitches(std::move(proj), kDiagSampleRate, 256, 0.0, 400.0, false);
        printGlitchReport("Jazz Drums SOLO RAW (No MxFX, No Auto, No OCTAFORM FX)", 256, rep);
    }

    // 3. Full Mix across FULL 100 bars at block sizes 128, 256, 512
    for (const int blk : { 128, 256, 512 })
    {
        auto proj = baseProject;
        prepareRealtimeProject(proj, kDiagSampleRate, nullptr, true, true, true);
        const auto rep = scanAudioGlitches(std::move(proj), kDiagSampleRate, blk, 0.0, 400.0, false);
        printGlitchReport("FULL MIX (Full 100 bars, Realtime)", blk, rep);
    }

    // 4. Inspect Jazz Drums note density & pitch histogram in Midnight Ballroom
    {
        std::map<int, int> pitchCounts;
        int totalDrumNotes = 0;
        double minInterOnsetMs = 1e9;
        std::vector<std::pair<double, int>> allOnsets;
        for (const auto& clip : baseProject.clips)
        {
            if (!clip.isPattern()) continue;
            const auto* pat = baseProject.findPattern(clip.patternId);
            if (!pat) continue;
            const auto& rows = pat->data.getChannels();
            if (rows.size() <= 10) continue;
            for (const auto& n : rows[10].notes)
            {
                const double beat = engine::toBeats(clip.start + n.start);
                allOnsets.push_back({ beat, n.noteNumber });
                ++pitchCounts[n.noteNumber];
                ++totalDrumNotes;
            }
        }
        std::sort(allOnsets.begin(), allOnsets.end());
        int simultaneousHits = 0;
        int samePitchOverlap = 0;
        for (std::size_t i = 1; i < allOnsets.size(); ++i)
        {
            const double dBeat = allOnsets[i].first - allOnsets[i - 1].first;
            const double dMs = dBeat * (60000.0 / baseProject.bpm);
            if (dBeat < 1e-6)
                ++simultaneousHits;
            else
                minInterOnsetMs = std::min(minInterOnsetMs, dMs);
            if (dBeat < 0.01 && allOnsets[i].second == allOnsets[i - 1].second)
                ++samePitchOverlap;
        }
        std::cout << "\n--- JAZZ DRUMS NOTE STATS ---\n";
        std::cout << "  totalNotes=" << totalDrumNotes
                  << " simultaneousPairs=" << simultaneousHits
                  << " samePitchNearSimultaneous=" << samePitchOverlap
                  << " minNonZeroInterOnsetMs=" << std::fixed << std::setprecision(2) << minInterOnsetMs << "\n  Pitches: ";
        for (const auto& [p, cnt] : pitchCounts)
            std::cout << "n" << p << "=" << cnt << " ";
        std::cout << "\n";
    }

    CHECK(true);
}
