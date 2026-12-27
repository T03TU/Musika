// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "BrowserThumbnails.h"
#include <algorithm>
#include <cmath>

namespace musika::ui
{
namespace
{
void paintMiniKeyboard(juce::Graphics& g, juce::Rectangle<float> area)
{
    g.setColour(juce::Colour(0xffdfe6ee));
    g.fillRoundedRectangle(area, 1.5f);

    const int whiteKeys = 14;
    const float kw = area.getWidth() / static_cast<float>(whiteKeys);
    g.setColour(juce::Colour(0xff9aa5b1));
    for (int i = 1; i < whiteKeys; ++i)
        g.drawVerticalLine(static_cast<int>(area.getX() + kw * static_cast<float>(i)), area.getY(), area.getBottom());

    g.setColour(juce::Colour(0xff1a2026));
    constexpr std::array<int, 10> blackOffsets { 0, 1, 3, 4, 5, 7, 8, 10, 11, 12 };
    for (int idx : blackOffsets)
    {
        const float bx = area.getX() + (static_cast<float>(idx) + 0.68f) * kw;
        g.fillRect(bx, area.getY(), kw * 0.62f, area.getHeight() * 0.62f);
    }
}

void paintKnob(juce::Graphics& g, float cx, float cy, float r, juce::Colour ring, float angleRad)
{
    g.setColour(juce::Colour(0xff1c2126));
    g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
    g.setColour(ring);
    g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, 1.0f);
    g.drawLine(cx, cy, cx + std::cos(angleRad) * (r * 0.72f), cy + std::sin(angleRad) * (r * 0.72f), 1.2f);
}

void paintProceduralCard(juce::Graphics& g,
                         juce::Rectangle<float> b,
                         const juce::String& key,
                         const workspace::Palette& palette)
{
    // Frame
    g.setColour(juce::Colour(0xff23292e));
    g.fillRoundedRectangle(b, 3.0f);

    auto header = b.removeFromTop(11.0f);
    g.setColour(juce::Colour(0xff181c20));
    g.fillRoundedRectangle(header, 2.0f);

    if (key == basicSynth.thumbnail || key == hexionSynth.thumbnail)
    {
        g.setColour(juce::Colour(0xff38434a));
        g.fillRect(b);

        // 3 oscillator strips inspired by classic 3-osc synths
        auto body = b.reduced(4.0f, 3.0f);
        auto keys = body.removeFromBottom(11.0f);
        body.removeFromBottom(2.0f);
        const float rowH = body.getHeight() / 2.0f;

        for (int r = 0; r < 2; ++r)
        {
            auto strip = body.removeFromTop(rowH).reduced(0.0f, 1.0f);
            g.setColour(juce::Colour(0xff262c31));
            g.fillRoundedRectangle(strip, 1.5f);
            g.setColour(juce::Colour(0xff586670));
            g.drawRoundedRectangle(strip, 1.5f, 0.7f);

            // Mini wave trace
            juce::Path wave;
            const float wy = strip.getCentreY();
            wave.startNewSubPath(strip.getX() + 5.0f, wy);
            wave.quadraticTo(strip.getX() + 11.0f, wy - 5.0f, strip.getX() + 17.0f, wy);
            wave.quadraticTo(strip.getX() + 23.0f, wy + 5.0f, strip.getX() + 29.0f, wy);
            g.setColour(palette.accent);
            g.strokePath(wave, juce::PathStrokeType(1.2f));

            for (int k = 0; k < 4; ++k)
                paintKnob(g, strip.getX() + 48.0f + static_cast<float>(k) * 18.0f, wy, 4.3f,
                          juce::Colour(0xff8fa0ac), -2.2f + static_cast<float>(k + r) * 0.7f);
        }
        paintMiniKeyboard(g, keys);

        g.setColour(palette.text.withAlpha(0.85f));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText(key == hexionSynth.thumbnail ? "HEXION" : "BASIC SYNTH",
                   header.reduced(4.0f, 0.0f), juce::Justification::centredLeft);
    }
    else if (key == octaformSynth.thumbnail)
    {
        g.setColour(juce::Colour(0xff0b0d11));
        g.fillRect(b);

        auto body = b.reduced(5.0f, 4.0f);
        auto keys = body.removeFromBottom(10.0f);
        body.removeFromBottom(3.0f);

        // Amber "OF" badge
        auto badge = body.removeFromLeft(22.0f).withSizeKeepingCentre(20.0f, 20.0f);
        g.setColour(juce::Colour(0xfff59e0b));
        g.fillRoundedRectangle(badge, 3.0f);
        g.setColour(juce::Colour(0xff0b0d11));
        g.setFont(workspace::font(9.0f, juce::Font::bold));
        g.drawText("OF", badge, juce::Justification::centred);

        body.removeFromLeft(5.0f);
        // Dark surface panel with cyan waveform trace
        g.setColour(juce::Colour(0xff12151c));
        g.fillRoundedRectangle(body, 2.5f);
        g.setColour(juce::Colour(0x28ffffff));
        g.drawRoundedRectangle(body, 2.5f, 0.8f);

        juce::Path wave;
        const float wy = body.getCentreY();
        const float wx0 = body.getX() + 4.0f;
        const float ww = juce::jmax(1.0f, body.getWidth() - 8.0f);
        const int segs = 28;
        for (int i = 0; i <= segs; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(segs);
            const float env = std::sin(t * juce::MathConstants<float>::pi);
            const float y = wy - std::sin(t * juce::MathConstants<float>::twoPi * 3.0f) * env * (body.getHeight() * 0.34f);
            const float x = wx0 + t * ww;
            if (i == 0)
                wave.startNewSubPath(x, y);
            else
                wave.lineTo(x, y);
        }
        g.setColour(juce::Colour(0xff38bdf8));
        g.strokePath(wave, juce::PathStrokeType(1.4f));

        // Amber 11 kHz marker dot
        g.setColour(juce::Colour(0xfff59e0b));
        g.fillEllipse(body.getRight() - 9.0f, body.getY() + 3.0f, 4.0f, 4.0f);

        paintMiniKeyboard(g, keys);

        g.setColour(juce::Colour(0xfff3f5f8));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText("OCTAFORM", header.reduced(4.0f, 0.0f), juce::Justification::centredLeft);
    }
    else if (key == kinetikSynth.thumbnail)
    {
        g.setColour(juce::Colour(0xff0b0d11));
        g.fillRect(b);

        auto body = b.reduced(5.0f, 4.0f);

        // Amber "KN" badge on the left
        auto badgeArea = body.removeFromLeft(22.0f);
        auto badge = badgeArea.withSizeKeepingCentre(20.0f, 20.0f);
        g.setColour(juce::Colour(0xfff59e0b));
        g.fillRoundedRectangle(badge, 3.0f);
        g.setColour(juce::Colour(0xff0b0d11));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText("KN", badge, juce::Justification::centred);

        body.removeFromLeft(5.0f);

        // Dark 4x4 MPC-style drum pad grid
        const float gap = 2.0f;
        const float cellW = (body.getWidth() - gap * 3.0f) * 0.25f;
        const float cellH = (body.getHeight() - gap * 3.0f) * 0.25f;
        for (int row = 0; row < 4; ++row)
        {
            for (int col = 0; col < 4; ++col)
            {
                const juce::Rectangle<float> pad(
                    body.getX() + static_cast<float>(col) * (cellW + gap),
                    body.getY() + static_cast<float>(row) * (cellH + gap),
                    cellW, cellH);
                const bool litAmber = (row == 3 && col == 0) || (row == 2 && col == 1);
                const bool litCyan = (row == 2 && col == 0) || (row == 3 && col == 3) || (row == 1 && col == 2);
                if (litAmber)
                    g.setColour(juce::Colour(0xfff59e0b));
                else if (litCyan)
                    g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.85f));
                else
                    g.setColour(juce::Colour(0xff1e2430));
                g.fillRoundedRectangle(pad, 1.5f);
                g.setColour(juce::Colour(0x28ffffff));
                g.drawRoundedRectangle(pad, 1.5f, 0.5f);
            }
        }

        g.setColour(juce::Colour(0xfff3f5f8));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText("KINETIK", header.reduced(4.0f, 0.0f), juce::Justification::centredLeft);
    }
    else if (key == "builtin:equalizer")
    {
        auto graph = b.reduced(5.0f, 4.0f);
        g.setColour(juce::Colour(0xff191e23));
        g.fillRoundedRectangle(graph, 2.0f);
        g.setColour(juce::Colour(0xff323b43));
        g.drawHorizontalLine(static_cast<int>(graph.getCentreY()), graph.getX(), graph.getRight());

        juce::Path curve;
        curve.startNewSubPath(graph.getX() + 2.0f, graph.getCentreY());
        curve.cubicTo(graph.getX() + graph.getWidth() * 0.25f, graph.getY() + 6.0f,
                      graph.getX() + graph.getWidth() * 0.55f, graph.getBottom() - 6.0f,
                      graph.getRight() - 2.0f, graph.getY() + 10.0f);
        g.setColour(palette.accent);
        g.strokePath(curve, juce::PathStrokeType(1.6f));

        const std::array<juce::Point<float>, 3> nodes {{
            { graph.getX() + graph.getWidth() * 0.23f, graph.getY() + 11.0f },
            { graph.getX() + graph.getWidth() * 0.52f, graph.getBottom() - 12.0f },
            { graph.getX() + graph.getWidth() * 0.80f, graph.getY() + 13.0f }
        }};
        for (const auto& pt : nodes)
        {
            g.setColour(palette.audio);
            g.fillEllipse(pt.x - 3.0f, pt.y - 3.0f, 6.0f, 6.0f);
        }
        g.setColour(palette.text.withAlpha(0.85f));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText("EQUALIZER", header.reduced(4.0f, 0.0f), juce::Justification::centredLeft);
    }
    else if (key == "builtin:filter")
    {
        auto graph = b.reduced(5.0f, 4.0f);
        g.setColour(juce::Colour(0xff191e23));
        g.fillRoundedRectangle(graph, 2.0f);

        juce::Path lp;
        lp.startNewSubPath(graph.getX() + 3.0f, graph.getCentreY());
        lp.lineTo(graph.getX() + graph.getWidth() * 0.52f, graph.getCentreY());
        lp.quadraticTo(graph.getX() + graph.getWidth() * 0.64f, graph.getY() + 3.0f,
                       graph.getX() + graph.getWidth() * 0.76f, graph.getBottom() - 4.0f);
        lp.lineTo(graph.getRight() - 3.0f, graph.getBottom() - 3.0f);
        g.setColour(palette.audio);
        g.strokePath(lp, juce::PathStrokeType(1.6f));

        g.setColour(palette.text.withAlpha(0.85f));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText("LOW-PASS FILTER", header.reduced(4.0f, 0.0f), juce::Justification::centredLeft);
    }
    else if (key == "builtin:compressor")
    {
        auto body = b.reduced(5.0f, 4.0f);
        auto meter = body.removeFromRight(12.0f);
        body.removeFromRight(5.0f);
        g.setColour(juce::Colour(0xff191e23));
        g.fillRoundedRectangle(body, 2.0f);
        g.fillRoundedRectangle(meter, 2.0f);

        juce::Path transfer;
        transfer.startNewSubPath(body.getX() + 4.0f, body.getBottom() - 4.0f);
        transfer.lineTo(body.getCentreX(), body.getCentreY());
        transfer.lineTo(body.getRight() - 4.0f, body.getY() + 10.0f);
        g.setColour(palette.signal);
        g.strokePath(transfer, juce::PathStrokeType(1.6f));

        g.setColour(juce::Colour(0xffe08a2e));
        g.fillRoundedRectangle(meter.reduced(2.0f).removeFromTop(meter.getHeight() * 0.45f), 1.5f);

        g.setColour(palette.text.withAlpha(0.85f));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText("COMPRESSOR", header.reduced(4.0f, 0.0f), juce::Justification::centredLeft);
    }
    else if (key == "builtin:reverb")
    {
        auto room = b.reduced(6.0f, 5.0f);
        g.setColour(juce::Colour(0xff191e23));
        g.fillRoundedRectangle(room, 2.0f);
        auto inner = room.reduced(16.0f, 8.0f);
        g.setColour(palette.audio.withAlpha(0.75f));
        g.drawRect(inner, 1.0f);
        g.drawLine(room.getX() + 4.0f, room.getY() + 3.0f, inner.getX(), inner.getY(), 0.9f);
        g.drawLine(room.getRight() - 4.0f, room.getY() + 3.0f, inner.getRight(), inner.getY(), 0.9f);
        g.drawLine(room.getX() + 4.0f, room.getBottom() - 3.0f, inner.getX(), inner.getBottom(), 0.9f);
        g.drawLine(room.getRight() - 4.0f, room.getBottom() - 3.0f, inner.getRight(), inner.getBottom(), 0.9f);

        g.setColour(palette.text.withAlpha(0.85f));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText("REVERB", header.reduced(4.0f, 0.0f), juce::Justification::centredLeft);
    }
    else if (key == "builtin:delay")
    {
        auto graph = b.reduced(5.0f, 4.0f);
        g.setColour(juce::Colour(0xff191e23));
        g.fillRoundedRectangle(graph, 2.0f);
        const float baseY = graph.getBottom() - 4.0f;
        for (int tap = 0; tap < 6; ++tap)
        {
            const float x = graph.getX() + 12.0f + static_cast<float>(tap) * 20.0f;
            const float h = (graph.getHeight() - 8.0f) * std::pow(0.72f, static_cast<float>(tap));
            g.setColour((tap % 2 == 0) ? palette.accent : palette.audio);
            g.fillRect(x, baseY - h, 5.0f, h);
        }
        g.setColour(palette.text.withAlpha(0.85f));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText("DELAY", header.reduced(4.0f, 0.0f), juce::Justification::centredLeft);
    }
    else
    {
        // Generic VST3 / Preset card
        const bool isInstrument = key.startsWith("vst3:inst:");
        auto payload = key.fromFirstOccurrenceOf(":", false, false).fromFirstOccurrenceOf(":", false, false);
        const auto name = payload.upToFirstOccurrenceOf("|", false, false);
        const auto vendor = payload.fromFirstOccurrenceOf("|", false, false);

        g.setColour(isInstrument ? juce::Colour(0xff2c2633) : juce::Colour(0xff242e36));
        g.fillRect(b);

        auto body = b.reduced(5.0f, 3.0f);
        if (isInstrument)
        {
            auto keys = body.removeFromBottom(11.0f);
            body.removeFromBottom(2.0f);
            paintMiniKeyboard(g, keys);
        }

        const float ky = body.getCentreY();
        for (int k = 0; k < 4; ++k)
            paintKnob(g, body.getX() + 16.0f + static_cast<float>(k) * 24.0f, ky, 5.5f,
                      isInstrument ? palette.accent : palette.audio, -2.0f + static_cast<float>(k) * 0.9f);

        g.setColour(palette.text.withAlpha(0.9f));
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText(name.isNotEmpty() ? name : "PLUGIN", header.reduced(4.0f, 0.0f), juce::Justification::centredLeft, true);

        if (vendor.isNotEmpty())
        {
            g.setColour(palette.muted);
            g.setFont(workspace::font(7.5f));
            g.drawText(vendor, header.reduced(4.0f, 0.0f), juce::Justification::centredRight, true);
        }
    }

    g.setColour(juce::Colour(0xff14181b));
    g.drawRoundedRectangle(b.withTop(header.getY()), 3.0f, 1.0f);
}
} // namespace

BrowserThumbnails::BrowserThumbnails() = default;

BrowserThumbnails::~BrowserThumbnails()
{
    alive->store(false);
    workerPool.removeAllJobs(true, 2000);
}

void BrowserThumbnails::clearCache()
{
    std::scoped_lock lock(cacheMutex);
    imageCache.clear();
    imageLru.clear();
    peakCache.clear();
    peakLru.clear();
}

void BrowserThumbnails::touchImageLruLocked(const std::string& key)
{
    imageLru.remove(key);
    imageLru.push_front(key);
    while (imageLru.size() > maxCachedImages)
    {
        const auto evict = imageLru.back();
        imageLru.pop_back();
        imageCache.erase(evict);
    }
}

void BrowserThumbnails::touchPeakLruLocked(const std::string& key)
{
    peakLru.remove(key);
    peakLru.push_front(key);
    while (peakLru.size() > maxCachedPeaks)
    {
        const auto evict = peakLru.back();
        peakLru.pop_back();
        peakCache.erase(evict);
    }
}

juce::Image BrowserThumbnails::getOrRequestImage(const juce::File& pngFile)
{
    if (!pngFile.existsAsFile())
        return {};

    const auto key = pngFile.getFullPathName().toStdString();
    {
        std::scoped_lock lock(cacheMutex);
        if (auto it = imageCache.find(key); it != imageCache.end())
        {
            touchImageLruLocked(key);
            return it->second;
        }
        if (pendingImages.count(key) > 0)
            return {};
        pendingImages.insert(key);
    }

    auto aliveFlag = alive;
    workerPool.addJob([this, aliveFlag, pngFile, key]
    {
        if (!aliveFlag->load())
            return;

        juce::Image decoded = juce::ImageFileFormat::loadFrom(pngFile);
        if (decoded.isValid() && (decoded.getWidth() > 360 || decoded.getHeight() > 160))
        {
            decoded = decoded.rescaled(std::min(decoded.getWidth(), 320),
                                       std::min(decoded.getHeight(), 120),
                                       juce::Graphics::mediumResamplingQuality);
        }

        if (!aliveFlag->load())
            return;

        {
            std::scoped_lock lock(cacheMutex);
            pendingImages.erase(key);
            if (decoded.isValid())
            {
                imageCache[key] = std::move(decoded);
                touchImageLruLocked(key);
            }
        }

        juce::MessageManager::callAsync([this, aliveFlag]
        {
            if (aliveFlag->load() && onAssetReady)
                onAssetReady();
        });
    });

    return {};
}

void BrowserThumbnails::paintThumbnail(juce::Graphics& g,
                                       juce::Rectangle<float> bounds,
                                       const juce::String& thumbnailKey,
                                       const juce::File& thumbnailFile,
                                       const workspace::Palette& palette)
{
    if (thumbnailFile.existsAsFile())
    {
        const auto img = getOrRequestImage(thumbnailFile);
        if (img.isValid())
        {
            g.setColour(juce::Colour(0xff14181b));
            g.fillRoundedRectangle(bounds, 2.5f);
            g.drawImageWithin(img,
                              static_cast<int>(bounds.getX() + 1.0f),
                              static_cast<int>(bounds.getY() + 1.0f),
                              static_cast<int>(bounds.getWidth() - 2.0f),
                              static_cast<int>(bounds.getHeight() - 2.0f),
                              juce::RectanglePlacement::centred);
            g.setColour(palette.line);
            g.drawRoundedRectangle(bounds, 2.5f, 1.0f);
            return;
        }
    }

    paintProceduralCard(g, bounds, thumbnailKey, palette);
}

std::shared_ptr<const WaveformPeakData> BrowserThumbnails::getOrRequestPeaks(const juce::File& audioFile)
{
    if (!audioFile.existsAsFile())
        return {};

    const auto key = audioFile.getFullPathName().toStdString();
    {
        std::scoped_lock lock(cacheMutex);
        if (auto it = peakCache.find(key); it != peakCache.end())
        {
            touchPeakLruLocked(key);
            return it->second;
        }
        if (pendingPeaks.count(key) > 0)
            return {};
        pendingPeaks.insert(key);
    }

    auto aliveFlag = alive;
    workerPool.addJob([this, aliveFlag, audioFile, key]
    {
        if (!aliveFlag->load())
            return;

        auto data = std::make_shared<WaveformPeakData>();
        data->file = audioFile;

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        if (std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(audioFile)); reader != nullptr)
        {
            const auto totalFrames = reader->lengthInSamples;
            data->stats.sampleRateHz = reader->sampleRate;
            data->stats.bitDepth = static_cast<int>(reader->bitsPerSample);
            data->stats.numChannels = static_cast<int>(reader->numChannels);
            data->stats.durationSeconds = reader->sampleRate > 0.0
                ? static_cast<double>(totalFrames) / reader->sampleRate : 0.0;

            if (totalFrames > 0)
            {
                data->minPeaks.assign(static_cast<std::size_t>(peakBinCount), 0.0f);
                data->maxPeaks.assign(static_cast<std::size_t>(peakBinCount), 0.0f);

                const int numCh = std::max(1, std::min(2, static_cast<int>(reader->numChannels)));
                const juce::int64 chunkSize = 8192;
                juce::AudioBuffer<float> buffer(numCh, static_cast<int>(chunkSize));
                juce::int64 pos = 0;

                while (pos < totalFrames && aliveFlag->load())
                {
                    const int toRead = static_cast<int>(std::min(chunkSize, totalFrames - pos));
                    if (!reader->read(&buffer, 0, toRead, pos, true, numCh > 1))
                        break;

                    for (int i = 0; i < toRead; ++i)
                    {
                        float sample = buffer.getSample(0, i);
                        if (numCh > 1)
                            sample = 0.5f * (sample + buffer.getSample(1, i));

                        const auto bin = static_cast<std::size_t>(
                            std::clamp(static_cast<int>(((pos + i) * peakBinCount) / totalFrames), 0, peakBinCount - 1));
                        data->minPeaks[bin] = std::min(data->minPeaks[bin], sample);
                        data->maxPeaks[bin] = std::max(data->maxPeaks[bin], sample);
                    }
                    pos += toRead;
                }
                data->valid = true;
            }
        }

        if (!aliveFlag->load())
            return;

        {
            std::scoped_lock lock(cacheMutex);
            pendingPeaks.erase(key);
            peakCache[key] = data;
            touchPeakLruLocked(key);
        }

        juce::MessageManager::callAsync([this, aliveFlag]
        {
            if (aliveFlag->load() && onAssetReady)
                onAssetReady();
        });
    });

    return {};
}

void BrowserThumbnails::paintNodeIcon(juce::Graphics& g,
                                      juce::Rectangle<float> r,
                                      IconType icon,
                                      juce::Colour colour)
{
    g.setColour(colour);
    const auto x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    const juce::PathStrokeType stroke(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    switch (icon)
    {
        case IconType::projectFolder:
        case IconType::folder:
        case IconType::recentFolder:
        case IconType::historyFolder:
        {
            juce::Path folder;
            folder.startNewSubPath(x + 1.5f, y + h * 0.28f);
            folder.lineTo(x + w * 0.42f, y + h * 0.28f);
            folder.lineTo(x + w * 0.54f, y + h * 0.40f);
            folder.lineTo(x + w - 1.5f, y + h * 0.40f);
            folder.lineTo(x + w - 1.5f, y + h - 2.0f);
            folder.lineTo(x + 1.5f, y + h - 2.0f);
            folder.closeSubPath();
            g.setColour(colour.withAlpha(0.22f));
            g.fillPath(folder);
            g.setColour(colour);
            g.strokePath(folder, stroke);
            if (icon == IconType::historyFolder || icon == IconType::recentFolder)
            {
                const float cx = x + w * 0.58f, cy = y + h * 0.66f;
                g.drawEllipse(cx - 2.6f, cy - 2.6f, 5.2f, 5.2f, 1.0f);
                g.drawLine(cx, cy - 1.5f, cx, cy, 1.0f);
                g.drawLine(cx, cy, cx + 1.4f, cy, 1.0f);
            }
            break;
        }
        case IconType::undoArrow:
        {
            juce::Path p;
            p.startNewSubPath(x + w * 0.40f, y + h * 0.28f);
            p.lineTo(x + w * 0.18f, y + h * 0.48f);
            p.lineTo(x + w * 0.40f, y + h * 0.68f);
            g.strokePath(p, stroke);
            juce::Path arc;
            arc.startNewSubPath(x + w * 0.22f, y + h * 0.48f);
            arc.lineTo(x + w * 0.68f, y + h * 0.48f);
            arc.quadraticTo(x + w * 0.88f, y + h * 0.48f, x + w * 0.88f, y + h * 0.68f);
            arc.quadraticTo(x + w * 0.88f, y + h * 0.85f, x + w * 0.58f, y + h * 0.85f);
            g.strokePath(arc, stroke);
            break;
        }
        case IconType::note:
        {
            g.fillEllipse(x + w * 0.22f, y + h * 0.62f, w * 0.30f, h * 0.24f);
            g.drawLine(x + w * 0.50f, y + h * 0.72f, x + w * 0.50f, y + h * 0.18f, 1.4f);
            g.drawLine(x + w * 0.50f, y + h * 0.18f, x + w * 0.82f, y + h * 0.28f, 1.8f);
            break;
        }
        case IconType::plug:
        {
            g.drawLine(x + w * 0.36f, y + h * 0.16f, x + w * 0.36f, y + h * 0.38f, 1.3f);
            g.drawLine(x + w * 0.64f, y + h * 0.16f, x + w * 0.64f, y + h * 0.38f, 1.3f);
            g.drawRoundedRectangle(x + w * 0.24f, y + h * 0.38f, w * 0.52f, h * 0.32f, 2.5f, 1.25f);
            g.drawLine(x + w * 0.50f, y + h * 0.70f, x + w * 0.50f, y + h * 0.88f, 1.3f);
            break;
        }
        case IconType::keys:
        {
            auto box = r.reduced(1.5f, 2.5f);
            g.drawRoundedRectangle(box, 1.5f, 1.2f);
            const float third = box.getWidth() / 3.0f;
            g.drawVerticalLine(static_cast<int>(box.getX() + third), box.getY(), box.getBottom());
            g.drawVerticalLine(static_cast<int>(box.getX() + third * 2.0f), box.getY(), box.getBottom());
            g.fillRect(box.getX() + third * 0.65f, box.getY(), third * 0.45f, box.getHeight() * 0.55f);
            g.fillRect(box.getX() + third * 1.65f, box.getY(), third * 0.45f, box.getHeight() * 0.55f);
            break;
        }
        case IconType::knob:
        {
            const auto dial = r.reduced(2.5f);
            g.drawEllipse(dial, 1.25f);
            g.drawLine(dial.getCentreX(), dial.getCentreY(), dial.getCentreX(), dial.getY() + 1.5f, 1.3f);
            break;
        }
        case IconType::waveform:
        {
            juce::Path wave;
            wave.startNewSubPath(x + 1.0f, y + h * 0.5f);
            wave.lineTo(x + w * 0.25f, y + h * 0.5f);
            wave.lineTo(x + w * 0.36f, y + h * 0.22f);
            wave.lineTo(x + w * 0.50f, y + h * 0.80f);
            wave.lineTo(x + w * 0.64f, y + h * 0.28f);
            wave.lineTo(x + w * 0.76f, y + h * 0.58f);
            wave.lineTo(x + w - 1.0f, y + h * 0.5f);
            g.strokePath(wave, stroke);
            break;
        }
        case IconType::gear:
        {
            const float cx = r.getCentreX(), cy = r.getCentreY();
            g.drawEllipse(cx - 2.6f, cy - 2.6f, 5.2f, 5.2f, 1.3f);
            for (int i = 0; i < 8; ++i)
            {
                const float a = static_cast<float>(i) * juce::MathConstants<float>::pi * 0.25f;
                g.drawLine(cx + std::cos(a) * 3.4f, cy + std::sin(a) * 3.4f,
                           cx + std::cos(a) * 5.2f, cy + std::sin(a) * 5.2f, 1.25f);
            }
            break;
        }
        case IconType::projectFile:
        {
            auto doc = r.reduced(2.5f, 1.5f);
            g.drawRoundedRectangle(doc, 1.5f, 1.2f);
            g.drawHorizontalLine(static_cast<int>(doc.getY() + doc.getHeight() * 0.42f), doc.getX() + 2.0f, doc.getRight() - 2.0f);
            g.drawHorizontalLine(static_cast<int>(doc.getY() + doc.getHeight() * 0.68f), doc.getX() + 2.0f, doc.getRight() - 3.5f);
            break;
        }
    }
}

void BrowserThumbnails::paintInspectorWatermark(juce::Graphics& g,
                                                juce::Rectangle<float> r,
                                                WatermarkType type,
                                                juce::Colour colour)
{
    g.setColour(colour);
    const juce::PathStrokeType stroke(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    switch (type)
    {
        case WatermarkType::backupFolder:
        {
            juce::Path folder;
            folder.startNewSubPath(r.getX() + 6.0f, r.getY() + 18.0f);
            folder.lineTo(r.getX() + r.getWidth() * 0.42f, r.getY() + 18.0f);
            folder.lineTo(r.getX() + r.getWidth() * 0.52f, r.getY() + 28.0f);
            folder.lineTo(r.getRight() - 6.0f, r.getY() + 28.0f);
            folder.lineTo(r.getRight() - 6.0f, r.getBottom() - 8.0f);
            folder.lineTo(r.getX() + 6.0f, r.getBottom() - 8.0f);
            folder.closeSubPath();
            g.strokePath(folder, stroke);
            break;
        }
        case WatermarkType::synthPlugin:
        {
            const auto box = r.reduced(10.0f, 18.0f);
            g.drawRoundedRectangle(box, 5.0f, 2.8f);
            g.drawEllipse(box.getX() + 10.0f, box.getY() + 10.0f, 14.0f, 14.0f, 2.4f);
            g.drawEllipse(box.getCentreX() - 7.0f, box.getY() + 10.0f, 14.0f, 14.0f, 2.4f);
            g.drawEllipse(box.getRight() - 24.0f, box.getY() + 10.0f, 14.0f, 14.0f, 2.4f);
            break;
        }
        case WatermarkType::projectTree:
        {
            const float x = r.getX() + 18.0f;
            g.drawLine(x, r.getY() + 14.0f, x, r.getBottom() - 14.0f, 3.0f);
            for (int i = 0; i < 3; ++i)
            {
                const float y = r.getY() + 24.0f + static_cast<float>(i) * 18.0f;
                g.drawLine(x, y, x + 16.0f, y, 2.6f);
                g.drawRoundedRectangle(x + 20.0f, y - 6.0f, 32.0f, 12.0f, 2.5f, 2.4f);
            }
            break;
        }
        case WatermarkType::audioWave:
        {
            juce::Path wave;
            const float cy = r.getCentreY();
            wave.startNewSubPath(r.getX() + 6.0f, cy);
            wave.lineTo(r.getX() + 20.0f, cy);
            wave.lineTo(r.getX() + 30.0f, cy - 22.0f);
            wave.lineTo(r.getX() + 42.0f, cy + 24.0f);
            wave.lineTo(r.getX() + 56.0f, cy - 18.0f);
            wave.lineTo(r.getX() + 68.0f, cy + 12.0f);
            wave.lineTo(r.getRight() - 6.0f, cy);
            g.strokePath(wave, stroke);
            break;
        }
    }
}

} // namespace musika::ui
