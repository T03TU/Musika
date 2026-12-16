// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "engine/Metronome.h"
#include "engine/Sequencer.h"
#include "engine/TempoTapper.h"
#include "storage/WavExport.h"
#include "ui/TempoTapperDialog.h"
#include "ui/WorkspaceShortcuts.h"
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <vector>

using namespace musika::engine;
using Catch::Approx;

namespace
{
Project silentProject(double bpm = 120.0)
{
    Project project;
    project.bpm = bpm;
    return project;
}

juce::AudioBuffer<float> renderAudio(Sequencer& sequencer, int frames, double sampleRate = 1000.0)
{
    juce::AudioBuffer<float> buffer(2, frames);
    sequencer.render(buffer.getArrayOfWritePointers(), 2, frames, sampleRate);
    return buffer;
}

int countBurstOnsets(const juce::AudioBuffer<float>& buffer, int channel, int minGapFrames, float threshold = 1.0e-3f)
{
    int count = 0;
    int cooldown = 0;
    const int n = buffer.getNumSamples();
    const float* data = buffer.getReadPointer(channel);
    for (int i = 0; i < n; ++i)
    {
        if (cooldown > 0)
        {
            --cooldown;
            continue;
        }
        if (std::abs(data[i]) > threshold)
        {
            ++count;
            cooldown = minGapFrames;
        }
    }
    return count;
}
} // namespace

TEST_CASE("TempoTapper computes rolling BPM, jitter, debounce, round, and 2500ms timeout reset", "[metronome][tapper]")
{
    TempoTapper tapper(130.0, 20.0, 999.0);

    // Tap #1 initializes timestamp without altering BPM
    auto s1 = tapper.tap(1000.0);
    CHECK(s1.totalTaps == 1);
    CHECK_FALSE(s1.hasValidEstimate);
    CHECK(s1.detectedBpm == Approx(130.0));

    // Tap #2 at +500 ms -> 120.0 BPM
    auto s2 = tapper.tap(1500.0);
    CHECK(s2.totalTaps == 2);
    CHECK(s2.hasValidEstimate);
    CHECK(s2.lastDeltaMs == Approx(500.0));
    CHECK(s2.meanDeltaMs == Approx(500.0));
    CHECK(s2.jitterStdDevMs == Approx(0.0));
    CHECK(s2.detectedBpm == Approx(120.0));

    // Debounce (< 40ms) is ignored
    auto sBounce = tapper.tap(1525.0);
    CHECK(sBounce.totalTaps == 2);
    CHECK(sBounce.detectedBpm == Approx(120.0));

    // Tap #3 at +400 ms (mean = 450 ms -> 133.333 BPM, stdDev = 50 ms)
    auto s3 = tapper.tap(1900.0);
    CHECK(s3.totalTaps == 3);
    CHECK(s3.lastDeltaMs == Approx(400.0));
    CHECK(s3.meanDeltaMs == Approx(450.0));
    CHECK(s3.jitterStdDevMs == Approx(50.0));
    CHECK(s3.detectedBpm == Approx(60000.0 / 450.0));

    // Round snaps to nearest integer
    CHECK(tapper.roundDetectedBpm() == Approx(133.0));

    // Rolling window caps at 10 intervals
    double t = 1900.0;
    for (int i = 0; i < 12; ++i)
    {
        t += 600.0; // 100 BPM
        tapper.tap(t);
    }
    const auto sWindow = tapper.stats(t);
    CHECK(sWindow.recentIntervalsMs.size() == TempoTapper::maxIntervals);
    CHECK(sWindow.meanDeltaMs == Approx(600.0));
    CHECK(sWindow.detectedBpm == Approx(100.0));

    // 2500 ms inactivity timeout resets the buffer cleanly
    CHECK_FALSE(tapper.checkTimeout(t + 2000.0));
    CHECK(tapper.checkTimeout(t + 2501.0));
    const auto sReset = tapper.stats(t + 2600.0);
    CHECK(sReset.totalTaps == 0);
    CHECK_FALSE(sReset.hasValidEstimate);
    CHECK(sReset.recentIntervalsMs.empty());

    // Clamping to [20, 999]
    tapper.tap(10000.0);
    auto sFast = tapper.tap(10045.0); // 45ms -> 1333.3 BPM -> clamped to 999.0
    CHECK(sFast.detectedBpm == Approx(999.0));
}

TEST_CASE("MetronomeBank presets, Hermite +500c accent ratio, and soft-clipper DSP behave accurately", "[metronome][dsp]")
{
    MetronomeBank bank;
    for (const auto preset : { MetronomePreset::hihat, MetronomePreset::tick, MetronomePreset::beep,
                               MetronomePreset::cowbell, MetronomePreset::pulse })
    {
        const auto& sample = bank.sampleFor(preset);
        CHECK(sample.sampleRate == Approx(44100.0));
        CHECK(sample.audio.getNumChannels() == 1);
        CHECK(sample.audio.getNumSamples() > 100);
        CHECK(sample.audio.getMagnitude(0, 0, sample.audio.getNumSamples()) > 0.1f);
    }

    // +500 cents ratio = 2^(500/1200)
    CHECK(downbeatPitchRatio == Approx(std::pow(2.0, 500.0 / 1200.0)).margin(1.0e-12));

    // Hermite interpolation reproduces linear ramp and bounds safely
    const float ramp[] { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    CHECK(hermiteSample(ramp, 5, 1.5) == Approx(0.375f).margin(1.0e-5f));
    CHECK(hermiteSample(ramp, 5, -0.1) == 0.0f);
    CHECK(hermiteSample(ramp, 5, 5.0) == 0.0f);

    // Gain <= 0 dB is linear; Gain > 0 dB soft-clips via normalized tanh within [-1, 1]
    CHECK(applyMetronomeGainAndClip(0.5f, 0.0f) == Approx(0.5f));
    CHECK(applyMetronomeGainAndClip(0.5f, -6.0f) == Approx(0.5f * std::pow(10.0f, -6.0f / 20.0f)));
    const float clipped = applyMetronomeGainAndClip(0.9f, 12.0f);
    CHECK(clipped > 0.9f);
    CHECK(clipped <= 1.0f);
    CHECK(applyMetronomeGainAndClip(-0.9f, 12.0f) == Approx(-clipped));
}

TEST_CASE("Sequencer schedules 4/4 and 6/8 metronome beats with Beat 1 accent and momentary nudge", "[metronome][sequencer]")
{
    // 120 BPM = 2 beats/sec. At 1000 Hz sampleRate, 1 beat = 500 samples.
    auto project = silentProject(120.0);
    Sequencer sequencer;
    MetronomeSettings settings;
    settings.enabled = true;
    settings.preset = MetronomePreset::beep;
    settings.timeSigNum = 4;
    settings.timeSigDenom = 4;
    sequencer.setMetronomeSettings(settings);
    sequencer.publish(project, 1);
    sequencer.togglePlay();

    // Render 16000 samples at 8000 Hz (4 beats in 4/4: frames 0, 4000, 8000, 12000)
    const auto out44 = renderAudio(sequencer, 16000, 8000.0);
    CHECK(countBurstOnsets(out44, 0, 600) == 4);
    // Beat 1 at frame 0..400 is louder (gain 1.0) than Beat 2 at frame 4000..4400 (gain 0.72)
    CHECK(out44.getMagnitude(0, 0, 400) > out44.getMagnitude(0, 4000, 400) * 1.15f);

    // 6/8 compound meter: beatStep = 0.5 beats = 2000 samples -> 8 eighth-note clicks in 16000 samples
    sequencer.stop();
    settings.timeSigNum = 6;
    settings.timeSigDenom = 8;
    sequencer.setMetronomeSettings(settings);
    sequencer.togglePlay();
    const auto out68 = renderAudio(sequencer, 16000, 8000.0);
    CHECK(countBurstOnsets(out68, 0, 600) == 8);

    // Momentary +2% tempo nudge speeds up beat arrival (4 beats fit before sample 12000)
    sequencer.stop();
    settings.timeSigNum = 4;
    settings.timeSigDenom = 4;
    sequencer.setMetronomeSettings(settings);
    sequencer.setTempoNudge(1.02);
    sequencer.togglePlay();
    const auto nudged = renderAudio(sequencer, 12000, 8000.0);
    // At 120 * 1.02 = 122.4 BPM and 8000 Hz, 3 beat intervals = 11764.7 samples -> 4th click starts before sample 12000
    CHECK(nudged.getMagnitude(0, 11760, 200) > 0.01f);
}

TEST_CASE("Sequencer precount counts down negative bars before playing pattern and supports preview bus under solo", "[metronome][sequencer]")
{
    Project project = silentProject(120.0);
    auto sample = std::make_shared<Sample>();
    sample->sampleRate = 8000.0;
    sample->audio.setSize(1, 2);
    sample->audio.setSample(0, 0, 0.25f);
    sample->audio.setSample(0, 1, 0.25f);
    project.addChannel("Kick", {}, sample);
    project.channels.front().mix.gain = 1.0f;
    project.channels.front().destination = 2; // Insert 2
    project.patterns.front().data.getChannels().front().steps[0] = true; // Beat 1 of Bar 1

    Sequencer sequencer;
    MetronomeSettings settings;
    settings.enabled = false; // Disabled during playback, yet precount forces clicks audible!
    settings.precountBars = 1;
    settings.preset = MetronomePreset::beep;
    settings.previewBus = 1; // Insert 1
    sequencer.setMetronomeSettings(settings);
    sequencer.setRecordingArmed(true);

    // Solo Insert 2 while Metronome Preview Bus is Insert 1
    SoloTracks solo;
    solo.set(2);
    sequencer.publish(project, 1, solo);
    sequencer.togglePlay();

    // At 120 BPM & 8000 Hz, 1 bar (4 beats) of precount = 16000 samples.
    // First 15600 samples must contain 4 precount clicks, and sequencer.position() must stay at 0.0 during precount.
    const auto precountAudio = renderAudio(sequencer, 15600, 8000.0);
    CHECK(sequencer.isInPrecount());
    CHECK(sequencer.position() == Approx(0.0));
    CHECK(countBurstOnsets(precountAudio, 0, 600) == 4);

    // Finish remaining 400 samples of precount + 200 samples of Bar 1 (Kick triggers at frame 400)
    const auto transitionAudio = renderAudio(sequencer, 600, 8000.0);
    CHECK_FALSE(sequencer.isInPrecount());
    CHECK(sequencer.position() > 0.0);
    CHECK(transitionAudio.getSample(0, 400) == Approx(0.25f));

    // Paused tap-audition still produces audio on Preview Bus
    sequencer.stop();
    sequencer.triggerMetronomeAudition(true);
    const auto auditionAudio = renderAudio(sequencer, 400, 8000.0);
    CHECK(auditionAudio.getMagnitude(0, 0, 400) > 0.05f);
}

TEST_CASE("Render mode and WavExport suppress metronome and audition clicks", "[metronome][export]")
{
    auto project = silentProject(120.0);
    project.clips.push_back({ 1, 0, 0, 1 }); // Empty pattern clip on playlist

    Sequencer sequencer;
    MetronomeSettings settings;
    settings.enabled = true;
    settings.precountBars = 1;
    settings.precountOnPlay = true;
    sequencer.setMetronomeSettings(settings);
    sequencer.setRenderMode(true);
    sequencer.publish(project, 1);
    sequencer.triggerMetronomeAudition(true);
    sequencer.togglePlay();

    const auto rendered = renderAudio(sequencer, 2000, 1000.0);
    CHECK(rendered.getMagnitude(0, 0, 2000) == 0.0f);
    CHECK(rendered.getMagnitude(1, 0, 2000) == 0.0f);

    // Full WavExport on a silent project with clips produces an all-zero WAV file
    const juce::TemporaryFile wavTarget(".wav");
    const auto res = musika::storage::exportSong(project, wavTarget.getFile(), 44100, {});
    REQUIRE(res.wasOk());
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(wavTarget.getFile().createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    juce::AudioBuffer<float> exported(2, static_cast<int>(reader->lengthInSamples));
    reader->read(&exported, 0, exported.getNumSamples(), 0, true, true);
    CHECK(exported.getMagnitude(0, 0, exported.getNumSamples()) == 0.0f);
    CHECK(exported.getMagnitude(1, 0, exported.getNumSamples()) == 0.0f);
}

TEST_CASE("Shortcuts and TempoTapperWindow instantiate cleanly", "[metronome][ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto defaults = musika::ui::defaultShortcuts();
    CHECK(defaults[static_cast<std::size_t>(musika::ui::Shortcut::metronome)]
          == juce::KeyPress('M', juce::ModifierKeys::commandModifier, 0));
    CHECK(defaults[static_cast<std::size_t>(musika::ui::Shortcut::precount)]
          == juce::KeyPress('P', juce::ModifierKeys::commandModifier, 0));
    CHECK(defaults[static_cast<std::size_t>(musika::ui::Shortcut::tempoTapper)]
          == juce::KeyPress(juce::KeyPress::F5Key, juce::ModifierKeys::commandModifier, 0));

    musika::ui::TempoTapperWindow window(128.0);
    CHECK(window.getWidth() > 0);
    CHECK(window.getHeight() > 0);
}
