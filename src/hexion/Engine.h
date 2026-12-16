// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Patch.h"

namespace musika::hexion
{
struct NoteEvent
{
    std::uint32_t id {};
    int pitch {}, frame {};
    float velocity {}, pan {};
    double elapsedBeats {};
    float modX { 0.5f };
    float modY { 0.5f };
    float release { 0.5f };
    std::uint8_t colorGroup { 0 };
    float finePitchSemi { 0.0f };
    bool isSlide { false };
    bool isPortamento { false };
    float portaFromPitch { 60.0f };
    double slideDurationSec { 0.05 };
};

class Engine
{
public:
    Engine();
    ~Engine();
    void prepare(double sampleRate);
    void render(float* left, float* right, int frames, double bpm, const Patch&, bool offline,
                std::span<const NoteEvent> notes, bool panic) noexcept;
    bool sounding() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state;
};

float filterMagnitude(const Filter&, float frequency, double sampleRate) noexcept;
}
