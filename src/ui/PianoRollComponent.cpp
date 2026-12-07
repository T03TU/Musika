#include "PianoRollComponent.h"
#include "WorkspaceTheme.h"
#include <algorithm>

namespace musika::ui
{
using namespace engine;

PianoRollComponent::PianoRollComponent(Pattern& pattern) : currentPattern(pattern)
{
    setWantsKeyboardFocus(true);
    setTitle("Piano Roll");
}

void PianoRollComponent::setChannelIndex(int channel)
{
    activeChannel = channel;
    selected = -1;
    original.reset();
    changed = false;
    repaint();
}

std::vector<MidiNoteEvent>* PianoRollComponent::notes()
{
    auto& channels = currentPattern.getChannels();
    return juce::isPositiveAndBelow(activeChannel, static_cast<int>(channels.size()))
        ? &channels[static_cast<std::size_t>(activeChannel)].notes : nullptr;
}

float PianoRollComponent::xAt(Tick tick) const noexcept
{
    return static_cast<float>(keyWidth) + static_cast<float>(tick) * static_cast<float>(gridWidth()) / static_cast<float>(currentPattern.length());
}

Tick PianoRollComponent::tickAt(int x) const noexcept
{
    return static_cast<Tick>(std::floor(static_cast<double>(x - keyWidth) * currentPattern.length() / std::max(1, gridWidth())));
}

void PianoRollComponent::paint(juce::Graphics& g)
{
    g.fillAll(workspace::canvas);
    const auto visible = g.getClipBounds();
    const auto gridEnd = xAt(currentPattern.length());
    const auto gridWidth = gridEnd - keyWidth;
    for (int i = std::max(0, visible.getY() / rowHeight); i < std::min(rows, visible.getBottom() / rowHeight + 1); ++i)
    {
        const int note = 127 - i;
        const int y = i * rowHeight;
        const int key = note % 12;
        const bool black = key == 1 || key == 3 || key == 6 || key == 8 || key == 10;
        g.setColour(juce::Colour(black ? 0xFF15161B : 0xFF202229));
        g.fillRect(static_cast<float>(keyWidth), static_cast<float>(y), gridWidth, static_cast<float>(rowHeight - 1));
        g.setColour(juce::Colour(black ? 0xFF22242B : 0xFFD0D3DC));
        g.fillRect(0, y, keyWidth - 2, rowHeight - 1);
        if (key == 0)
        {
            g.setColour(juce::Colour(0xFF20262A));
            g.setFont(12.0f);
            g.drawText("C" + juce::String(note / 12 - 1), 4, y, keyWidth - 9, rowHeight, juce::Justification::centredRight);
        }
    }

    const auto gridStep = std::max(snap, ticksPerBeat / 8);
    const auto first = std::max(0, tickAt(visible.getX()) / gridStep * gridStep);
    const auto end = std::min(currentPattern.length(), tickAt(visible.getRight()) + gridStep);
    for (auto tick = first; tick <= end; tick += gridStep)
    {
        g.setColour(juce::Colour(tick % ticksPerBeat == 0 ? 0xFF3E424F : 0xFF262932));
        g.drawVerticalLine(static_cast<int>(xAt(tick)), static_cast<float>(visible.getY()), static_cast<float>(visible.getBottom()));
    }
    if (auto* list = notes())
        for (std::size_t i = 0; i < list->size(); ++i)
        {
            const auto& note = (*list)[i];
            const auto x = xAt(note.start);
            const auto width = std::max(2.0f, xAt(note.start + note.duration) - x - 1.0f);
            const auto y = static_cast<float>((127 - note.noteNumber) * rowHeight + 1);
            g.setColour(static_cast<int>(i) == selected ? workspace::accent : workspace::audio);
            g.fillRoundedRectangle(x, y, width, static_cast<float>(rowHeight - 2), 3.0f);
        }

    if (playhead >= 0.0)
    {
        g.setColour(workspace::signal);
        g.drawVerticalLine(static_cast<int>(xAt(toTicks(playhead))), 0.0f, static_cast<float>(getHeight()));
    }
}

void PianoRollComponent::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (e.x < keyWidth || e.x >= getWidth() || (!e.mods.isLeftButtonDown() && !e.mods.isPopupMenu()))
        return;
    const auto tick = tickAt(e.x);
    auto* list = notes();
    if (list == nullptr && e.mods.isLeftButtonDown() && onFirstNote)
    {
        onFirstNote();
        list = notes();
    }
    if (list == nullptr || tick < 0 || tick >= currentPattern.length())
        return;

    const int pitch = juce::jlimit(0, 127, 127 - e.y / rowHeight);
    const auto hit = std::find_if(list->rbegin(), list->rend(), [&](const auto& note)
    {
        return pitch == note.noteNumber && tick >= note.start && tick < note.start + note.duration;
    });
    selected = hit == list->rend() ? -1 : static_cast<int>(hit.base() - list->begin()) - 1;
    if (e.mods.isPopupMenu())
    {
        if (selected >= 0)
        {
            list->erase(list->begin() + selected);
            selected = -1;
            commit();
        }
        return;
    }
    if (selected >= 0)
    {
        original = (*list)[static_cast<std::size_t>(selected)];
        resize = xAt(original->start + original->duration) - e.x <= 7.0f;
    }
    else if (list->size() < 16384)
    {
        const auto start = tick / snap * snap;
        const auto duration = std::min(std::max(snap, ticksPerStep), currentPattern.length() - start);
        list->push_back({ pitch, start, duration, 0.8f });
        selected = static_cast<int>(list->size()) - 1;
        original = list->back();
        resize = true;
        changed = true;
    }
    grabTick = tick;
    grabPitch = pitch;
    repaint();
}

void PianoRollComponent::mouseDrag(const juce::MouseEvent& e)
{
    auto* list = notes();
    if (!original || list == nullptr || !juce::isPositiveAndBelow(selected, static_cast<int>(list->size())))
        return;

    auto next = *original;
    const auto tick = tickAt(e.x);
    if (resize)
    {
        const auto snapped = static_cast<Tick>(std::lround(static_cast<double>(tick) / snap)) * snap;
        next.duration = std::clamp(snapped - next.start, 1, currentPattern.length() - next.start);
    }
    else
    {
        const auto delta = static_cast<Tick>(std::lround(static_cast<double>(tick - grabTick) / snap)) * snap;
        next.start = std::clamp(next.start + delta, 0, currentPattern.length() - next.duration);
        next.noteNumber = std::clamp(next.noteNumber + 127 - e.y / rowHeight - grabPitch, 0, 127);
    }
    const auto& existing = (*list)[static_cast<std::size_t>(selected)];
    if (existing.start != next.start || existing.duration != next.duration || existing.noteNumber != next.noteNumber)
    {
        (*list)[static_cast<std::size_t>(selected)] = next;
        changed = true;
        repaint();
    }
}

void PianoRollComponent::mouseUp(const juce::MouseEvent&)
{
    if (changed)
        commit();
    original.reset();
}

bool PianoRollComponent::keyPressed(const juce::KeyPress& key)
{
    auto* list = notes();
    if (key.getKeyCode() != juce::KeyPress::deleteKey || list == nullptr
        || !juce::isPositiveAndBelow(selected, static_cast<int>(list->size())))
        return false;
    list->erase(list->begin() + selected);
    selected = -1;
    commit();
    return true;
}

void PianoRollComponent::paintVelocity(juce::Graphics& g, int offset, int height)
{
    g.fillAll(workspace::panel);
    if (auto* list = notes())
        for (std::size_t i = 0; i < list->size(); ++i)
        {
            const auto& note = (*list)[i];
            const auto x = xAt(note.start) - offset;
            const auto y = (1.0f - note.velocity) * (height - 5) + 2.0f;
            g.setColour(static_cast<int>(i) == selected ? workspace::accent : workspace::audio);
            g.drawLine(x, y, x, static_cast<float>(height), 2.0f);
            g.fillEllipse(x - 3.0f, y - 2.0f, 6.0f, 6.0f);
        }
    g.setColour(workspace::muted);
    g.drawText("Velocity", 4, 2, keyWidth - 4, height - 4, juce::Justification::centredLeft);
}

void PianoRollComponent::changeVelocity(int x, float value, bool start)
{
    auto* list = notes();
    if (list == nullptr)
        return;
    if (start)
    {
        auto distance = 9.0f;
        auto closest = -1;
        for (std::size_t i = 0; i < list->size(); ++i)
        {
            const auto dx = std::abs(xAt((*list)[i].start) - x);
            if (dx < distance || (dx == distance && static_cast<int>(i) == selected))
            {
                distance = dx;
                closest = static_cast<int>(i);
            }
        }
        selected = closest;
    }
    if (juce::isPositiveAndBelow(selected, static_cast<int>(list->size())))
    {
        auto& note = (*list)[static_cast<std::size_t>(selected)];
        const auto velocity = std::clamp(value, 0.0f, 1.0f);
        if (note.velocity != velocity)
        {
            note.velocity = velocity;
            changed = true;
            repaint();
        }
    }
}

void PianoRollComponent::finishVelocity()
{
    if (changed)
        commit();
}

void PianoRollComponent::commit()
{
    changed = false;
    if (onEdit) onEdit();
    repaint();
}
}
