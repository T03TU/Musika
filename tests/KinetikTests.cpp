// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "kinetik/Engine.h"
#include "kinetik/KitImporter.h"
#include "kinetik/Patch.h"
#include "kinetik/SampleBank.h"
#include "engine/Project.h"
#include "engine/Sequencer.h"
#include "plugins/HostedProcessor.h"
#include "storage/ProjectSerializer.h"
#include "storage/WavExport.h"
#include "ui/KinetikEditor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <set>
#include <string_view>
#include <vector>

namespace
{
using namespace musika;
using namespace musika::kinetik;
using Catch::Approx;

constexpr double kRate44 = 44100.0;
constexpr double kRate48 = 48000.0;

struct TempDirFixture
{
    juce::File dir;

    explicit TempDirFixture(const juce::String& prefix = "musika_kinetik_test_")
    {
        dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile(prefix + juce::Uuid().toString().removeCharacters("-"));
        REQUIRE(dir.createDirectory().wasOk());
    }

    ~TempDirFixture()
    {
        dir.deleteRecursively();
    }

    TempDirFixture(const TempDirFixture&) = delete;
    TempDirFixture& operator=(const TempDirFixture&) = delete;

    juce::File writeWav(const juce::String& relPath, double sampleRate = kRate48,
                        int numSamples = 1024, double freqHz = 120.0, int channels = 2) const
    {
        const juce::File file = dir.getChildFile(relPath);
        REQUIRE(file.getParentDirectory().createDirectory().wasOk());
        file.deleteFile();

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
        REQUIRE(stream != nullptr);
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wav.createWriterFor(stream.get(), sampleRate, static_cast<unsigned int>(channels), 16, {}, 0));
        REQUIRE(writer != nullptr);
        stream.release(); // owned by writer

        juce::AudioBuffer<float> buf(channels, numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            const double env = std::exp(-static_cast<double>(i) / std::max(1.0, numSamples * 0.35));
            const float s = static_cast<float>(0.6 * env * std::sin(2.0 * std::numbers::pi * freqHz * i / sampleRate));
            for (int ch = 0; ch < channels; ++ch)
                buf.setSample(ch, i, s);
        }
        REQUIRE(writer->writeFromAudioSampleBuffer(buf, 0, numSamples));
        return file;
    }

    juce::File writeTextFile(const juce::String& relPath, const juce::String& content = "placeholder") const
    {
        const juce::File file = dir.getChildFile(relPath);
        REQUIRE(file.getParentDirectory().createDirectory().wasOk());
        REQUIRE(file.replaceWithText(content));
        return file;
    }
};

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

double stereoPeak(const juce::AudioBuffer<float>& audio, int startSample = 0, int numSamples = -1)
{
    const int end = numSamples < 0 ? audio.getNumSamples() : std::min(audio.getNumSamples(), startSample + numSamples);
    double peak = 0.0;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const float* data = audio.getReadPointer(ch);
        for (int i = startSample; i < end; ++i)
            peak = std::max(peak, std::abs(static_cast<double>(data[i])));
    }
    return peak;
}

double monoRms(const juce::AudioBuffer<float>& audio, int startSample = 0, int numSamples = -1)
{
    const int end = numSamples < 0 ? audio.getNumSamples() : std::min(audio.getNumSamples(), startSample + numSamples);
    const int count = end - startSample;
    if (count <= 0)
        return 0.0;
    double sumSq = 0.0;
    for (int i = startSample; i < end; ++i)
    {
        const double m = 0.5 * (static_cast<double>(audio.getSample(0, i))
                                + static_cast<double>(audio.getSample(1, i)));
        sumSq += m * m;
    }
    return std::sqrt(sumSq / static_cast<double>(count));
}

void addKinetikChannel(engine::Project& project, std::shared_ptr<const Patch> patch, bool live = false,
                       double rate = kRate48)
{
    const int idx = project.addChannel("KINETIK", {}, nullptr);
    auto& channel = project.channels[static_cast<std::size_t>(idx)];
    channel.instrument.kind = engine::ProcessorKind::kinetik;
    channel.instrument.name = "KINETIK";
    channel.instrument.kinetikPatch = std::move(patch);
    if (live)
    {
        juce::String error;
        channel.instrument.runtime = plugins::HostedProcessor::create(channel.instrument, nullptr, rate, false, error);
        REQUIRE(channel.instrument.runtime != nullptr);
    }
}

juce::File findLocalDrumAssetsDir()
{
    juce::File dir = juce::File::getCurrentWorkingDirectory();
    for (int depth = 0; depth < 5; ++depth)
    {
        const juce::File candidate = dir.getChildFile("assets").getChildFile("drums");
        if (candidate.isDirectory())
            return candidate;
        const juce::File parent = dir.getParentDirectory();
        if (parent == dir)
            break;
        dir = parent;
    }
    return {};
}
} // namespace

TEST_CASE("KINETIK factory kits synthesize finite non-silent audio at 44.1 kHz and 48 kHz", "[kinetik]")
{
    CHECK(factoryKitCount == 3);
    CHECK(padsPerBank == 16);
    CHECK(bankCount == 2);
    CHECK(totalPads == 32);
    CHECK(factoryKitName(0) == "Kinetic Analog");
    CHECK(factoryKitName(1) == "Tight Punch");
    CHECK(factoryKitName(2) == "Deep Sub");

    // Verify bottom-to-top MPC key mapping labels
    constexpr std::array<const char*, padsPerBank> expectedKeys {
        "Z", "X", "C", "V",
        "A", "S", "D", "F",
        "Q", "W", "E", "R",
        "1", "2", "3", "4"
    };
    for (int i = 0; i < padsPerBank; ++i)
        CHECK(std::string_view(padKeyLabel(i)) == expectedKeys[static_cast<std::size_t>(i)]);

    for (const double rate : { kRate44, kRate48 })
    {
        Engine engine;
        engine.prepare(rate, 1024);

        for (int kit = 0; kit < factoryKitCount; ++kit)
        {
            const auto patch = compile(factoryPatch(kit));
            const auto audioSet = SampleBankCache::instance().loadAudioSet(*patch, rate);
            REQUIRE(audioSet != nullptr);
            engine.setAudioSet(audioSet);

            // Check every core Bank A pad (0..15)
            for (int padIdx = 0; padIdx < padsPerBank; ++padIdx)
            {
                const auto& pad = patch->pads[static_cast<std::size_t>(padIdx)];
                REQUIRE(audioSet->pads[static_cast<std::size_t>(padIdx)] != nullptr);

                engine.reset();
                const auto buf = renderBlock(engine, *patch, 4096,
                                             {{ static_cast<std::uint32_t>(kit * 100 + padIdx + 1),
                                                pad.midiNote, 0, 0.90f, 0.0f }},
                                             120.0, false, false);
                requireAllFinite(buf);
                CAPTURE(rate, kit, factoryKitName(kit).toStdString(), padIdx, pad.label.toStdString());
                CHECK(stereoPeak(buf) > 1e-3);
            }
        }
    }
}

TEST_CASE("KINETIK Patch sanitize, compile, and JSON codec handle edge cases", "[kinetik]")
{
    SECTION("sanitize clamps out-of-range and NaN/Inf fields")
    {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();

        Patch bad = factoryPatch(0);
        bad.activeBank = 99;
        bad.bus.gain = nan;
        bad.bus.pan = -5.0f;
        bad.bus.drive = inf;
        bad.bus.roomMix = 4.0f;
        bad.bus.limiterThresholdDb = 12.0f;
        bad.pads[0].gain = 99.0f;
        bad.pads[0].pan = nan;
        bad.pads[0].tuneSemitones = -100.0f;
        bad.pads[0].startNorm = 0.9f;
        bad.pads[0].endNorm = 0.2f;
        bad.pads[0].chokeGroup = 42;
        bad.pads[0].filterCutoffHz = 5.0f;
        bad.pads[0].filterReso = inf;
        bad.pads[0].selectedVariantIndex = 999;

        const Patch clean = sanitize(bad);
        CHECK(clean.activeBank >= 0);
        CHECK(clean.activeBank < bankCount);
        CHECK(std::isfinite(clean.bus.gain));
        CHECK(clean.bus.pan >= -1.0f);
        CHECK(std::isfinite(clean.bus.drive));
        CHECK(clean.bus.roomMix <= 0.8f);
        CHECK(clean.bus.limiterThresholdDb <= 0.0f);
        CHECK(clean.pads[0].gain <= 2.0f);
        CHECK(std::isfinite(clean.pads[0].pan));
        CHECK(clean.pads[0].tuneSemitones >= -24.0f);
        CHECK(clean.pads[0].endNorm > clean.pads[0].startNorm);
        CHECK(clean.pads[0].chokeGroup >= 0);
        CHECK(clean.pads[0].chokeGroup <= maxChokeGroups);
        CHECK(clean.pads[0].filterCutoffHz >= 20.0f);
        CHECK(std::isfinite(clean.pads[0].filterReso));
        CHECK(clean.pads[0].selectedVariantIndex == 0);
    }

    SECTION("compile bumps revision only when content changes and decode rejects non-objects")
    {
        const auto p1 = compile(factoryPatch(0));
        const auto p2 = compile(*p1, p1.get());
        CHECK(p2->revision == p1->revision);

        Patch mod = *p1;
        mod.bus.drive = 0.55f;
        const auto p3 = compile(mod, p1.get());
        CHECK(p3->revision > p1->revision);

        const auto roundTripped = decode(encode(mod));
        REQUIRE(roundTripped != nullptr);
        CHECK(*roundTripped == mod);

        CHECK(decode(juce::var {}) == nullptr);
        CHECK(decode(juce::var(123)) == nullptr);
        CHECK(decode(juce::var("bad")) == nullptr);
        CHECK(decode(juce::var(juce::Array<juce::var> {})) == nullptr);
    }
}

TEST_CASE("KINETIK KitImporter normalizes, categorizes, sorts, filters, and reassigns", "[kinetik]")
{
    SECTION("Generic vendor-prefixed filenames normalize to agnostic display names")
    {
        const juce::String n1 = normalizeSampleDisplayName("AcmeStudio - Pack Vol 1 - Kick 01 - C");
        CHECK_FALSE(n1.containsIgnoreCase("AcmeStudio"));
        CHECK_FALSE(n1.containsIgnoreCase("Pack Vol 1"));
        CHECK(n1.containsIgnoreCase("Kick 01"));

        const juce::String n2 = normalizeSampleDisplayName("Alpha x Beta - Snare Tight 02");
        CHECK_FALSE(n2.containsIgnoreCase("Alpha"));
        CHECK_FALSE(n2.containsIgnoreCase("Beta"));
        CHECK(n2.containsIgnoreCase("Snare Tight 02"));

        const juce::String n3 = normalizeSampleDisplayName("SoundLab_Vol2_808_Heavy_01_F#");
        CHECK(n3.containsIgnoreCase("808"));
        CHECK(extractNoteLabel(n3).isNotEmpty());
    }

    SECTION("Subfolder context resolves all core categories accurately")
    {
        TempDirFixture fx("kinetik_cat_");
        fx.writeWav("Kicks/Shot_01.wav", kRate48, 512, 80.0);
        fx.writeWav("808s/Boom_C.wav", kRate48, 1024, 55.0);
        fx.writeWav("Snares/Crack_01.wav", kRate48, 512, 220.0);
        fx.writeWav("Claps/Pop_01.wav", kRate48, 512, 340.0);
        fx.writeWav("Closed Hats/Tick_01.wav", kRate48, 512, 1200.0);
        fx.writeWav("Open Hats/Sizzle_01.wav", kRate48, 1024, 1400.0);
        fx.writeWav("Crashes/Splash_01.wav", kRate48, 1024, 900.0);
        fx.writeWav("Rides/Ping_01.wav", kRate48, 1024, 1100.0);
        fx.writeWav("Perc/Wood_01.wav", kRate48, 512, 480.0);
        fx.writeWav("FX/Sweep_01.wav", kRate48, 1024, 600.0);

        const ImportResult res = importKitFolder(fx.dir, 0);
        REQUIRE(res.ok);
        CHECK(res.scannedAudio == 10);
        CHECK(res.mappedVariants == 10);
        CHECK(res.issueCount == 0);

        auto findPadWithCustomFile = [&](PadCategory cat, const juce::String& substr) -> const PadSettings*
        {
            for (const auto& p : res.patch.pads)
            {
                if (p.category == cat && !p.isFallbackDefault)
                {
                    for (const auto& v : p.variants)
                    {
                        if (v.sourcePath.containsIgnoreCase(substr))
                            return &p;
                    }
                }
            }
            return nullptr;
        };

        CHECK(findPadWithCustomFile(PadCategory::kick, "Shot_01") != nullptr);
        CHECK(findPadWithCustomFile(PadCategory::sub808, "Boom_C") != nullptr);
        CHECK(findPadWithCustomFile(PadCategory::snare, "Crack_01") != nullptr);
        CHECK(findPadWithCustomFile(PadCategory::clap, "Pop_01") != nullptr);
        CHECK(findPadWithCustomFile(PadCategory::closedHat, "Tick_01") != nullptr);
        CHECK(findPadWithCustomFile(PadCategory::openHat, "Sizzle_01") != nullptr);
        CHECK(findPadWithCustomFile(PadCategory::crash, "Splash_01") != nullptr);
        CHECK(findPadWithCustomFile(PadCategory::ride, "Ping_01") != nullptr);
        CHECK(findPadWithCustomFile(PadCategory::perc, "Wood_01") != nullptr);
        CHECK(findPadWithCustomFile(PadCategory::fx, "Sweep_01") != nullptr);
    }

    SECTION("Variants sort in natural numeric order (1, 2, ..., 10)")
    {
        TempDirFixture fx("kinetik_sort_");
        for (int i : { 10, 2, 1, 9, 3, 7, 4, 8, 6, 5 })
            fx.writeWav("Kicks/Kick_" + juce::String(i) + ".wav", kRate48, 256, 70.0 + i);

        const ImportResult res = importKitFolder(fx.dir, 0);
        REQUIRE(res.ok);
        const auto& kickPad = res.patch.pads[0];
        REQUIRE(kickPad.variants.size() == 10);
        CHECK_FALSE(kickPad.isFallbackDefault);
        for (int i = 0; i < 10; ++i)
        {
            const juce::String expectedSuffix = "Kick " + juce::String(i + 1);
            CHECK(kickPad.variants[static_cast<std::size_t>(i)].displayName == expectedSuffix);
        }
        CHECK(naturalCompareStrings("Kick 2", "Kick 10") < 0);
        CHECK(naturalCompareStrings("Kick 10", "Kick 2") > 0);
    }

    SECTION("Loops, BPM tags, MIDI, OS metadata, and non-audio files are skipped")
    {
        TempDirFixture fx("kinetik_skip_");
        fx.writeWav("One Shots/Kick_01.wav", kRate48, 512, 80.0);
        fx.writeWav("One Shots/Kick_Loop_120.wav", kRate48, 512, 80.0);
        fx.writeWav("One Shots/Snare_140bpm.wav", kRate48, 512, 180.0);
        fx.writeWav("One Shots/Perc_BPM_95.wav", kRate48, 512, 400.0);
        fx.writeWav("Loops/Top_01.wav", kRate48, 512, 1000.0);
        fx.writeTextFile("One Shots/Pattern.mid", "MThd");
        fx.writeTextFile(".DS_Store", "meta");
        fx.writeTextFile("Thumbs.db", "meta");
        fx.writeTextFile("One Shots/._Kick_01.wav", "appledouble");
        fx.writeTextFile("ReadMe.txt", "notes");
        fx.writeTextFile("Cover.png", "png");

        const ImportResult res = importKitFolder(fx.dir, 0);
        REQUIRE(res.ok);
        CHECK(res.mappedVariants == 1);
        CHECK(res.skippedLoops >= 4);
        CHECK(res.skippedMeta >= 3);

        for (const auto& pad : res.patch.pads)
        {
            for (const auto& v : pad.variants)
            {
                const juce::String sp = v.sourcePath.toLowerCase();
                CHECK_FALSE(sp.contains("loop"));
                CHECK_FALSE(sp.contains("bpm"));
                CHECK_FALSE(sp.endsWith(".mid"));
                CHECK_FALSE(sp.endsWith(".ds_store"));
                CHECK_FALSE(sp.endsWith(".txt"));
                CHECK_FALSE(sp.endsWith(".png"));
            }
        }
    }

    SECTION("Ambiguous/unrecognized items are flagged, missing core pads fall back, and reassignIssueToPad works")
    {
        TempDirFixture fx("kinetik_issues_");
        fx.writeWav("Kick_01.wav", kRate48, 512, 80.0);
        fx.writeWav("Mystery_Texture_01.wav", kRate48, 512, 300.0);
        fx.writeWav("Kick Snare Hit.wav", kRate48, 512, 190.0);

        ImportResult res = importKitFolder(fx.dir, 1);
        REQUIRE(res.ok);
        REQUIRE(res.patch.unmappedItems.size() == 2);
        CHECK(res.missingCorePads > 0);

        // Kick pad mapped from custom file; Snare pad should remain a built-in fallback
        CHECK_FALSE(res.patch.pads[0].isFallbackDefault);
        CHECK(res.patch.pads[1].isFallbackDefault);
        CHECK(res.patch.pads[1].activeVariant() != nullptr);
        CHECK(res.patch.pads[1].activeVariant()->builtinId.startsWith("builtin:"));

        std::size_t unrecIdx = 0;
        std::size_t ambigIdx = 0;
        bool sawUnrec = false;
        bool sawAmbig = false;
        for (std::size_t i = 0; i < res.patch.unmappedItems.size(); ++i)
        {
            const auto& iss = res.patch.unmappedItems[i];
            if (iss.displayName.containsIgnoreCase("Mystery"))
            {
                sawUnrec = true;
                unrecIdx = i;
                CHECK(iss.inferredCategory == PadCategory::custom);
                CHECK(iss.reason.isNotEmpty());
            }
            else if (iss.displayName.containsIgnoreCase("Kick Snare"))
            {
                sawAmbig = true;
                ambigIdx = i;
                CHECK(iss.candidateCategories.size() >= 2);
                CHECK(iss.reason.containsIgnoreCase("multiple"));
            }
        }
        REQUIRE(sawUnrec);
        REQUIRE(sawAmbig);

        // Reassign unrecognized item onto Snare pad (index 1)
        const std::size_t prevVariants = res.patch.pads[1].variants.size();
        REQUIRE(reassignIssueToPad(res.patch, unrecIdx, 1));
        CHECK(res.patch.unmappedItems[unrecIdx].assignedPadIndex == 1);
        CHECK(res.patch.pads[1].variants.size() == prevVariants + 1);
        CHECK(res.patch.pads[1].selectedVariantIndex == static_cast<int>(prevVariants));
        CHECK_FALSE(res.patch.pads[1].isFallbackDefault);
        CHECK(res.patch.pads[1].activeVariant()->displayName.containsIgnoreCase("Mystery"));

        // Mark ambiguous item as ignored (-1)
        REQUIRE(reassignIssueToPad(res.patch, ambigIdx, -1));
        CHECK(res.patch.unmappedItems[ambigIdx].assignedPadIndex == -1);
    }
}

TEST_CASE("KINETIK optional local pack smoke test when assets/drums exists", "[kinetik][localpack]")
{
    const juce::File root = findLocalDrumAssetsDir();
    if (!root.isDirectory())
    {
        SUCCEED("assets/drums not present in this environment; skipping optional local-pack smoke test.");
        return;
    }

    const auto subfolders = root.findChildFiles(juce::File::findDirectories, false);
    if (subfolders.isEmpty())
    {
        SUCCEED("assets/drums contains no kit subfolders; nothing to scan.");
        return;
    }

    for (const auto& kitDir : subfolders)
    {
        const ImportResult res = importKitFolder(kitDir, 0);
        CAPTURE(kitDir.getFileName().toStdString(), res.scannedAudio, res.mappedVariants, res.skippedLoops, res.skippedMeta);
        CHECK(res.ok);

        for (const auto& pad : res.patch.pads)
        {
            for (const auto& v : pad.variants)
            {
                if (v.sourcePath.isEmpty())
                    continue;
                const juce::File f(v.sourcePath);
                CHECK(isSupportedAudioFile(f));
                CHECK_FALSE(isMetaOrLoopPath(f, kitDir));
                CHECK_FALSE(v.sourcePath.endsWithIgnoreCase(".mid"));
                CHECK_FALSE(v.sourcePath.endsWithIgnoreCase(".ds_store"));
            }
        }
    }
}

TEST_CASE("KINETIK SampleBankCache shares DecodedSample pointers across loads", "[kinetik]")
{
    auto& cache = SampleBankCache::instance();

    SECTION("Factory kit loads share identical DecodedSample pointers with zero duplicate RAM")
    {
        const Patch patch = factoryPatch(0);
        const auto setA = cache.loadAudioSet(patch, kRate48);
        REQUIRE(setA != nullptr);
        const std::size_t countAfterFirst = cache.cachedCount();
        const std::size_t bytesAfterFirst = cache.cachedBytes();

        const auto setB = cache.loadAudioSet(patch, kRate48);
        REQUIRE(setB != nullptr);
        CHECK(cache.cachedCount() == countAfterFirst);
        CHECK(cache.cachedBytes() == bytesAfterFirst);

        for (int i = 0; i < totalPads; ++i)
        {
            REQUIRE(setA->pads[static_cast<std::size_t>(i)] != nullptr);
            CHECK(setA->pads[static_cast<std::size_t>(i)].get() == setB->pads[static_cast<std::size_t>(i)].get());
        }

        Engine eng;
        eng.prepare(kRate48, 512);
        eng.setAudioSet(setA);
        CHECK(eng.telemetry().sampleMemoryBytes.load() == setA->totalBytes());
        CHECK(setA->totalBytes() > 0);
    }

    SECTION("Custom WAV pack loads share identical DecodedSample pointers")
    {
        TempDirFixture fx("kinetik_share_");
        fx.writeWav("Kicks/Kick_01.wav", kRate48, 1024, 70.0);
        fx.writeWav("Snares/Snare_01.wav", kRate48, 1024, 210.0);

        const ImportResult imp = importKitFolder(fx.dir, 0);
        REQUIRE(imp.ok);

        const auto set1 = cache.loadAudioSet(imp.patch, kRate48);
        REQUIRE(set1 != nullptr);
        const std::size_t bytes1 = cache.cachedBytes();

        const auto set2 = cache.loadAudioSet(imp.patch, kRate48);
        REQUIRE(set2 != nullptr);
        CHECK(cache.cachedBytes() == bytes1);

        CHECK(set1->pads[0].get() == set2->pads[0].get());
        CHECK(set1->pads[1].get() == set2->pads[1].get());
    }

    cache.evictUnused();
}

TEST_CASE("KINETIK Engine enforces choke groups, 64-voice stress limits, fast path, and telemetry", "[kinetik]")
{
    auto patchPtr = compile(factoryPatch(0));
    const auto audioSet = SampleBankCache::instance().loadAudioSet(*patchPtr, kRate48);
    REQUIRE(audioSet != nullptr);

    SECTION("CH1 (Closed HH chokes Open HH) and CH2 (808 mono self-choke) fade smoothly")
    {
        // CH1: pad 4 = Closed HH (MIDI 40), pad 5 = Open HH (MIDI 41)
        const int openNote = patchPtr->pads[5].midiNote;
        const int closedNote = patchPtr->pads[4].midiNote;
        REQUIRE(patchPtr->pads[4].chokeGroup == 1);
        REQUIRE(patchPtr->pads[5].chokeGroup == 1);

        Engine freeEng;
        Engine chokeEng;
        freeEng.prepare(kRate48, 1024);
        chokeEng.prepare(kRate48, 1024);
        freeEng.setAudioSet(audioSet);
        chokeEng.setAudioSet(audioSet);

        renderBlock(freeEng, *patchPtr, 1200, {{ 1, openNote, 0, 0.95f, 0.0f }});
        renderBlock(chokeEng, *patchPtr, 1200, {{ 1, openNote, 0, 0.95f, 0.0f }});

        const auto freeTail = renderBlock(freeEng, *patchPtr, 4800);
        // Trigger Closed HH softly so attenuation of the Open HH tail is isolated
        const auto chokedTail = renderBlock(chokeEng, *patchPtr, 4800, {{ 2, closedNote, 0, 0.02f, 0.0f }});
        requireAllFinite(freeTail);
        requireAllFinite(chokedTail);
        CHECK(chokeEng.telemetry().lastChokeGroup.load() == 1);
        CHECK(stereoPeak(chokedTail) <= 1.05);
        CHECK(monoRms(chokedTail, 1200, 2400) < monoRms(freeTail, 1200, 2400) * 0.35);

        // CH2: pad 3 = 808 Sub (mono self-choke)
        // Use full velocity sensitivity and dry bus so the soft retrigger isolates the choked tail.
        Patch subPatch = *patchPtr;
        subPatch.bus.roomMix = 0.0f;
        subPatch.pads[3].velocitySensitivity = 1.0f;
        const int subNote = subPatch.pads[3].midiNote;
        REQUIRE(subPatch.pads[3].chokeGroup == 2);

        Engine freeSub;
        Engine chokeSub;
        freeSub.prepare(kRate48, 1024);
        chokeSub.prepare(kRate48, 1024);
        freeSub.setAudioSet(audioSet);
        chokeSub.setAudioSet(audioSet);

        renderBlock(freeSub, subPatch, 2048, {{ 10, subNote, 0, 0.95f, 0.0f }});
        renderBlock(chokeSub, subPatch, 2048, {{ 10, subNote, 0, 0.95f, 0.0f }});

        const auto freeSubTail = renderBlock(freeSub, subPatch, 4800);
        const auto chokedSubTail = renderBlock(chokeSub, subPatch, 4800, {{ 11, subNote, 0, 0.02f, 0.0f }});
        requireAllFinite(freeSubTail);
        requireAllFinite(chokedSubTail);
        CHECK(chokeSub.telemetry().lastChokeGroup.load() == 2);
        CHECK(stereoPeak(chokedSubTail) <= 1.05);
        CHECK(monoRms(chokedSubTail, 800, 2400) < monoRms(freeSubTail, 800, 2400) * 0.25);
    }

    SECTION("128 simultaneous + rapid 32nd-note bursts across 600 blocks stay bounded and fast")
    {
        Engine engine;
        engine.prepare(kRate48, 512);
        engine.setAudioSet(audioSet);

        juce::AudioBuffer<float> block(2, 512);
        std::vector<NoteEvent> blast;
        blast.reserve(128);
        for (int i = 0; i < 128; ++i)
        {
            const int padIdx = i % totalPads;
            blast.push_back({ static_cast<std::uint32_t>(i + 1),
                              patchPtr->pads[static_cast<std::size_t>(padIdx)].midiNote,
                              (i % 4) * 32, 0.92f, 0.0f });
        }

        const auto t0 = std::chrono::steady_clock::now();
        engine.render(block.getWritePointer(0), block.getWritePointer(1), 512, 120.0, *patchPtr, false, blast, false);
        requireAllFinite(block);
        CHECK(engine.telemetry().activeVoices.load() <= maxVoices);
        CHECK(engine.telemetry().voicesStolen.load() > 0);
        double maxPeak = stereoPeak(block);

        std::uint32_t nextId = 200;
        for (int b = 0; b < 600; ++b)
        {
            std::vector<NoteEvent> burst;
            if (b % 3 == 0)
            {
                // Rapid 32nd-note style bursts across multiple pads
                for (int k = 0; k < 6; ++k)
                {
                    const int padIdx = (b + k * 3) % totalPads;
                    burst.push_back({ nextId++,
                                      patchPtr->pads[static_cast<std::size_t>(padIdx)].midiNote,
                                      k * 48, 0.88f, 0.0f });
                }
            }
            engine.render(block.getWritePointer(0), block.getWritePointer(1), 512, 120.0, *patchPtr, false, burst, false);
            requireAllFinite(block);
            maxPeak = std::max(maxPeak, stereoPeak(block));
            CHECK(engine.telemetry().activeVoices.load() <= maxVoices);
        }

        const double elapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        CAPTURE(elapsedMs, maxPeak, engine.telemetry().voicesStolen.load());
        // Limiter enabled: peak remains tightly bounded
        CHECK(maxPeak <= 1.25);
        CHECK(engine.telemetry().peakVoices.load() <= maxVoices);
        CHECK(engine.telemetry().voicesStolen.load() > 0);
        CHECK(engine.telemetry().renderCpuMicros.load() > 0);
        // 600 blocks * 512 @ 48 kHz = 6.4s audio; stay well inside real-time budget even in Debug
        CHECK(elapsedMs < 6400.0);
    }

    SECTION("Silent-block fast path, sounding/tail transitions, ScopeRingBuffer, and Telemetry")
    {
        Engine engine;
        engine.prepare(kRate48, 512);
        engine.setAudioSet(audioSet);

        CHECK_FALSE(engine.sounding());
        const auto silent = renderBlock(engine, *patchPtr, 512);
        CHECK(stereoPeak(silent) == 0.0);
        CHECK_FALSE(engine.sounding());
        CHECK(engine.telemetry().activeVoices.load() == 0);

        const auto hit = renderBlock(engine, *patchPtr, 512, {{ 1, patchPtr->pads[0].midiNote, 0, 0.90f, 0.0f }});
        requireAllFinite(hit);
        CHECK(engine.sounding());
        CHECK(engine.telemetry().lastTriggeredPad.load() == 0);
        CHECK(engine.telemetry().peakLeft.load() > 0.0f);
        CHECK(engine.telemetry().padLevels[0].load() > 0.0f);

        std::array<float, 256> scopeL {};
        std::array<float, 256> scopeR {};
        const int copied = engine.scope().copyLatest(scopeL.data(), scopeR.data(), 256);
        REQUIRE(copied == 256);
        for (int i = 0; i < copied; ++i)
        {
            CHECK(std::isfinite(scopeL[static_cast<std::size_t>(i)]));
            CHECK(std::isfinite(scopeR[static_cast<std::size_t>(i)]));
        }

        // Panic immediately silences engine (including tone filter and glue comp state)
        Patch fxPatch = *patchPtr;
        fxPatch.bus.toneTilt = -0.8f;
        fxPatch.bus.glueComp = 0.9f;
        renderBlock(engine, fxPatch, 512, {{ 2, fxPatch.pads[0].midiNote, 0, 0.95f, 0.0f }});
        const auto panicked = renderBlock(engine, fxPatch, 256, {}, 120.0, false, true);
        CHECK(stereoPeak(panicked) == 0.0);
        const auto postPanicSilence = renderBlock(engine, fxPatch, 256);
        CHECK(stereoPeak(postPanicSilence) == 0.0);
        CHECK_FALSE(engine.sounding());

        // HostedProcessor tail transition check
        engine::Project project;
        addKinetikChannel(project, patchPtr, true, kRate48);
        auto& rt = *project.channels[0].instrument.runtime;
        rt.prepare(kRate48);
        juce::AudioBuffer<float> procBuf(2, 512);
        procBuf.clear();
        rt.process(procBuf.getWritePointer(0), procBuf.getWritePointer(1), 512,
                   kRate48, 120.0, 0.0, true, project.channels[0].instrument, true);
        CHECK_FALSE(rt.hasKinetikTail());

        CHECK_FALSE(rt.beginMidi(false));
        rt.note(patchPtr->pads[0].midiNote, 0.92f, 0, 42);
        procBuf.clear();
        rt.process(procBuf.getWritePointer(0), procBuf.getWritePointer(1), 512,
                   kRate48, 120.0, 0.0, true, project.channels[0].instrument, true);
        requireAllFinite(procBuf);
        CHECK(stereoPeak(procBuf) > 1e-3);
        CHECK(rt.hasKinetikTail());

        REQUIRE(rt.beginMidi(true));
        procBuf.clear();
        rt.process(procBuf.getWritePointer(0), procBuf.getWritePointer(1), 512,
                   kRate48, 120.0, 0.0, true, project.channels[0].instrument, true);
        CHECK_FALSE(rt.hasKinetikTail());
    }
}

TEST_CASE("KINETIK ProjectSerializer schema versioning and full round-trip", "[kinetik]")
{
    SECTION("Projects without KINETIK save at schemaVersion <= 13")
    {
        engine::Project plain;
        plain.addChannel("Sampler", {}, nullptr);
        const juce::TemporaryFile file(".musika");
        REQUIRE(storage::ProjectSerializer::saveProject(file.getFile(), plain).wasOk());
        const auto json = juce::JSON::parse(file.getFile().loadFileAsString());
        REQUIRE(json.isObject());
        CHECK(static_cast<int>(json.getProperty("schemaVersion", 0)) <= 13);
    }

    SECTION("Projects with KINETIK save schemaVersion 14 and round-trip all fields")
    {
        TempDirFixture fx("kinetik_ser_");
        fx.writeWav("Kicks/Kick_1.wav", kRate48, 512, 70.0);
        fx.writeWav("Kicks/Kick_2.wav", kRate48, 512, 85.0);
        fx.writeWav("Odd_Item_99.wav", kRate48, 512, 330.0);

        ImportResult imp = importKitFolder(fx.dir, 2);
        REQUIRE(imp.ok);
        Patch p = imp.patch;
        p.activeBank = 1;
        p.velocityCurve = VelocityCurve::hard;
        p.pads[0].selectedVariantIndex = 1;
        p.pads[0].gain = 1.25f;
        p.pads[0].pan = -0.35f;
        p.pads[0].tuneSemitones = 3.5f;
        p.pads[0].fineCents = -18.0f;
        p.pads[0].startNorm = 0.05f;
        p.pads[0].endNorm = 0.88f;
        p.pads[0].reverse = true;
        p.pads[0].attackMs = 4.5f;
        p.pads[0].holdMs = 12.0f;
        p.pads[0].decayMs = 310.0f;
        p.pads[0].sustain = 0.25f;
        p.pads[0].releaseMs = 90.0f;
        p.pads[0].oneShot = false;
        p.pads[0].filterEnabled = true;
        p.pads[0].filterType = FilterType::bandPass;
        p.pads[0].filterCutoffHz = 2400.0f;
        p.pads[0].filterReso = 0.42f;
        p.pads[0].drive = 0.31f;
        p.pads[0].velocitySensitivity = 0.65f;
        p.pads[0].muted = true;
        p.pads[0].solo = false;
        p.bus.gain = 0.77f;
        p.bus.pan = 0.15f;
        p.bus.drive = 0.38f;
        p.bus.toneTilt = -0.22f;
        p.bus.glueComp = 0.44f;
        p.bus.roomMix = 0.29f;
        p.bus.limiterEnabled = false;
        p.bus.limiterThresholdDb = -6.5f;

        engine::Project project;
        addKinetikChannel(project, compile(p));

        const juce::TemporaryFile file(".musika");
        REQUIRE(storage::ProjectSerializer::saveProject(file.getFile(), project).wasOk());

        auto json = juce::JSON::parse(file.getFile().loadFileAsString());
        REQUIRE(json.isObject());
        CHECK(static_cast<int>(json.getProperty("schemaVersion", 0)) == 14);

        engine::Project loaded;
        REQUIRE(storage::ProjectSerializer::loadProject(file.getFile(), loaded).wasOk());
        REQUIRE(loaded.channels.size() == 1);
        REQUIRE(loaded.channels[0].instrument.kinetikPatch != nullptr);
        const auto& lp = *loaded.channels[0].instrument.kinetikPatch;
        CHECK(lp.kitName == p.kitName);
        CHECK(lp.sourceFolder == p.sourceFolder);
        CHECK(lp.isCustomPack == p.isCustomPack);
        CHECK(lp.activeBank == p.activeBank);
        CHECK(lp.velocityCurve == p.velocityCurve);
        CHECK(lp.pads[0].variants == p.pads[0].variants);
        CHECK(lp.pads[0].selectedVariantIndex == 1);
        CHECK(lp.pads[0] == p.pads[0]);
        CHECK(lp.bus == p.bus);
        CHECK(lp.unmappedItems == p.unmappedItems);
        CHECK(loaded == project);

        // Corrupt kinetikPatch must fail load without overwriting loaded project
        const auto channels = json.getProperty("channels", {});
        REQUIRE(channels.isArray());
        auto* firstInstr = (*channels.getArray())[0].getProperty("instrument", {}).getDynamicObject();
        REQUIRE(firstInstr != nullptr);
        firstInstr->setProperty("kinetikPatch", "corrupted-payload");
        REQUIRE(file.getFile().replaceWithText(juce::JSON::toString(json)));

        const engine::Project before = loaded;
        CHECK(storage::ProjectSerializer::loadProject(file.getFile(), loaded).failed());
        CHECK(loaded == before);
    }
}

TEST_CASE("KINETIK offline WavExport renders 2-bar stereo WAV at 44.1 kHz and 48 kHz", "[kinetik]")
{
    juce::ScopedJuceInitialiser_GUI juce;

    for (const int rate : { 44100, 48000 })
    {
        engine::Project project;
        project.bpm = 120.0;
        const auto patch = compile(factoryPatch(0));
        addKinetikChannel(project, patch, true, static_cast<double>(rate));

        // 2-bar beat pattern: kick, snare, closed hat, 808 sub
        auto& pat = project.patterns.front().data;
        for (int beat = 0; beat < 4; ++beat)
        {
            const int start = beat * engine::ticksPerBeat;
            pat.addNote(0, { patch->pads[0].midiNote, start, engine::ticksPerStep, 0.92f, 0.0f });
            pat.addNote(0, { patch->pads[4].midiNote, start + engine::ticksPerBeat / 2, engine::ticksPerStep, 0.72f, 0.0f });
            if (beat == 1 || beat == 3)
                pat.addNote(0, { patch->pads[1].midiNote, start, engine::ticksPerStep, 0.88f, 0.0f });
        }
        pat.addNote(0, { patch->pads[3].midiNote, 0, engine::ticksPerBeat * 2, 0.85f, 0.0f });

        // Place 2 consecutive 1-bar clips (2 bars @ 120 BPM = 4.0 seconds)
        project.clips.push_back({ 1, 0, 0, 1 });
        project.clips.push_back({ 2, 0, engine::ticksPerBar, 1 });

        const juce::TemporaryFile wavFile(".wav");
        REQUIRE(storage::exportSong(project, wavFile.getFile(), rate).wasOk());

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(
            wav.createReaderFor(wavFile.getFile().createInputStream().release(), true));
        REQUIRE(reader != nullptr);
        CHECK(reader->sampleRate == Approx(static_cast<double>(rate)));
        CHECK(reader->numChannels == 2);
        CHECK(reader->bitsPerSample == 24);
        CHECK(reader->lengthInSamples == static_cast<juce::int64>(rate) * 4);

        const int readFrames = static_cast<int>(reader->lengthInSamples);
        juce::AudioBuffer<float> exported(2, readFrames);
        REQUIRE(reader->read(&exported, 0, readFrames, 0, true, true));
        requireAllFinite(exported);
        CAPTURE(rate);
        CHECK(stereoPeak(exported) > 0.05);
        CHECK(monoRms(exported) > 0.005);
    }
}

TEST_CASE("KinetikEditor UI, telemetry tiers, banner, variants, banks, and keyboard cleanup", "[kinetik]")
{
    juce::ScopedJuceInitialiser_GUI gui;

    EngineTelemetry telemetry;
    telemetry.activeVoices.store(10);
    telemetry.sampleMemoryBytes.store(4ull * 1024ull * 1024ull);

    double mockLoad = 0.45;
    std::size_t mockResident = 180ull * 1024ull * 1024ull;
    std::size_t mockSample = 4ull * 1024ull * 1024ull;

    // Build a custom patch with 1 unmapped item and 2 variants on Pad 0
    Patch custom = factoryPatch(0);
    custom.isCustomPack = true;
    custom.kitName = "Test Pack";
    custom.sourceFolder = "test_pack";
    custom.pads[0].variants.push_back({ "Kick Alt 2", "", "builtin:punch:kick", "", PadCategory::kick, MatchConfidence::high });
    custom.unmappedItems.push_back({ "mystery.wav", "Mystery", PadCategory::custom, "No matching drum category token", -1, {} });

    int editCount = 0;
    std::shared_ptr<const Patch> lastEdited;
    std::vector<std::pair<int, int>> previewLog;

    ui::KinetikEditor editor(compile(custom), kRate48);
    editor.readTelemetry = [&]() -> const EngineTelemetry* { return &telemetry; };
    editor.readPerformance = [&]() -> ui::KinetikEditor::Performance
    {
        return { mockLoad, mockResident, mockSample };
    };
    editor.onEdit = [&](std::shared_ptr<const Patch> p, bool /*commit*/)
    {
        ++editCount;
        lastEdited = std::move(p);
    };
    editor.onPreview = [&](int pitch, int velocity)
    {
        previewLog.emplace_back(pitch, velocity);
    };

    editor.setSize(1280, 820);
    editor.resized();

    auto findPerfLabel = [&]() -> juce::Label*
    {
        for (auto* child : editor.getChildren())
            if (auto* l = dynamic_cast<juce::Label*>(child); l && l->getText().startsWith("CPU "))
                return l;
        return nullptr;
    };

    auto findBannerLabel = [&]() -> juce::Label*
    {
        std::vector<juce::Label*> labels;
        const auto walk = [&](auto&& self, juce::Component& c) -> void
        {
            if (auto* l = dynamic_cast<juce::Label*>(&c))
                labels.push_back(l);
            for (auto* ch : c.getChildren())
                self(self, *ch);
        };
        walk(walk, editor);
        for (auto* l : labels)
            if (l->getText().startsWith("Kit import note:"))
                return l;
        return nullptr;
    };

    // 1. CPU/RAM/Voices pill color tiers (neutral < 70%, amber >= 70%, coral >= 90%)
    editor.refreshTelemetryNow();
    juce::Label* perfLabel = findPerfLabel();
    REQUIRE(perfLabel != nullptr);
    CHECK(perfLabel->getText().contains("45%"));
    CHECK(perfLabel->getText().contains("180 MB"));
    CHECK(perfLabel->getText().contains("10v"));
    const juce::Colour neutralCol = perfLabel->findColour(juce::Label::textColourId);

    mockLoad = 0.74;
    telemetry.activeVoices.store(18);
    editor.refreshTelemetryNow();
    CHECK(perfLabel->getText().contains("74%"));
    CHECK(perfLabel->getText().contains("18v"));
    const juce::Colour amberCol = perfLabel->findColour(juce::Label::textColourId);
    CHECK(amberCol != neutralCol);

    mockLoad = 0.94;
    telemetry.activeVoices.store(52);
    editor.refreshTelemetryNow();
    CHECK(perfLabel->getText().contains("94%"));
    CHECK(perfLabel->getText().contains("52v"));
    const juce::Colour coralCol = perfLabel->findColour(juce::Label::textColourId);
    CHECK(coralCol != amberCol);
    CHECK(coralCol != neutralCol);

    // 2. Warning banner shows for unmapped items and hides when clean
    juce::Label* bannerLbl = findBannerLabel();
    REQUIRE(bannerLbl != nullptr);
    REQUIRE(bannerLbl->getParentComponent() != nullptr);
    CHECK(bannerLbl->getParentComponent()->isVisible());
    CHECK(bannerLbl->getText().contains("1 unmapped"));

    // Resolve issue and push clean patch -> banner hides
    Patch resolved = custom;
    resolved.unmappedItems[0].assignedPadIndex = 1;
    editor.setPatch(compile(resolved));
    CHECK_FALSE(bannerLbl->getParentComponent()->isVisible());

    // Restore custom patch with 2 variants on Pad 0
    editor.setPatch(compile(custom));
    REQUIRE(bannerLbl->getParentComponent()->isVisible());

    // 3. Variant ComboBox selection updates selectedVariantIndex and triggers onEdit
    std::vector<juce::ComboBox*> variantCombos;
    const auto collectCombos = [&](auto&& self, juce::Component& c) -> void
    {
        if (auto* cb = dynamic_cast<juce::ComboBox*>(&c);
            cb && cb->getComponentID() == "variant" && cb->getParentComponent() != nullptr
            && cb->getParentComponent()->isVisible())
            variantCombos.push_back(cb);
        for (auto* ch : c.getChildren())
            self(self, *ch);
    };
    collectCombos(collectCombos, editor);
    REQUIRE(variantCombos.size() >= padsPerBank);
    REQUIRE(variantCombos[0]->getNumItems() >= 2);
    const int editsBefore = editCount;
    variantCombos[0]->setSelectedId(2, juce::sendNotificationSync);
    CHECK(editor.currentPatch().pads[0].selectedVariantIndex == 1);
    CHECK(editCount > editsBefore);
    REQUIRE(lastEdited != nullptr);
    CHECK(lastEdited->pads[0].selectedVariantIndex == 1);

    // 4. Switching Bank A <-> Bank B changes activeBank, quick-strip pad label, and QWERTY key pitch
    auto findQuickStripLabel = [&]() -> juce::Label*
    {
        std::vector<juce::Label*> labels;
        const auto walk = [&](auto&& self, juce::Component& c) -> void
        {
            if (auto* l = dynamic_cast<juce::Label*>(&c); l && l->getText().startsWith("Pad "))
                labels.push_back(l);
            for (auto* ch : c.getChildren())
                self(self, *ch);
        };
        walk(walk, editor);
        return labels.empty() ? nullptr : labels.front();
    };

    CHECK(editor.activeBank() == 0);
    juce::Label* qsLabel = findQuickStripLabel();
    REQUIRE(qsLabel != nullptr);
    CHECK(qsLabel->getText().contains("(A)"));
    CHECK(qsLabel->getText().contains("Kick"));
    std::vector<juce::TextButton*> buttons;
    const auto collectBtns = [&](auto&& self, juce::Component& c) -> void
    {
        if (auto* b = dynamic_cast<juce::TextButton*>(&c))
            buttons.push_back(b);
        for (auto* ch : c.getChildren())
            self(self, *ch);
    };
    collectBtns(collectBtns, editor);

    juce::TextButton* bankBBtn = nullptr;
    juce::TextButton* bankABtn = nullptr;
    for (auto* b : buttons)
    {
        if (b->getButtonText() == "Bank B") bankBBtn = b;
        if (b->getButtonText() == "Bank A") bankABtn = b;
    }
    REQUIRE(bankABtn != nullptr);
    REQUIRE(bankBBtn != nullptr);

    // Press 'z' in Bank A -> triggers Pad 0 MIDI note (36)
    previewLog.clear();
    CHECK(editor.keyPressed(juce::KeyPress('z')));
    REQUIRE(previewLog.size() == 1);
    CHECK(previewLog[0].first == custom.pads[0].midiNote);
    CHECK(previewLog[0].second > 0);
    editor.releaseKeys();
    REQUIRE(previewLog.size() == 2);
    CHECK(previewLog[1].first == custom.pads[0].midiNote);
    CHECK(previewLog[1].second == 0);

    // Switch to Bank B via button callback (triggerClick() is async in headless JUCE)
    if (bankBBtn->onClick)
        bankBBtn->onClick();
    CHECK(editor.activeBank() == 1);
    CHECK(qsLabel->getText().contains("(B)"));
    CHECK(qsLabel->getText().contains("Tom Low"));
    previewLog.clear();
    CHECK(editor.keyPressed(juce::KeyPress('z')));
    CHECK(editor.keyPressed(juce::KeyPress('a')));
    CHECK(editor.selectedPad() == padsPerBank + 4);
    REQUIRE(previewLog.size() == 2);
    CHECK(previewLog[0].first == custom.pads[padsPerBank].midiNote);
    CHECK(previewLog[1].first == custom.pads[padsPerBank + 4].midiNote);

    // Release keys cleans up ALL held notes (zero stuck voices)
    editor.releaseKeys();
    REQUIRE(previewLog.size() == 4);
    std::set<int> held;
    for (const auto& [pitch, vel] : previewLog)
    {
        if (vel > 0)
            held.insert(pitch);
        else
            held.erase(pitch);
    }
    CHECK(held.empty());

    // Switch back to Bank A via '[' shortcut
    CHECK(editor.keyPressed(juce::KeyPress('[')));
    CHECK(editor.activeBank() == 0);
}

TEST_CASE("KINETIK syncKinetikAudioSet, Channel Rack step mapping, and window deactivate flush", "[kinetik]")
{
    TempDirFixture fixture;
    const auto customWav = fixture.writeWav("Kick_Custom.wav", 44100.0, 22050, 180.0, 2);

    // 1. syncKinetikAudioSet skips reload on param tweaks & updates when sample source changes at same rate
    auto defaultP = compile(factoryPatch(0));
    engine::Project project;
    addKinetikChannel(project, defaultP, true, kRate48);
    auto& slot = project.channels[0].instrument;
    REQUIRE(slot.runtime != nullptr);
    const auto initialSet = slot.runtime->kinetikAudioSet();
    REQUIRE(initialSet != nullptr);

    // Tweaking gain/tune/filter must NOT reload or replace the audio set pointer
    Patch tweaked = *defaultP;
    tweaked.pads[0].gain = 0.6f;
    tweaked.pads[0].tuneSemitones = 3.0f;
    tweaked.bus.roomMix = 0.45f;
    slot.runtime->syncKinetikAudioSet(tweaked, kRate48, true);
    CHECK(slot.runtime->kinetikAudioSet().get() == initialSet.get());

    // Changing pad 0 to an imported WAV at the SAME sample rate MUST reload the audio set
    Patch imported = tweaked;
    imported.isCustomPack = true;
    imported.kitName = "Imported Test";
    imported.pads[0].variants.clear();
    SampleVariant v;
    v.displayName = "Kick Custom";
    v.sourcePath = customWav.getFullPathName();
    v.inferredCategory = PadCategory::kick;
    v.confidence = MatchConfidence::high;
    imported.pads[0].variants.push_back(v);
    imported.pads[0].selectedVariantIndex = 0;
    imported.pads[0].isFallbackDefault = false;
    auto importedPtr = compile(imported);
    slot.kinetikPatch = importedPtr;
    slot.runtime->prepare(kRate48); // same rate would previously no-op
    slot.runtime->syncKinetikAudioSet(*importedPtr, kRate48, true);
    const auto reloadedSet = slot.runtime->kinetikAudioSet();
    REQUIRE(reloadedSet != nullptr);
    CHECK(reloadedSet.get() != initialSet.get());
    CHECK(reloadedSet->pads[0].get() != initialSet->pads[0].get());

    // 2. Channel Rack step button (rackStepPitch=72) triggers Pad 0's imported sample via Sequencer
    auto& row = project.patterns.front().data.getChannels()[0];
    row.steps.fill(false);
    row.notes.clear();
    row.setRackStep(0, true);
    engine::Sequencer seq;
    seq.publish(project, project.patterns.front().id, {}, 1);
    seq.togglePlay();

    juce::AudioBuffer<float> mix(2, 2048);
    mix.clear();
    float* ptrs[2] { mix.getWritePointer(0), mix.getWritePointer(1) };
    seq.render(ptrs, 2, 2048, kRate48, nullptr);
    requireAllFinite(mix);
    CHECK(stereoPeak(mix) > 0.05);

    // Non-step Piano Roll note at C5 (72) must remain unmapped (silent)
    row.steps.fill(false);
    row.notes.clear();
    row.notes.push_back({ engine::rackStepPitch, 0, engine::ticksPerStep * 2, 1.0f });
    seq.stop();
    seq.resetToStartOfProject();
    seq.publish(project, project.patterns.front().id, {}, 2);
    seq.togglePlay();
    mix.clear();
    seq.render(ptrs, 2, 2048, kRate48, nullptr);
    requireAllFinite(mix);
    CHECK(stereoPeak(mix) < 1e-4);

    // 3. KinetikWindow::closeButtonPressed invokes onDeactivate after finishing gesture
    auto ed = std::make_unique<ui::KinetikEditor>(importedPtr, kRate48);
    ui::KinetikWindow win("KINETIK Test", std::move(ed));
    bool deactivated = false;
    win.onDeactivate = [&] { deactivated = true; };
    win.closeButtonPressed();
    CHECK(deactivated);
}
