// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "BrowserModel.h"
#include "WorkspaceTheme.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_graphics/juce_graphics.h>
#include <atomic>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace musika::ui
{

struct WaveformPeakData
{
    juce::File file;
    std::vector<float> minPeaks;
    std::vector<float> maxPeaks;
    AudioStats stats;
    bool valid { false };
};

/**
 * Provides asynchronous .png sidecar thumbnail decoding (bounded LRU cache),
 * DPI-independent procedural vector plugin GUI snapshots, and async audio
 * waveform peak extraction for the Browser inspector pane.
 */
class BrowserThumbnails
{
public:
    BrowserThumbnails();
    ~BrowserThumbnails();

    /** Callback invoked on the JUCE message thread when an async image or peak finishes loading. */
    std::function<void()> onAssetReady;

    /**
     * Returns a cached sidecar .png image if already loaded, or schedules an async decode.
     */
    juce::Image getOrRequestImage(const juce::File& pngFile);

    /**
     * Paints a plugin/preset thumbnail into bounds — using a decoded .png sidecar if available,
     * otherwise rendering a DPI-independent procedural GUI snapshot matching thumbnailKey.
     */
    void paintThumbnail(juce::Graphics& g,
                        juce::Rectangle<float> bounds,
                        const juce::String& thumbnailKey,
                        const juce::File& thumbnailFile,
                        const workspace::Palette& palette);

    /**
     * Returns cached waveform peaks & AudioStats for an audio file, or schedules async extraction.
     */
    std::shared_ptr<const WaveformPeakData> getOrRequestPeaks(const juce::File& audioFile);

    /** Clears decoded thumbnail and waveform peak caches. */
    void clearCache();

    /** Paints a crisp vector glyph for a BrowserNode IconType. */
    static void paintNodeIcon(juce::Graphics& g,
                              juce::Rectangle<float> bounds,
                              IconType icon,
                              juce::Colour colour);

    /** Paints the subtle bottom-right vector watermark in the Zone 5 metadata inspector. */
    static void paintInspectorWatermark(juce::Graphics& g,
                                        juce::Rectangle<float> bounds,
                                        WatermarkType type,
                                        juce::Colour colour);

private:
    static constexpr std::size_t maxCachedImages = 96;
    static constexpr std::size_t maxCachedPeaks = 32;
    static constexpr int peakBinCount = 160;

    void touchImageLruLocked(const std::string& key);
    void touchPeakLruLocked(const std::string& key);

    juce::ThreadPool workerPool { 1 };
    std::shared_ptr<std::atomic<bool>> alive { std::make_shared<std::atomic<bool>>(true) };

    std::mutex cacheMutex;
    std::unordered_map<std::string, juce::Image> imageCache;
    std::list<std::string> imageLru;
    std::set<std::string> pendingImages;

    std::unordered_map<std::string, std::shared_ptr<const WaveformPeakData>> peakCache;
    std::list<std::string> peakLru;
    std::set<std::string> pendingPeaks;
};

} // namespace musika::ui
