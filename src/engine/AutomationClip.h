// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Pattern.h"
#include <juce_core/juce_core.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace musika::engine
{
struct Project;
struct Sample;

inline constexpr int maxAutomationNodes = 16384;
inline constexpr int maxAutomationTargets = 128;
inline constexpr int maxInitializedControls = 1024;

enum class CurveType : std::uint8_t
{
    singleCurve = 0,
    doubleCurve = 1,
    altSingleCurve = 2,
    altDoubleCurve = 3,
    hold = 4,
    stairs = 5,
    smoothStairs = 6,
    pulse = 7,
    wave = 8,
    halfSine = 9,
    smooth = 10
};

enum class LfoCombinerMode : std::uint8_t
{
    multiply = 0,
    add = 1
};

struct AutomationNode
{
    Tick tick {};
    double value { 0.5 };
    double tension { 0.0 };
    CurveType curve { CurveType::singleCurve };

    bool operator==(const AutomationNode&) const = default;
};

struct AutomationLfo
{
    bool enabled { false };
    LfoCombinerMode mode { LfoCombinerMode::multiply };
    double speedBeats { 1.0 };
    double tension { 0.0 };
    double skew { 0.0 };
    double pulseWidth { 0.5 };
    double level { 0.4 };

    bool operator==(const AutomationLfo&) const = default;
};

enum class AutomationDomain : std::uint8_t
{
    channel = 0,
    sampler = 1,
    hexion = 2,
    bus = 3,
    busEffect = 4,
    vst3Instrument = 5,
    vst3Effect = 6,
    audioClip = 7,
    transportBpm = 8
};

namespace AutomationParam
{
    // AutomationDomain::channel
    enum ChannelParam : int { chGain = 0, chPan = 1, chMute = 2 };

    // AutomationDomain::sampler
    enum SamplerParam : int
    {
        smpPitch = 0,
        smpStartOffset = 1,
        smpFilterCutoff = 2,
        smpFilterResonance = 3,
        smpStretchMul = 4,
        smpStretchPitchCents = 5
    };

    // AutomationDomain::hexion (auxIndex: -1=global, 0..2=filter, 3=chorus, 4..6=delay 0..2, 7=room)
    enum HexionGlobalParam : int { hxVolume = 0, hxPan = 1, hxGlobalPitch = 2, hxX = 3, hxY = 4 };
    enum HexionFilterParam : int { hxFiltCut = 0, hxFiltRes = 1, hxFiltDrive = 2 };
    enum HexionFxParam : int { hxChorusWet = 0, hxDelayWet = 1, hxDelayFeedback = 2, hxRoomWet = 3 };

    // AutomationDomain::bus (auxIndex: send index when paramIndex == busSendGain)
    enum BusParam : int
    {
        busGain = 0,
        busPan = 1,
        busMute = 2,
        busStereoWidth = 3,
        busSendGain = 4,
        busEqBase = 100 // + 0..8 for 3-band track EQ parameters
    };

    // AutomationDomain::busEffect
    enum BusEffectParam : int
    {
        fxMix = 0,
        fxBypass = 1,
        fxAmount = 2,
        fxParamBase = 100 // + 0..8 for EffectParameters[0..8]
    };

    // AutomationDomain::audioClip
    enum AudioClipParam : int { acVolume = 0, acPan = 1 };

    // AutomationDomain::transportBpm
    enum TransportParam : int { trBpm = 0 };
}

struct AutomationTarget
{
    AutomationDomain domain {};
    int objectId {};
    int slotIndex { -1 };
    int paramIndex {};
    int auxIndex { -1 };
    juce::String displayName;

    bool operator==(const AutomationTarget&) const = default;

    bool matchesTarget(const AutomationTarget& o) const noexcept
    {
        return domain == o.domain
            && objectId == o.objectId
            && slotIndex == o.slotIndex
            && paramIndex == o.paramIndex
            && auxIndex == o.auxIndex;
    }
};

struct AutomationFormulaBytecode
{
    enum class OpCode : std::uint8_t
    {
        pushConst = 0,
        pushInput,
        neg,
        add,
        sub,
        mul,
        div,
        mod,
        pow,
        tension2,
        abs,
        sin,
        cos,
        tan,
        asin,
        acos,
        atan,
        sqrt,
        exp,
        log,
        log10,
        floor,
        ceil,
        round,
        frac,
        min2,
        max2,
        clamp3,
        lt,
        le,
        gt,
        ge,
        eq,
        ne,
        select
    };

    struct Op
    {
        OpCode code { OpCode::pushConst };
        double value { 0.0 };

        bool operator==(const Op&) const = default;
    };

    static constexpr std::size_t maxOps = 64;

    std::array<Op, maxOps> ops {};
    std::size_t count {};
    bool valid { true };

    bool operator==(const AutomationFormulaBytecode&) const = default;
    double evaluate(double input) const noexcept;
};

bool compileAutomationFormula(const juce::String& expr, AutomationFormulaBytecode& out, juce::String& error);

struct AutomationTargetLink
{
    AutomationTarget target;
    juce::String formula { "Input" };
    float smoothingMs { 10.0f };

    bool operator==(const AutomationTargetLink&) const = default;
};

struct InitializedControl
{
    AutomationTarget target;
    double normalizedValue { 0.0 };

    bool operator==(const InitializedControl&) const = default;
};

struct AutomationClipData
{
    double minRange { 0.0 };
    double maxRange { 1.0 };
    double timeMult { 1.0 };
    int rootNote { 60 };
    Tick lengthTicks { 4 * ticksPerBar };
    Tick loopStartTick { -1 };
    Tick loopEndTick { -1 };
    std::uint32_t colourArgb { 0xffff9c2au };
    AutomationLfo lfo;
    std::vector<AutomationNode> nodes;
    std::vector<AutomationTargetLink> targets;

    bool operator==(const AutomationClipData&) const = default;
};

struct AutomationEvalResult
{
    double raw {};
    double lfo {};
    double combined {};
    double scaled {};

    bool operator==(const AutomationEvalResult&) const = default;
};

// Core evaluation (real-time safe)
double evalCurveWarp(double t, double tension, CurveType curve) noexcept;
double evaluateRawSpline(std::span<const AutomationNode> nodes, double tick) noexcept;
double evaluateClipLfo(const AutomationLfo& lfo, double localBeats) noexcept;
AutomationEvalResult evaluateAutomationClip(const AutomationClipData& clip, double localTicks) noexcept;
AutomationEvalResult evaluateAutomationClip(const AutomationClipData& clip, double localTicks, int midiNote) noexcept;
const char* curveTypeName(CurveType curve) noexcept;

// Options DSP & state serialization
enum class SequencePreset : std::uint8_t
{
    pulse = 0,
    sawDown = 1,
    sawUp = 2,
    triangle = 3,
    gate = 4
};

void flipVertically(AutomationClipData& clip) noexcept;
void scaleLevels(AutomationClipData& clip, double multiply, double offset = 0.0, double center = 0.5) noexcept;
void normalizeLevels(AutomationClipData& clip) noexcept;
void smoothUp(AutomationClipData& clip, double amount = 0.5, int passes = 1) noexcept;
void decimatePoints(AutomationClipData& clip, double epsilon = 0.02);
void createSequence(AutomationClipData& clip, int stepCount, double highValue = 1.0, double lowValue = 0.0,
                    double gateFraction = 0.5, SequencePreset preset = SequencePreset::pulse);
void createSequence(AutomationClipData& clip, std::span<const double> stepLevels, double gateFraction = 0.5);
std::vector<AutomationNode> analyzeAudioToEnvelope(const Sample& sample, double bpm = 120.0,
                                                   double windowMs = 20.0, double decimateEpsilon = 0.02);

juce::var encodeAutomationClipData(const AutomationClipData& clip);
bool decodeAutomationClipData(const juce::var& data, AutomationClipData& out);
juce::String encodeAutomationStateJson(const AutomationClipData& clip);
bool decodeAutomationStateJson(const juce::String& json, AutomationClipData& out);

// Parameter registry
struct AutomatableParamDescriptor
{
    AutomationTarget target;
    juce::String category;
    juce::String name;
    juce::String unit;
    double minValue { 0.0 };
    double maxValue { 1.0 };
    double defaultValue { 0.0 };
    double step { 0.0 };
    bool logarithmic { false };
    bool discrete { false };
    juce::String choices;

    bool operator==(const AutomatableParamDescriptor&) const = default;
};

double normalizedToNative(const AutomatableParamDescriptor& desc, double normalized) noexcept;
double nativeToNormalized(const AutomatableParamDescriptor& desc, double native) noexcept;
juce::String formatAutomationValue(const AutomatableParamDescriptor& desc, double normalized);
std::vector<AutomatableParamDescriptor> listProjectAutomatableTargets(const Project& project);
std::optional<AutomatableParamDescriptor> describeAutomationTarget(const Project& project, const AutomationTarget& target);
}

