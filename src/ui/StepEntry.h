// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/LiveMidi.h"
#include "../engine/Pattern.h"
#include <algorithm>

namespace musika::ui
{
class StepEntry
{
public:
    bool isArmed() const noexcept { return cursor.has_value(); }
    std::optional<engine::Tick> position() const noexcept { return cursor; }
    const std::vector<engine::MidiNoteEvent>& pending() const noexcept { return notes; }

    void seek(engine::Tick tick, engine::Tick snap, engine::Tick length)
    {
        cancel();
        step = snap > 1 ? snap : engine::ticksPerStep;
        end = length;
        cursor = std::clamp(tick / step * step, 0, end);
    }

    void cancel()
    {
        held.clear();
        notes.clear();
        next = cursor.value_or(0);
    }

    void disarm() { cancel(); cursor.reset(); }

    void forward()
    {
        if (!cursor)
            return;
        if (held.empty())
            *cursor = std::min(end, *cursor + step);
        else
        {
            next = std::min(end, next + step);
            for (auto& note : notes)
                if (std::any_of(held.begin(), held.end(), [&](const auto& key) { return key.pitch == note.noteNumber; }))
                    note.duration = next - *cursor;
        }
    }

    void backward()
    {
        if (cursor && held.empty())
            *cursor = std::max(0, *cursor - step);
    }

    std::vector<engine::MidiNoteEvent> input(const engine::LiveMidiEvent& event)
    {
        using Kind = engine::LiveMidiEvent::Kind;
        if (!cursor)
            return {};
        if (event.kind == Kind::reset || (event.kind == Kind::releaseSource
            && std::any_of(held.begin(), held.end(), [&](const auto& key)
            { return key.source == event.source && (event.channel == 0 || key.channel == event.channel); })))
            cancel();
        if (event.kind != Kind::note)
            return {};
        const auto key = std::find_if(held.begin(), held.end(), [&](const auto& other) { return other.sameKey(event); });
        if (event.value > 0)
        {
            if (key != held.end() || *cursor >= end || event.pitch < 0 || event.pitch > 127)
                return {};
            if (held.empty())
                next = std::min(end, *cursor + step);
            held.push_back(event);
            const auto pitch = std::find_if(notes.begin(), notes.end(),
                [&](const auto& note) { return note.noteNumber == event.pitch; });
            const auto velocity = static_cast<float>(event.value) / 127.0f;
            if (pitch == notes.end())
                notes.push_back({ event.pitch, *cursor, std::min(step, end - *cursor), velocity });
            else
                pitch->velocity = std::max(pitch->velocity, velocity);
            return {};
        }
        if (key == held.end())
            return {};
        held.erase(key);
        if (!held.empty())
            return {};
        *cursor = next;
        return std::exchange(notes, {});
    }

private:
    std::optional<engine::Tick> cursor;
    engine::Tick step { engine::ticksPerStep }, end {}, next {};
    std::vector<engine::LiveMidiEvent> held;
    std::vector<engine::MidiNoteEvent> notes;
};
}
