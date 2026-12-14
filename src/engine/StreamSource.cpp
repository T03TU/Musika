// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "StreamSource.h"
#include <cmath>
#include <limits>
#include <mutex>

namespace musika::engine
{
namespace
{
std::shared_ptr<juce::TimeSliceThread> acquireMediaWorker()
{
    struct Worker : juce::TimeSliceThread
    {
        Worker() : TimeSliceThread("Musika disk streaming") { startThread(); }
        ~Worker() override { stopThread(2000); }
    };
    static std::mutex lock;
    static std::weak_ptr<juce::TimeSliceThread> sharedWorker;
    const std::lock_guard guard(lock);
    auto worker = sharedWorker.lock();
    if (!worker)
    {
        worker = std::make_shared<Worker>();
        sharedWorker = worker;
    }
    return worker;
}
}

std::shared_ptr<StreamSource> StreamSource::open(const juce::File& file, bool realtime)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > 2'000'000'000
        || reader->numChannels < 1 || reader->numChannels > 2
        || !std::isfinite(reader->sampleRate) || reader->sampleRate < 1000 || reader->sampleRate > 384000)
        return {};
    return std::shared_ptr<StreamSource>(new StreamSource(std::move(reader), realtime));
}

StreamSource::StreamSource(std::unique_ptr<juce::AudioFormatReader> decoder, bool useWorker)
    : reader(std::move(decoder)), mediaWorker(useWorker ? acquireMediaWorker() : nullptr)
{
    if (mediaWorker)
        mediaWorker->addTimeSliceClient(this);
}

StreamSource::~StreamSource()
{
    if (mediaWorker)
        mediaWorker->removeTimeSliceClient(this);
}

bool StreamSource::load(Page& page) noexcept
{
    page.audio.clear();
    if (reader->read(&page.audio, 0, pageFrames + 1, page.start, true, true))
        return true;
    readFailed.store(true, std::memory_order_relaxed);
    return false;
}

int StreamSource::useTimeSlice()
{
    for (auto& page : pages)
    {
        auto state = requested;
        if (page.state.compare_exchange_strong(state, loading))
        {
            page.state.store(load(page) ? ready : empty);
            return 0;
        }
    }

    if (!failed() && overviewPosition < length())
    {
        const auto count = static_cast<int>(std::min<juce::int64>(pageFrames, length() - overviewPosition));
        if (!reader->read(&overviewBuffer, 0, count, overviewPosition, true, true))
        {
            readFailed.store(true);
            return 20;
        }
        for (int i = 0; i < count; ++i)
        {
            const auto bin = static_cast<std::size_t>((overviewPosition + i) * waveformBins / length());
            const auto magnitude = juce::jmax(std::abs(overviewBuffer.getSample(0, i)),
                                              std::abs(overviewBuffer.getSample(1, i)));
            if (std::isfinite(magnitude) && magnitude > waveform[bin].load(std::memory_order_relaxed))
                waveform[bin].store(magnitude, std::memory_order_relaxed);
        }
        overviewPosition += count;
        return 2;
    }
    return 8;
}

StreamSource::Page* StreamSource::acquire(juce::int64 start) noexcept
{
    for (auto& page : pages)
    {
        auto state = ready;
        if (!page.state.compare_exchange_strong(state, reading))
            continue;
        if (page.start == start)
        {
            page.lastUse = ++useCounter;
            return &page;
        }
        page.state.store(ready);
    }
    return nullptr;
}

void StreamSource::request(juce::int64 start) noexcept
{
    if (start >= length() || failed())
        return;

    Page* available = nullptr;
    for (auto& page : pages)
    {
        const auto state = page.state.load();
        if (state != empty && page.start == start)
            return;
        if (state == empty)
            available = &page;
        else if (state == ready && (available == nullptr
                                    || (available->state.load() != empty && page.lastUse < available->lastUse)))
            available = &page;
    }
    if (available == nullptr)
        return;

    // Only the consumer claims empty/ready pages. The worker claims requested pages.
    available->state.store(reading);
    available->start = start;
    available->lastUse = ++useCounter;
    if (mediaWorker)
        available->state.store(requested);
    else
        available->state.store(load(*available) ? ready : empty);
}

void StreamSource::prefetch(double position) noexcept
{
    if (position >= 0 && position < static_cast<double>(length()))
    {
        const auto page = static_cast<juce::int64>(position) / pageFrames * pageFrames;
        request(page);
        request(page + pageFrames);
    }
}

bool StreamSource::mix(float* left, float* right, int count, double position, double increment,
                       const Clip& clip) noexcept
{
    bool complete = true;
    const auto end = static_cast<double>(clip.sourceStart + clip.sourceLength);
    const auto fadeIn = static_cast<double>(clip.fadeIn);
    const auto fadeOut = static_cast<double>(clip.fadeOut);
    const auto sourceStart = static_cast<double>(clip.sourceStart);
    int frame = 0;
    while (frame < count && position < end)
    {
        const auto start = static_cast<juce::int64>(position) / pageFrames * pageFrames;
        auto* page = acquire(start);
        if (page == nullptr)
        {
            request(start);
            if (!mediaWorker)
                page = acquire(start);
        }
        if (page == nullptr)
            complete = false;

        const auto pageEnd = std::min(end, static_cast<double>(start + pageFrames));
        while (frame < count && position < pageEnd)
        {
            if (page != nullptr)
            {
                const auto index = static_cast<int>(position - static_cast<double>(start));
                const auto alpha = static_cast<float>(position - static_cast<double>(start) - index);
                const auto next = static_cast<juce::int64>(position) + 1 < clip.sourceStart + clip.sourceLength
                    ? index + 1 : index;
                float gain = 1.0f;
                if (fadeIn > 0)
                    gain = std::min(gain, static_cast<float>((position - sourceStart + static_cast<double>(clip.fadeInOffset)) / fadeIn));
                if (fadeOut > 0)
                    gain = std::min(gain, static_cast<float>((end - position + static_cast<double>(clip.fadeOutOffset)) / fadeOut));
                for (int channel = 0; channel < 2; ++channel)
                {
                    const auto* data = page->audio.getReadPointer(reader->numChannels == 1 ? 0 : channel);
                    const float value = data[index] + (data[next] - data[index]) * alpha;
                    if (std::isfinite(value))
                        (channel == 0 ? left : right)[frame] += value * gain;
                }
            }
            ++frame;
            position += increment;
        }
        if (page != nullptr)
            page->state.store(ready);
    }
    return complete;
}
}
