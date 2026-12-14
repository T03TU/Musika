// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/LiveMidi.h"
#include "../engine/Pattern.h"
#include <algorithm>

namespace musika::ui
{
class PatternRecording
{
public:
    PatternRecording(unsigned take, int channel, engine::Tick length, engine::Tick snap)
        : id(take), target(channel), end(length), grid(snap) {}

    void input(const engine::LiveMidi::RecordedEvent& captured)
    {
        using Kind = engine::LiveMidiEvent::Kind;
        if (captured.take != id || failed)
            return;
        const auto& event = captured.input;
        const auto position = std::max(last, captured.beat);
        last = position;
        if (event.kind == Kind::reset)
        {
            failed = true;
            return;
        }
        if (event.kind == Kind::releaseSource)
        {
            for (auto it = held.begin(); it != held.end();)
                if (it->note.source == event.source && (event.channel == 0 || it->note.channel == event.channel))
                {
                    close(*it, position);
                    it = held.erase(it);
                }
                else
                    ++it;
            return;
        }
        if (event.kind != Kind::note)
            return;
        if (const auto it = std::find_if(held.begin(), held.end(),
                [&](const auto& press) { return press.note.sameKey(event); }); it != held.end())
        {
            close(*it, position);
            held.erase(it);
        }
        if (event.value > 0 && event.target == target && event.pitch >= 0 && event.pitch <= 127)
            held.push_back({ event, position });
    }

    void finish(double beat)
    {
        for (const auto& press : held)
            close(press, std::max(last, beat));
        held.clear();
    }

    const unsigned id;
    bool failed {};
    std::vector<engine::MidiNoteEvent> notes;

private:
    struct Press { engine::LiveMidiEvent note; double beat; };

    void close(const Press& press, double release)
    {
        using namespace engine;
        const auto tick = [](double beat) { return static_cast<std::int64_t>(std::llround(beat * ticksPerBeat)); };
        const auto start = tick(press.beat);
        const auto stop = std::max(start + 1, tick(release));
        for (auto left = start; left < stop;)
        {
            const auto local = static_cast<Tick>(left % end);
            const auto right = std::min(stop, left + end - local);
            const auto snapped = std::min((end - 1) / grid * grid, (local + grid / 2) / grid * grid);
            const auto duration = std::min(end - snapped, static_cast<Tick>(right - left));
            if (notes.size() >= maxNotesPerChannel)
            {
                failed = true;
                return;
            }
            notes.push_back({ press.note.pitch, snapped, duration, static_cast<float>(press.note.value) / 127.0f });
            left = right;
        }
    }

    int target;
    engine::Tick end, grid;
    double last {};
    std::vector<Press> held;
};
}
