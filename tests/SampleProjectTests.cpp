// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AutomationClip.h"
#include "engine/Project.h"
#include "octaform/Catalog.h"
#include "octaform/Patch.h"
#include "storage/ProjectSerializer.h"
#include "storage/WavExport.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using namespace musika;
using Catch::Approx;

#ifndef MUSIKA_SOURCE_DIR
#define MUSIKA_SOURCE_DIR "."
#endif

juce::File sampleProjectFile()
{
    return juce::File(MUSIKA_SOURCE_DIR)
        .getChildFile("samples")
        .getChildFile("Midnight Ballroom.musika");
}

struct ScopedTempFile
{
    explicit ScopedTempFile(const juce::String& suffix)
        : temp(suffix)
    {
    }

    ~ScopedTempFile()
    {
        temp.getFile().deleteFile();
    }

    const juce::File& file() const noexcept { return temp.getFile(); }

    juce::TemporaryFile temp;
};

engine::Project loadSampleProject()
{
    const auto file = sampleProjectFile();
    INFO("Sample project path: " << file.getFullPathName().toStdString());
    REQUIRE(file.existsAsFile());

    engine::Project project;
    const auto result = storage::ProjectSerializer::loadProject(file, project);
    INFO("loadProject error: " << result.getErrorMessage().toStdString());
    REQUIRE(result.wasOk());
    return project;
}

double sectionRms(const std::vector<double>& barSumSq, const std::vector<std::int64_t>& barFrames,
                  int firstBar1Based, int lastBar1Based)
{
    double sumSq = 0.0;
    std::int64_t frames = 0;
    const int startIdx = std::max(0, firstBar1Based - 1);
    const int endIdx = std::min(static_cast<int>(barSumSq.size()) - 1, lastBar1Based - 1);
    for (int b = startIdx; b <= endIdx; ++b)
    {
        sumSq += barSumSq[static_cast<std::size_t>(b)];
        frames += barFrames[static_cast<std::size_t>(b)];
    }
    if (frames <= 0)
        return 0.0;
    return std::sqrt(sumSq / static_cast<double>(frames));
}
} // namespace

TEST_CASE("Sample project Midnight Ballroom loads and satisfies schema, instrument, mixer, and timeline invariants",
          "[sample-project]")
{
    const auto project = loadSampleProject();

    SECTION("Tempo and channel instrumentation match the Midnight Ballroom big-band blueprint")
    {
        CHECK(project.bpm == Approx(168.0));
        REQUIRE(project.channels.size() == 12);

        int octaformCount = 0;
        int melodicCount = 0;
        int drumCount = 0;
        int automationCount = 0;
        std::vector<int> melodicPrograms;

        for (std::size_t i = 0; i < project.channels.size(); ++i)
        {
            const auto& ch = project.channels[i];
            CAPTURE(i, ch.id, ch.name.toStdString());
            CHECK(ch.id > 0);
            CHECK(ch.name.isNotEmpty());
            CHECK(ch.destination >= 0);
            CHECK(ch.destination < static_cast<int>(project.buses.size()));

            if (ch.instrument.kind == engine::ProcessorKind::octaform)
            {
                ++octaformCount;
                REQUIRE(ch.instrument.octaformPatch != nullptr);
                const auto& patch = *ch.instrument.octaformPatch;
                if (patch.mode == octaform::PresetType::melodic)
                {
                    ++melodicCount;
                    CHECK(patch.program >= 1);
                    CHECK(patch.program <= octaform::gmProgramCount);
                    melodicPrograms.push_back(patch.program);
                }
                else if (patch.mode == octaform::PresetType::drum)
                {
                    ++drumCount;
                    CHECK(patch.kitIndex == 5); // Jazz Drum Kit
                }
                else
                {
                    FAIL("Unexpected OCTAFORM PresetType on channel " << ch.name.toStdString());
                }
            }
            else if (ch.isAutomation())
            {
                ++automationCount;
                REQUIRE(ch.automation.has_value());
                CHECK(ch.automation->lengthTicks > 0);
                CHECK_FALSE(ch.automation->nodes.empty());
                CHECK_FALSE(ch.automation->targets.empty());
            }
            else
            {
                FAIL("Unexpected channel processor kind on channel " << ch.name.toStdString());
            }
        }

        CHECK(octaformCount == 11);
        CHECK(melodicCount == 10);
        CHECK(drumCount == 1);
        CHECK(automationCount == 1);

        const std::vector<int> expectedPrograms { 72, 66, 67, 68, 57, 60, 58, 1, 27, 33 };
        CHECK(melodicPrograms == expectedPrograms);
    }

    SECTION("15-bus Mixer architecture has empty Master sends and valid acyclic routing")
    {
        REQUIRE(project.buses.size() == 15);
        CHECK(project.buses[0].sends.empty());

        std::vector<int> order;
        CHECK(engine::routingOrder(project.buses, order));
        CHECK(order.size() == project.buses.size());

        for (std::size_t b = 0; b < project.buses.size(); ++b)
        {
            const auto& bus = project.buses[b];
            CAPTURE(b, bus.name.toStdString());
            CHECK(std::isfinite(bus.gain));
            CHECK(bus.gain >= 0.0f);
            CHECK(bus.gain <= engine::maxBusGain);
            CHECK(std::isfinite(bus.pan));
            CHECK(bus.pan >= -1.0f);
            CHECK(bus.pan <= 1.0f);
            CHECK(std::isfinite(bus.stereoWidth));
        }
    }

    SECTION("Automation targets resolve cleanly and initializedControls are valid")
    {
        REQUIRE_FALSE(project.initializedControls.empty());
        for (const auto& ic : project.initializedControls)
        {
            const auto desc = engine::describeAutomationTarget(project, ic.target);
            CAPTURE(ic.target.displayName.toStdString(), ic.target.objectId, ic.target.paramIndex);
            CHECK(desc.has_value());
            CHECK(std::isfinite(ic.normalizedValue));
            CHECK(ic.normalizedValue >= 0.0);
            CHECK(ic.normalizedValue <= 1.0);
        }

        int resolvedLinks = 0;
        for (const auto& ch : project.channels)
        {
            if (!ch.isAutomation())
                continue;

            const auto& autoData = *ch.automation;
            engine::Tick prevTick = -1;
            for (const auto& node : autoData.nodes)
            {
                CHECK(node.tick >= 0);
                CHECK(node.tick <= autoData.lengthTicks);
                CHECK(node.tick >= prevTick);
                CHECK(std::isfinite(node.value));
                CHECK(node.value >= 0.0);
                CHECK(node.value <= 1.0);
                prevTick = node.tick;
            }

            for (const auto& link : autoData.targets)
            {
                const auto desc = engine::describeAutomationTarget(project, link.target);
                CAPTURE(link.target.displayName.toStdString(), link.target.objectId, link.target.paramIndex);
                CHECK(desc.has_value());

                engine::AutomationFormulaBytecode bytecode;
                juce::String formulaErr;
                CHECK(engine::compileAutomationFormula(link.formula, bytecode, formulaErr));
                CHECK(project.findInitializedControl(link.target) != nullptr);
                ++resolvedLinks;
            }
        }
        CHECK(resolvedLinks >= 2);
    }

    SECTION("All pattern notes and Playlist clips lie in valid tick bounds and end at bar 100")
    {
        REQUIRE_FALSE(project.patterns.empty());
        REQUIRE_FALSE(project.clips.empty());

        std::size_t totalNotes = 0;
        for (const auto& pat : project.patterns)
        {
            CAPTURE(pat.id, pat.data.getName().toStdString(), pat.data.getBars());
            CHECK(pat.id > 0);
            CHECK(pat.data.getBars() >= 1);
            CHECK(pat.data.getBars() <= engine::maxPatternBars);
            const engine::Tick patLen = pat.data.length();
            REQUIRE(pat.data.getChannels().size() == project.channels.size());

            for (std::size_t chIdx = 0; chIdx < pat.data.getChannels().size(); ++chIdx)
            {
                const auto& row = pat.data.getChannels()[chIdx];
                for (const auto& note : row.notes)
                {
                    CHECK(note.noteNumber >= 0);
                    CHECK(note.noteNumber <= 127);
                    CHECK(note.start >= 0);
                    CHECK(note.start < patLen);
                    CHECK(note.duration > 0);
                    CHECK(note.start + note.duration <= patLen);
                    CHECK(std::isfinite(note.velocity));
                    CHECK(note.velocity > 0.0f);
                    CHECK(note.velocity <= 1.0f);
                    ++totalNotes;
                }
            }
        }
        CHECK(totalNotes > 0);

        double maxEndBeats = 0.0;
        int patternClipCount = 0;
        int automationClipCount = 0;

        for (const auto& clip : project.clips)
        {
            CAPTURE(clip.id, clip.lane, clip.start);
            CHECK(clip.id > 0);
            CHECK(clip.lane >= 0);
            CHECK(clip.lane < project.lanes.size());
            CHECK(clip.start >= 0);
            CHECK(clip.start <= engine::timelineLimit);

            if (clip.isPattern())
            {
                ++patternClipCount;
                const auto* pat = project.findPattern(clip.patternId);
                REQUIRE(pat != nullptr);
                CHECK(clip.start + pat->data.length() <= engine::timelineLimit);
            }
            else if (clip.isAutomation())
            {
                ++automationClipCount;
                const auto* autoCh = project.findAutomationChannel(clip.automationChannelId);
                REQUIRE(autoCh != nullptr);
                CHECK(clip.automationStart >= 0);
                CHECK(clip.automationLength > 0);
                CHECK(clip.start + clip.automationLength <= engine::timelineLimit);
            }
            else
            {
                FAIL("Unexpected audio clip in zero-external-sample project");
            }

            const double endBeats = engine::toBeats(clip.start) + project.clipBeats(clip);
            maxEndBeats = std::max(maxEndBeats, endBeats);
        }

        CHECK(patternClipCount > 0);
        CHECK(automationClipCount > 0);
        CHECK(maxEndBeats == Approx(400.0).margin(1.0e-6));
    }
}

TEST_CASE("Sample project Midnight Ballroom round-trips cleanly through ProjectSerializer", "[sample-project]")
{
    const auto original = loadSampleProject();
    const ScopedTempFile tempMusika(".musika");

    const auto saveRes = storage::ProjectSerializer::saveProject(tempMusika.file(), original);
    INFO("saveProject error: " << saveRes.getErrorMessage().toStdString());
    REQUIRE(saveRes.wasOk());

    const auto savedJson = juce::JSON::parse(tempMusika.file().loadFileAsString());
    REQUIRE(savedJson.isObject());
    CHECK(static_cast<int>(savedJson.getProperty("schemaVersion", 0)) == octaform::patchSchemaVersion);

    engine::Project reloaded;
    const auto loadRes = storage::ProjectSerializer::loadProject(tempMusika.file(), reloaded);
    INFO("reloadProject error: " << loadRes.getErrorMessage().toStdString());
    REQUIRE(loadRes.wasOk());

    CHECK(reloaded == original);
}

TEST_CASE("Sample project Midnight Ballroom exports clean, balanced stereo WAV at 44.1 kHz", "[sample-project]")
{
    constexpr int kSampleRate = 44100;
    constexpr int kTotalBars = 100;
    constexpr double kExpectedBeats = 400.0;

    const auto project = loadSampleProject();
    const ScopedTempFile tempWav(".wav");

    const auto exportRes = storage::exportSong(project, tempWav.file(), kSampleRate);
    INFO("exportSong error: " << exportRes.getErrorMessage().toStdString());
    REQUIRE(exportRes.wasOk());

    const double expectedSeconds = kExpectedBeats * 60.0 / project.bpm;
    const auto expectedFrames = static_cast<juce::int64>(std::ceil(expectedSeconds * kSampleRate - 1.0e-7));
    const double framesPerBar = 4.0 * 60.0 / project.bpm * kSampleRate;

    std::int64_t totalFramesRead = 0;
    std::int64_t nonFiniteCount = 0;
    double overallPeak = 0.0;
    double diffSumSq = 0.0;
    std::vector<double> barSumSq(static_cast<std::size_t>(kTotalBars), 0.0);
    std::vector<std::int64_t> barFrames(static_cast<std::size_t>(kTotalBars), 0);

    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(
            wav.createReaderFor(tempWav.file().createInputStream().release(), true));
        REQUIRE(reader != nullptr);
        CHECK(reader->numChannels == 2);
        CHECK(reader->bitsPerSample == 24);
        CHECK(reader->sampleRate == Approx(static_cast<double>(kSampleRate)));
        CHECK(reader->lengthInSamples == expectedFrames);

        constexpr int kChunkFrames = 16384;
        juce::AudioBuffer<float> chunk(2, kChunkFrames);
        for (juce::int64 pos = 0; pos < reader->lengthInSamples;)
        {
            const int toRead = static_cast<int>(std::min<juce::int64>(kChunkFrames, reader->lengthInSamples - pos));
            REQUIRE(reader->read(&chunk, 0, toRead, pos, true, true));

            const float* left = chunk.getReadPointer(0);
            const float* right = chunk.getReadPointer(1);
            for (int i = 0; i < toRead; ++i)
            {
                const float l = left[i];
                const float r = right[i];
                if (!std::isfinite(l) || !std::isfinite(r))
                {
                    ++nonFiniteCount;
                    continue;
                }

                const double dl = static_cast<double>(l);
                const double dr = static_cast<double>(r);
                overallPeak = std::max(overallPeak, std::max(std::abs(dl), std::abs(dr)));
                const double diff = dl - dr;
                diffSumSq += diff * diff;

                const juce::int64 globalFrame = pos + i;
                const int barIdx = std::clamp(static_cast<int>(static_cast<double>(globalFrame) / framesPerBar),
                                              0, kTotalBars - 1);
                barSumSq[static_cast<std::size_t>(barIdx)] += 0.5 * (dl * dl + dr * dr);
                ++barFrames[static_cast<std::size_t>(barIdx)];
            }

            pos += toRead;
            totalFramesRead += toRead;
        }
    } // Close WAV file handle before ScopedTempFile cleanup

    REQUIRE(totalFramesRead == expectedFrames);

    const double stereoSepRms = std::sqrt(diffSumSq / static_cast<double>(std::max<std::int64_t>(1, totalFramesRead)));
    const double introRms = sectionRms(barSumSq, barFrames, 1, 4);
    const double headA1Rms = sectionRms(barSumSq, barFrames, 5, 16);
    const double headA2Rms = sectionRms(barSumSq, barFrames, 17, 28);
    const double bridgeRms = sectionRms(barSumSq, barFrames, 29, 44);
    const double tenorSoloRms = sectionRms(barSumSq, barFrames, 45, 56);
    const double mutedTptSoloRms = sectionRms(barSumSq, barFrames, 57, 68);
    const double shoutChorusRms = sectionRms(barSumSq, barFrames, 69, 80);
    const double codaFalse1Rms = sectionRms(barSumSq, barFrames, 81, 84);
    const double codaFalse2Rms = sectionRms(barSumSq, barFrames, 85, 88);
    const double codaPppRms = sectionRms(barSumSq, barFrames, 89, 92);
    const double finaleRms = sectionRms(barSumSq, barFrames, 94, 100);

    std::ostringstream metrics;
    metrics << std::fixed << std::setprecision(4)
            << "durationSec=" << (static_cast<double>(totalFramesRead) / kSampleRate)
            << " overallPeak=" << overallPeak
            << " stereoSepRms=" << stereoSepRms
            << " | Intro(1-4)=" << introRms
            << " HeadA1(5-16)=" << headA1Rms
            << " HeadA2(17-28)=" << headA2Rms
            << " Bridge(29-44)=" << bridgeRms
            << " TenorSolo(45-56)=" << tenorSoloRms
            << " MutedTptSolo(57-68)=" << mutedTptSoloRms
            << " ShoutChorus(69-80)=" << shoutChorusRms
            << " CodaFE1(81-84)=" << codaFalse1Rms
            << " CodaFE2(85-88)=" << codaFalse2Rms
            << " CodaPPP(89-92)=" << codaPppRms
            << " Finale(94-100)=" << finaleRms;
    INFO(metrics.str());

    CHECK(nonFiniteCount == 0);
    CHECK(overallPeak < 0.99);
    CHECK(overallPeak > 0.15);
    CHECK(stereoSepRms > 0.005);

    // Non-silent RMS across all 8 musical sections
    constexpr double kMinSectionRms = 0.01;
    CHECK(introRms > kMinSectionRms);
    CHECK(headA1Rms > kMinSectionRms);
    CHECK(headA2Rms > kMinSectionRms);
    CHECK(bridgeRms > kMinSectionRms);
    CHECK(tenorSoloRms > kMinSectionRms);
    CHECK(mutedTptSoloRms > kMinSectionRms);
    CHECK(shoutChorusRms > kMinSectionRms);
    CHECK(finaleRms > kMinSectionRms);

    // Verified Coda dynamic arc: mp -> pp -> ppp drop before explosive Grand Finale
    CHECK(codaFalse2Rms < codaFalse1Rms);
    CHECK(codaPppRms < codaFalse2Rms);
    CHECK(codaPppRms < shoutChorusRms * 0.5);
    CHECK(codaPppRms < finaleRms * 0.5);
}

#include "SampleProjectPerfDiag.h"
