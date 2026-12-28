// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "PianoRollComponent.h"
#include "../engine/MidiScale.h"
#include "../engine/PianoRollTransforms.h"
#include "ChordPresets.h"
#include "ViewportLayout.h"
#include "WorkspaceTheme.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace musika::ui
{
using namespace engine;

namespace
{
constexpr std::array<juce::uint32, 16> flColorPalette {{
    0xff4ade80, 0xff38bdf8, 0xfff472b6, 0xfffbbf24,
    0xffa78bfa, 0xfffb7185, 0xff2dd4bf, 0xfffb923c,
    0xffa3e635, 0xff60a5fa, 0xffe879f9, 0xfffacc15,
    0xff34d399, 0xff22d3ee, 0xff818cf8, 0xfff87171
}};

juce::String pitchLabel(int midi)
{
    static constexpr std::array<const char*, 12> names {{
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    }};
    const int clamped = std::clamp(midi, 0, 127);
    return juce::String(names[static_cast<std::size_t>(clamped % 12)]) + juce::String(clamped / 12 - 1);
}
}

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

juce::Colour PianoRollComponent::colorForGroup(std::uint8_t group) noexcept
{
    return juce::Colour(flColorPalette[static_cast<std::size_t>(group & 0x0f)]);
}

void PianoRollComponent::setColorGroup(std::uint8_t group) noexcept
{
    activeColorGroup = static_cast<std::uint8_t>(group & 0x0f);
    if (auto* list = notes(); list != nullptr && !selected.empty() && !isEditing())
    {
        bool anyChanged = false;
        for (const auto index : selected)
        {
            auto& note = (*list)[static_cast<std::size_t>(index)];
            if (note.colorGroup != activeColorGroup)
            {
                note.colorGroup = activeColorGroup;
                anyChanged = true;
            }
        }
        if (anyChanged)
            commit();
    }
    repaint();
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

const std::vector<MidiNoteEvent>* PianoRollComponent::notes() const
{
    const auto& channels = currentPattern.getChannels();
    return juce::isPositiveAndBelow(activeChannel, static_cast<int>(channels.size()))
        ? &channels[static_cast<std::size_t>(activeChannel)].notes : nullptr;
}

int PianoRollComponent::applyScaleLock(int pitch) const noexcept
{
    const int clamped = std::clamp(pitch, 0, 127);
    if (!scaleLock || scaleMask == midiScales.front().mask)
        return clamped;
    return snapMidiPitch(clamped, scaleRoot, scaleMask);
}

int PianoRollComponent::hitTestNote(juce::Point<int> pos) const noexcept
{
    const auto* list = notes();
    if (list == nullptr)
        return -1;
    const int pitch = std::clamp(127 - pos.y / rowHeight, 0, 127);
    for (int i = static_cast<int>(list->size()) - 1; i >= 0; --i)
    {
        const auto& note = (*list)[static_cast<std::size_t>(i)];
        const auto bounds = noteBounds(note);
        if (note.noteNumber == pitch && pos.x >= bounds.getX() && pos.x < bounds.getRight() + 1.0f)
            return i;
    }
    return -1;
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

void PianoRollComponent::drawNotesAt(int pitch, Tick tick, bool startResize)
{
    const int lockedPitch = applyScaleLock(pitch);
    const auto& preset = chords::presets[static_cast<std::size_t>(chordPreset)];
    const auto start = tick / snap * snap;
    const auto duration = tool == Tool::drum
        ? std::min(std::max<Tick>(ticksPerStep / 2, std::min(snap, ticksPerStep)), currentPattern.length() - start)
        : std::min(std::max(snap, ticksPerStep), currentPattern.length() - start);

    std::uint16_t noteFlags = 0;
    if (slideMode)
        noteFlags |= static_cast<std::uint16_t>(NoteFlags::slide);
    if (portaMode)
        noteFlags |= static_cast<std::uint16_t>(NoteFlags::portamento);

    auto makeNote = [&](int p)
    {
        MidiNoteEvent ev;
        ev.noteNumber = p;
        ev.start = start;
        ev.duration = duration;
        ev.velocity = 0.8f;
        ev.colorGroup = activeColorGroup;
        ev.flags = noteFlags;
        return ev;
    };

    std::array<MidiNoteEvent, chords::presets.front().upperTones.size() + 1> additions {
        makeNote(lockedPitch)
    };
    std::size_t count = 1;
    juce::StringArray toneNames { chords::spellTone(lockedPitch, { 1, 0 }) };
    for (const auto tone : preset.upperTones)
    {
        if (tone.degree == 0)
            break;
        if (lockedPitch + tone.semitones >= rows)
        {
            if (onStatus)
                onStatus("Choose a lower root so the whole chord fits.");
            return;
        }
        additions[count++] = makeNote(lockedPitch + tone.semitones);
        toneNames.add(chords::spellTone(lockedPitch, tone));
    }

    if (!appendNotes(std::span(additions).first(count)))
        return;

    if (!slideMode && onAuditionNote)
        onAuditionNote(lockedPitch, 0.8f);
    if (chordPreset != 0 && onStatus)
        onStatus(toneNames[0] + " " + preset.name + " (" + toneNames.joinIntoString(", ") + ")");
    if (startResize)
    {
        const auto& list = *notes();
        for (const auto index : selected)
            originals.emplace_back(index, list[static_cast<std::size_t>(index)]);
        // Adding the first instrument can reset the editor's gesture state.
        grabTick = tick;
        gesture = Gesture::resize;
        changed = true;
    }
    else
    {
        commit();
    }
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
    const float centre = static_cast<float>(height) * 0.5f;
    const float span = std::max(1.0f, static_cast<float>(height - 10));
    switch (noteControl)
    {
        case NoteControl::pan:
            return centre + std::clamp(note.pan, -1.0f, 1.0f) * (centre - 5.0f);
        case NoteControl::finePitch:
            return centre - std::clamp(note.finePitchSemi / 1.2f, -1.0f, 1.0f) * (centre - 5.0f);
        case NoteControl::release:
            return 5.0f + (1.0f - std::clamp(note.release, 0.0f, 1.0f)) * span;
        case NoteControl::modX:
            return 5.0f + (1.0f - std::clamp(note.modX, 0.0f, 1.0f)) * span;
        case NoteControl::modY:
            return 5.0f + (1.0f - std::clamp(note.modY, 0.0f, 1.0f)) * span;
        case NoteControl::velocity:
        default:
            return 5.0f + (1.0f - std::clamp(note.velocity, 0.0f, 1.0f)) * span;
    }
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

    if (ghostChannels)
    {
        const auto& channels = currentPattern.getChannels();
        for (int ch = 0; ch < static_cast<int>(channels.size()); ++ch)
        {
            if (ch == activeChannel)
                continue;
            for (const auto& ghost : channels[static_cast<std::size_t>(ch)].notes)
            {
                if (ghost.isMuted())
                    continue;
                const auto bounds = noteBounds(ghost);
                if (!bounds.intersects(visible.toFloat()))
                    continue;
                g.setColour(palette.muted.withAlpha(0.16f));
                g.fillRoundedRectangle(bounds, 2.5f);
                g.setColour(palette.muted.withAlpha(0.32f));
                g.drawRoundedRectangle(bounds, 2.5f, 1.0f);
            }
        }
    }

    if (auto* list = notes())
    {
        for (const auto& sNote : *list)
        {
            if (!sNote.isSlide() || sNote.isMuted())
                continue;
            for (const auto& parent : *list)
            {
                if (parent.isSlide() || parent.isMuted() || parent.colorGroup != sNote.colorGroup)
                    continue;
                if (parent.start <= sNote.start && parent.start + parent.duration > sNote.start)
                {
                    const float x1 = xAt(sNote.start);
                    const float y1 = noteBounds(parent).getCentreY();
                    const float x2 = xAt(sNote.start + sNote.duration);
                    const float y2 = noteBounds(sNote).getCentreY();
                    juce::Path curve;
                    curve.startNewSubPath(x1, y1);
                    curve.cubicTo(x1 + (x2 - x1) * 0.45f, y1, x1 + (x2 - x1) * 0.55f, y2, x2, y2);
                    juce::Path dashed;
                    constexpr float dashes[] { 4.0f, 3.0f };
                    juce::PathStrokeType(1.6f).createDashedStroke(dashed, curve, dashes, 2);
                    g.setColour(colorForGroup(sNote.colorGroup).withAlpha(0.8f));
                    g.fillPath(dashed);
                    break;
                }
            }
        }

        for (int i = 0; i < static_cast<int>(list->size()); ++i)
        {
            const auto& note = (*list)[static_cast<std::size_t>(i)];
            const auto bounds = noteBounds(note);
            if (!bounds.intersects(visible.toFloat()))
                continue;
            const bool highlighted = isSelected(i);
            const auto baseColour = note.colorGroup == 0 ? palette.audio : colorForGroup(note.colorGroup);
            const auto colour = highlighted ? palette.accent : baseColour;
            const float alpha = note.isMuted() ? 0.32f : (highlighted ? 1.0f : 0.72f + 0.28f * note.velocity);
            g.setColour(colour.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(bounds, 3.0f);
            g.setColour((highlighted ? juce::Colours::white : colour.brighter(0.35f)).withMultipliedAlpha(note.isMuted() ? 0.4f : 0.9f));
            g.drawRoundedRectangle(bounds, 3.0f, highlighted ? 1.5f : 0.9f);
            if (note.isSlide() && bounds.getWidth() >= 8.0f)
            {
                const float tri = std::min({ 7.0f, bounds.getHeight() - 3.0f, bounds.getWidth() - 4.0f });
                juce::Path slideTri;
                slideTri.addTriangle(bounds.getRight() - 2.0f, bounds.getBottom() - 2.0f,
                                     bounds.getRight() - 2.0f - tri, bounds.getBottom() - 2.0f,
                                     bounds.getRight() - 2.0f, bounds.getBottom() - 2.0f - tri);
                g.setColour(juce::Colours::white.withAlpha(note.isMuted() ? 0.35f : 0.92f));
                g.fillPath(slideTri);
            }
            if (bounds.getWidth() >= 28.0f)
            {
                g.setColour(colour.contrasting().withAlpha(note.isMuted() ? 0.35f : 0.85f));
                g.setFont(workspace::font(10.0f, juce::Font::bold));
                const auto label = (note.isPortamento() ? juce::String("~") : juce::String()) + pitchLabel(note.noteNumber);
                g.drawText(label, bounds.reduced(3.0f, 1.0f), juce::Justification::centredLeft, true);
            }
            if (bounds.getWidth() >= 18.0f && !note.isSlide())
            {
                g.setColour(colour.contrasting().withAlpha(0.38f));
                g.fillRoundedRectangle(bounds.withLeft(bounds.getRight() - 4.0f).reduced(1.0f, 4.0f), 1.0f);
            }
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
    if (gesture == Gesture::slice)
    {
        g.setColour(juce::Colour(0xfffb7185));
        g.drawLine(static_cast<float>(sliceStart.x), static_cast<float>(sliceStart.y),
                   static_cast<float>(sliceEnd.x), static_cast<float>(sliceEnd.y), 2.0f);
    }
    const bool isLightTheme = palette.background.getPerceivedBrightness() > 0.5f;
    const auto whiteKeyCol = isLightTheme ? juce::Colour(0xfffafbfd) : palette.text.interpolatedWith(palette.panel, 0.14f);
    const auto whiteKeyEdge = palette.line.withAlpha(isLightTheme ? 0.85f : 0.70f);
    const auto blackKeyCol = isLightTheme ? juce::Colour(0xff232933) : palette.background.interpolatedWith(palette.canvas, 0.35f);
    const auto blackKeyHighlight = blackKeyCol.brighter(isLightTheme ? 0.22f : 0.16f);
    const int blackKeyW = static_cast<int>(std::round(static_cast<float>(keyWidth) * 0.62f));

    for (int i = firstRow; i < lastRow; ++i)
    {
        const auto pitch = 127 - i;
        const auto semitone = pitch % 12;
        const auto y = i * rowHeight;
        const bool black = isBlack(pitch);

        // White key bed spans full key width so black keys sit properly on top of white keys
        g.setColour(whiteKeyEdge);
        g.fillRect(keyboardX, y, keyWidth, rowHeight);
        g.setColour(whiteKeyCol);
        g.fillRect(keyboardX, y, keyWidth - 1, rowHeight - ((!black && (semitone == 0 || semitone == 5)) ? 1 : 0));

        if (black)
        {
            // Subtle white-key seam extending behind each black key (C|D, D|E, F|G, G|A, A|B)
            g.setColour(whiteKeyEdge.withAlpha(0.55f));
            g.drawHorizontalLine(y + rowHeight / 2, static_cast<float>(keyboardX + blackKeyW),
                                 static_cast<float>(keyboardX + keyWidth - 1));

            // Dark raised ebony key cap on the left (~62% width)
            g.setColour(blackKeyCol);
            g.fillRoundedRectangle(static_cast<float>(keyboardX), static_cast<float>(y + 1),
                                   static_cast<float>(blackKeyW), static_cast<float>(rowHeight - 2), 1.5f);
            g.setColour(blackKeyHighlight);
            g.fillRect(keyboardX + 1, y + 1, std::max(1, blackKeyW - 4), 1);
            g.drawVerticalLine(keyboardX + blackKeyW - 2, static_cast<float>(y + 1), static_cast<float>(y + rowHeight - 2));
        }
        else if (semitone == 0)
        {
            // Stronger octave boundary line directly under C (separating C from B below)
            g.setColour(palette.muted.withAlpha(0.65f));
            g.drawHorizontalLine(y + rowHeight - 1, static_cast<float>(keyboardX),
                                 static_cast<float>(keyboardX + keyWidth));

            // Crisp octave label on white C key (e.g. C5)
            g.setColour(isLightTheme ? juce::Colour(0xff1e2430) : palette.background.darker(0.35f));
            g.setFont(workspace::font(10.5f, juce::Font::bold));
            g.drawText("C" + juce::String(pitch / 12 - 1), keyboardX + 4, y, keyWidth - 9, rowHeight,
                       juce::Justification::centredRight);
        }
        else if (semitone == 5)
        {
            // Subtle divider line under F (separating F from E below, matching real piano key layout)
            g.setColour(palette.muted.withAlpha(0.45f));
            g.drawHorizontalLine(y + rowHeight - 1, static_cast<float>(keyboardX),
                                 static_cast<float>(keyboardX + keyWidth));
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
    if (startMarkerBeat > 0.0)
    {
        const auto sx = std::min(getWidth() - 1, static_cast<int>(xAt(toTicks(startMarkerBeat)))) - offset;
        if (sx >= keyWidth && sx < width)
        {
            g.setColour(palette.accent);
            g.drawVerticalLine(sx, 0.0f, static_cast<float>(height));
            juce::Path startMarker;
            startMarker.addTriangle(sx - 4.0f, static_cast<float>(height), sx + 4.0f, static_cast<float>(height),
                                    static_cast<float>(sx), static_cast<float>(height - 6));
            g.fillPath(startMarker);
        }
    }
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

void PianoRollComponent::repaintPlayhead(double prevBeat, double nextBeat, juce::Component* ruler)
{
    const int offset = view.getViewPositionX();
    const auto dirtyFor = [&](double beat)
    {
        if (beat < 0.0)
            return;
        const int x = static_cast<int>(xAt(toTicks(beat)));
        repaint(x - 4, 0, 9, getHeight());
        if (ruler != nullptr)
        {
            const int rx = std::min(getWidth() - 1, x) - offset;
            if (rx + 7 >= keyWidth && rx - 7 < ruler->getWidth())
                ruler->repaint(rx - 7, 0, 15, ruler->getHeight());
        }
    };
    dirtyFor(prevBeat);
    dirtyFor(nextBeat);
}

void PianoRollComponent::seekFromRuler(int x)
{
    if (onSeek)
    {
        const auto gridX = std::clamp(x, keyWidth, std::max(keyWidth, view.getViewWidth() - 1));
        onSeek(toBeats(std::clamp(tickAt(gridX + view.getViewPositionX()), 0, currentPattern.length() - 1)));
    }
}

void PianoRollComponent::mouseMove(const juce::MouseEvent& e)
{
    if (e.x < keyWidth + view.getViewPositionX())
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        return;
    }
    if (tool == Tool::draw)
    {
        const int hit = hitTestNote(e.getPosition());
        if (hit >= 0)
        {
            const auto& note = (*notes())[static_cast<std::size_t>(hit)];
            const bool atEdge = e.x >= std::max(xAt(note.start) + 4.0f, xAt(note.start + note.duration) - 6.0f);
            setMouseCursor(atEdge ? juce::MouseCursor::RightEdgeResizeCursor : juce::MouseCursor::NormalCursor);
            return;
        }
    }
    setMouseCursor(tool == Tool::draw ? juce::MouseCursor::NormalCursor : juce::MouseCursor::CrosshairCursor);
}

void PianoRollComponent::mouseDown(const juce::MouseEvent& e)
{
    if (isShowing())
        grabKeyboardFocus();
    if (e.mods.isMiddleButtonDown() || (e.mods.isLeftButtonDown() && e.mods.isAltDown() && !e.mods.isCtrlDown()))
    {
        panStart = view.getViewPosition();
        panPointerStart = e.getEventRelativeTo(&view).getPosition();
        gesture = Gesture::pan;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }

    if (e.x < keyWidth + view.getViewPositionX() && e.mods.isLeftButtonDown())
    {
        const int pitch = std::clamp(127 - e.y / rowHeight, 0, 127);
        const float relX = static_cast<float>(e.x - view.getViewPositionX()) / static_cast<float>(keyWidth);
        const float vel = std::clamp(0.25f + relX * 0.75f, 0.1f, 1.0f);
        if (onAuditionNote)
            onAuditionNote(pitch, vel);
        return;
    }

    const auto tick = tickAt(e.x);
    if (e.x < keyWidth + view.getViewPositionX() || tick >= currentPattern.length()
        || (!e.mods.isLeftButtonDown() && !e.mods.isPopupMenu()))
        return;

    const auto pitch = std::clamp(127 - e.y / rowHeight, 0, 127);
    const bool additive = e.mods.isShiftDown();
    const bool ctrlMarquee = e.mods.isCtrlDown() && !e.mods.isAltDown();

    if (e.mods.isCtrlDown() && e.mods.isAltDown() && ghostChannels && onSwitchChannel)
    {
        const auto& channels = currentPattern.getChannels();
        for (int ch = 0; ch < static_cast<int>(channels.size()); ++ch)
        {
            if (ch == activeChannel)
                continue;
            for (const auto& ghost : channels[static_cast<std::size_t>(ch)].notes)
            {
                const auto bounds = noteBounds(ghost);
                if (!ghost.isMuted() && ghost.noteNumber == pitch && e.x >= bounds.getX() && e.x < bounds.getRight() + 1.0f)
                {
                    onSwitchChannel(ch);
                    return;
                }
            }
        }
    }

    auto* list = notes();
    const int hit = hitTestNote(e.getPosition());

    if (e.mods.isPopupMenu())
    {
        if (hit >= 0)
            eraseNotes({ hit });
        return;
    }
    if (ctrlMarquee)
    {
        if (!additive)
            setSelection(hit >= 0 ? std::vector<int> { hit } : std::vector<int> {});
        marqueeBase = additive ? selected : std::vector<int> {};
        marquee = { e.x, e.y, 0, 0 };
        gesture = Gesture::marquee;
        return;
    }
    if (tool == Tool::mute)
    {
        if (hit >= 0 && list != nullptr)
        {
            auto& note = (*list)[static_cast<std::size_t>(hit)];
            note.flags ^= static_cast<std::uint16_t>(NoteFlags::muted);
            commit();
        }
        return;
    }
    if (tool == Tool::scrub)
    {
        gesture = Gesture::scrub;
        lastScrubTick = tick;
        lastScrubPitch = -1;
        if (onSeek)
            onSeek(toBeats(std::clamp(tick, 0, currentPattern.length() - 1)));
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
        else
        {
            sliceStart = e.getPosition();
            sliceEnd = e.getPosition();
            gesture = Gesture::slice;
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

    if (tool == Tool::paint || tool == Tool::drum)
    {
        drawNotesAt(pitch, tick, false);
        gesture = Gesture::paint;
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
    if (gesture == Gesture::slice)
    {
        sliceEnd = e.getPosition();
        repaint();
        return;
    }
    if (gesture == Gesture::scrub)
    {
        const auto tick = std::clamp(tickAt(e.x), 0, currentPattern.length() - 1);
        if (onSeek)
            onSeek(toBeats(tick));
        if (auto* list = notes(); list != nullptr && onAuditionNote)
        {
            for (const auto& note : *list)
            {
                if (!note.isSlide() && !note.isMuted() && tick >= note.start && tick < note.start + note.duration)
                {
                    if (note.noteNumber != lastScrubPitch || note.start != lastScrubTick)
                    {
                        lastScrubPitch = note.noteNumber;
                        lastScrubTick = note.start;
                        onAuditionNote(note.noteNumber, note.velocity);
                    }
                    break;
                }
            }
        }
        return;
    }

    auto* list = notes();
    if (list == nullptr)
        return;

    if (gesture == Gesture::paint)
    {
        const auto tick = std::clamp(tickAt(e.x), 0, currentPattern.length() - 1);
        const auto stepStart = tick / snap * snap;
        const int pitch = applyScaleLock(std::clamp(127 - e.y / rowHeight, 0, 127));
        const bool exists = std::any_of(list->begin(), list->end(), [&](const auto& n)
        {
            return n.noteNumber == pitch && n.start == stepStart;
        });
        if (!exists)
            drawNotesAt(pitch, stepStart, false);
        return;
    }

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
        const int rawTranspose = 127 - e.y / rowHeight - grabPitch;
        const int transpose = std::clamp(rawTranspose, -lowest, 127 - highest);
        for (const auto& [index, original] : originals)
        {
            auto next = original;
            next.start += delta;
            next.noteNumber = applyScaleLock(next.noteNumber + transpose);
            auto& note = (*list)[static_cast<std::size_t>(index)];
            changed |= note != next;
            note = next;
        }
    }
    repaint();
}

void PianoRollComponent::mouseUp(const juce::MouseEvent&)
{
    if (gesture == Gesture::slice)
        applySliceLine(sliceStart, sliceEnd);
    finishInteraction();
}

void PianoRollComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!e.mods.isCtrlDown() || std::abs(wheel.deltaY) <= 0.0f)
    {
        juce::Component::mouseWheelMove(e, wheel);
        return;
    }

    constexpr int minBeatPx = 28;
    constexpr int maxBeatPx = 420;
    constexpr int minRowPx = 10;
    constexpr int maxRowPx = 42;

    const double factor = std::clamp(std::pow(1.18, static_cast<double>(wheel.deltaY) * 4.0), 0.70, 1.45);
    const int oldPixelsPerBeat = std::clamp(pixelsPerBeat, minBeatPx, maxBeatPx);
    const int oldRowHeight = std::clamp(rowHeight, minRowPx, maxRowPx);

    const double anchorTick = std::max(0.0, (e.position.x - keyWidth) * static_cast<double>(ticksPerBeat)
                                                / static_cast<double>(oldPixelsPerBeat));
    const double anchorRow = std::max(0.0, e.position.y / static_cast<double>(oldRowHeight));
    const double cursorX = e.position.x - view.getViewPositionX();
    const double cursorY = e.position.y - view.getViewPositionY();

    int nextPixelsPerBeat = std::clamp(static_cast<int>(std::llround(oldPixelsPerBeat * factor)), minBeatPx, maxBeatPx);
    int nextRowHeight = std::clamp(static_cast<int>(std::llround(oldRowHeight * factor)), minRowPx, maxRowPx);

    if (factor > 1.0)
    {
        if (nextPixelsPerBeat == oldPixelsPerBeat && oldPixelsPerBeat < maxBeatPx)
            nextPixelsPerBeat = oldPixelsPerBeat + 1;
        if (nextRowHeight == oldRowHeight && oldRowHeight < maxRowPx)
            nextRowHeight = oldRowHeight + 1;
    }
    else if (factor < 1.0)
    {
        if (nextPixelsPerBeat == oldPixelsPerBeat && oldPixelsPerBeat > minBeatPx)
            nextPixelsPerBeat = oldPixelsPerBeat - 1;
        if (nextRowHeight == oldRowHeight && oldRowHeight > minRowPx)
            nextRowHeight = oldRowHeight - 1;
    }

    pixelsPerBeat = nextPixelsPerBeat;
    rowHeight = nextRowHeight;

    fillViewport(*this, view, keyWidth + currentPattern.getBars() * 4 * pixelsPerBeat, rows * rowHeight);

    const int maxViewX = std::max(0, getWidth() - view.getViewWidth());
    const int maxViewY = std::max(0, getHeight() - view.getViewHeight());
    const int newViewX = std::clamp(
        static_cast<int>(std::llround(keyWidth + anchorTick * pixelsPerBeat / static_cast<double>(ticksPerBeat) - cursorX)),
        0, maxViewX);
    const int newViewY = std::clamp(
        static_cast<int>(std::llround(anchorRow * rowHeight - cursorY)),
        0, maxViewY);
    view.setViewPosition(newViewX, newViewY);

    if (onZoomChanged)
        onZoomChanged();
    repaint();
}

void PianoRollComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.x < keyWidth + view.getViewPositionX() || !e.mods.isLeftButtonDown())
        return;
    const int hit = hitTestNote(e.getPosition());
    if (hit >= 0)
    {
        if (!isSelected(hit))
            setSelection({ hit });
        openNotePropertiesPopover(hit, e.getPosition());
    }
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

bool PianoRollComponent::nudgeSelected(int deltaSemitones, Tick deltaTicks)
{
    auto* list = notes();
    if (list == nullptr || selected.empty() || isEditing())
        return false;

    Tick earliest = currentPattern.length(), latest = 0;
    int lowest = 127, highest = 0;
    for (const auto index : selected)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(list->size())))
            continue;
        const auto& n = (*list)[static_cast<std::size_t>(index)];
        earliest = std::min(earliest, n.start);
        latest = std::max(latest, n.start + n.duration);
        lowest = std::min(lowest, n.noteNumber);
        highest = std::max(highest, n.noteNumber);
    }

    const int clampedPitch = std::clamp(deltaSemitones, -lowest, 127 - highest);
    const Tick clampedTick = std::clamp(deltaTicks, -earliest, currentPattern.length() - latest);
    if (clampedPitch == 0 && clampedTick == 0)
        return false;

    bool moved = false;
    for (const auto index : selected)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(list->size())))
            continue;
        auto& n = (*list)[static_cast<std::size_t>(index)];
        n.noteNumber += clampedPitch;
        n.start += clampedTick;
        moved = true;
    }
    if (moved)
    {
        commit();
        if (clampedPitch != 0 && onAuditionNote)
        {
            const auto& first = (*list)[static_cast<std::size_t>(selected.front())];
            if (!first.isSlide())
                onAuditionNote(first.noteNumber, first.velocity);
        }
        reveal(std::max<Tick>(0, earliest + clampedTick));
    }
    return moved;
}

bool PianoRollComponent::keyPressed(const juce::KeyPress& key)
{
    if (selected.empty() || isEditing())
        return false;

    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();
    const bool ctrl = mods.isCommandDown();
    const bool shift = mods.isShiftDown();

    if (ctrl && !shift)
    {
        if (code == juce::KeyPress::upKey) return nudgeSelected(12, 0);
        if (code == juce::KeyPress::downKey) return nudgeSelected(-12, 0);
        if (code == juce::KeyPress::rightKey) return nudgeSelected(0, ticksPerBar);
        if (code == juce::KeyPress::leftKey) return nudgeSelected(0, -ticksPerBar);
    }
    else if (shift && !ctrl)
    {
        if (code == juce::KeyPress::upKey) return nudgeSelected(1, 0);
        if (code == juce::KeyPress::downKey) return nudgeSelected(-1, 0);
        if (code == juce::KeyPress::rightKey) return nudgeSelected(0, std::max<Tick>(1, snap));
        if (code == juce::KeyPress::leftKey) return nudgeSelected(0, -std::max<Tick>(1, snap));
    }
    return false;
}

bool PianoRollComponent::applyTransform(Transform kind)
{
    auto* list = notes();
    if (list == nullptr || list->empty() || isEditing())
        return false;

    bool changedAny = false;
    switch (kind)
    {
        case Transform::quantize:
            changedAny = transforms::quantize(*list, selected, snap, 1.0f, currentPattern.length());
            break;
        case Transform::arpeggiate:
            changedAny = transforms::arpeggiate(*list, selected, std::max(snap, ticksPerStep / 2), 1,
                                                scaleRoot, scaleMask, currentPattern.length());
            if (changedAny)
                setSelection({});
            break;
        case Transform::strumize:
            changedAny = transforms::strumize(*list, selected, std::max<Tick>(1, ticksPerStep / 4), 0.05f,
                                              currentPattern.length());
            break;
        case Transform::chop:
            changedAny = transforms::chop(*list, selected, std::max<Tick>(1, ticksPerStep / 2), 0.35f, 0.25f);
            if (changedAny)
                setSelection({});
            break;
        case Transform::randomize:
            changedAny = transforms::randomize(*list, selected, 0.14f, 0.18f, 0.15f,
                                                 static_cast<std::uint32_t>(juce::Time::getMillisecondCounter()));
            break;
        case Transform::flipVertical:
            changedAny = transforms::flipVertical(*list, selected, scaleRoot, scaleMask);
            break;
        case Transform::legato:
            changedAny = transforms::legato(*list, selected, currentPattern.length());
            break;
        case Transform::limitToScale:
            changedAny = transforms::limitToScale(*list, selected, scaleRoot, scaleMask);
            break;
        case Transform::humanize:
        {
            transforms::HumanizeParams hp;
            hp.seed = static_cast<std::uint32_t>(juce::Time::getMillisecondCounter());
            changedAny = transforms::humanize(*list, selected, hp, currentPattern.length());
            break;
        }
    }
    if (changedAny)
        commit();
    return changedAny;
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

void PianoRollComponent::applySliceLine(juce::Point<int> start, juce::Point<int> end)
{
    auto* list = notes();
    if (list == nullptr)
        return;
    const auto cut = snapNearest(tickAt((start.x + end.x) / 2));
    const int minY = std::min(start.y, end.y);
    const int maxY = std::max(start.y, end.y);
    std::vector<int> targets;
    for (int i = 0; i < static_cast<int>(list->size()); ++i)
    {
        const auto bounds = noteBounds((*list)[static_cast<std::size_t>(i)]);
        if (bounds.getBottom() >= static_cast<float>(minY) && bounds.getY() <= static_cast<float>(maxY))
            targets.push_back(i);
    }
    if (!targets.empty())
        splitNotes(targets, cut);
}

void PianoRollComponent::openNotePropertiesPopover(int noteIndex, juce::Point<int> anchor)
{
    auto* list = notes();
    if (list == nullptr || !juce::isPositiveAndBelow(noteIndex, static_cast<int>(list->size())))
        return;

    struct NotePropertiesPanel final : juce::Component
    {
        NotePropertiesPanel(PianoRollComponent& owner, int index)
            : editor(owner), noteIdx(index)
        {
            const auto& n = (*editor.notes())[static_cast<std::size_t>(noteIdx)];
            titleLabel.setText("Note Properties (" + pitchLabel(n.noteNumber) + ")", juce::dontSendNotification);
            titleLabel.setFont(workspace::font(13.0f, juce::Font::bold));
            addAndMakeVisible(titleLabel);

            auto setupSlider = [&](juce::Slider& s, juce::Label& l, const char* name,
                                   double minV, double maxV, double step, double val)
            {
                l.setText(name, juce::dontSendNotification);
                l.setFont(workspace::font(11.5f));
                s.setSliderStyle(juce::Slider::LinearHorizontal);
                s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
                s.setRange(minV, maxV, step);
                s.setValue(val, juce::dontSendNotification);
                s.onValueChange = [this] { applyToSelection(); };
                s.onDragEnd = [this] { editor.commit(); };
                addAndMakeVisible(l);
                addAndMakeVisible(s);
            };

            setupSlider(velSlider, velLabel, "Velocity", 0.0, 1.0, 0.01, n.velocity);
            setupSlider(panSlider, panLabel, "Pan", -1.0, 1.0, 0.01, n.pan);
            setupSlider(relSlider, relLabel, "Release", 0.0, 1.0, 0.01, n.release);
            setupSlider(modXSlider, modXLabel, "Mod X", 0.0, 1.0, 0.01, n.modX);
            setupSlider(modYSlider, modYLabel, "Mod Y", 0.0, 1.0, 0.01, n.modY);
            setupSlider(pitchSlider, pitchLabelCtrl, "Pitch (st)", -1.2, 1.2, 0.05, n.finePitchSemi);

            slideToggle.setButtonText("Slide");
            slideToggle.setToggleState(n.isSlide(), juce::dontSendNotification);
            slideToggle.onClick = [this] { applyToSelection(); editor.commit(); };
            portaToggle.setButtonText("Porta");
            portaToggle.setToggleState(n.isPortamento(), juce::dontSendNotification);
            portaToggle.onClick = [this] { applyToSelection(); editor.commit(); };
            addAndMakeVisible(slideToggle);
            addAndMakeVisible(portaToggle);

            for (int c = 1; c <= 16; ++c)
                colorBox.addItem("Ch " + juce::String(c), c);
            colorBox.setSelectedId(static_cast<int>(n.colorGroup) + 1, juce::dontSendNotification);
            colorBox.onChange = [this] { applyToSelection(); editor.commit(); };
            addAndMakeVisible(colorBox);

            setSize(270, 232);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced(10);
            titleLabel.setBounds(area.removeFromTop(22));
            area.removeFromTop(4);
            auto row = [&](juce::Label& l, juce::Slider& s)
            {
                auto r = area.removeFromTop(24);
                l.setBounds(r.removeFromLeft(68));
                s.setBounds(r);
            };
            row(velLabel, velSlider);
            row(panLabel, panSlider);
            row(relLabel, relSlider);
            row(modXLabel, modXSlider);
            row(modYLabel, modYSlider);
            row(pitchLabelCtrl, pitchSlider);
            area.removeFromTop(6);
            auto flagsRow = area.removeFromTop(24);
            slideToggle.setBounds(flagsRow.removeFromLeft(68));
            portaToggle.setBounds(flagsRow.removeFromLeft(70));
            colorBox.setBounds(flagsRow);
        }

        void applyToSelection()
        {
            auto* notesList = editor.notes();
            if (notesList == nullptr)
                return;
            const auto applyOne = [&](MidiNoteEvent& target)
            {
                target.velocity = static_cast<float>(velSlider.getValue());
                target.pan = static_cast<float>(panSlider.getValue());
                target.release = static_cast<float>(relSlider.getValue());
                target.modX = static_cast<float>(modXSlider.getValue());
                target.modY = static_cast<float>(modYSlider.getValue());
                target.finePitchSemi = static_cast<float>(pitchSlider.getValue());
                target.colorGroup = static_cast<std::uint8_t>(std::max(0, colorBox.getSelectedId() - 1));
                if (slideToggle.getToggleState())
                    target.flags |= static_cast<std::uint16_t>(NoteFlags::slide);
                else
                    target.flags &= ~static_cast<std::uint16_t>(NoteFlags::slide);
                if (portaToggle.getToggleState())
                    target.flags |= static_cast<std::uint16_t>(NoteFlags::portamento);
                else
                    target.flags &= ~static_cast<std::uint16_t>(NoteFlags::portamento);
            };
            if (editor.selected.empty())
            {
                if (juce::isPositiveAndBelow(noteIdx, static_cast<int>(notesList->size())))
                    applyOne((*notesList)[static_cast<std::size_t>(noteIdx)]);
            }
            else
            {
                for (const auto idx : editor.selected)
                    if (juce::isPositiveAndBelow(idx, static_cast<int>(notesList->size())))
                        applyOne((*notesList)[static_cast<std::size_t>(idx)]);
            }
            editor.repaint();
        }

        PianoRollComponent& editor;
        int noteIdx;
        juce::Label titleLabel, velLabel, panLabel, relLabel, modXLabel, modYLabel, pitchLabelCtrl;
        juce::Slider velSlider, panSlider, relSlider, modXSlider, modYSlider, pitchSlider;
        juce::ToggleButton slideToggle, portaToggle;
        juce::ComboBox colorBox;
    };

    auto panel = std::make_unique<NotePropertiesPanel>(*this, noteIndex);
    const auto screenAnchor = localAreaToGlobal(juce::Rectangle<int>(anchor.x, anchor.y, 4, rowHeight));
    juce::CallOutBox::launchAsynchronously(std::move(panel), screenAnchor, nullptr);
}

void PianoRollComponent::paintNoteControls(juce::Graphics& g, int height)
{
    const auto& palette = workspace::colours(*this);
    const int offset = view.getViewPositionX();
    const int width = view.getViewWidth();
    const bool bipolar = noteControl == NoteControl::pan || noteControl == NoteControl::finePitch;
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
                const auto baseColour = note.colorGroup == 0 ? palette.audio : colorForGroup(note.colorGroup);
                g.setColour(highlighted ? palette.accent : baseColour.withAlpha(0.76f));
                g.drawLine(x, y, x, static_cast<float>(bipolar ? centre : height), highlighted ? 2.5f : 1.5f);
                g.fillEllipse(x - 2.5f, y - 2.5f, 5.0f, 5.0f);
            }
    g.setColour(palette.raised);
    g.fillRect(0, 1, keyWidth, height - 1);
    g.setColour(palette.muted);
    g.setFont(workspace::font(11.0f, juce::Font::bold));
    const char* title = "Velocity";
    switch (noteControl)
    {
        case NoteControl::pan: title = "Note pan"; break;
        case NoteControl::release: title = "Release"; break;
        case NoteControl::modX: title = "Mod X"; break;
        case NoteControl::modY: title = "Mod Y"; break;
        case NoteControl::finePitch: title = "Pitch"; break;
        case NoteControl::velocity: default: break;
    }
    g.drawText(title, 4, 4, keyWidth - 8, 18, juce::Justification::centred);
    if (auto* list = notes(); list != nullptr && editingNote >= 0)
    {
        const auto& note = (*list)[static_cast<std::size_t>(editingNote)];
        juce::String value;
        switch (noteControl)
        {
            case NoteControl::pan:
            {
                const auto percentage = juce::roundToInt(note.pan * 100.0f);
                value = percentage == 0 ? juce::String("Centre")
                                        : (percentage < 0 ? "L " : "R ") + juce::String(std::abs(percentage));
                break;
            }
            case NoteControl::finePitch:
            {
                const int cents = juce::roundToInt(note.finePitchSemi * 100.0f);
                value = (cents >= 0 ? "+" : "") + juce::String(cents) + "c";
                break;
            }
            case NoteControl::release:
                value = juce::String(juce::roundToInt(note.release * 100.0f)) + "%";
                break;
            case NoteControl::modX:
                value = juce::String(juce::roundToInt(note.modX * 100.0f)) + "%";
                break;
            case NoteControl::modY:
                value = juce::String(juce::roundToInt(note.modY * 100.0f)) + "%";
                break;
            case NoteControl::velocity:
            default:
                value = juce::String(juce::roundToInt(note.velocity * 127.0f));
                break;
        }
        g.setColour(palette.accent);
        g.drawText(value, 4, 22, keyWidth - 8, 16, juce::Justification::centred);
    }
    else if (noteControl == NoteControl::pan)
        g.drawText("L   /   R", 4, 22, keyWidth - 8, 16, juce::Justification::centred);
}

void PianoRollComponent::changeNoteControl(juce::Point<int> position, int height, bool start)
{
    auto* list = notes();
    if (list == nullptr || height <= 10 || gesture != Gesture::none)
        return;
    const bool bipolar = noteControl == NoteControl::pan || noteControl == NoteControl::finePitch;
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

    float level = 0.0f;
    if (noteControl == NoteControl::pan)
    {
        const float value = std::clamp(static_cast<float>(position.y - centre) / (centre - 5), -1.0f, 1.0f);
        level = juce::roundToInt(value * 100.0f) / 100.0f;
    }
    else if (noteControl == NoteControl::finePitch)
    {
        const float value = std::clamp(static_cast<float>(centre - position.y) / (centre - 5), -1.0f, 1.0f);
        level = (juce::roundToInt(value * 24.0f) / 24.0f) * 1.2f;
    }
    else
    {
        const float value = std::clamp(1.0f - static_cast<float>(position.y - 5) / (height - 10), 0.0f, 1.0f);
        const float resolution = noteControl == NoteControl::velocity ? 127.0f : 100.0f;
        level = juce::roundToInt(value * resolution) / resolution;
    }
    (void) bipolar;

    for (const auto index : selected)
    {
        auto& note = (*list)[static_cast<std::size_t>(index)];
        float* attribute = &note.velocity;
        switch (noteControl)
        {
            case NoteControl::pan: attribute = &note.pan; break;
            case NoteControl::release: attribute = &note.release; break;
            case NoteControl::modX: attribute = &note.modX; break;
            case NoteControl::modY: attribute = &note.modY; break;
            case NoteControl::finePitch: attribute = &note.finePitchSemi; break;
            case NoteControl::velocity: default: break;
        }
        changed |= *attribute != level;
        *attribute = level;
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
