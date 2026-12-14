// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "PianoRollComponent.h"
#include "../engine/MidiScale.h"
#include "ChordPresets.h"
#include "WorkspaceTheme.h"
#include <algorithm>
#include <numeric>

namespace musika::ui
{
using namespace engine;

PianoRollComponent::PianoRollComponent(Pattern& pattern, juce::Viewport& viewport)
    : currentPattern(pattern), view(viewport)
{
    setWantsKeyboardFocus(true);
    setTitle("Piano Roll");
}

void PianoRollComponent::setChannelIndex(int channel)
{
    activeChannel = channel;
    originals.clear();
    marqueeBase.clear();
    gesture = Gesture::none;
    editingNote = -1;
    changed = false;
    setSelection({});
}

void PianoRollComponent::reveal(Tick tick)
{
    const auto x = juce::roundToInt(xAt(tick));
    int left = view.getViewPositionX();
    int top = view.getViewPositionY();
    const int width = view.getViewWidth();
    const int height = view.getViewHeight();
    if (x < left + keyWidth || x >= left + width - 6)
        left = x - keyWidth - std::max(0, width - keyWidth) / 3;

    int pitch = rackStepPitch;
    if (const auto* list = notes(); list && !list->empty())
    {
        const auto distance = [tick](const MidiNoteEvent& note)
        {
            return std::max({ 0, note.start - tick, tick - (note.start + note.duration) });
        };
        const auto nearest = std::min_element(list->begin(), list->end(),
            [&](const auto& a, const auto& b) { return distance(a) < distance(b); });
        pitch = nearest->noteNumber;
    }
    const int y = (rows - 1 - pitch) * rowHeight;
    if (y < top || y + rowHeight > top + height)
        top = y + (rowHeight - height) / 2;
    view.setViewPosition(left, top);
}

void PianoRollComponent::setTool(Tool next)
{
    tool = next;
    setMouseCursor(tool == Tool::draw ? juce::MouseCursor::NormalCursor : juce::MouseCursor::CrosshairCursor);
}

void PianoRollComponent::setChordPreset(int index)
{
    if (juce::isPositiveAndBelow(index, static_cast<int>(chords::presets.size())))
        chordPreset = index;
}

std::vector<MidiNoteEvent>* PianoRollComponent::notes()
{
    auto& channels = currentPattern.getChannels();
    return juce::isPositiveAndBelow(activeChannel, static_cast<int>(channels.size()))
        ? &channels[static_cast<std::size_t>(activeChannel)].notes : nullptr;
}

bool PianoRollComponent::isSelected(int index) const
{
    return std::binary_search(selected.begin(), selected.end(), index);
}

void PianoRollComponent::setSelection(std::vector<int> indices)
{
    selected = std::move(indices);
    if (onSelectionChanged)
        onSelectionChanged();
    repaint();
}

void PianoRollComponent::clearSelection()
{
    if (!isEditing())
        setSelection({});
}

void PianoRollComponent::selectAll()
{
    if (auto* list = notes(); list != nullptr && !isEditing())
    {
        std::vector<int> indices;
        indices.reserve(list->size());
        for (int i = 0; i < static_cast<int>(list->size()); ++i)
            indices.push_back(i);
        setSelection(std::move(indices));
    }
}

bool PianoRollComponent::copySelection()
{
    const auto* list = notes();
    if (list == nullptr || selected.empty() || isEditing())
        return false;

    noteClipboard.clear();
    noteClipboard.reserve(selected.size());
    for (const auto index : selected)
        noteClipboard.push_back((*list)[static_cast<std::size_t>(index)]);

    clipboardStart = std::min_element(noteClipboard.begin(), noteClipboard.end(),
                                      [](const auto& a, const auto& b) { return a.start < b.start; })->start;
    return true;
}

void PianoRollComponent::copySelected()
{
    if (copySelection())
    {
        clipboardWasCut = false;
        if (onStatus)
            onStatus("Copied notes. Point at the grid to paste them at a new time.");
    }
    else if (!isEditing() && onStatus)
        onStatus("Select notes to copy.");
}

void PianoRollComponent::cutSelected()
{
    if (copySelection())
    {
        clipboardWasCut = true;
        eraseNotes(selected);
        if (onStatus)
            onStatus("Cut notes. Press Paste to place them at the pointer or playhead.");
    }
}

void PianoRollComponent::pasteNotes(std::optional<Tick> at)
{
    if (isEditing())
        return;
    if (noteClipboard.empty())
    {
        if (onStatus)
            onStatus("Cut or copy notes before pasting.");
        return;
    }

    const auto visible = view.getViewArea().withTrimmedLeft(keyWidth);
    const auto pointer = getMouseXYRelative();
    if (!at && isMouseOver() && visible.contains(pointer))
        at = tickAt(pointer.x);
    if (!at && clipboardWasCut)
        at = playhead >= 0.0 ? toTicks(playhead) : tickAt(visible.getX());
    const auto start = at ? std::clamp(*at, 0, currentPattern.length() - 1) / snap * snap : clipboardStart;
    auto additions = noteClipboard;
    for (auto& note : additions)
        note.start += start - clipboardStart;
    if (appendNotes(additions))
        commit();
}

bool PianoRollComponent::appendNotes(std::span<const MidiNoteEvent> additions)
{
    if (std::any_of(additions.begin(), additions.end(), [this](const auto& note)
        { return note.start + note.duration > currentPattern.length(); }))
    {
        if (onStatus)
            onStatus("Extend the pattern to fit all the notes, or choose an earlier position.");
        return false;
    }

    auto* list = notes();
    if (list == nullptr && onFirstNote)
    {
        onFirstNote();
        list = notes();
    }
    if (list == nullptr)
        return false;
    if (list->size() + additions.size() > maxNotesPerChannel)
    {
        if (onStatus)
            onStatus("The channel has reached its note limit.");
        return false;
    }

    std::vector<int> indices(additions.size());
    std::iota(indices.begin(), indices.end(), static_cast<int>(list->size()));
    list->insert(list->end(), additions.begin(), additions.end());
    setSelection(std::move(indices));
    return true;
}

bool PianoRollComponent::writeInputNotes(std::span<const MidiNoteEvent> additions, bool replace)
{
    auto* list = notes();
    if (isEditing() || list == nullptr || additions.empty())
        return false;
    if (std::any_of(additions.begin(), additions.end(), [this](const auto& note)
        { return note.noteNumber < 0 || note.noteNumber > 127 || note.start < 0 || note.duration <= 0
              || note.start + note.duration > currentPattern.length(); }))
        return false;
    const auto matches = [additions](const auto& existing)
    {
        return std::any_of(additions.begin(), additions.end(), [&](const auto& next)
        { return existing.start == next.start && existing.noteNumber == next.noteNumber; });
    };
    const auto replaced = replace ? static_cast<std::size_t>(std::count_if(list->begin(), list->end(), matches)) : 0;
    if (list->size() - replaced + additions.size() > maxNotesPerChannel)
    {
        if (onStatus)
            onStatus("The channel has reached its note limit.");
        return false;
    }
    if (replace)
    {
        std::erase_if(*list, matches);
        auto& steps = currentPattern.getChannels()[static_cast<std::size_t>(activeChannel)].steps;
        for (const auto& note : additions)
            if (note.noteNumber == legacyStepPitch && note.start % ticksPerStep == 0)
                steps[static_cast<std::size_t>(note.start / ticksPerStep)] = false;
    }
    if (!appendNotes(additions))
        return false;
    commit();
    return true;
}

void PianoRollComponent::drawNotesAt(int pitch, Tick tick)
{
    const auto& preset = chords::presets[static_cast<std::size_t>(chordPreset)];
    const auto start = tick / snap * snap;
    const auto duration = std::min(std::max(snap, ticksPerStep), currentPattern.length() - start);
    std::array<MidiNoteEvent, chords::presets.front().upperTones.size() + 1> additions {
        MidiNoteEvent { pitch, start, duration, 0.8f }
    };
    std::size_t count = 1;
    juce::StringArray toneNames { chords::spellTone(pitch, { 1, 0 }) };
    for (const auto tone : preset.upperTones)
    {
        if (tone.degree == 0)
            break;
        if (pitch + tone.semitones >= rows)
        {
            if (onStatus)
                onStatus("Choose a lower root so the whole chord fits.");
            return;
        }
        additions[count++] = { pitch + tone.semitones, start, duration, 0.8f };
        toneNames.add(chords::spellTone(pitch, tone));
    }

    if (!appendNotes(std::span(additions).first(count)))
        return;

    if (chordPreset != 0 && onStatus)
        onStatus(toneNames[0] + " " + preset.name + " (" + toneNames.joinIntoString(", ") + ")");
    const auto& list = *notes();
    for (const auto index : selected)
        originals.emplace_back(index, list[static_cast<std::size_t>(index)]);
    // Adding the first instrument can reset the editor's gesture state.
    grabTick = tick;
    gesture = Gesture::resize;
    changed = true;
}

float PianoRollComponent::xAt(Tick tick) const noexcept
{
    return static_cast<float>(keyWidth + toBeats(tick) * std::max(1, getWidth() - keyWidth)
                                          / toBeats(currentPattern.length()));
}

Tick PianoRollComponent::tickAt(int x) const noexcept
{
    return static_cast<Tick>(std::floor(static_cast<double>(x - keyWidth) * currentPattern.length()
                                       / std::max(1, getWidth() - keyWidth)));
}

Tick PianoRollComponent::snapNearest(Tick tick) const noexcept
{
    return static_cast<Tick>(std::lround(static_cast<double>(tick) / snap)) * snap;
}

float PianoRollComponent::controlY(const MidiNoteEvent& note, int height) const noexcept
{
    const int centre = height / 2;
    return noteControl == NoteControl::pan ? centre + note.pan * (centre - 5)
                                           : 5.0f + (1.0f - note.velocity) * (height - 10);
}

juce::Rectangle<float> PianoRollComponent::noteBounds(const MidiNoteEvent& note) const noexcept
{
    const auto x = xAt(note.start);
    return { x, static_cast<float>((127 - note.noteNumber) * rowHeight + 1),
             std::max(2.0f, xAt(note.start + note.duration) - x - 1.0f), static_cast<float>(rowHeight - 2) };
}

void PianoRollComponent::paint(juce::Graphics& g)
{
    const auto& palette = workspace::colours(*this);
    g.fillAll(palette.canvas);
    const auto visible = g.getClipBounds();
    const int keyboardX = view.getViewPositionX();
    const int firstRow = std::max(0, visible.getY() / rowHeight);
    const int lastRow = std::min(rows, visible.getBottom() / rowHeight + 1);
    const auto isBlack = [](int note)
    {
        constexpr std::array blackKeys { false, true, false, true, false, false, true, false, true, false, true, false };
        return blackKeys[static_cast<std::size_t>(note % 12)];
    };
    for (int i = firstRow; i < lastRow; ++i)
    {
        g.setColour(isBlack(127 - i) ? palette.canvas : palette.panel);
        g.fillRect(keyboardX + keyWidth, i * rowHeight, getWidth() - keyboardX - keyWidth, rowHeight - 1);
        if (scaleMask != midiScales.front().mask && inMidiScale(127 - i, scaleRoot, scaleMask))
        {
            g.setColour(palette.accent.withAlpha((127 - i) % 12 == scaleRoot ? 0.16f : 0.07f));
            g.fillRect(keyboardX + keyWidth, i * rowHeight, getWidth() - keyboardX - keyWidth, rowHeight - 1);
        }
    }

    const auto gridStep = std::clamp(snap, ticksPerBeat / 8, ticksPerBeat);
    const auto first = std::max(0, tickAt(std::max(visible.getX(), keyboardX + keyWidth)) / gridStep * gridStep);
    const auto end = std::min(currentPattern.length(), tickAt(visible.getRight()) + gridStep);
    for (auto tick = first; tick <= end; tick += gridStep)
    {
        g.setColour(tick % ticksPerBar == 0 ? palette.muted.withAlpha(0.55f)
                  : tick % ticksPerBeat == 0 ? palette.line : palette.line.withAlpha(0.44f));
        g.drawVerticalLine(static_cast<int>(xAt(tick)), static_cast<float>(visible.getY()), static_cast<float>(visible.getBottom()));
    }

    if (auto* list = notes())
        for (int i = 0; i < static_cast<int>(list->size()); ++i)
        {
            const auto& note = (*list)[static_cast<std::size_t>(i)];
            const auto bounds = noteBounds(note);
            if (!bounds.intersects(visible.toFloat()))
                continue;
            const bool highlighted = isSelected(i);
            const auto colour = highlighted ? palette.accent : palette.audio;
            g.setColour(colour.withMultipliedAlpha(highlighted ? 1.0f : 0.72f + 0.28f * note.velocity));
            g.fillRoundedRectangle(bounds, 3.0f);
            if (bounds.getWidth() >= 18.0f)
            {
                g.setColour(colour.contrasting().withAlpha(0.38f));
                g.fillRoundedRectangle(bounds.withLeft(bounds.getRight() - 4.0f).reduced(1.0f, 4.0f), 1.0f);
            }
        }

    if (stepCursor)
    {
        g.setColour(palette.accent.withAlpha(0.45f));
        for (const auto& note : stepPreview)
            g.fillRoundedRectangle(noteBounds(note), 3.0f);
        g.setColour(palette.accent);
        g.drawVerticalLine(std::min(getWidth() - 1, static_cast<int>(xAt(*stepCursor))),
                           0.0f, static_cast<float>(getHeight()));
    }
    else if (playhead >= 0.0)
    {
        g.setColour(palette.signal);
        g.drawVerticalLine(static_cast<int>(xAt(toTicks(playhead))), 0.0f, static_cast<float>(getHeight()));
    }
    if (gesture == Gesture::marquee)
    {
        g.setColour(palette.accent.withAlpha(0.15f));
        g.fillRect(marquee);
        g.setColour(palette.accent);
        g.drawRect(marquee);
    }
    for (int i = firstRow; i < lastRow; ++i)
    {
        const auto pitch = 127 - i;
        const auto y = i * rowHeight;
        const auto key = isBlack(pitch) ? palette.raised : palette.muted;
        g.setColour(palette.background);
        g.fillRect(keyboardX, y, keyWidth, rowHeight);
        g.setColour(key);
        g.fillRect(keyboardX, y, keyWidth - 1, rowHeight - 1);
        if (pitch % 12 == 0)
        {
            g.setColour(key.contrasting());
            g.setFont(workspace::font(11.0f, juce::Font::bold));
            g.drawText("C" + juce::String(pitch / 12 - 1), keyboardX + 5, y, keyWidth - 12, rowHeight,
                       juce::Justification::centredRight);
        }
    }
}

void PianoRollComponent::paintRuler(juce::Graphics& g, int height) const
{
    const auto& palette = workspace::colours(*this);
    const int offset = view.getViewPositionX();
    const int width = view.getViewWidth();
    g.fillAll(palette.panel);
    g.setFont(workspace::font(11.0f, juce::Font::bold));
    const auto first = std::max(0, tickAt(offset + keyWidth) / ticksPerBeat * ticksPerBeat);
    for (auto tick = first; tick < currentPattern.length(); tick += ticksPerBeat)
    {
        const int x = static_cast<int>(xAt(tick)) - offset;
        if (x < keyWidth)
            continue;
        if (x >= width)
            break;
        const bool bar = tick % ticksPerBar == 0;
        g.setColour(bar ? palette.accent : palette.line);
        g.drawVerticalLine(x, bar ? 1.0f : height - 5.0f, static_cast<float>(height));
        if (bar)
            g.drawText(juce::String(tick / ticksPerBar + 1), x + 5, 0, 30, height, juce::Justification::centredLeft);
    }
    g.setColour(palette.line);
    g.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));
    g.drawVerticalLine(keyWidth - 1, 0.0f, static_cast<float>(height));
    g.setColour(palette.muted);
    g.drawText("Pitch", 8, 0, keyWidth - 8, height, juce::Justification::centredLeft);
    if (stepCursor || playhead >= 0.0)
    {
        const auto tick = stepCursor.value_or(playhead >= 0.0 ? toTicks(playhead) : 0);
        const auto x = std::min(getWidth() - 1, static_cast<int>(xAt(tick))) - offset;
        if (x >= keyWidth && x < width)
        {
            g.setColour(stepCursor ? palette.accent : palette.signal);
            g.drawVerticalLine(x, 0.0f, static_cast<float>(height));
            juce::Path marker;
            marker.addTriangle(x - 5.0f, 0.0f, x + 5.0f, 0.0f, static_cast<float>(x), 8.0f);
            g.fillPath(marker);
        }
    }
}

void PianoRollComponent::seekFromRuler(int x)
{
    if (onSeek)
    {
        const auto gridX = std::clamp(x, keyWidth, std::max(keyWidth, view.getViewWidth() - 1));
        onSeek(toBeats(std::clamp(tickAt(gridX + view.getViewPositionX()), 0, currentPattern.length() - 1)));
    }
}

void PianoRollComponent::mouseDown(const juce::MouseEvent& e)
{
    if (isShowing())
        grabKeyboardFocus();
    if (e.mods.isMiddleButtonDown() || (e.mods.isLeftButtonDown() && e.mods.isAltDown()))
    {
        panStart = view.getViewPosition();
        panPointerStart = e.getEventRelativeTo(&view).getPosition();
        gesture = Gesture::pan;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }

    const auto tick = tickAt(e.x);
    if (e.x < keyWidth + view.getViewPositionX() || tick >= currentPattern.length()
        || (!e.mods.isLeftButtonDown() && !e.mods.isPopupMenu()))
        return;

    const auto pitch = std::clamp(127 - e.y / rowHeight, 0, 127);
    const bool additive = e.mods.isShiftDown();
    if (tool == Tool::draw && chordPreset != 0 && !additive && !e.mods.isPopupMenu())
    {
        drawNotesAt(pitch, tick);
        return;
    }

    auto* list = notes();
    int hit = -1;
    if (list != nullptr)
        for (int i = static_cast<int>(list->size()) - 1; i >= 0; --i)
        {
            const auto& note = (*list)[static_cast<std::size_t>(i)];
            const auto bounds = noteBounds(note);
            if (note.noteNumber == pitch && e.x >= bounds.getX() && e.x < bounds.getRight() + 1.0f)
            {
                hit = i;
                break;
            }
        }

    if (e.mods.isPopupMenu())
    {
        if (hit >= 0)
            eraseNotes({ hit });
        return;
    }
    if (tool == Tool::split && !additive)
    {
        if (hit >= 0)
        {
            const auto& note = (*list)[static_cast<std::size_t>(hit)];
            const auto snapped = snapNearest(tick);
            const auto cut = snapped > note.start && snapped < note.start + note.duration ? snapped : tick;
            splitNotes(isSelected(hit) ? selected : std::vector<int> { hit }, cut);
        }
        return;
    }

    grabTick = tick;
    grabPitch = pitch;
    if (hit >= 0)
    {
        if (additive)
        {
            auto indices = selected;
            const auto position = std::lower_bound(indices.begin(), indices.end(), hit);
            if (position != indices.end() && *position == hit)
                indices.erase(position);
            else
                indices.insert(position, hit);
            setSelection(std::move(indices));
            return;
        }
        if (!isSelected(hit))
            setSelection({ hit });
        const auto& note = (*list)[static_cast<std::size_t>(hit)];
        const bool atEdge = e.x >= std::max(xAt(note.start) + 4.0f, xAt(note.start + note.duration) - 6.0f);
        gesture = tool == Tool::draw && atEdge ? Gesture::resize : Gesture::move;
        if (gesture == Gesture::resize)
            originals.emplace_back(hit, note);
        else
            for (const auto index : selected)
                originals.emplace_back(index, (*list)[static_cast<std::size_t>(index)]);
        return;
    }

    if (additive || tool == Tool::select)
    {
        if (!additive)
            setSelection({});
        marqueeBase = selected;
        marquee = { e.x, e.y, 0, 0 };
        gesture = Gesture::marquee;
        return;
    }

    drawNotesAt(pitch, tick);
}

void PianoRollComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (gesture == Gesture::pan)
    {
        view.setViewPosition(panStart - (e.getEventRelativeTo(&view).getPosition() - panPointerStart));
        return;
    }

    auto* list = notes();
    if (list == nullptr)
        return;

    if (gesture == Gesture::marquee)
    {
        const auto clip = [this](juce::Point<int> p)
        {
            return juce::Point { std::max(keyWidth + view.getViewPositionX(), p.x), p.y };
        };
        marquee = juce::Rectangle<int>(clip(e.getMouseDownPosition()), clip(e.getPosition())).expanded(0, 1);
        std::vector<int> next;
        for (int i = 0; i < static_cast<int>(list->size()); ++i)
            if (std::binary_search(marqueeBase.begin(), marqueeBase.end(), i)
                || marquee.toFloat().intersects(noteBounds((*list)[static_cast<std::size_t>(i)])))
                next.push_back(i);
        setSelection(std::move(next));
        return;
    }

    if (gesture == Gesture::resize)
    {
        const auto delta = snapNearest(tickAt(e.x) - grabTick);
        for (const auto& [index, original] : originals)
        {
            auto& note = (*list)[static_cast<std::size_t>(index)];
            const auto duration = std::clamp(original.duration + delta, 1, currentPattern.length() - note.start);
            changed |= note.duration != duration;
            note.duration = duration;
        }
    }
    else if (gesture == Gesture::move)
    {
        Tick earliest = currentPattern.length(), latest = 0;
        int lowest = 127, highest = 0;
        for (const auto& [index, note] : originals)
        {
            earliest = std::min(earliest, note.start);
            latest = std::max(latest, note.start + note.duration);
            lowest = std::min(lowest, note.noteNumber);
            highest = std::max(highest, note.noteNumber);
        }
        const auto delta = std::clamp(snapNearest(tickAt(e.x) - grabTick), -earliest, currentPattern.length() - latest);
        const int transpose = std::clamp(127 - e.y / rowHeight - grabPitch, -lowest, 127 - highest);
        for (const auto& [index, original] : originals)
        {
            auto next = original;
            next.start += delta;
            next.noteNumber += transpose;
            auto& note = (*list)[static_cast<std::size_t>(index)];
            changed |= note != next;
            note = next;
        }
    }
    repaint();
}

void PianoRollComponent::mouseUp(const juce::MouseEvent&)
{
    finishInteraction();
}

void PianoRollComponent::finishInteraction()
{
    if (gesture == Gesture::pan)
        setTool(tool);
    gesture = Gesture::none;
    originals.clear();
    marqueeBase.clear();
    if (changed && editingNote < 0)
        commit();
    finishNoteControl();
    repaint();
}

void PianoRollComponent::eraseNotes(const std::vector<int>& indices)
{
    auto* list = notes();
    if (list == nullptr || indices.empty())
        return;

    std::vector<int> remaining;
    std::size_t removed = 0;
    int index = 0;
    std::erase_if(*list, [&](const auto&)
    {
        const int current = index++;
        if (removed < indices.size() && current == indices[removed])
        {
            ++removed;
            return true;
        }
        if (isSelected(current))
            remaining.push_back(current - static_cast<int>(removed));
        return false;
    });
    setSelection(std::move(remaining));
    commit();
}

void PianoRollComponent::deleteSelected()
{
    if (!isEditing())
        eraseNotes(selected);
}

void PianoRollComponent::duplicateSelected()
{
    auto* list = notes();
    if (list == nullptr || selected.empty() || isEditing())
        return;

    Tick start = currentPattern.length(), end = 0;
    for (const auto index : selected)
    {
        const auto& note = (*list)[static_cast<std::size_t>(index)];
        start = std::min(start, note.start);
        end = std::max(end, note.start + note.duration);
    }
    const auto span = end - start;
    const auto shift = (span + snap - 1) / snap * snap;
    if (end + shift > currentPattern.length() || list->size() + selected.size() > maxNotesPerChannel)
    {
        if (onStatus)
            onStatus(end + shift > currentPattern.length() ? "Extend the pattern to make room for the copies."
                                                            : "The channel has reached its note limit.");
        return;
    }
    list->reserve(list->size() + selected.size());
    std::vector<int> copies;
    copies.reserve(selected.size());
    for (const auto index : selected)
    {
        auto copy = (*list)[static_cast<std::size_t>(index)];
        copy.start += shift;
        copies.push_back(static_cast<int>(list->size()));
        list->push_back(copy);
    }
    setSelection(std::move(copies));
    commit();
}

void PianoRollComponent::splitSelected()
{
    if (!isEditing())
        splitNotes(selected, std::nullopt);
}

void PianoRollComponent::splitNotes(const std::vector<int>& indices, std::optional<Tick> cut)
{
    auto* list = notes();
    if (list == nullptr || indices.empty())
        return;

    std::vector<std::pair<int, Tick>> splits;
    for (const auto index : indices)
    {
        const auto& note = (*list)[static_cast<std::size_t>(index)];
        const auto at = cut.value_or(note.start + note.duration / 2);
        if (at > note.start && at < note.start + note.duration)
            splits.emplace_back(index, at);
    }
    if (splits.empty() || list->size() + splits.size() > maxNotesPerChannel)
    {
        if (onStatus)
            onStatus(splits.empty() ? "Choose a split point inside a note. Use finer snap for short notes."
                                    : "The channel has reached its note limit.");
        return;
    }

    auto next = indices;
    list->reserve(list->size() + splits.size());
    next.reserve(next.size() + splits.size());
    for (const auto& [index, at] : splits)
    {
        auto& left = (*list)[static_cast<std::size_t>(index)];
        auto right = left;
        right.start = at;
        left.duration = at - left.start;
        right.duration -= left.duration;
        next.push_back(static_cast<int>(list->size()));
        list->push_back(right);
    }
    setSelection(std::move(next));
    commit();
}

void PianoRollComponent::paintNoteControls(juce::Graphics& g, int height)
{
    const auto& palette = workspace::colours(*this);
    const int offset = view.getViewPositionX();
    const int width = view.getViewWidth();
    const bool pan = noteControl == NoteControl::pan;
    const int centre = height / 2;
    g.fillAll(palette.panel);
    g.setColour(palette.line);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(width));
    g.drawHorizontalLine(centre, static_cast<float>(keyWidth), static_cast<float>(width));
    if (auto* list = notes())
        for (const bool highlighted : { false, true })
            for (int i = 0; i < static_cast<int>(list->size()); ++i)
            {
                if (isSelected(i) != highlighted)
                    continue;
                const auto& note = (*list)[static_cast<std::size_t>(i)];
                const auto x = xAt(note.start) - offset;
                if (x < keyWidth || x >= width)
                    continue;
                const auto y = controlY(note, height);
                g.setColour(highlighted ? palette.accent : palette.audio.withAlpha(0.66f));
                g.drawLine(x, y, x, static_cast<float>(pan ? centre : height), highlighted ? 2.5f : 1.5f);
                g.fillEllipse(x - 2.5f, y - 2.5f, 5.0f, 5.0f);
            }
    g.setColour(palette.raised);
    g.fillRect(0, 1, keyWidth, height - 1);
    g.setColour(palette.muted);
    g.setFont(workspace::font(11.0f, juce::Font::bold));
    g.drawText(pan ? "Note pan" : "Velocity", 4, 4, keyWidth - 8, 18, juce::Justification::centred);
    if (auto* list = notes(); list != nullptr && editingNote >= 0)
    {
        const auto& note = (*list)[static_cast<std::size_t>(editingNote)];
        const auto percentage = juce::roundToInt(note.pan * 100.0f);
        const auto value = pan ? (percentage == 0 ? juce::String("Centre")
                                                    : (percentage < 0 ? "L " : "R ") + juce::String(std::abs(percentage)))
                               : juce::String(juce::roundToInt(note.velocity * 127.0f));
        g.setColour(palette.accent);
        g.drawText(value, 4, 22, keyWidth - 8, 16, juce::Justification::centred);
    }
    else if (pan)
        g.drawText("L   /   R", 4, 22, keyWidth - 8, 16, juce::Justification::centred);
}

void PianoRollComponent::changeNoteControl(juce::Point<int> position, int height, bool start)
{
    auto* list = notes();
    if (list == nullptr || height <= 10 || gesture != Gesture::none)
        return;
    const bool pan = noteControl == NoteControl::pan;
    const int centre = height / 2;
    if (start)
    {
        if (position.x < keyWidth || position.x >= view.getViewWidth())
            return;
        int closest = -1;
        float distance = 0.0f;
        for (int i = 0; i < static_cast<int>(list->size()); ++i)
        {
            const auto& note = (*list)[static_cast<std::size_t>(i)];
            const auto x = xAt(note.start) - view.getViewPositionX();
            const auto dx = std::abs(x - position.x);
            if (x < keyWidth || dx > 8.0f)
                continue;
            const auto y = controlY(note, height);
            const auto score = dx * 2.0f + std::abs(y - position.y) * 0.15f;
            if (closest < 0 || score < distance || (score == distance && isSelected(i)))
            {
                closest = i;
                distance = score;
            }
        }
        editingNote = closest;
        if (closest >= 0 && !isSelected(closest))
            setSelection({ closest });
    }
    if (editingNote < 0)
        return;

    const auto value = pan ? std::clamp(static_cast<float>(position.y - centre) / (centre - 5), -1.0f, 1.0f)
                           : std::clamp(1.0f - static_cast<float>(position.y - 5) / (height - 10), 0.0f, 1.0f);
    const float resolution = pan ? 100.0f : 127.0f;
    const auto level = juce::roundToInt(value * resolution) / resolution;
    for (const auto index : selected)
    {
        auto& note = (*list)[static_cast<std::size_t>(index)];
        auto& attribute = pan ? note.pan : note.velocity;
        changed |= attribute != level;
        attribute = level;
    }
    repaint();
}

void PianoRollComponent::finishNoteControl()
{
    if (editingNote < 0)
        return;
    editingNote = -1;
    if (changed)
        commit();
}

void PianoRollComponent::commit()
{
    changed = false;
    if (onEdit)
        onEdit();
    repaint();
}
}
