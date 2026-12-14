#include "PlaylistComponent.h"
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

void PlaylistComponent::fit()
{
    double end = 0.0;
    for (const auto& clip : project.clips)
        end = std::max(end, toBeats(clip.start) + project.clipBeats(clip));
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
        g.setColour(lane % 2 == 0 ? panel : canvas);
        g.fillRect(visible.getX(), y, visible.getWidth(), laneHeight - 1);
        g.setColour(lane % 2 == 0 ? raised : panel);
        g.fillRect(0, y, headerWidth - 1, laneHeight - 1);
        g.setColour(text);
        g.drawFittedText(project.lanes[lane], { 12, y, headerWidth - 22, laneHeight },
                         juce::Justification::centredLeft, 1);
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

    const auto drawClip = [&](const Clip& clip)
    {
        const auto area = bounds(clip);
        if (!area.intersects(visible.toFloat()))
            return;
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
            const auto& rows = pattern->data.getChannels();
            const auto scale = score.getWidth() / static_cast<float>(pattern->data.length());
            g.setColour(clipColour.withAlpha(0.7f));
            for (std::size_t i = 0; i < std::min<std::size_t>(rows.size(), 4); ++i)
            {
                const auto& row = rows[i];
                const auto y = score.getY() + static_cast<float>(i) * 4.0f;
                const auto stepEnd = pattern->data.stepCount();
                for (int step = 0; step < stepEnd; ++step)
                    if (row.steps[static_cast<std::size_t>(step)])
                        g.fillRect(score.getX() + static_cast<float>(step * ticksPerStep) * scale, y,
                                   std::max(1.0f, static_cast<float>(ticksPerStep) * scale * 0.61f), 2.0f);
                const auto noteCount = std::min<std::size_t>(row.notes.size(), 64);
                for (std::size_t n = 0; n < noteCount; ++n)
                {
                    const auto& note = row.notes[n];
                    g.fillRect(score.getX() + static_cast<float>(note.start) * scale,
                               score.getBottom() - 2.0f - static_cast<float>(note.noteNumber % 12),
                               std::max(1.0f, static_cast<float>(note.duration) * scale), 2.0f);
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
        g.drawFittedText(missing ? "Missing: " + name : name, area.toNearestInt().withHeight(23).reduced(6, 2),
                         juce::Justification::centredLeft, 1);
        if (clip.id == selected)
        {
            g.setColour(clipColour);
            g.drawRoundedRectangle(area, 5.0f, 1.5f);
        }
    };
    for (const auto& clip : project.clips)
        if (!preview || preview->id != clip.id)
            drawClip(clip);
    if (preview)
        drawClip(*preview);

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

Clip* PlaylistComponent::clipById(int id)
{
    const auto found = std::find_if(project.clips.begin(), project.clips.end(), [id](const auto& clip) { return clip.id == id; });
    return found == project.clips.end() ? nullptr : &*found;
}

void PlaylistComponent::mouseDown(const juce::MouseEvent& e)
{
    if (isShowing())
        grabKeyboardFocus();
    original.reset();
    preview.reset();
    if (e.y < view.getViewPositionY() + rulerHeight)
    {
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
        if (e.getNumberOfClicks() > 1 || e.mods.isPopupMenu())
            renameLane(lane);
        return;
    }

    const auto hit = std::find_if(project.clips.rbegin(), project.clips.rend(), [&](const auto& clip)
    {
        return bounds(clip).contains(e.position);
    });
    if (hit != project.clips.rend())
    {
        selected = hit->id;
        if (e.mods.isPopupMenu())
            showClipMenu(selected, tickAt(e.x, true));
        else if (e.mods.isLeftButtonDown() && e.getNumberOfClicks() >= 2 && hit->isAudio() && onOpenAudioSampler)
        {
            onOpenAudioSampler(hit->assetId);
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
        }
        repaint();
        return;
    }

    const auto* pattern = project.findPattern(patternId);
    const auto start = tickAt(e.x);
    if (e.mods.isLeftButtonDown() && pattern != nullptr && start + pattern->data.length() <= timelineLimit
        && project.clips.size() < maxClips)
    {
        selected = nextId(project.clips);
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
    if (seeking)
    {
        seekFromRuler(e.x);
        return;
    }
    if (!original)
        return;
    auto clip = *original;
    const auto length = std::clamp(std::ceil(project.clipBeats(clip) * ticksPerBeat), 1.0, static_cast<double>(timelineLimit));
    const auto dx = (e.x - e.getMouseDownX()) * static_cast<double>(ticksPerBar) / pixelsPerBar;
    const auto delta = static_cast<Tick>(std::round(dx / snap)) * snap;
    if (gesture == Gesture::move)
    {
        clip.start = std::clamp(original->start + delta, 0, timelineLimit - static_cast<Tick>(length));
        clip.lane = std::clamp(laneAt(e.y), 0, project.lanes.size() - 1);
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
    seeking = false;
    if (original && preview && *original != *preview)
        if (auto* target = clipById(original->id))
        {
            *target = *preview;
            commit();
        }
    original.reset();
    preview.reset();
    repaint();
}

bool PlaylistComponent::deleteSelection()
{
    if (selected == 0 || original)
        return false;
    eraseSelected();
    return true;
}

void PlaylistComponent::showClipMenu(int id, Tick at)
{
    const auto* clip = clipById(id);
    if (clip == nullptr)
        return;
    juce::PopupMenu menu;
    menu.addItem(1, "Duplicate after clip", project.clips.size() < maxClips);
    menu.addItem(2, "Delete");
    if (clip->isAudio())
    {
        menu.addItem(6, "Open in Channel Sampler...");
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
            safe->selected = copy.id;
        }
        else if (choice == 2)
        {
            safe->selected = id;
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
    if (std::erase_if(project.clips, [this](const auto& clip) { return clip.id == selected; }) != 0)
    {
        selected = 0;
        commit();
    }
}

void PlaylistComponent::clearSelection() noexcept
{
    selected = 0;
    original.reset();
    preview.reset();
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
        || description.startsWith("musika-pattern:");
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
