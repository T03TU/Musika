// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "AudioRecorder.h"
#include <juce_events/juce_events.h>
#include <algorithm>
#include <cmath>

namespace musika::engine
{

DiskRecorderStream::DiskRecorderStream(int busIndexIn, int numChannelsIn, juce::File targetFileIn,
                                       double sampleRateIn, bool isWetTapIn, juce::int64 netIdcSamples)
    : busIndex(busIndexIn)
    , numChannels(std::clamp(numChannelsIn, 1, 2))
    , targetFile(std::move(targetFileIn))
    , sampleRate(sampleRateIn)
    , isWetTap(isWetTapIn)
    , ringBuffer(numChannels, fifoCapacity)
{
    ringBuffer.clear();
    if (netIdcSamples > 0)
        discardRemaining = netIdcSamples;
    else if (netIdcSamples < 0)
        leadZeroSamplesPending = -netIdcSamples;
}

DiskRecorderStream::~DiskRecorderStream()
{
    writer.reset();
}

bool DiskRecorderStream::open()
{
    if (sampleRate <= 0.0)
        return false;

    targetFile.getParentDirectory().createDirectory();
    auto stream = std::make_unique<juce::FileOutputStream>(targetFile);
    if (!stream->openedOk())
        return false;

    juce::WavAudioFormat wavFormat;
    writer.reset(wavFormat.createWriterFor(stream.get(), sampleRate,
                                           static_cast<unsigned int>(numChannels), 32, {}, 0));
    if (writer == nullptr)
        return false;

    stream.release();
    return true;
}

void DiskRecorderStream::pushBlock(const float* left, const float* right, int frames) noexcept
{
    if (frames <= 0)
        return;

    if (discardRemaining > 0)
    {
        const int toDiscard = static_cast<int>(std::min<juce::int64>(discardRemaining, frames));
        discardRemaining -= toDiscard;
        frames -= toDiscard;
        if (left != nullptr)
            left += toDiscard;
        if (right != nullptr)
            right += toDiscard;
        if (frames <= 0)
            return;
    }

    const auto scope = fifo.write(frames);
    const int written = scope.blockSize1 + scope.blockSize2;
    if (written < frames)
        droppedFrames.fetch_add(frames - written, std::memory_order_relaxed);
    if (written == 0)
        return;

    auto writeChannel = [&](int ch, const float* src)
    {
        if (src != nullptr)
        {
            if (scope.blockSize1 > 0)
                juce::FloatVectorOperations::copy(ringBuffer.getWritePointer(ch, scope.startIndex1), src, scope.blockSize1);
            if (scope.blockSize2 > 0)
                juce::FloatVectorOperations::copy(ringBuffer.getWritePointer(ch, scope.startIndex2),
                                                  src + scope.blockSize1, scope.blockSize2);
        }
        else
        {
            if (scope.blockSize1 > 0)
                juce::FloatVectorOperations::clear(ringBuffer.getWritePointer(ch, scope.startIndex1), scope.blockSize1);
            if (scope.blockSize2 > 0)
                juce::FloatVectorOperations::clear(ringBuffer.getWritePointer(ch, scope.startIndex2), scope.blockSize2);
        }
    };

    writeChannel(0, left);
    if (numChannels > 1)
        writeChannel(1, right);
}

void DiskRecorderStream::drainToDisk(juce::AudioBuffer<float>& zeroScratch)
{
    if (writer == nullptr)
        return;

    const int ready = fifo.getNumReady();
    if (framesWritten == 0 && ready <= 0)
        return;

    while (leadZeroSamplesPending > 0)
    {
        const int chunk = static_cast<int>(std::min<juce::int64>(leadZeroSamplesPending, zeroScratch.getNumSamples()));
        const float* ptrs[2] = {
            zeroScratch.getReadPointer(0),
            numChannels > 1 ? zeroScratch.getReadPointer(1) : nullptr
        };
        if (!writer->writeFromFloatArrays(ptrs, numChannels, chunk))
            break;
        framesWritten += chunk;
        leadZeroSamplesPending -= chunk;
    }

    if (ready <= 0)
        return;

    const auto scope = fifo.read(ready);
    auto writeSegment = [&](int startIndex, int count)
    {
        if (count <= 0)
            return;
        const float* ptrs[2] = {
            ringBuffer.getReadPointer(0, startIndex),
            numChannels > 1 ? ringBuffer.getReadPointer(1, startIndex) : nullptr
        };
        if (writer->writeFromFloatArrays(ptrs, numChannels, count))
            framesWritten += count;
    };

    writeSegment(scope.startIndex1, scope.blockSize1);
    writeSegment(scope.startIndex2, scope.blockSize2);
}

RecordedTrackResult DiskRecorderStream::finalize(juce::AudioBuffer<float>& zeroScratch, juce::int64 startTick)
{
    drainToDisk(zeroScratch);
    writer.reset();

    if (framesWritten == 0 && targetFile.existsAsFile())
        targetFile.deleteFile();

    return {
        busIndex,
        targetFile,
        sampleRate,
        framesWritten,
        startTick,
        isWetTap,
        droppedFrames.load(std::memory_order_relaxed)
    };
}

AudioRecorder::WriterThread::WriterThread(AudioRecorder& ownerIn)
    : juce::Thread("MusikaAudioRecorder")
    , owner(ownerIn)
{
}

void AudioRecorder::WriterThread::run()
{
    while (!threadShouldExit())
    {
        if (owner.activeSession != nullptr
            && owner.activeSession->hasStartBeat.load(std::memory_order_acquire))
        {
            owner.applySubTickAlignmentIfReady();
            if (owner.subTickApplied)
                for (const auto& stream : owner.activeSession->ownedStreams)
                    stream->drainToDisk(owner.zeroScratch);
        }
        wait(4);
    }
}

AudioRecorder::AudioRecorder()
    : writerThread(*this)
{
    zeroScratch.clear();
}

AudioRecorder::~AudioRecorder()
{
    stopSession({});
}

void AudioRecorder::applySubTickAlignmentIfReady()
{
    if (subTickApplied || activeSession == nullptr || !activeSession->hasStartBeat.load(std::memory_order_acquire))
        return;

    const double startBeat = std::max(0.0, activeSession->actualStartBeat.load(std::memory_order_acquire));
    computedStartTick = static_cast<juce::int64>(std::floor(startBeat * ticksPerBeat));
    const double tickBeat = static_cast<double>(computedStartTick) / static_cast<double>(ticksPerBeat);
    const double deltaBeats = std::max(0.0, startBeat - tickBeat);
    const auto subTickSamples = static_cast<juce::int64>(
        std::llround(deltaBeats * 60.0 / activeSession->bpm * activeSession->sampleRate));

    if (subTickSamples > 0)
        for (const auto& stream : activeSession->ownedStreams)
            stream->addLeadZeroSamples(subTickSamples);

    subTickApplied = true;
}

AudioRecorderSession* AudioRecorder::startSession(const Project& project, double sampleRate,
                                                  const juce::File& outputFolder, int rtlSamples)
{
    if (activeSession != nullptr || sampleRate <= 0.0 || project.bpm <= 0.0)
        return nullptr;

    outputFolder.createDirectory();
    auto session = std::make_unique<AudioRecorderSession>();
    session->bpm = project.bpm;
    session->sampleRate = sampleRate;

    const auto stamp = juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S");
    for (std::size_t bus = 1; bus < project.buses.size() && bus < maxBusCount; ++bus)
    {
        const auto& binding = project.buses[bus].inputBinding;
        if (!binding.recordArmed)
            continue;

        const bool isWetTap = (binding.pickup != RecordingPickup::ext);
        if (!isWetTap && !binding.hasExternalInput())
            continue;

        const int numChannels = (!isWetTap && binding.isMono()) ? 1 : 2;
        const juce::String baseName = "Rec_Bus" + juce::String(static_cast<int>(bus)) + "_" + stamp + ".wav";
        const juce::File file = outputFolder.getNonexistentChildFile(
            juce::File::createLegalFileName(baseName).upToLastOccurrenceOf(".wav", false, true), ".wav");

        const juce::int64 netIdc = (isWetTap ? 0 : static_cast<juce::int64>(rtlSamples))
            + static_cast<juce::int64>(binding.manualIdcSamples);

        auto stream = std::make_unique<DiskRecorderStream>(
            static_cast<int>(bus), numChannels, file, sampleRate, isWetTap, netIdc);
        if (!stream->open())
            continue;

        session->streams[bus] = stream.get();
        session->ownedStreams.push_back(std::move(stream));
    }

    if (session->ownedStreams.empty())
        return nullptr;

    subTickApplied = false;
    computedStartTick = 0;
    session->acceptingAudio.store(true, std::memory_order_release);
    activeSession = std::move(session);
    writerThread.startThread(juce::Thread::Priority::high);
    return activeSession.get();
}

void AudioRecorder::stopSession(std::function<void(std::vector<RecordedTrackResult>)> onComplete)
{
    if (activeSession == nullptr)
    {
        if (onComplete)
            juce::MessageManager::callAsync([cb = std::move(onComplete)]() { cb({}); });
        return;
    }

    activeSession->acceptingAudio.store(false, std::memory_order_release);
    writerThread.signalThreadShouldExit();
    writerThread.stopThread(3000);

    applySubTickAlignmentIfReady();

    std::vector<RecordedTrackResult> results;
    results.reserve(activeSession->ownedStreams.size());
    for (const auto& stream : activeSession->ownedStreams)
    {
        auto result = stream->finalize(zeroScratch, computedStartTick);
        if (result.frames > 0)
            results.push_back(std::move(result));
    }

    activeSession.reset();

    if (onComplete)
    {
        juce::MessageManager::callAsync([cb = std::move(onComplete), res = std::move(results)]() mutable
        {
            cb(std::move(res));
        });
    }
}

} // namespace musika::engine
