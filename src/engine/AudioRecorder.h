// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Project.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace musika::engine
{

struct RecordedTrackResult
{
    int busIndex { 0 };
    juce::File file;
    double sampleRate { 44100.0 };
    juce::int64 frames { 0 };
    juce::int64 startTick { 0 };
    bool isWetTap { false };
    juce::int64 droppedFrames { 0 };
};

class DiskRecorderStream
{
public:
    static constexpr int fifoCapacity = 262144;

    DiskRecorderStream(int busIndex, int numChannels, juce::File targetFile, double sampleRate,
                       bool isWetTap, juce::int64 netIdcSamples);
    ~DiskRecorderStream();

    bool open();

    /** Lock-free, allocation-free audio-thread push. */
    void pushBlock(const float* left, const float* right, int frames) noexcept;

    /** Writer-thread drain to WAV file. */
    void drainToDisk(juce::AudioBuffer<float>& zeroScratch);

    /** Drains remaining FIFO, flushes & closes writer, deletes file if 0 frames written. */
    RecordedTrackResult finalize(juce::AudioBuffer<float>& zeroScratch, juce::int64 startTick);

    void addLeadZeroSamples(juce::int64 samples) noexcept { leadZeroSamplesPending += samples; }
    int getBusIndex() const noexcept { return busIndex; }
    bool getIsWetTap() const noexcept { return isWetTap; }

private:
    int busIndex { 0 };
    int numChannels { 2 };
    juce::File targetFile;
    double sampleRate { 44100.0 };
    bool isWetTap { false };

    juce::AbstractFifo fifo { fifoCapacity };
    juce::AudioBuffer<float> ringBuffer;
    std::unique_ptr<juce::AudioFormatWriter> writer;

    juce::int64 discardRemaining { 0 };
    juce::int64 leadZeroSamplesPending { 0 };
    juce::int64 framesWritten { 0 };
    std::atomic<juce::int64> droppedFrames { 0 };
};

struct AudioRecorderSession
{
    std::array<DiskRecorderStream*, maxBusCount> streams {};
    std::vector<std::unique_ptr<DiskRecorderStream>> ownedStreams;
    std::atomic<bool> acceptingAudio { false };
    std::atomic<bool> hasStartBeat { false };
    std::atomic<double> actualStartBeat { 0.0 };
    double bpm { 120.0 };
    double sampleRate { 44100.0 };
};

class AudioRecorder
{
public:
    AudioRecorder();
    ~AudioRecorder();

    AudioRecorder(const AudioRecorder&) = delete;
    AudioRecorder& operator=(const AudioRecorder&) = delete;

    AudioRecorderSession* startSession(const Project& project, double sampleRate,
                                       const juce::File& outputFolder, int rtlSamples);
    void stopSession(std::function<void(std::vector<RecordedTrackResult>)> onComplete = {});
    bool isRecording() const noexcept { return activeSession != nullptr; }

private:
    class WriterThread final : public juce::Thread
    {
    public:
        explicit WriterThread(AudioRecorder& owner);
        void run() override;

    private:
        AudioRecorder& owner;
    };

    void applySubTickAlignmentIfReady();

    WriterThread writerThread;
    std::unique_ptr<AudioRecorderSession> activeSession;
    juce::AudioBuffer<float> zeroScratch { 2, 4096 };
    bool subTickApplied { false };
    juce::int64 computedStartTick { 0 };
};

} // namespace musika::engine
