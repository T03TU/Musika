// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "PlaylistComponent.h"
#include "ChannelCustomizeDialog.h"
#include "ViewportLayout.h"
#include "WorkspaceTheme.h"
#include "../engine/StreamSource.h"
#include <algorithm>
#include <cmath>

namespace musika::ui
{
using namespace engine;

PlaylistComponent::PlaylistComponent(Project& state, juce::Viewport& viewport) : project(state), view(viewport)
{
    setWantsKeyboardFocus(true);
    setTitle("Playlist");
}

float PlaylistComponent::xAt(double beat) const noexcept
{
    return static_cast<float>(headerWidth + beat * pixelsPerBar / 4.0);
}

Tick PlaylistComponent::tickAt(int x, bool nearest) const noexcept
{
    const auto raw = static_cast<double>(x - headerWidth) * ticksPerBar / pixelsPerBar;
    const auto scaled = raw / snap;
    return std::clamp(static_cast<Tick>(nearest ? std::round(scaled) : std::floor(scaled)) * snap, 0, timelineLimit - 1);
}

int PlaylistComponent::laneAt(int y) const noexcept
{
    return y < rulerHeight ? -1 : (y - rulerHeight) / laneHeight;
}

juce::Rectangle<float> PlaylistComponent::bounds(const Clip& clip) const
{
    const auto x = xAt(toBeats(clip.start));
    const auto width = static_cast<float>(project.clipBeats(clip) * pixelsPerBar / 4.0);
    return { x + 1.0f, static_cast<float>(rulerHeight + clip.lane * laneHeight + 3),
             std::max(3.0f, width - 2.0f), static_cast<float>(laneHeight - 6) };
}

juce::Rectangle<float> PlaylistComponent::automationBodyRect(const juce::Rectangle<float>& area) const noexcept
{
    return area.withTrimmedTop(std::min(autoHeaderHeight, area.getHeight())).reduced(2.0f, 3.0f);
}

void PlaylistComponent::setTimeSelection(Tick startTick, Tick endTick)
{
    const Tick lo = std::clamp(std::min(startTick, endTick), 0, timelineLimit);
    const Tick hi = std::clamp(std::max(startTick, endTick), 0, timelineLimit);
    const auto next = hi > lo ? std::optional<std::pair<Tick, Tick>> { std::make_pair(lo, hi) }
                              : std::optional<std::pair<Tick, Tick>> {};
    if (next != timeSelection)
    {
        timeSelection = next;
        if (onTimeSelectionChanged)
            onTimeSelectionChanged(timeSelection);
    }
    repaint();
}

void PlaylistComponent::clearTimeSelection() noexcept
{
    if (timeSelection.has_value())
    {
        timeSelection.reset();
        if (onTimeSelectionChanged)
            onTimeSelectionChanged(timeSelection);
        repaint();
    }
}

void PlaylistComponent::fit()
{
    double end = 0.0;
    for (const auto& clip : project.clips)
        end = std::max(end, toBeats(clip.start) + project.clipBeats(clip));
    if (timeSelection)
        end = std::max(end, toBeats(timeSelection->second));
    const auto bars = static_cast<int>(std::clamp(std::ceil(end / 4.0) + 8.0, 16.0, static_cast<double>(maxBars)));
    fillViewport(*this, view, headerWidth + bars * pixelsPerBar, rulerHeight + project.lanes.size() * laneHeight);
}

void PlaylistComponent::paint(juce::Graphics& g)
{
    using namespace workspace;
    const auto& [background, panel, canvas, raised, line, text, muted, accent, audio, signal] = colours(*this);
    g.fillAll(canvas);
    const auto visible = g.getClipBounds();
    const int rulerY = view.getViewPositionY();
    g.setFont(font(13.0f, juce::Font::bold));
    for (int lane = 0; lane < project.lanes.size(); ++lane)
    {
        const int y = rulerHeight + lane * laneHeight;
        if (y >= visible.getBottom() || y + laneHeight < visible.getY())
            continue;
        const auto customArgb = project.laneColour(lane);
        const bool hasCustom = customArgb != 0u;
        const auto laneCol = juce::Colour(customArgb);

        g.setColour(lane % 2 == 0 ? panel : canvas);
        g.fillRect(visible.getX(), y, visible.getWidth(), laneHeight - 1);
        if (hasCustom)
        {
            g.setColour(laneCol.withAlpha(0.06f));
            g.fillRect(visible.getX(), y, visible.getWidth(), laneHeight - 1);
        }

        g.setColour(lane % 2 == 0 ? raised : panel);
        g.fillRect(0, y, headerWidth - 1, laneHeight - 1);
        if (hasCustom)
        {
            g.setColour(laneCol.withAlpha(0.20f));
            g.fillRect(0, y, headerWidth - 1, laneHeight - 1);
        }

        g.setColour(text);
        g.drawFittedText(project.lanes[lane], { 12, y, headerWidth - 26, laneHeight },
                         juce::Justification::centredLeft, 1);

        const float level = static_cast<std::size_t>(lane) < lastLaneActivity.size()
            ? std::clamp(lastLaneActivity[static_cast<std::size_t>(lane)], 0.0f, 1.0f)
            : 0.0f;
        const auto lightBar = juce::Rectangle<float>(static_cast<float>(headerWidth - 9),
                                                     static_cast<float>(y + 5),
                                                     5.0f,
                                                     static_cast<float>(std::max(1, laneHeight - 11)));
        const auto baseCol = hasCustom ? laneCol : signal;
        if (level > 0.02f)
        {
            g.setColour(baseCol.withAlpha(0.28f * level));
            g.fillRoundedRectangle(lightBar.expanded(1.5f, 1.0f), 3.0f);
            const auto litCol = baseCol.interpolatedWith(text, 0.35f * level);
            g.setColour(litCol.withAlpha(0.35f + 0.65f * level));
            g.fillRoundedRectangle(lightBar, 2.0f);
        }
        else
        {
            g.setColour(baseCol.withAlpha(0.22f));
            g.fillRoundedRectangle(lightBar, 2.0f);
        }
    }

    const auto beatWidth = pixelsPerBar / 4.0f;
    const int first = std::max(0, static_cast<int>((visible.getX() - headerWidth) / beatWidth));
    const int last = std::min(maxBars * 4, static_cast<int>((visible.getRight() - headerWidth) / beatWidth) + 1);
    for (int beat = first; beat <= last; ++beat)
    {
        const auto x = static_cast<int>(xAt(beat));
        g.setColour(beat % 16 == 0 ? muted.withAlpha(0.42f) : beat % 4 == 0 ? line : line.withAlpha(0.38f));
        if (visible.getBottom() > rulerY + rulerHeight)
            g.drawVerticalLine(x, static_cast<float>(rulerY + rulerHeight), static_cast<float>(visible.getBottom()));
    }

    if (timeSelection && timeSelection->second > timeSelection->first)
    {
        const float selAlpha = loopEnabled ? 1.0f : 0.45f;
        const float selX0 = std::max(static_cast<float>(headerWidth), xAt(toBeats(timeSelection->first)));
        const float selX1 = std::max(selX0, xAt(toBeats(timeSelection->second)));
        const float laneTop = static_cast<float>(rulerY + rulerHeight);
        const float laneBot = static_cast<float>(visible.getBottom());
        if (laneBot > laneTop)
        {
            g.setColour(accent.withAlpha(0.10f * selAlpha));
            g.fillRect(selX0, laneTop, selX1 - selX0, laneBot - laneTop);
            g.setColour(accent.withAlpha(0.45f * selAlpha));
            g.drawVerticalLine(static_cast<int>(selX0), laneTop, laneBot);
            g.drawVerticalLine(static_cast<int>(selX1), laneTop, laneBot);
        }
    }

    const auto drawAutomationClip = [&](const Clip& clip, const juce::Rectangle<float>& area)
    {
        const auto* autoCh = project.findAutomationChannel(clip.automationChannelId);
        const juce::Colour baseAmber = autoCh != nullptr
            ? juce::Colour(autoCh->automation->colourArgb)
            : juce::Colour(0xffff9c2au);
        const bool isMuted = autoCh != nullptr && autoCh->mix.muted;
        const auto clipColour = isMuted ? baseAmber.interpolatedWith(muted, 0.55f) : baseAmber;

        g.setColour(clipColour.interpolatedWith(panel, 0.78f));
        g.fillRoundedRectangle(area, 5.0f);

        const float headerH = std::min(autoHeaderHeight, area.getHeight());
        const auto headerRect = area.withHeight(headerH);
        g.setColour(clipColour.withAlpha(isMuted ? 0.22f : 0.36f));
        g.fillRoundedRectangle(headerRect, 4.0f);
        g.setColour(clipColour.withAlpha(0.88f));
        g.fillRoundedRectangle(area.withWidth(std::min(3.0f, area.getWidth())).reduced(0.0f, 2.0f), 1.5f);

        if (autoCh != nullptr && clip.automationLength > 0)
        {
            const auto body = automationBodyRect(area);
            if (body.getWidth() >= 6.0f && body.getHeight() >= 8.0f)
            {
                const auto& data = *autoCh->automation;
                const int sampleCols = std::clamp(static_cast<int>(std::ceil(body.getWidth() / 2.0f)), 2, 512);
                juce::Path splinePath;
                juce::Path lfoPath;

                for (int s = 0; s <= sampleCols; ++s)
                {
                    const double u = static_cast<double>(s) / static_cast<double>(sampleCols);
                    const double localTick = static_cast<double>(clip.automationStart)
                        + u * static_cast<double>(clip.automationLength);
                    const double rawVal = evaluateRawSpline(data.nodes, localTick);
                    const float px = body.getX() + static_cast<float>(u) * body.getWidth();
                    const float py = body.getBottom() - static_cast<float>(std::clamp(rawVal, 0.0, 1.0)) * body.getHeight();

                    if (s == 0)
                        splinePath.startNewSubPath(px, py);
                    else
                        splinePath.lineTo(px, py);

                    if (data.lfo.enabled)
                    {
                        const double localBeats = localTick / static_cast<double>(ticksPerBeat);
                        const double lfoVal = evaluateClipLfo(data.lfo, localBeats);
                        const double level = std::clamp(data.lfo.level, -1.0, 1.0);
                        double combinedVal = rawVal;
                        if (data.lfo.mode == LfoCombinerMode::multiply)
                            combinedVal = rawVal * (1.0 + lfoVal * level);
                        else
                            combinedVal = rawVal + lfoVal * level * 0.5;
                        combinedVal = std::clamp(combinedVal, 0.0, 1.0);
                        const float ly = body.getBottom()
                            - static_cast<float>(combinedVal) * body.getHeight();
                        if (s == 0)
                            lfoPath.startNewSubPath(px, ly);
                        else
                            lfoPath.lineTo(px, ly);
                    }
                }

                juce::Path areaFill = splinePath;
                areaFill.lineTo(body.getRight(), body.getBottom());
                areaFill.lineTo(body.getX(), body.getBottom());
                areaFill.closeSubPath();
                g.setColour(clipColour.withAlpha(isMuted ? 0.10f : 0.20f));
                g.fillPath(areaFill);

                g.setColour(clipColour.withAlpha(isMuted ? 0.55f : 0.95f));
                g.strokePath(splinePath, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

                if (data.lfo.enabled)
                {
                    juce::Path dashed;
                    const float dashes[2] { 4.0f, 3.0f };
                    juce::PathStrokeType(1.3f).createDashedStroke(dashed, lfoPath, dashes, 2);
                    g.setColour(juce::Colour(0xffb48eff).withAlpha(isMuted ? 0.45f : 0.9f));
                    g.fillPath(dashed);
                }

                const Tick clipEnd = clip.automationStart + clip.automationLength;
                const bool clipIsSelected = isClipSelected(clip.id);
                for (std::size_t i = 0; i < data.nodes.size(); ++i)
                {
                    const auto& n = data.nodes[i];
                    if (n.tick >= clip.automationStart && n.tick <= clipEnd)
                    {
                        const auto pt = autoPointFor(clip, body, n.tick, n.value);
                        const bool nodeSelected = clipIsSelected && selectedAutoNodes.count(static_cast<int>(i)) > 0;
                        if (nodeSelected)
                        {
                            g.setColour(juce::Colours::white.withAlpha(0.9f));
                            g.drawEllipse(pt.x - 5.2f, pt.y - 5.2f, 10.4f, 10.4f, 1.5f);
                        }
                        g.setColour(panel);
                        g.fillEllipse(pt.x - 4.2f, pt.y - 4.2f, 8.4f, 8.4f);
                        g.setColour(nodeSelected ? juce::Colours::white : clipColour);
                        g.fillEllipse(pt.x - 3.0f, pt.y - 3.0f, 6.0f, 6.0f);
                    }

                    if (i + 1 < data.nodes.size() && data.nodes[i + 1].curve != CurveType::hold)
                    {
                        const auto& next = data.nodes[i + 1];
                        const Tick midTick = static_cast<Tick>(std::llround(0.5 * (static_cast<double>(n.tick) + static_cast<double>(next.tick))));
                        if (midTick >= clip.automationStart && midTick <= clipEnd)
                        {
                            const double midVal = evaluateRawSpline(data.nodes, static_cast<double>(midTick));
                            const auto mpt = autoPointFor(clip, body, midTick, midVal);
                            g.setColour(panel.withAlpha(0.85f));
                            g.fillEllipse(mpt.x - 3.2f, mpt.y - 3.2f, 6.4f, 6.4f);
                            g.setColour(juce::Colour(0xff5ce6b8));
                            g.drawEllipse(mpt.x - 3.2f, mpt.y - 3.2f, 6.4f, 6.4f, 1.25f);
                        }
                    }
                }
            }
        }

        auto label = autoCh != nullptr ? autoCh->name : ("Automation #" + juce::String(clip.automationChannelId));
        if (isMuted)
            label += " [MUTE]";
        g.setColour(text);
        g.setFont(font(11.5f, juce::Font::bold));
        g.drawFittedText(label, headerRect.toNearestInt().reduced(6, 1), juce::Justification::centredLeft, 1);

        if (isClipSelected(clip.id))
        {
            g.setColour(clipColour);
            g.drawRoundedRectangle(area, 5.0f, 1.5f);
        }
        if (autoGesture == AutoGesture::marquee && clip.id == autoEditClipId && !autoMarqueeRect.isEmpty())
        {
            g.setColour(accent.withAlpha(0.16f));
            g.fillRect(autoMarqueeRect);
            g.setColour(accent.withAlpha(0.85f));
            g.drawRect(autoMarqueeRect, 1.0f);
        }
    };

    const auto drawClip = [&](const Clip& clip)
    {
        const auto area = bounds(clip);
        if (!area.intersects(visible.toFloat()))
            return;
        if (clip.isAutomation())
        {
            drawAutomationClip(clip, area);
            return;
        }
        const auto* asset = project.findAsset(clip.assetId);
        const auto* pattern = project.findPattern(clip.patternId);
        const auto* linked = asset != nullptr ? project.findSamplerForAsset(*asset) : nullptr;
        const auto activeSample = linked != nullptr
            ? ((linked->sampler.keepOnDisk || !linked->cachedSample) ? linked->sample : linked->cachedSample)
            : std::shared_ptr<const Sample> {};
        const bool hasWave = activeSample != nullptr && activeSample->audio.getNumSamples() > 0 && activeSample->audio.getNumChannels() > 0;
        const bool missing = asset != nullptr && !hasWave && (!asset->stream || asset->stream->failed());
        const bool mutedSampler = linked != nullptr && linked->mix.muted;
        const auto clipColour = missing ? juce::Colour(0xfff2a098)
            : mutedSampler ? muted.withAlpha(0.7f)
            : asset ? audio : accent;
        g.setColour(clipColour.interpolatedWith(panel, 0.72f));
        g.fillRoundedRectangle(area, 5.0f);
        g.setColour(clipColour.withAlpha(0.85f));
        g.fillRoundedRectangle(area.withWidth(std::min(3.0f, area.getWidth())).reduced(0.0f, 2.0f), 1.5f);
        if (pattern != nullptr && area.getWidth() > 18.0f)
        {
            const auto score = area.withTrimmedTop(23.0f).reduced(7.0f, 4.0f);
            if (score.getWidth() > 2.0f && score.getHeight() > 2.0f)
            {
                const auto& rows = pattern->data.getChannels();
                const auto scale = score.getWidth() / static_cast<float>(std::max(1, pattern->data.length()));
                const float visLeft = static_cast<float>(visible.getX());
                const float visRight = static_cast<float>(visible.getRight());
                const int firstStep = std::max(0, static_cast<int>(std::floor((visLeft - score.getX()) / (static_cast<float>(ticksPerStep) * scale))));
                const int lastStep = std::min(pattern->data.stepCount() - 1,
                                              static_cast<int>(std::ceil((visRight - score.getX()) / (static_cast<float>(ticksPerStep) * scale))));

                int minPitch = 127;
                int maxPitch = 0;
                int stepRowCount = 0;
                for (const auto& row : rows)
                {
                    if (row.steps.any())
                        ++stepRowCount;
                    for (const auto& note : row.notes)
                    {
                        minPitch = std::min(minPitch, note.noteNumber);
                        maxPitch = std::max(maxPitch, note.noteNumber);
                    }
                }

                const float usableH = std::max(2.0f, score.getHeight() - 2.0f);
                const int pitchSpan = maxPitch - minPitch;
                int activeStepRow = 0;
                g.setColour(clipColour.withAlpha(0.75f));
                for (const auto& row : rows)
                {
                    if (row.steps.any())
                    {
                        const float y = stepRowCount <= 1
                            ? score.getCentreY() - 1.0f
                            : score.getY() + usableH * (static_cast<float>(activeStepRow) / static_cast<float>(stepRowCount - 1));
                        for (int step = firstStep; step <= lastStep; ++step)
                        {
                            if (!row.steps[static_cast<std::size_t>(step)])
                                continue;
                            const float nx = score.getX() + static_cast<float>(step * ticksPerStep) * scale;
                            const float nw = std::max(1.0f, static_cast<float>(ticksPerStep) * scale * 0.61f);
                            g.fillRect(nx, y, nw, 2.0f);
                        }
                        ++activeStepRow;
                    }
                    for (const auto& note : row.notes)
                    {
                        const float nx = score.getX() + static_cast<float>(note.start) * scale;
                        const float nw = std::max(1.5f, static_cast<float>(note.duration) * scale);
                        if (nx + nw < visLeft || nx > visRight)
                            continue;
                        const float ny = pitchSpan > 0
                            ? score.getBottom() - 2.0f - usableH * static_cast<float>(note.noteNumber - minPitch) / static_cast<float>(pitchSpan)
                            : score.getY() + usableH * 0.5f - usableH * 0.25f * (static_cast<float>((note.noteNumber % 12) - 6) / 6.0f);
                        g.fillRect(nx, std::clamp(ny, score.getY(), score.getBottom() - 2.0f), nw, 2.0f);
                    }
                }
            }
        }
        if (asset != nullptr && (hasWave || asset->stream) && area.getWidth() >= 12.0f)
        {
            auto wave = area.withTrimmedTop(21.0f).reduced(3.0f, 4.0f);
            auto x = std::max(static_cast<int>(wave.getX()), visible.getX());
            const auto limit = std::min(static_cast<int>(wave.getRight()), visible.getRight());
            const float gainVisual = linked != nullptr
                ? (linked->mix.muted ? 0.35f : std::clamp(linked->mix.gain / 0.8f, 0.1f, 1.4f))
                : 1.0f;
            const double assetTotalFrames = static_cast<double>(std::max<juce::int64>(1, asset->frames));
            const float startOffset = linked != nullptr ? std::clamp(linked->sampler.startOffset, 0.0f, 0.999f) : 0.0f;
            const std::array<float, 512>* samplePeaks = hasWave ? &peaksForSample(*activeSample) : nullptr;
            g.setColour(clipColour.withAlpha(mutedSampler ? 0.45f : 0.85f));
            for (; x < limit; ++x)
            {
                const auto fraction = std::clamp((x - wave.getX()) / wave.getWidth(), 0.0f, 1.0f);
                const float effFraction = std::clamp(startOffset + fraction * (1.0f - startOffset), 0.0f, 1.0f);
                const double frame = static_cast<double>(clip.sourceStart) + effFraction * static_cast<double>(clip.sourceLength);
                const int bin = std::clamp(static_cast<int>(frame * StreamSource::waveformBins / assetTotalFrames),
                                           0, StreamSource::waveformBins - 1);
                const float peakVal = samplePeaks != nullptr
                    ? (*samplePeaks)[static_cast<std::size_t>(bin)]
                    : asset->stream->peak(bin);
                const auto height = std::min(1.0f, peakVal * gainVisual) * wave.getHeight() * 0.5f;
                g.drawVerticalLine(x, wave.getCentreY() - height, wave.getCentreY() + height);
            }
            const auto drawFade = [&](juce::int64 length, juce::int64 offset, float x, float direction)
            {
                if (length <= offset)
                    return;
                const auto visibleFrames = std::min(length - offset, clip.sourceLength);
                const auto width = area.getWidth() * static_cast<float>(static_cast<double>(visibleFrames) / static_cast<double>(clip.sourceLength));
                const auto y = [&](juce::int64 frame)
                {
                    return area.getY() + 16.0f - 13.0f * static_cast<float>(static_cast<double>(offset + frame) / static_cast<double>(length));
                };
                g.drawLine(x, y(0), x + direction * width, y(visibleFrames));
            };
            g.setColour(clipColour.interpolatedWith(text, 0.4f));
            drawFade(clip.fadeIn, clip.fadeInOffset, area.getX(), 1.0f);
            drawFade(clip.fadeOut, clip.fadeOutOffset, area.getRight(), -1.0f);
        }
        auto name = asset != nullptr ? asset->file.getFileNameWithoutExtension()
                                     : pattern != nullptr ? pattern->data.getName() : juce::String();
        if (linked != nullptr && asset != nullptr)
        {
            juce::String tags;
            if (linked->mix.muted) tags += " [MUTE]";
            if (linked->sampler.tools.reverse && !linked->sampler.keepOnDisk) tags += " [REV]";
            const double st = static_cast<double>(linked->sampler.pitchKnob)
                * static_cast<double>(std::clamp(linked->sampler.pitchRangeSemitones, 1, 48));
            if (std::abs(st) >= 0.05)
                tags += " [" + juce::String(st > 0 ? "+" : "") + juce::String(st, 1) + "st]";
            if (std::abs(linked->sampler.stretchMul - 1.0f) >= 0.02f)
                tags += " [" + juce::String(static_cast<int>(std::llround(linked->sampler.stretchMul * 100.0f))) + "%]";
            name += tags;
        }
        g.setColour(text);
        g.setFont(font(13.0f, juce::Font::bold));
        g.drawFittedText(missing ? "Missing: " + name : name, area.toNearestInt().withHeight(23).reduced(6, 2),
                         juce::Justification::centredLeft, 1);
        if (isClipSelected(clip.id))
        {
            g.setColour(clipColour);
            g.drawRoundedRectangle(area, 5.0f, 1.5f);
        }
    };
    const auto isPreviewed = [&](int id)
    {
        if (preview && preview->id == id)
            return true;
        return std::any_of(multiPreview.begin(), multiPreview.end(),
                           [id](const Clip& c) { return c.id == id; });
    };
    for (const auto& clip : project.clips)
        if (!isPreviewed(clip.id))
            drawClip(clip);
    if (preview)
        drawClip(*preview);
    for (const auto& clip : multiPreview)
        drawClip(clip);

    if (clipMarquee && !clipMarqueeRect.isEmpty())
    {
        g.setColour(accent.withAlpha(0.15f));
        g.fillRect(clipMarqueeRect);
        g.setColour(accent);
        g.drawRect(clipMarqueeRect, 1.0f);
    }

    if (project.clips.empty())
    {
        const juce::Rectangle<int> card(headerWidth + 25, rulerHeight + 25, std::min(330, std::max(200, view.getViewWidth() - headerWidth - 42)), 74);
        g.setColour(panel);
        g.fillRoundedRectangle(card.toFloat(), 8.0f);
        g.setColour(line);
        g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 8.0f, 1.0f);
        auto copy = card.reduced(14, 11);
        g.setColour(text);
        g.setFont(font(16.0f, juce::Font::bold));
        g.drawText("Start your arrangement", copy.removeFromTop(24), juce::Justification::centredLeft);
        g.setColour(muted);
        g.setFont(font(12.0f));
        g.drawFittedText("Drop audio here or click a lane to place a pattern.", copy, juce::Justification::centredLeft, 2);
    }

    g.setColour(panel);
    g.fillRect(0, rulerY, getWidth(), rulerHeight);
    if (timeSelection && timeSelection->second > timeSelection->first)
    {
        const float selAlpha = loopEnabled ? 1.0f : 0.45f;
        const float selX0 = std::max(static_cast<float>(headerWidth), xAt(toBeats(timeSelection->first)));
        const float selX1 = std::max(selX0, xAt(toBeats(timeSelection->second)));
        const float rTop = static_cast<float>(rulerY);
        const float rBot = static_cast<float>(rulerY + rulerHeight);
        g.setColour(accent.withAlpha(0.24f * selAlpha));
        g.fillRect(selX0, rTop, selX1 - selX0, static_cast<float>(rulerHeight));
        g.setColour(accent.withAlpha(selAlpha));
        g.fillRect(selX0, rTop, selX1 - selX0, 3.0f);
        g.drawVerticalLine(static_cast<int>(selX0), rTop, rBot);
        g.drawVerticalLine(static_cast<int>(selX1), rTop, rBot);
        if (selX1 - selX0 >= 10.0f)
        {
            g.fillRect(selX0, rBot - 2.0f, 5.0f, 2.0f);
            g.fillRect(selX1 - 5.0f, rBot - 2.0f, 5.0f, 2.0f);
        }
    }
    g.setColour(muted);
    g.setFont(font(13.0f, juce::Font::bold));
    g.drawText("LANES", 12, rulerY, headerWidth - 20, rulerHeight, juce::Justification::centredLeft);
    for (int beat = first / 4 * 4; beat <= last; beat += 4)
    {
        const auto x = static_cast<int>(xAt(beat));
        g.setColour(beat % 16 == 0 ? muted.withAlpha(0.42f) : line);
        g.drawVerticalLine(x, static_cast<float>(rulerY), static_cast<float>(rulerY + rulerHeight));
        g.setColour(beat % 16 == 0 ? accent : muted);
        g.drawText(juce::String(beat / 4 + 1), x + 6, rulerY, pixelsPerBar - 8, rulerHeight,
                   juce::Justification::centredLeft);
    }

    if (startMarkerBeat > 0.0)
    {
        const auto sx = xAt(startMarkerBeat);
        if (sx >= static_cast<float>(visible.getX() - 8) && sx <= static_cast<float>(visible.getRight() + 8))
        {
            g.setColour(accent);
            g.drawVerticalLine(static_cast<int>(sx), static_cast<float>(rulerY), static_cast<float>(rulerY + rulerHeight));
            juce::Path startMarker;
            startMarker.addTriangle(sx - 4.0f, static_cast<float>(rulerY + rulerHeight),
                                    sx + 4.0f, static_cast<float>(rulerY + rulerHeight),
                                    sx, static_cast<float>(rulerY + rulerHeight - 6));
            g.fillPath(startMarker);
        }
    }

    if (playhead >= 0.0)
    {
        const auto x = xAt(playhead);
        g.setColour(signal);
        g.drawVerticalLine(static_cast<int>(x), static_cast<float>(rulerY), static_cast<float>(visible.getBottom()));
        juce::Path marker;
        marker.addTriangle(x - 5.0f, static_cast<float>(rulerY), x + 5.0f, static_cast<float>(rulerY), x, rulerY + 8.0f);
        g.fillPath(marker);
    }
}

void PlaylistComponent::repaintPlayhead(double prevBeat, double nextBeat)
{
    const auto dirtyFor = [&](double beat)
    {
        if (beat < 0.0)
            return;
        const int x = static_cast<int>(xAt(beat));
        repaint(x - 7, 0, 15, getHeight());
    };
    dirtyFor(prevBeat);
    dirtyFor(nextBeat);
}

void PlaylistComponent::refreshActivityMeters()
{
    const auto laneCount = static_cast<std::size_t>(std::max(0, project.lanes.size()));
    if (lastLaneActivity.size() != laneCount)
        lastLaneActivity.resize(laneCount, 0.0f);
    if (laneCount == 0 || laneHeight <= 0)
        return;

    const int viewY = view.getViewPositionY();
    const int viewH = view.getViewHeight();
    if (viewH <= 0)
        return;
    const int contentBottom = viewY + viewH - rulerHeight;
    if (contentBottom <= 0)
        return;

    const int firstLane = std::max(0, (viewY - rulerHeight) / laneHeight);
    const int lastLane = std::min(static_cast<int>(laneCount) - 1, (contentBottom - 1) / laneHeight);

    for (int lane = firstLane; lane <= lastLane; ++lane)
    {
        float raw = queryLaneActivity ? std::clamp(queryLaneActivity(lane), 0.0f, 1.0f) : 0.0f;
        if (!std::isfinite(raw) || raw < 0.01f)
            raw = 0.0f;
        const float quantized = raw == 0.0f ? 0.0f : std::round(raw * 32.0f) / 32.0f;
        auto& cached = lastLaneActivity[static_cast<std::size_t>(lane)];
        if (cached != quantized)
        {
            cached = quantized;
            const int y = rulerHeight + lane * laneHeight;
            repaint(headerWidth - 11, y, 10, laneHeight);
        }
    }
}

Clip* PlaylistComponent::clipById(int id)
{
    const auto found = std::find_if(project.clips.begin(), project.clips.end(), [id](const auto& clip) { return clip.id == id; });
    return found == project.clips.end() ? nullptr : &*found;
}

const Clip* PlaylistComponent::findHitClip(juce::Point<float> pos) const
{
    const auto matchesFocus = [this](const Clip& c)
    {
        switch (clipFocus)
        {
            case ClipFocus::automation: return c.isAutomation();
            case ClipFocus::audio:      return c.isAudio();
            case ClipFocus::pattern:    return c.isPattern();
        }
        return false;
    };
    for (auto it = project.clips.rbegin(); it != project.clips.rend(); ++it)
        if (matchesFocus(*it) && bounds(*it).contains(pos))
            return &*it;
    for (auto it = project.clips.rbegin(); it != project.clips.rend(); ++it)
        if (bounds(*it).contains(pos))
            return &*it;
    return nullptr;
}

Tick PlaylistComponent::autoTickAtX(const Clip& clip, const juce::Rectangle<float>& body, float px, bool applySnap) const noexcept
{
    if (body.getWidth() <= 0.0f || clip.automationLength <= 0)
        return clip.automationStart;
    const double rel = std::clamp((static_cast<double>(px) - body.getX()) / body.getWidth(), 0.0, 1.0);
    const double rawTick = static_cast<double>(clip.automationStart) + rel * static_cast<double>(clip.automationLength);
    if (!applySnap)
        return std::clamp(static_cast<Tick>(std::llround(rawTick)), 0, timelineLimit - 1);
    const double step = static_cast<double>(std::max<Tick>(1, snap));
    const double snapped = std::round(rawTick / step) * step;
    return std::clamp(static_cast<Tick>(std::llround(snapped)), 0, timelineLimit - 1);
}

double PlaylistComponent::autoValueAtY(const juce::Rectangle<float>& body, float py) const noexcept
{
    if (body.getHeight() <= 0.0f)
        return 0.5;
    return std::clamp((body.getBottom() - static_cast<double>(py)) / body.getHeight(), 0.0, 1.0);
}

juce::Point<float> PlaylistComponent::autoPointFor(const Clip& clip, const juce::Rectangle<float>& body, Tick tick, double value) const noexcept
{
    const double len = static_cast<double>(std::max<Tick>(1, clip.automationLength));
    const float u = static_cast<float>((static_cast<double>(tick) - static_cast<double>(clip.automationStart)) / len);
    const float x = body.getX() + u * body.getWidth();
    const float y = body.getBottom() - static_cast<float>(std::clamp(value, 0.0, 1.0)) * body.getHeight();
    return { x, y };
}

int PlaylistComponent::hitTestAutoNode(const Clip& clip, const AutomationClipData& data, juce::Point<float> pos) const
{
    const auto body = automationBodyRect(bounds(clip));
    const Tick clipEnd = clip.automationStart + clip.automationLength;
    int best = -1;
    float bestDist = 9.0f;
    for (std::size_t i = 0; i < data.nodes.size(); ++i)
    {
        const auto& n = data.nodes[i];
        if (n.tick < clip.automationStart || n.tick > clipEnd)
            continue;
        const float d = pos.getDistanceFrom(autoPointFor(clip, body, n.tick, n.value));
        if (d < bestDist)
        {
            bestDist = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

int PlaylistComponent::hitTestAutoTension(const Clip& clip, const AutomationClipData& data, juce::Point<float> pos) const
{
    const auto body = automationBodyRect(bounds(clip));
    const Tick clipEnd = clip.automationStart + clip.automationLength;
    int best = -1;
    float bestDist = 9.0f;
    for (std::size_t i = 0; i + 1 < data.nodes.size(); ++i)
    {
        if (data.nodes[i + 1].curve == CurveType::hold)
            continue;
        const Tick midTick = static_cast<Tick>(std::llround(0.5 * (static_cast<double>(data.nodes[i].tick) + static_cast<double>(data.nodes[i + 1].tick))));
        if (midTick < clip.automationStart || midTick > clipEnd)
            continue;
        const double midVal = evaluateRawSpline(data.nodes, static_cast<double>(midTick));
        const float d = pos.getDistanceFrom(autoPointFor(clip, body, midTick, midVal));
        if (d < bestDist)
        {
            bestDist = d;
            best = static_cast<int>(i + 1);
        }
    }
    return best;
}

int PlaylistComponent::insertOrUpdateAutoNode(AutomationClipData& data, Tick tick, double value, CurveType curve)
{
    const double clampedVal = std::clamp(value, 0.0, 1.0);
    const Tick clampedTick = std::clamp(tick, 0, timelineLimit - 1);
    for (std::size_t i = 0; i < data.nodes.size(); ++i)
    {
        if (data.nodes[i].tick == clampedTick)
        {
            data.nodes[i].value = clampedVal;
            data.nodes[i].curve = curve;
            return static_cast<int>(i);
        }
    }
    if (static_cast<int>(data.nodes.size()) >= maxAutomationNodes)
        return -1;
    const auto it = std::lower_bound(data.nodes.begin(), data.nodes.end(), clampedTick,
                                     [](const AutomationNode& n, Tick t) { return n.tick < t; });
    const int idx = static_cast<int>(it - data.nodes.begin());
    data.nodes.insert(it, AutomationNode { clampedTick, clampedVal, 0.0, curve });
    return idx;
}

bool PlaylistComponent::handleAutomationBodyMouseDown(const Clip& clip, const juce::MouseEvent& e)
{
    auto* autoCh = project.findAutomationChannel(clip.automationChannelId);
    if (autoCh == nullptr)
        return false;
    auto& data = *autoCh->automation;
    const auto body = automationBodyRect(bounds(clip));

    if (e.mods.isMiddleButtonDown())
    {
        selectedAutoNodes.clear();
        repaint();
        return true;
    }

    const int nodeIdx = hitTestAutoNode(clip, data, e.position);
    if (nodeIdx >= 0)
    {
        if (e.mods.isPopupMenu())
        {
            if (selectedAutoNodes.count(nodeIdx) == 0)
                selectedAutoNodes = { nodeIdx };
            showAutomationNodeMenu(clip.id, nodeIdx);
            repaint();
            return true;
        }
        if (e.mods.isShiftDown() || e.getNumberOfClicks() >= 2)
        {
            if (data.nodes.size() > 2)
            {
                data.nodes.erase(data.nodes.begin() + nodeIdx);
                selectedAutoNodes.clear();
                commit();
            }
            return true;
        }
        if (e.mods.isLeftButtonDown())
        {
            if (selectedAutoNodes.count(nodeIdx) == 0)
                selectedAutoNodes = { nodeIdx };
            autoGesture = AutoGesture::moveNodes;
            autoEditClipId = clip.id;
            autoEditChannelId = clip.automationChannelId;
            autoDragAnchorNode = nodeIdx;
            autoDragStartTick = data.nodes[static_cast<std::size_t>(nodeIdx)].tick;
            autoDragStartValue = data.nodes[static_cast<std::size_t>(nodeIdx)].value;
            autoOriginalNodes = data.nodes;
            repaint();
            return true;
        }
    }

    const int tensionIdx = hitTestAutoTension(clip, data, e.position);
    if (tensionIdx >= 1)
    {
        if (e.mods.isPopupMenu())
        {
            showAutomationCurveMenu(clip.id, tensionIdx);
            return true;
        }
        if (e.getNumberOfClicks() >= 2)
        {
            data.nodes[static_cast<std::size_t>(tensionIdx)].tension = 0.0;
            commit();
            return true;
        }
        if (e.mods.isLeftButtonDown())
        {
            autoGesture = AutoGesture::bendTension;
            autoEditClipId = clip.id;
            autoEditChannelId = clip.automationChannelId;
            autoDragAnchorNode = tensionIdx;
            autoTensionStart = data.nodes[static_cast<std::size_t>(tensionIdx)].tension;
            autoOriginalNodes = data.nodes;
            return true;
        }
    }

    if (e.mods.isPopupMenu())
    {
        const Tick t = autoTickAtX(clip, body, e.position.x, !e.mods.isAltDown());
        const double v = autoValueAtY(body, e.position.y);
        if (stepMode && e.mods.isShiftDown())
        {
            autoOriginalNodes = data.nodes;
            autoGesture = AutoGesture::drawHoldSteps;
            autoEditClipId = clip.id;
            autoEditChannelId = clip.automationChannelId;
            const int inserted = insertOrUpdateAutoNode(data, t, v, CurveType::hold);
            if (inserted >= 0)
                selectedAutoNodes = { inserted };
            repaint();
            return true;
        }
        const int inserted = insertOrUpdateAutoNode(data, t, v, CurveType::singleCurve);
        if (inserted >= 0)
        {
            selectedAutoNodes = { inserted };
            commit();
        }
        return true;
    }

    if (e.mods.isLeftButtonDown())
    {
        if (e.mods.isCtrlDown())
        {
            autoGesture = AutoGesture::marquee;
            autoEditClipId = clip.id;
            autoEditChannelId = clip.automationChannelId;
            autoMarqueeToggle = e.mods.isShiftDown();
            autoMarqueeBase = selectedAutoNodes;
            autoMarqueeRect = { e.position.x, e.position.y, 0.0f, 0.0f };
            repaint();
            return true;
        }
        if (stepMode)
        {
            autoOriginalNodes = data.nodes;
            autoGesture = AutoGesture::drawSteps;
            autoEditClipId = clip.id;
            autoEditChannelId = clip.automationChannelId;
            const Tick t = autoTickAtX(clip, body, e.position.x, !e.mods.isAltDown());
            const double v = autoValueAtY(body, e.position.y);
            const int inserted = insertOrUpdateAutoNode(data, t, v, CurveType::singleCurve);
            if (inserted >= 0)
                selectedAutoNodes = { inserted };
            repaint();
            return true;
        }
        selectedAutoNodes.clear();
        repaint();
        return true;
    }

    return false;
}

void PlaylistComponent::handleAutomationBodyMouseDrag(const juce::MouseEvent& e)
{
    const auto* clip = clipById(autoEditClipId);
    auto* autoCh = project.findAutomationChannel(autoEditChannelId);
    if (clip == nullptr || autoCh == nullptr)
        return;
    auto& data = *autoCh->automation;
    const auto body = automationBodyRect(bounds(*clip));

    if (autoGesture == AutoGesture::marquee)
    {
        const auto p0 = e.getMouseDownPosition().toFloat();
        const auto p1 = e.position;
        autoMarqueeRect = juce::Rectangle<float>::leftTopRightBottom(
            std::min(p0.x, p1.x), std::min(p0.y, p1.y), std::max(p0.x, p1.x), std::max(p0.y, p1.y));
        std::set<int> enclosed;
        const Tick clipEnd = clip->automationStart + clip->automationLength;
        for (std::size_t i = 0; i < data.nodes.size(); ++i)
        {
            const auto& n = data.nodes[i];
            if (n.tick < clip->automationStart || n.tick > clipEnd)
                continue;
            if (autoMarqueeRect.contains(autoPointFor(*clip, body, n.tick, n.value)))
                enclosed.insert(static_cast<int>(i));
        }
        if (autoMarqueeToggle)
        {
            selectedAutoNodes = autoMarqueeBase;
            for (int idx : enclosed)
            {
                if (selectedAutoNodes.count(idx) > 0)
                    selectedAutoNodes.erase(idx);
                else
                    selectedAutoNodes.insert(idx);
            }
        }
        else
        {
            selectedAutoNodes = std::move(enclosed);
        }
        repaint();
        return;
    }

    if (autoGesture == AutoGesture::drawSteps || autoGesture == AutoGesture::drawHoldSteps)
    {
        const Tick t = autoTickAtX(*clip, body, e.position.x, !e.mods.isAltDown());
        const double v = autoValueAtY(body, e.position.y);
        const auto curve = autoGesture == AutoGesture::drawHoldSteps ? CurveType::hold : CurveType::singleCurve;
        const int inserted = insertOrUpdateAutoNode(data, t, v, curve);
        if (inserted >= 0)
            selectedAutoNodes = { inserted };
        repaint();
        return;
    }

    if (autoGesture == AutoGesture::bendTension)
    {
        if (autoDragAnchorNode < 1 || !juce::isPositiveAndBelow(autoDragAnchorNode, static_cast<int>(data.nodes.size())))
            return;
        const auto idx = static_cast<std::size_t>(autoDragAnchorNode);
        const double sign = (data.nodes[idx].value >= data.nodes[idx - 1].value) ? 1.0 : -1.0;
        const double sens = e.mods.isShiftDown() ? 180.0 : 70.0;
        const double dy = static_cast<double>(e.position.y - e.getMouseDownPosition().y);
        data.nodes[idx].tension = std::clamp(autoTensionStart + sign * dy / sens, -1.0, 1.0);
        repaint();
        return;
    }

    if (autoGesture == AutoGesture::moveNodes)
    {
        if (!juce::isPositiveAndBelow(autoDragAnchorNode, static_cast<int>(autoOriginalNodes.size())))
            return;
        const auto p0 = e.getMouseDownPosition();
        const double len = static_cast<double>(std::max<Tick>(1, clip->automationLength));
        const double rawDt = body.getWidth() > 0.0f
            ? static_cast<double>(e.position.x - p0.x) / body.getWidth() * len : 0.0;
        const double rawDv = body.getHeight() > 0.0f
            ? -static_cast<double>(e.position.y - p0.y) / body.getHeight() : 0.0;

        double dv = e.mods.isShiftDown() ? 0.0 : rawDv;
        Tick dt = 0;
        if (!e.mods.isCtrlDown())
        {
            double targetTick = static_cast<double>(autoDragStartTick) + rawDt;
            if (!e.mods.isAltDown())
            {
                const double step = static_cast<double>(std::max<Tick>(1, snap));
                targetTick = std::round(targetTick / step) * step;
            }
            dt = static_cast<Tick>(std::llround(targetTick)) - autoDragStartTick;
        }

        data.nodes = autoOriginalNodes;
        const int nCount = static_cast<int>(data.nodes.size());

        if (slideMode && selectedAutoNodes.size() <= 1)
        {
            const Tick minDt = autoDragAnchorNode > 0
                ? data.nodes[static_cast<std::size_t>(autoDragAnchorNode - 1)].tick - autoDragStartTick
                : -autoDragStartTick;
            const Tick maxDt = (timelineLimit - 1) - data.nodes.back().tick;
            const Tick appliedDt = std::clamp(dt, minDt, std::max(minDt, maxDt));
            for (int i = autoDragAnchorNode; i < nCount; ++i)
                data.nodes[static_cast<std::size_t>(i)].tick = std::clamp(
                    data.nodes[static_cast<std::size_t>(i)].tick + appliedDt, 0, timelineLimit - 1);
            data.nodes[static_cast<std::size_t>(autoDragAnchorNode)].value = std::clamp(autoDragStartValue + dv, 0.0, 1.0);
        }
        else
        {
            Tick minDt = -timelineLimit;
            Tick maxDt = timelineLimit;
            for (int idx : selectedAutoNodes)
            {
                if (!juce::isPositiveAndBelow(idx, nCount))
                    continue;
                const Tick origT = autoOriginalNodes[static_cast<std::size_t>(idx)].tick;
                minDt = std::max(minDt, -origT);
                maxDt = std::min(maxDt, (timelineLimit - 1) - origT);
                if (idx > 0 && selectedAutoNodes.count(idx - 1) == 0)
                    minDt = std::max(minDt, autoOriginalNodes[static_cast<std::size_t>(idx - 1)].tick - origT);
                if (idx + 1 < nCount && selectedAutoNodes.count(idx + 1) == 0)
                    maxDt = std::min(maxDt, autoOriginalNodes[static_cast<std::size_t>(idx + 1)].tick - origT);
            }
            const Tick appliedDt = std::clamp(dt, minDt, std::max(minDt, maxDt));
            for (int idx : selectedAutoNodes)
            {
                if (!juce::isPositiveAndBelow(idx, nCount))
                    continue;
                auto& n = data.nodes[static_cast<std::size_t>(idx)];
                n.tick = std::clamp(n.tick + appliedDt, 0, timelineLimit - 1);
                n.value = std::clamp(n.value + dv, 0.0, 1.0);
            }
        }
        repaint();
    }
}

void PlaylistComponent::handleAutomationBodyMouseUp()
{
    const auto g = std::exchange(autoGesture, AutoGesture::none);
    autoMarqueeRect = {};
    if (g == AutoGesture::moveNodes || g == AutoGesture::bendTension
        || g == AutoGesture::drawSteps || g == AutoGesture::drawHoldSteps)
    {
        if (auto* autoCh = project.findAutomationChannel(autoEditChannelId))
        {
            if (autoCh->automation->nodes != autoOriginalNodes)
                commit();
        }
    }
    autoOriginalNodes.clear();
    autoEditClipId = 0;
    autoEditChannelId = 0;
    autoDragAnchorNode = -1;
    repaint();
}

void PlaylistComponent::mouseDown(const juce::MouseEvent& e)
{
    if (isShowing())
        grabKeyboardFocus();
    original.reset();
    preview.reset();
    multiOriginal.clear();
    multiPreview.clear();
    clipMarquee = false;
    clipMarqueeRect = {};
    if (e.y < view.getViewPositionY() + rulerHeight)
    {
        if (e.mods.isPopupMenu() || (e.mods.isLeftButtonDown() && e.getNumberOfClicks() >= 2))
        {
            clearTimeSelection();
            return;
        }
        if (e.x >= headerWidth && e.mods.isLeftButtonDown() && e.mods.isCtrlDown())
        {
            rulerSelecting = true;
            if (e.mods.isAltDown())
            {
                const auto rawTick = static_cast<double>(e.x - headerWidth) * ticksPerBar / pixelsPerBar;
                rulerAnchorTick = std::clamp(static_cast<Tick>(std::llround(rawTick)), 0, timelineLimit - 1);
            }
            else
            {
                rulerAnchorTick = tickAt(e.x, true);
            }
            timeSelection.reset();
            repaint();
            return;
        }
        seeking = e.x >= headerWidth && e.mods.isLeftButtonDown();
        if (seeking)
            seekFromRuler(e.x);
        return;
    }
    const int lane = laneAt(e.y);
    if (!juce::isPositiveAndBelow(lane, project.lanes.size()))
        return;
    if (e.x < headerWidth)
    {
        if (e.mods.isPopupMenu())
            showLaneMenu(lane);
        else if (e.getNumberOfClicks() > 1)
            renameLane(lane);
        return;
    }

    const auto* hit = findHitClip(e.position);

    if (e.mods.isLeftButtonDown() && e.mods.isCtrlDown())
    {
        // Preserve Ctrl+Drag marquee node selection inside automation clip bodies.
        if (hit != nullptr && hit->isAutomation())
        {
            const auto area = bounds(*hit);
            const auto headerRect = area.withHeight(std::min(autoHeaderHeight, area.getHeight()));
            const bool onHeader = headerRect.contains(e.position) || area.getHeight() <= autoHeaderHeight + 6.0f;
            if (!onHeader)
            {
                if (!isClipSelected(hit->id))
                {
                    selectedAutoNodes.clear();
                    setSingleSelection(hit->id);
                }
                if (handleAutomationBodyMouseDown(*hit, e))
                    return;
            }
        }

        clipMarquee = true;
        clipMarqueeAdditive = e.mods.isShiftDown();
        clipMarqueeBase = clipMarqueeAdditive ? selectedClips : std::set<int> {};
        if (!clipMarqueeAdditive)
        {
            selectedAutoNodes.clear();
            if (hit != nullptr)
                setSingleSelection(hit->id);
            else
                setSingleSelection(0);
        }
        clipMarqueeRect = { e.position.x, e.position.y, 0.0f, 0.0f };
        repaint();
        return;
    }

    if (hit != nullptr)
    {
        const bool hitAlreadyInGroup = selectedClips.size() > 1 && isClipSelected(hit->id);
        if (selected != hit->id)
            selectedAutoNodes.clear();
        if (!hitAlreadyInGroup)
            setSingleSelection(hit->id);
        else
            selected = hit->id;

        if (hit->isAutomation())
        {
            const auto area = bounds(*hit);
            const auto headerRect = area.withHeight(std::min(autoHeaderHeight, area.getHeight()));
            const bool onHeader = headerRect.contains(e.position) || area.getHeight() <= autoHeaderHeight + 6.0f;

            if (!onHeader)
            {
                if (handleAutomationBodyMouseDown(*hit, e))
                    return;
            }

            if (e.mods.isPopupMenu())
            {
                showAutomationHeaderMenu(selected, tickAt(e.x, true));
                repaint();
                return;
            }
            if (e.mods.isLeftButtonDown() && e.getNumberOfClicks() >= 2 && onOpenAutomationEditor)
            {
                onOpenAutomationEditor(hit->automationChannelId);
                repaint();
                return;
            }
            if (e.mods.isLeftButtonDown())
            {
                original = *hit;
                const auto left = e.position.x - area.getX();
                const auto right = area.getRight() - e.position.x;
                const auto edge = std::min(9.0f, area.getWidth() / 4.0f);
                gesture = Gesture::move;
                if (e.mods.isAltDown())
                    gesture = Gesture::slip;
                else if (left < edge)
                    gesture = Gesture::trimLeft;
                else if (right < edge)
                    gesture = Gesture::trimRight;
                if (gesture == Gesture::move && selectedClips.size() > 1)
                {
                    for (const auto& c : project.clips)
                        if (isClipSelected(c.id))
                            multiOriginal.push_back(c);
                }
            }
            repaint();
            return;
        }

        if (e.mods.isPopupMenu())
            showClipMenu(selected, tickAt(e.x, true));
        else if (e.mods.isLeftButtonDown() && e.getNumberOfClicks() >= 2 && hit->isAudio() && onOpenAudioSampler)
        {
            onOpenAudioSampler(hit->assetId);
        }
        else if (e.mods.isLeftButtonDown() && e.getNumberOfClicks() >= 2 && hit->isPattern() && onOpenPattern)
        {
            onOpenPattern(hit->patternId);
        }
        else
        {
            original = *hit;
            const auto area = bounds(*hit);
            const auto left = e.position.x - area.getX();
            const auto right = area.getRight() - e.position.x;
            const auto edge = std::min(9.0f, area.getWidth() / 4.0f);
            gesture = Gesture::move;
            if (hit->isAudio())
            {
                if (e.mods.isAltDown())
                    gesture = Gesture::slip;
                else if (e.position.y < area.getY() + 14.0f && (left < edge || right < edge))
                    gesture = left < right ? Gesture::fadeIn : Gesture::fadeOut;
                else if (left < edge)
                    gesture = Gesture::trimLeft;
                else if (right < edge)
                    gesture = Gesture::trimRight;
            }
            if (gesture == Gesture::move && selectedClips.size() > 1)
            {
                for (const auto& c : project.clips)
                    if (isClipSelected(c.id))
                        multiOriginal.push_back(c);
            }
        }
        repaint();
        return;
    }

    selectedAutoNodes.clear();
    const auto* pattern = project.findPattern(patternId);
    const auto start = tickAt(e.x);
    if (e.mods.isLeftButtonDown() && pattern != nullptr && start + pattern->data.length() <= timelineLimit
        && project.clips.size() < maxClips)
    {
        setSingleSelection(nextId(project.clips));
        project.clips.push_back({ selected, lane, start, patternId });
        commit();
    }
}

void PlaylistComponent::mouseMove(const juce::MouseEvent& e)
{
    setMouseCursor(e.y < view.getViewPositionY() + rulerHeight && e.x >= headerWidth
                       ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void PlaylistComponent::seekFromRuler(int x)
{
    if (onSeek)
    {
        const int left = view.getViewPositionX();
        const int pointer = std::clamp(x, left, left + std::max(0, view.getViewWidth() - 1));
        onSeek(std::clamp((pointer - headerWidth) * 4.0 / pixelsPerBar, 0.0, toBeats(timelineLimit - 1)));
    }
}

void PlaylistComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (rulerSelecting)
    {
        const int viewX = view.getViewPositionX();
        const int viewW = view.getViewWidth();
        const int maxViewX = std::max(0, getWidth() - viewW);
        const int leftEdge = std::max(viewX, headerWidth) + 20;
        const int rightEdge = viewX + viewW - 20;
        constexpr int edgeScrollMaxStep = 16;
        if (e.x < leftEdge && viewX > 0)
        {
            const int step = std::min(edgeScrollMaxStep, std::max(2, (leftEdge - e.x) / 2));
            view.setViewPosition(std::max(0, viewX - step), view.getViewPositionY());
        }
        else if (e.x > rightEdge && viewX < maxViewX)
        {
            const int step = std::min(edgeScrollMaxStep, std::max(2, (e.x - rightEdge) / 2));
            view.setViewPosition(std::min(maxViewX, viewX + step), view.getViewPositionY());
        }

        const Tick t = e.mods.isAltDown()
            ? std::clamp(static_cast<Tick>(std::llround(static_cast<double>(e.x - headerWidth) * ticksPerBar / pixelsPerBar)), 0, timelineLimit - 1)
            : tickAt(e.x, true);
        const Tick lo = std::min(rulerAnchorTick, t);
        const Tick hi = std::max(rulerAnchorTick, t);
        if (hi > lo)
            timeSelection = std::make_pair(lo, hi);
        else
            timeSelection.reset();
        repaint();
        return;
    }
    if (seeking)
    {
        seekFromRuler(e.x);
        return;
    }
    if (clipMarquee)
    {
        const float minX = static_cast<float>(headerWidth);
        const float minY = static_cast<float>(view.getViewPositionY() + rulerHeight);
        const auto p0 = e.getMouseDownPosition().toFloat();
        const auto p1 = e.position;
        const float x0 = std::max(minX, std::min(p0.x, p1.x));
        const float y0 = std::max(minY, std::min(p0.y, p1.y));
        const float x1 = std::max(minX, std::max(p0.x, p1.x));
        const float y1 = std::max(minY, std::max(p0.y, p1.y));
        clipMarqueeRect = juce::Rectangle<float>::leftTopRightBottom(x0, y0, x1, y1);
        selectedClips = clipMarqueeBase;
        for (const auto& clip : project.clips)
            if (bounds(clip).intersects(clipMarqueeRect))
                selectedClips.insert(clip.id);
        syncPrimarySelection();
        repaint();
        return;
    }
    if (autoGesture != AutoGesture::none)
    {
        handleAutomationBodyMouseDrag(e);
        return;
    }
    if (!original)
        return;
    auto clip = *original;
    const auto length = std::clamp(std::ceil(project.clipBeats(clip) * ticksPerBeat), 1.0, static_cast<double>(timelineLimit));
    const auto dx = (e.x - e.getMouseDownX()) * static_cast<double>(ticksPerBar) / pixelsPerBar;
    const auto delta = static_cast<Tick>(std::round(dx / snap)) * snap;
    if (gesture == Gesture::move && multiOriginal.size() > 1)
    {
        Tick minDelta = -timelineLimit;
        Tick maxDelta = timelineLimit;
        int minLaneDelta = -project.lanes.size();
        int maxLaneDelta = project.lanes.size();
        for (const auto& c : multiOriginal)
        {
            const auto len = static_cast<Tick>(std::clamp(std::ceil(project.clipBeats(c) * ticksPerBeat),
                                                          1.0, static_cast<double>(timelineLimit)));
            minDelta = std::max(minDelta, -c.start);
            maxDelta = std::min(maxDelta, timelineLimit - len - c.start);
            minLaneDelta = std::max(minLaneDelta, -c.lane);
            maxLaneDelta = std::min(maxLaneDelta, (project.lanes.size() - 1) - c.lane);
        }
        const Tick appliedDelta = std::clamp(delta, minDelta, std::max(minDelta, maxDelta));
        const int rawLaneDelta = std::clamp(laneAt(e.y), 0, project.lanes.size() - 1) - original->lane;
        const int appliedLaneDelta = std::clamp(rawLaneDelta, minLaneDelta, std::max(minLaneDelta, maxLaneDelta));
        multiPreview = multiOriginal;
        for (auto& c : multiPreview)
        {
            c.start += appliedDelta;
            c.lane += appliedLaneDelta;
        }
        repaint();
        return;
    }
    if (gesture == Gesture::move)
    {
        clip.start = std::clamp(original->start + delta, 0, timelineLimit - static_cast<Tick>(length));
        clip.lane = std::clamp(laneAt(e.y), 0, project.lanes.size() - 1);
    }
    else if (clip.isAutomation())
    {
        const Tick minLen = std::max<Tick>(1, ticksPerStep / 4);
        if (gesture == Gesture::slip)
        {
            clip.automationStart = std::clamp<Tick>(original->automationStart + delta, 0,
                                                    std::max<Tick>(0, timelineLimit - clip.automationLength));
        }
        else if (gesture == Gesture::trimLeft)
        {
            const Tick minTrim = -std::min(original->start, original->automationStart);
            const Tick maxTrim = original->automationLength - minLen;
            const Tick applied = std::clamp(delta, minTrim, maxTrim);
            clip.start = original->start + applied;
            clip.automationStart = original->automationStart + applied;
            clip.automationLength = original->automationLength - applied;
        }
        else if (gesture == Gesture::trimRight)
        {
            const Tick maxLen = timelineLimit - clip.start;
            clip.automationLength = std::clamp(original->automationLength + delta, minLen, std::max(minLen, maxLen));
        }
    }
    else if (const auto* asset = project.findAsset(clip.assetId))
    {
        const auto framesPerTick = 60.0 * asset->sampleRate / (project.bpm * ticksPerBeat);
        const auto shift = static_cast<juce::int64>(std::llround(delta * framesPerTick));
        const auto rawShift = static_cast<juce::int64>(std::llround(dx * framesPerTick));
        if (gesture == Gesture::slip)
            clip.sourceStart = std::clamp(clip.sourceStart + shift, juce::int64 {}, asset->frames - clip.sourceLength);
        else if (gesture == Gesture::trimLeft)
        {
            const auto applied = std::clamp(shift, -std::min(clip.sourceStart, static_cast<juce::int64>(clip.start * framesPerTick)),
                                           clip.sourceLength - 1);
            clip.sourceStart += applied;
            clip.sourceLength -= applied;
            if (clip.fadeIn > 0)
                clip.fadeInOffset = std::clamp(clip.fadeInOffset + applied, juce::int64 {}, asset->frames);
            clip.start += static_cast<Tick>(std::llround(static_cast<double>(applied) / framesPerTick));
        }
        else if (gesture == Gesture::trimRight)
        {
            const auto rightLimit = static_cast<juce::int64>((timelineLimit - clip.start) * framesPerTick);
            clip.sourceLength = std::clamp(clip.sourceLength + shift, juce::int64 { 1 },
                                          std::max<juce::int64>(1, std::min(asset->frames - clip.sourceStart, rightLimit)));
            if (clip.fadeOut > 0)
                clip.fadeOutOffset = std::clamp(clip.fadeOutOffset + original->sourceLength - clip.sourceLength,
                                                juce::int64 {}, asset->frames);
        }
        else if (gesture == Gesture::fadeIn && rawShift != 0)
        {
            clip.fadeIn = std::clamp(clip.fadeIn - clip.fadeInOffset + rawShift, juce::int64 {}, clip.sourceLength);
            clip.fadeInOffset = 0;
        }
        else if (gesture == Gesture::fadeOut && rawShift != 0)
        {
            clip.fadeOut = std::clamp(clip.fadeOut - clip.fadeOutOffset - rawShift, juce::int64 {}, clip.sourceLength);
            clip.fadeOutOffset = 0;
        }
    }
    preview = clip;
    repaint();
}

void PlaylistComponent::mouseUp(const juce::MouseEvent&)
{
    const bool finishedRulerSelect = rulerSelecting;
    seeking = false;
    rulerSelecting = false;
    if (finishedRulerSelect)
    {
        if (onTimeSelectionChanged)
            onTimeSelectionChanged(timeSelection);
        repaint();
        return;
    }
    if (clipMarquee)
    {
        clipMarquee = false;
        clipMarqueeRect = {};
        clipMarqueeBase.clear();
        repaint();
        return;
    }
    if (autoGesture != AutoGesture::none)
    {
        handleAutomationBodyMouseUp();
        return;
    }
    if (!multiOriginal.empty() && multiPreview.size() == multiOriginal.size())
    {
        bool anyChanged = false;
        for (std::size_t i = 0; i < multiOriginal.size(); ++i)
        {
            if (multiOriginal[i] != multiPreview[i])
            {
                if (auto* target = clipById(multiOriginal[i].id))
                {
                    *target = multiPreview[i];
                    anyChanged = true;
                }
            }
        }
        original.reset();
        preview.reset();
        multiOriginal.clear();
        multiPreview.clear();
        if (anyChanged)
            commit();
        else
            repaint();
        return;
    }
    if (original && preview && *original != *preview)
        if (auto* target = clipById(original->id))
        {
            *target = *preview;
            commit();
        }
    original.reset();
    preview.reset();
    multiOriginal.clear();
    multiPreview.clear();
    repaint();
}

void PlaylistComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!e.mods.isCtrlDown() || std::abs(wheel.deltaY) <= 0.0f)
    {
        juce::Component::mouseWheelMove(e, wheel);
        return;
    }

    constexpr int minBarPx = 24;
    constexpr int maxBarPx = 420;
    constexpr int minLanePx = 28;
    constexpr int maxLanePx = 140;

    const double factor = std::clamp(std::pow(1.18, static_cast<double>(wheel.deltaY) * 4.0), 0.70, 1.45);
    const int oldPixelsPerBar = std::clamp(pixelsPerBar, minBarPx, maxBarPx);
    const int oldLaneHeight = std::clamp(laneHeight, minLanePx, maxLanePx);

    const double anchorBeat = std::max(0.0, (e.position.x - headerWidth) * 4.0 / static_cast<double>(oldPixelsPerBar));
    const double anchorLane = std::max(0.0, (e.position.y - rulerHeight) / static_cast<double>(oldLaneHeight));
    const double cursorX = e.position.x - view.getViewPositionX();
    const double cursorY = e.position.y - view.getViewPositionY();

    int nextPixelsPerBar = std::clamp(static_cast<int>(std::llround(oldPixelsPerBar * factor)), minBarPx, maxBarPx);
    int nextLaneHeight = std::clamp(static_cast<int>(std::llround(oldLaneHeight * factor)), minLanePx, maxLanePx);

    if (factor > 1.0)
    {
        if (nextPixelsPerBar == oldPixelsPerBar && oldPixelsPerBar < maxBarPx)
            nextPixelsPerBar = oldPixelsPerBar + 1;
        if (nextLaneHeight == oldLaneHeight && oldLaneHeight < maxLanePx)
            nextLaneHeight = oldLaneHeight + 1;
    }
    else if (factor < 1.0)
    {
        if (nextPixelsPerBar == oldPixelsPerBar && oldPixelsPerBar > minBarPx)
            nextPixelsPerBar = oldPixelsPerBar - 1;
        if (nextLaneHeight == oldLaneHeight && oldLaneHeight > minLanePx)
            nextLaneHeight = oldLaneHeight - 1;
    }

    pixelsPerBar = nextPixelsPerBar;
    laneHeight = nextLaneHeight;

    fit();

    const int maxViewX = std::max(0, getWidth() - view.getViewWidth());
    const int maxViewY = std::max(0, getHeight() - view.getViewHeight());
    const int newViewX = std::clamp(
        static_cast<int>(std::llround(headerWidth + anchorBeat * pixelsPerBar / 4.0 - cursorX)),
        0, maxViewX);
    const int newViewY = std::clamp(
        static_cast<int>(std::llround(rulerHeight + anchorLane * laneHeight - cursorY)),
        0, maxViewY);
    view.setViewPosition(newViewX, newViewY);

    if (onZoomChanged)
        onZoomChanged();
    repaint();
}

void PlaylistComponent::zoomToFitHorizontal()
{
    double startBeat = 0.0;
    double spanBeats = 0.0;
    if (const auto* sel = clipById(selected); sel != nullptr && sel->isAutomation())
    {
        startBeat = toBeats(sel->start);
        spanBeats = std::max(4.0, project.clipBeats(*sel));
    }
    else
    {
        double maxEnd = 0.0;
        for (const auto& c : project.clips)
            maxEnd = std::max(maxEnd, toBeats(c.start) + project.clipBeats(c));
        spanBeats = std::max(16.0, maxEnd);
    }

    const int availW = std::max(120, view.getViewWidth() - headerWidth - 24);
    const double bars = std::max(1.0, spanBeats / 4.0);
    pixelsPerBar = std::clamp(static_cast<int>(std::floor(static_cast<double>(availW) / bars)), 24, 420);
    fit();
    const int targetScrollX = std::max(0, static_cast<int>(std::floor(startBeat * pixelsPerBar / 4.0)));
    view.setViewPosition(targetScrollX, view.getViewPositionY());
    repaint();
}

bool PlaylistComponent::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::homeKey)
    {
        zoomToFitHorizontal();
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        return deleteSelection();
    }
    return false;
}

bool PlaylistComponent::deleteSelection()
{
    if ((selected == 0 && selectedClips.empty()) || original || autoGesture != AutoGesture::none)
        return false;

    if (!selectedAutoNodes.empty())
    {
        if (const auto* clip = clipById(selected); clip != nullptr && clip->isAutomation())
        {
            if (auto* autoCh = project.findAutomationChannel(clip->automationChannelId))
            {
                auto& nodes = autoCh->automation->nodes;
                std::vector<int> desc(selectedAutoNodes.begin(), selectedAutoNodes.end());
                std::sort(desc.rbegin(), desc.rend());
                bool deletedAny = false;
                for (int idx : desc)
                {
                    if (nodes.size() <= 2)
                        break;
                    if (juce::isPositiveAndBelow(idx, static_cast<int>(nodes.size())))
                    {
                        nodes.erase(nodes.begin() + idx);
                        deletedAny = true;
                    }
                }
                selectedAutoNodes.clear();
                if (deletedAny)
                    commit();
                else
                    repaint();
                return deletedAny;
            }
        }
        selectedAutoNodes.clear();
    }

    eraseSelected();
    return true;
}

void PlaylistComponent::showAutomationHeaderMenu(int id, Tick at)
{
    const auto* clip = clipById(id);
    if (clip == nullptr || !clip->isAutomation())
        return;

    juce::PopupMenu menu;
    menu.addItem(1, "Open Channel Settings...");
    menu.addSeparator();
    menu.addItem(2, "Duplicate after clip", project.clips.size() < maxClips);
    menu.addItem(3, "Split at cursor", at > clip->start && at < clip->start + clip->automationLength
                                       && clip->automationLength > 1 && project.clips.size() < maxClips);
    menu.addItem(4, "Make Unique", project.channels.size() < maxChannels);
    menu.addSeparator();
    menu.addItem(5, "Delete");

    menu.showMenuAsync(juce::PopupMenu::Options(), [safe = SafePointer(this), id, at](int choice)
    {
        if (!safe || choice == 0)
            return;
        auto* target = safe->clipById(id);
        if (target == nullptr || !target->isAutomation())
            return;
        auto& state = safe->project;
        if (choice == 1)
        {
            if (safe->onOpenAutomationEditor)
                safe->onOpenAutomationEditor(target->automationChannelId);
            return;
        }
        if (choice == 2)
        {
            auto copy = *target;
            const auto length = std::max<Tick>(1, copy.automationLength);
            if (copy.start + 2 * length > timelineLimit || state.clips.size() >= maxClips)
            {
                if (safe->onStatus) safe->onStatus("The duplicate would exceed the Playlist limits.");
                return;
            }
            copy.id = nextId(state.clips);
            copy.start += length;
            state.clips.push_back(copy);
            safe->setSingleSelection(copy.id);
            safe->selectedAutoNodes.clear();
        }
        else if (choice == 3)
        {
            if (!state.splitAutomationClip(id, at))
                return;
            safe->selectedAutoNodes.clear();
        }
        else if (choice == 4)
        {
            if (!state.makeAutomationClipUnique(id))
                return;
            safe->selectedAutoNodes.clear();
        }
        else if (choice == 5)
        {
            safe->setSingleSelection(id);
            safe->selectedAutoNodes.clear();
            safe->eraseSelected();
            return;
        }
        else
            return;
        safe->commit();
    });
}

void PlaylistComponent::showAutomationNodeMenu(int clipId, int nodeIdx)
{
    const auto* clip = clipById(clipId);
    if (clip == nullptr || !clip->isAutomation())
        return;
    const auto* autoCh = project.findAutomationChannel(clip->automationChannelId);
    if (autoCh == nullptr || !juce::isPositiveAndBelow(nodeIdx, static_cast<int>(autoCh->automation->nodes.size())))
        return;
    const auto& node = autoCh->automation->nodes[static_cast<std::size_t>(nodeIdx)];

    juce::PopupMenu menu;
    menu.addItem(1, "Delete", autoCh->automation->nodes.size() > 2);
    menu.addItem(2, "Copy value");
    menu.addItem(3, "Paste value", copiedAutoValue.has_value());
    menu.addItem(4, "Type in value...");
    menu.addSeparator();
    for (int c = 0; c <= 10; ++c)
    {
        const auto ct = static_cast<CurveType>(c);
        menu.addItem(100 + c, curveTypeName(ct), true, node.curve == ct);
    }

    menu.showMenuAsync(juce::PopupMenu::Options(), [safe = SafePointer(this), clipId, nodeIdx](int choice)
    {
        if (!safe || choice == 0)
            return;
        auto* c = safe->clipById(clipId);
        if (c == nullptr || !c->isAutomation())
            return;
        auto* ch = safe->project.findAutomationChannel(c->automationChannelId);
        if (ch == nullptr)
            return;
        auto& nodes = ch->automation->nodes;
        if (!juce::isPositiveAndBelow(nodeIdx, static_cast<int>(nodes.size())))
            return;

        if (choice == 1)
        {
            if (nodes.size() > 2)
            {
                nodes.erase(nodes.begin() + nodeIdx);
                safe->selectedAutoNodes.clear();
                safe->commit();
            }
        }
        else if (choice == 2)
        {
            safe->copiedAutoValue = nodes[static_cast<std::size_t>(nodeIdx)].value;
        }
        else if (choice == 3 && safe->copiedAutoValue.has_value())
        {
            nodes[static_cast<std::size_t>(nodeIdx)].value = *safe->copiedAutoValue;
            safe->commit();
        }
        else if (choice == 4)
        {
            safe->promptNodeValueDialog(clipId, nodeIdx);
        }
        else if (choice >= 100 && choice <= 110)
        {
            nodes[static_cast<std::size_t>(nodeIdx)].curve = static_cast<CurveType>(choice - 100);
            safe->commit();
        }
    });
}

void PlaylistComponent::showAutomationCurveMenu(int clipId, int nodeIdx)
{
    const auto* clip = clipById(clipId);
    if (clip == nullptr || !clip->isAutomation())
        return;
    const auto* autoCh = project.findAutomationChannel(clip->automationChannelId);
    if (autoCh == nullptr || nodeIdx < 1 || !juce::isPositiveAndBelow(nodeIdx, static_cast<int>(autoCh->automation->nodes.size())))
        return;
    const auto currentCurve = autoCh->automation->nodes[static_cast<std::size_t>(nodeIdx)].curve;

    juce::PopupMenu menu;
    for (int c = 0; c <= 10; ++c)
    {
        const auto ct = static_cast<CurveType>(c);
        menu.addItem(100 + c, curveTypeName(ct), true, currentCurve == ct);
    }
    menu.addSeparator();
    menu.addItem(200, "Reset tension");

    menu.showMenuAsync(juce::PopupMenu::Options(), [safe = SafePointer(this), clipId, nodeIdx](int choice)
    {
        if (!safe || choice == 0)
            return;
        auto* c = safe->clipById(clipId);
        if (c == nullptr || !c->isAutomation())
            return;
        auto* ch = safe->project.findAutomationChannel(c->automationChannelId);
        if (ch == nullptr || nodeIdx < 1 || !juce::isPositiveAndBelow(nodeIdx, static_cast<int>(ch->automation->nodes.size())))
            return;
        if (choice == 200)
        {
            ch->automation->nodes[static_cast<std::size_t>(nodeIdx)].tension = 0.0;
            safe->commit();
        }
        else if (choice >= 100 && choice <= 110)
        {
            ch->automation->nodes[static_cast<std::size_t>(nodeIdx)].curve = static_cast<CurveType>(choice - 100);
            safe->commit();
        }
    });
}

void PlaylistComponent::promptNodeValueDialog(int clipId, int nodeIdx)
{
    const auto* clip = clipById(clipId);
    if (clip == nullptr || !clip->isAutomation())
        return;
    const auto* autoCh = project.findAutomationChannel(clip->automationChannelId);
    if (autoCh == nullptr || !juce::isPositiveAndBelow(nodeIdx, static_cast<int>(autoCh->automation->nodes.size())))
        return;

    auto* dialog = new juce::AlertWindow("Node Value", "Enter a normalized value (0.0 to 1.0) or percentage (0% to 100%).",
                                         juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("value", juce::String(autoCh->automation->nodes[static_cast<std::size_t>(nodeIdx)].value, 3));
    dialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe = SafePointer(this), dialog, clipId, nodeIdx](int result)
    {
        if (!safe || result != 1)
            return;
        auto* c = safe->clipById(clipId);
        if (c == nullptr || !c->isAutomation())
            return;
        auto* ch = safe->project.findAutomationChannel(c->automationChannelId);
        if (ch == nullptr || !juce::isPositiveAndBelow(nodeIdx, static_cast<int>(ch->automation->nodes.size())))
            return;
        auto raw = dialog->getTextEditorContents("value").trim();
        const bool isPct = raw.endsWithChar('%');
        if (isPct)
            raw = raw.dropLastCharacters(1).trim();
        if (!raw.containsAnyOf("0123456789"))
            return;
        double val = raw.getDoubleValue();
        if (isPct)
            val /= 100.0;
        if (!std::isfinite(val))
            return;
        ch->automation->nodes[static_cast<std::size_t>(nodeIdx)].value = std::clamp(val, 0.0, 1.0);
        safe->commit();
    }), true);
}

void PlaylistComponent::showClipMenu(int id, Tick at)
{
    const auto* clip = clipById(id);
    if (clip == nullptr)
        return;
    if (clip->isAutomation())
    {
        showAutomationHeaderMenu(id, at);
        return;
    }
    juce::PopupMenu menu;
    menu.addItem(1, "Duplicate after clip", project.clips.size() < maxClips);
    menu.addItem(2, "Delete");
    if (clip->isAudio())
    {
        menu.addItem(6, "Open in Channel Sampler...");
        if (onOpenInExternalEditor)
        {
            if (const auto* asset = project.findAsset(clip->assetId); asset != nullptr && asset->file.existsAsFile())
                menu.addItem(7, "Open in audio editor");
        }
        juce::PopupMenu automateSub;
        automateSub.addItem(200, "Volume");
        automateSub.addItem(201, "Panning");
        menu.addSubMenu("Automate", automateSub);
        menu.addSeparator();
        menu.addItem(3, "Split at cursor", at > clip->start && toBeats(at - clip->start) < project.clipBeats(*clip)
                                           && project.clips.size() < maxClips);
        menu.addItem(4, "Relink audio source");
        juce::PopupMenu output;
        for (int i = 0; i < static_cast<int>(project.buses.size()); ++i)
            output.addItem(100 + i, i == 0 ? "Master" : "Insert " + juce::String(i), true, clip->destination == i);
        menu.addSubMenu("Mixer destination", output);
    }
    else
        menu.addItem(5, "Make Unique", project.patterns.size() < maxPatterns);

    menu.showMenuAsync(juce::PopupMenu::Options(), [safe = SafePointer(this), id, at](int choice)
    {
        if (!safe || choice == 0)
            return;
        auto* target = safe->clipById(id);
        if (target == nullptr)
            return;
        auto& state = safe->project;
        if (choice == 1)
        {
            auto copy = *target;
            const auto length = std::ceil(state.clipBeats(copy) * ticksPerBeat);
            if (copy.start + 2.0 * length > timelineLimit || state.clips.size() >= maxClips)
            {
                if (safe->onStatus) safe->onStatus("The duplicate would exceed the Playlist limits.");
                return;
            }
            copy.id = nextId(state.clips);
            copy.start += static_cast<Tick>(length);
            state.clips.push_back(copy);
            safe->setSingleSelection(copy.id);
        }
        else if (choice == 2)
        {
            safe->setSingleSelection(id);
            safe->eraseSelected();
            return;
        }
        else if (choice == 3)
        {
            if (!state.splitAudioClip(id, at))
                return;
        }
        else if (choice == 4)
        {
            if (safe->onRelink) safe->onRelink(target->assetId);
            return;
        }
        else if (choice == 5)
        {
            const auto* pattern = state.findPattern(target->patternId);
            if (pattern == nullptr || state.patterns.size() >= maxPatterns)
                return;
            auto copy = *pattern;
            copy.id = nextId(state.patterns);
            copy.data.setName(copy.data.getName().substring(0, 75) + " copy");
            target->patternId = copy.id;
            state.patterns.push_back(std::move(copy));
        }
        else if (choice == 6)
        {
            if (safe->onOpenAudioSampler) safe->onOpenAudioSampler(target->assetId);
            return;
        }
        else if (choice == 7)
        {
            if (safe->onOpenInExternalEditor)
                if (const auto* asset = state.findAsset(target->assetId); asset != nullptr && asset->file.existsAsFile())
                    safe->onOpenInExternalEditor(asset->file);
            return;
        }
        else if (choice == 200 || choice == 201)
        {
            if (safe->onAutomateAudioClip) safe->onAutomateAudioClip(target->id, choice - 200);
            return;
        }
        else if (choice >= 100 && choice < 100 + static_cast<int>(state.buses.size()))
        {
            target->destination = choice - 100;
            if (const auto* asset = state.findAsset(target->assetId))
                if (auto* linked = state.findSamplerForAsset(*asset))
                    linked->destination = target->destination;
        }
        else
            return;
        safe->commit();
    });
}

const std::array<float, 512>& PlaylistComponent::peaksForSample(const Sample& sample) const
{
    const int frames = sample.audio.getNumSamples();
    const int channels = sample.audio.getNumChannels();
    for (const auto& entry : samplerPeaks)
        if (entry.sample == &sample && entry.frames == frames && entry.channels == channels)
            return entry.peaks;

    if (samplerPeaks.size() >= 32)
        samplerPeaks.erase(samplerPeaks.begin());

    CachedWave entry { &sample, frames, channels, {} };
    if (frames > 0 && channels > 0)
    {
        const float* ch0 = sample.audio.getReadPointer(0);
        const float* ch1 = channels > 1 ? sample.audio.getReadPointer(1) : nullptr;
        for (int bin = 0; bin < 512; ++bin)
        {
            const int f0 = static_cast<int>((static_cast<double>(bin) / 512.0) * frames);
            const int f1 = std::min(frames, std::max(f0 + 1, static_cast<int>((static_cast<double>(bin + 1) / 512.0) * frames)));
            const int stride = std::max(1, (f1 - f0) / 16);
            float pk = 0.0f;
            for (int f = f0; f < f1; f += stride)
            {
                float mag = std::abs(ch0[f]);
                if (ch1 != nullptr)
                    mag = std::max(mag, std::abs(ch1[f]));
                if (std::isfinite(mag))
                    pk = std::max(pk, mag);
            }
            entry.peaks[static_cast<std::size_t>(bin)] = pk;
        }
    }
    samplerPeaks.push_back(std::move(entry));
    return samplerPeaks.back().peaks;
}

void PlaylistComponent::showLaneMenu(int lane)
{
    if (!juce::isPositiveAndBelow(lane, project.lanes.size()))
        return;
    juce::PopupMenu menu;
    menu.addItem(1, "Rename lane...");
    menu.addItem(2, "Change color...");
    menu.addItem(3, "Reset color", project.laneColour(lane) != 0u);
    menu.showMenuAsync(juce::PopupMenu::Options(), [safe = SafePointer(this), lane](int choice)
    {
        if (!safe || !juce::isPositiveAndBelow(lane, safe->project.lanes.size()))
            return;
        if (choice == 1)
            safe->renameLane(lane);
        else if (choice == 2)
            safe->changeLaneColour(lane);
        else if (choice == 3 && safe->project.laneColour(lane) != 0u)
        {
            safe->project.setLaneColour(lane, 0u);
            safe->commit();
        }
    });
}

void PlaylistComponent::changeLaneColour(int lane)
{
    if (!juce::isPositiveAndBelow(lane, project.lanes.size()))
        return;
    showLaneColourDialog(this, project.lanes[lane], project.laneColour(lane),
                         [safe = SafePointer(this), lane](std::uint32_t col)
    {
        if (!safe || !juce::isPositiveAndBelow(lane, safe->project.lanes.size()))
            return;
        if (safe->project.laneColour(lane) != col)
        {
            safe->project.setLaneColour(lane, col);
            safe->commit();
        }
    });
}

void PlaylistComponent::renameLane(int lane)
{
    auto* dialog = new juce::AlertWindow("Rename lane", "Enter a lane name.", juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("name", project.lanes[lane]);
    dialog->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe = SafePointer(this), dialog, lane](int result)
    {
        if (!safe || result != 1 || !juce::isPositiveAndBelow(lane, safe->project.lanes.size()))
            return;
        const auto name = dialog->getTextEditorContents("name").trim().substring(0, 80);
        if (name.isNotEmpty() && name != safe->project.lanes[lane])
        {
            safe->project.lanes.set(lane, name);
            safe->commit();
        }
    }), true);
}

void PlaylistComponent::addLane()
{
    if (project.lanes.size() < maxLanes)
    {
        project.lanes.add("Lane " + juce::String(project.lanes.size() + 1));
        commit();
    }
}

void PlaylistComponent::eraseSelected()
{
    std::vector<int> deletedAudioClipIds;
    for (const auto& clip : project.clips)
        if (isClipSelected(clip.id) && clip.isAudio())
            deletedAudioClipIds.push_back(clip.id);

    if (std::erase_if(project.clips, [this](const auto& clip) { return isClipSelected(clip.id); }) != 0)
    {
        for (int clipId : deletedAudioClipIds)
        {
            const auto matchesAudioClip = [clipId](const AutomationTarget& t)
            {
                return t.domain == AutomationDomain::audioClip && t.objectId == clipId;
            };
            for (auto& ch : project.channels)
                if (ch.automation)
                    std::erase_if(ch.automation->targets, [&](const auto& link) { return matchesAudioClip(link.target); });
            std::erase_if(project.initializedControls, [&](const auto& ic) { return matchesAudioClip(ic.target); });
        }
        setSingleSelection(0);
        selectedAutoNodes.clear();
        commit();
    }
}

void PlaylistComponent::setSingleSelection(int clipId) noexcept
{
    selected = clipId;
    selectedClips.clear();
    if (clipId != 0)
        selectedClips.insert(clipId);
}

void PlaylistComponent::syncPrimarySelection() noexcept
{
    if (selectedClips.empty())
        selected = 0;
    else if (selected == 0 || selectedClips.count(selected) == 0)
        selected = *selectedClips.begin();
}

void PlaylistComponent::clearSelection() noexcept
{
    setSingleSelection(0);
    selectedAutoNodes.clear();
    clipMarquee = false;
    clipMarqueeRect = {};
    clipMarqueeBase.clear();
    original.reset();
    preview.reset();
    multiOriginal.clear();
    multiPreview.clear();
    autoGesture = AutoGesture::none;
    autoOriginalNodes.clear();
}

bool PlaylistComponent::selectClipById(int clipId)
{
    const auto* clip = clipById(clipId);
    if (clip == nullptr)
        return false;

    setSingleSelection(clip->id);
    selectedAutoNodes.clear();
    fit();
    const int targetX = std::max(0, static_cast<int>(std::floor(toBeats(clip->start) * pixelsPerBar / 4.0)) - 24);
    const int laneY = clip->lane * laneHeight;
    const int curY = view.getViewPositionY();
    const int viewH = std::max(laneHeight, view.getViewHeight() - rulerHeight);
    int targetY = curY;
    if (laneY < curY)
        targetY = laneY;
    else if (laneY + laneHeight > curY + viewH)
        targetY = std::max(0, laneY + laneHeight - viewH);
    view.setViewPosition(targetX, targetY);
    repaint();
    return true;
}

bool PlaylistComponent::selectAutomationClip(int channelId)
{
    for (const auto& clip : project.clips)
    {
        if (clip.isAutomation() && clip.automationChannelId == channelId)
            return selectClipById(clip.id);
    }
    return false;
}

void PlaylistComponent::commit()
{
    fit();
    if (onEdit) onEdit();
    repaint();
}

bool PlaylistComponent::isInterestedInDragSource(const SourceDetails& details)
{
    const auto description = details.description.toString();
    return description.startsWith("musika-file:")
        || description.startsWith("musika-audio-source:")
        || description.startsWith("musika-pattern:")
        || description.startsWith("musika-automation:");
}

void PlaylistComponent::itemDropped(const SourceDetails& details)
{
    const auto description = details.description.toString();
    const auto [x, y] = details.localPosition;
    if (description.startsWith("musika-audio-source:"))
    {
        if (onPlaceAudio && isAudioDropPosition(x, y))
            onPlaceAudio(description.fromFirstOccurrenceOf(":", false, false).getIntValue(), laneAt(y), tickAt(x));
    }
    else if (description.startsWith("musika-pattern:"))
    {
        if (onPlacePattern && isAudioDropPosition(x, y))
            onPlacePattern(description.fromFirstOccurrenceOf(":", false, false).getIntValue(), laneAt(y), tickAt(x));
    }
    else if (description.startsWith("musika-automation:"))
    {
        if (onPlaceAutomation && isAudioDropPosition(x, y))
            onPlaceAutomation(description.fromFirstOccurrenceOf(":", false, false).getIntValue(), laneAt(y), tickAt(x));
    }
    else if (description.startsWith("musika-file:"))
        filesDropped({ description.fromFirstOccurrenceOf("musika-file:", false, false) }, x, y);
}

bool PlaylistComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    return files.size() == 1;
}

void PlaylistComponent::filesDropped(const juce::StringArray& files, int x, int y)
{
    if (onImport && files.size() == 1 && isAudioDropPosition(x, y))
        onImport(juce::File(files[0]), laneAt(y), tickAt(x));
}

bool PlaylistComponent::isAudioDropPosition(int x, int y) const noexcept
{
    return x >= headerWidth && y >= view.getViewPositionY() + rulerHeight
        && juce::isPositiveAndBelow(laneAt(y), project.lanes.size());
}
}
