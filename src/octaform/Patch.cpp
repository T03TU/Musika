// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Patch.h"
#include <algorithm>
#include <atomic>
#include <cmath>

namespace musika::octaform
{
namespace
{
float clampFinite(float value, float lo, float hi, float fallback) noexcept
{
    if (!std::isfinite(value))
        return fallback;
    return std::clamp(value, lo, hi);
}

bool readNumber(const juce::var& v, float& out) noexcept
{
    if (!(v.isDouble() || v.isInt() || v.isInt64()))
        return false;
    const double d = static_cast<double>(v);
    if (!std::isfinite(d))
        return false;
    out = static_cast<float>(d);
    return true;
}

bool readInt(const juce::var& v, int& out) noexcept
{
    if (v.isInt() || v.isInt64())
    {
        const auto val = static_cast<std::int64_t>(v);
        if (val < -1000000 || val > 1000000)
            return false;
        out = static_cast<int>(val);
        return true;
    }
    if (v.isDouble())
    {
        const double d = static_cast<double>(v);
        if (!std::isfinite(d) || d < -1000000.0 || d > 1000000.0)
            return false;
        out = static_cast<int>(std::lround(d));
        return true;
    }
    return false;
}

void readBool(const juce::var& v, bool& out) noexcept
{
    if (v.isBool())
        out = static_cast<bool>(v);
}

juce::var encodeAhdsr(const AhdsrParams& env)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("attackSec", env.attackSec);
    obj->setProperty("holdSec", env.holdSec);
    obj->setProperty("decaySec", env.decaySec);
    obj->setProperty("sustain", env.sustain);
    obj->setProperty("releaseSec", env.releaseSec);
    return juce::var(obj);
}

void decodeAhdsr(const juce::var& v, AhdsrParams& env) noexcept
{
    if (v.getDynamicObject() == nullptr)
        return;
    readNumber(v.getProperty("attackSec", {}), env.attackSec);
    readNumber(v.getProperty("holdSec", {}), env.holdSec);
    readNumber(v.getProperty("decaySec", {}), env.decaySec);
    readNumber(v.getProperty("sustain", {}), env.sustain);
    readNumber(v.getProperty("releaseSec", {}), env.releaseSec);
}

bool equalContent(const Patch& a, const Patch& b) noexcept
{
    return a.mode == b.mode
        && a.program == b.program
        && a.kitIndex == b.kitIndex
        && a.subIndex == b.subIndex
        && a.macros == b.macros
        && a.volEnv == b.volEnv
        && a.fltEnv == b.fltEnv
        && a.cutout == b.cutout
        && a.drum == b.drum
        && a.sub808 == b.sub808
        && a.fx == b.fx
        && a.sustainPedal == b.sustainPedal
        && a.baseOctave == b.baseOctave;
}

std::atomic<std::uint64_t> globalRevisionCounter { 1 };
} // namespace

Patch sanitize(Patch patch) noexcept
{
    const auto modeVal = static_cast<int>(patch.mode);
    if (modeVal < static_cast<int>(PresetType::melodic) || modeVal > static_cast<int>(PresetType::sub808))
        patch.mode = PresetType::melodic;

    patch.program = std::clamp(patch.program, 1, gmProgramCount);
    patch.kitIndex = std::clamp(patch.kitIndex, 0, drumKitCount - 1);
    patch.subIndex = std::clamp(patch.subIndex, 0, sub808PresetCount - 1);

    for (auto& m : patch.macros)
        m = clampFinite(m, 0.0f, 1.0f, 0.5f);

    // Volume envelope (sustain floor 0.05 per Patch.h contract)
    patch.volEnv.attackSec  = clampFinite(patch.volEnv.attackSec,  0.002f, 1.0f, 0.010f);
    patch.volEnv.holdSec    = clampFinite(patch.volEnv.holdSec,    0.0f,   0.5f, 0.040f);
    patch.volEnv.decaySec   = clampFinite(patch.volEnv.decaySec,   0.03f,  2.0f, 0.380f);
    patch.volEnv.sustain    = clampFinite(patch.volEnv.sustain,    0.05f,  1.0f, 0.68f);
    patch.volEnv.releaseSec = clampFinite(patch.volEnv.releaseSec, 0.03f,  2.5f, 0.320f);

    // Filter envelope
    patch.fltEnv.attackSec  = clampFinite(patch.fltEnv.attackSec,  0.002f, 1.0f, 0.012f);
    patch.fltEnv.holdSec    = clampFinite(patch.fltEnv.holdSec,    0.0f,   0.5f, 0.030f);
    patch.fltEnv.decaySec   = clampFinite(patch.fltEnv.decaySec,   0.03f,  2.0f, 0.300f);
    patch.fltEnv.sustain    = clampFinite(patch.fltEnv.sustain,    0.0f,   1.0f, 0.50f);
    patch.fltEnv.releaseSec = clampFinite(patch.fltEnv.releaseSec, 0.03f,  2.5f, 0.260f);

    // GM 11 kHz Cutout
    patch.cutout.centerHz = clampFinite(patch.cutout.centerHz, 2000.0f, 18000.0f, 11000.0f);
    patch.cutout.qFactor  = clampFinite(patch.cutout.qFactor,  0.5f,    20.0f,    9.5f);

    // Drum bus
    patch.drum.roomMix       = clampFinite(patch.drum.roomMix,       0.0f,  0.8f, 0.28f);
    patch.drum.overheadWidth = clampFinite(patch.drum.overheadWidth, 0.0f,  1.0f, 0.75f);
    patch.drum.tapeGlue      = clampFinite(patch.drum.tapeGlue,      0.0f,  1.0f, 0.32f);
    patch.drum.kitPitchSemi  = clampFinite(patch.drum.kitPitchSemi, -12.0f, 12.0f, 0.0f);
    patch.drum.kitDecayScale = clampFinite(patch.drum.kitDecayScale, 0.25f, 3.0f, 1.0f);
    patch.drum.snareWire     = clampFinite(patch.drum.snareWire,     0.0f,  2.0f, 1.0f);

    // 808 Sub
    patch.sub808.pitchDropSt = clampFinite(patch.sub808.pitchDropSt, 0.0f,   36.0f,   18.0f);
    patch.sub808.punchMs     = clampFinite(patch.sub808.punchMs,     8.0f,   60.0f,   26.0f);
    patch.sub808.click       = clampFinite(patch.sub808.click,       0.0f,   1.0f,    0.22f);
    patch.sub808.decaySec    = clampFinite(patch.sub808.decaySec,    0.3f,   2.5f,    1.25f);
    patch.sub808.drive       = clampFinite(patch.sub808.drive,       0.0f,   1.0f,    0.18f);
    patch.sub808.toneHz      = clampFinite(patch.sub808.toneHz,      240.0f, 3200.0f, 950.0f);
    patch.sub808.glideMs     = clampFinite(patch.sub808.glideMs,     10.0f,  180.0f,  35.0f);
    patch.sub808.fmGrit      = clampFinite(patch.sub808.fmGrit,      0.0f,   0.6f,    0.0f);
    const auto satVal = static_cast<int>(patch.sub808.satMode);
    if (satVal < static_cast<int>(SatMode::clean) || satVal > static_cast<int>(SatMode::fold))
        patch.sub808.satMode = SatMode::clean;

    // Master FX rack
    patch.fx.satDrive           = clampFinite(patch.fx.satDrive,           0.0f,    1.0f,     0.18f);
    patch.fx.satToneHz          = clampFinite(patch.fx.satToneHz,          1500.0f, 18000.0f, 12000.0f);
    patch.fx.chorusRateHz       = clampFinite(patch.fx.chorusRateHz,       0.1f,    4.0f,     0.8f);
    patch.fx.chorusMix          = clampFinite(patch.fx.chorusMix,          0.0f,    0.8f,     0.22f);
    patch.fx.delayTimeSec       = clampFinite(patch.fx.delayTimeSec,       0.06f,   0.75f,    0.28f);
    patch.fx.delayFeedback      = clampFinite(patch.fx.delayFeedback,      0.0f,    0.75f,    0.26f);
    patch.fx.delayMix           = clampFinite(patch.fx.delayMix,           0.0f,    0.6f,     0.12f);
    patch.fx.reverbMix          = clampFinite(patch.fx.reverbMix,          0.0f,    0.8f,     0.24f);
    patch.fx.limiterThresholdDb = clampFinite(patch.fx.limiterThresholdDb, -24.0f,  0.0f,    -4.0f);
    patch.fx.masterGain         = clampFinite(patch.fx.masterGain,         0.0f,    1.0f,     0.78f);

    patch.baseOctave = std::clamp(patch.baseOctave, 1, 5);
    return patch;
}

Patch defaultPatch() noexcept
{
    return factoryMelodicPatch(1);
}

Patch factoryMelodicPatch(int program1Based) noexcept
{
    Patch p;
    p.mode = PresetType::melodic;
    const auto& info = gmProgram(program1Based);
    p.program = info.program;
    p.kitIndex = 0;
    p.subIndex = 0;

    switch (info.familyIndex)
    {
        case 0: // Piano
            p.volEnv = { 0.004f, 0.050f, 0.900f, 0.28f, 0.420f };
            p.fltEnv = { 0.004f, 0.020f, 0.420f, 0.48f, 0.280f };
            p.macros = { 0.68f, 0.56f, 0.30f, 0.58f, 0.52f, 0.62f, 0.42f, 0.35f };
            p.fx.reverbMix = 0.22f;
            p.fx.delayMix = 0.06f;
            p.fx.chorusEnabled = (info.program == 5 || info.program == 6);
            p.fx.chorusMix = p.fx.chorusEnabled ? 0.28f : 0.16f;
            p.baseOctave = 3;
            break;
        case 1: // Chromatic Percussion
            p.volEnv = { 0.002f, 0.020f, 0.650f, 0.18f, 0.550f };
            p.fltEnv = { 0.002f, 0.015f, 0.350f, 0.40f, 0.300f };
            p.macros = { 0.72f, 0.66f, 0.58f, 0.48f, 0.55f, 0.50f, 0.46f, 0.42f };
            p.fx.reverbMix = 0.30f;
            p.fx.delayMix = 0.14f;
            p.baseOctave = 4;
            break;
        case 2: // Organ
            p.volEnv = { 0.006f, 0.000f, 0.120f, 0.92f, 0.120f };
            p.fltEnv = { 0.006f, 0.000f, 0.160f, 0.85f, 0.140f };
            p.macros = { 0.74f, 0.46f, 0.48f, 0.42f, 0.56f, 0.44f, 0.32f, 0.18f };
            p.fx.chorusEnabled = true;
            p.fx.chorusRateHz = 1.6f;
            p.fx.chorusMix = 0.24f;
            p.fx.reverbMix = 0.24f;
            p.baseOctave = 3;
            break;
        case 3: // Guitar
            p.volEnv = { 0.003f, 0.030f, 0.750f, 0.26f, 0.320f };
            p.fltEnv = { 0.003f, 0.015f, 0.300f, 0.42f, 0.240f };
            p.macros = { 0.62f, (info.program >= 30 ? 0.72f : 0.20f), 0.60f, 0.50f, 0.58f, 0.56f, 0.38f, 0.30f };
            p.fx.satDrive = (info.program == 30) ? 0.56f : (info.program == 31 ? 0.78f : 0.18f);
            p.fx.reverbMix = 0.22f;
            p.fx.delayMix = 0.14f;
            p.baseOctave = 3;
            break;
        case 4: // Bass
            p.volEnv = { 0.003f, 0.025f, 0.420f, 0.52f, 0.180f };
            p.fltEnv = { 0.003f, 0.010f, 0.240f, 0.38f, 0.150f };
            p.macros = { 0.78f, 0.64f, 0.42f, 0.56f, 0.38f, 0.30f, 0.54f, 0.48f };
            p.fx.reverbMix = 0.08f;
            p.fx.delayEnabled = false;
            p.fx.chorusEnabled = false;
            p.fx.satDrive = 0.28f;
            p.baseOctave = 2;
            break;
        case 5: // Strings
            p.volEnv = { 0.140f, 0.040f, 0.380f, 0.84f, 0.460f };
            p.fltEnv = { 0.160f, 0.030f, 0.360f, 0.68f, 0.420f };
            p.macros = { 0.48f, 0.70f, 0.55f, 0.64f, 0.50f, 0.45f, 0.56f, 0.48f };
            p.fx.reverbMix = 0.38f;
            p.fx.chorusEnabled = true;
            p.fx.chorusMix = 0.22f;
            p.baseOctave = 3;
            break;
        case 6: // Ensemble
            p.volEnv = { (info.program == 56 ? 0.008f : 0.240f), 0.050f, 0.420f, 0.86f, 0.680f };
            p.fltEnv = { 0.200f, 0.040f, 0.400f, 0.65f, 0.550f };
            p.macros = { 0.45f, 0.72f, 0.74f, 0.62f, 0.48f, 0.50f, 0.66f, 0.60f };
            p.fx.reverbMix = 0.46f;
            p.fx.chorusEnabled = true;
            p.fx.chorusMix = 0.30f;
            p.baseOctave = 3;
            break;
        case 7: // Brass
            p.volEnv = { 0.032f, 0.030f, 0.280f, 0.80f, 0.240f };
            p.fltEnv = { 0.045f, 0.030f, 0.260f, 0.60f, 0.220f };
            p.macros = { 0.58f, 0.68f, 0.56f, 0.52f, 0.54f, 0.72f, 0.46f, 0.30f };
            p.fx.reverbMix = 0.28f;
            p.baseOctave = 3;
            break;
        case 8: // Reed
            p.volEnv = { 0.040f, 0.020f, 0.240f, 0.78f, 0.220f };
            p.fltEnv = { 0.048f, 0.020f, 0.220f, 0.58f, 0.200f };
            p.macros = { 0.52f, 0.58f, 0.62f, 0.50f, 0.58f, 0.46f, 0.44f, 0.28f };
            p.fx.reverbMix = 0.26f;
            p.baseOctave = 3;
            break;
        case 9: // Pipe
            p.volEnv = { 0.055f, 0.020f, 0.220f, 0.82f, 0.280f };
            p.fltEnv = { 0.050f, 0.020f, 0.240f, 0.62f, 0.240f };
            p.macros = { 0.58f, 0.62f, 0.58f, 0.52f, 0.48f, 0.46f, 0.48f, 0.32f };
            p.fx.reverbMix = 0.34f;
            p.baseOctave = 4;
            break;
        case 10: // Synth Lead
            p.volEnv = { 0.008f, 0.020f, 0.280f, 0.78f, 0.220f };
            p.fltEnv = { 0.008f, 0.025f, 0.260f, 0.48f, 0.220f };
            p.macros = { 0.74f, 0.42f, 0.58f, 0.50f, 0.30f, 0.52f, 0.42f, 0.30f };
            p.fx.delayMix = 0.20f;
            p.fx.reverbMix = 0.24f;
            p.fx.satDrive = 0.26f;
            p.baseOctave = 3;
            break;
        case 11: // Synth Pad
            p.volEnv = { 0.360f, 0.080f, 0.600f, 0.82f, 0.950f };
            p.fltEnv = { 0.420f, 0.080f, 0.680f, 0.56f, 0.880f };
            p.macros = { 0.58f, 0.36f, 0.72f, 0.52f, 0.48f, 0.54f, 0.70f, 0.72f };
            p.fx.chorusEnabled = true;
            p.fx.chorusMix = 0.38f;
            p.fx.delayMix = 0.22f;
            p.fx.reverbMix = 0.52f;
            p.baseOctave = 3;
            break;
        case 12: // Synth Effects
            p.volEnv = { 0.180f, 0.060f, 0.720f, 0.64f, 0.920f };
            p.fltEnv = { 0.120f, 0.060f, 0.650f, 0.50f, 0.800f };
            p.macros = { 0.64f, 0.56f, 0.68f, 0.60f, 0.55f, 0.48f, 0.68f, 0.74f };
            p.fx.delayEnabled = true;
            p.fx.delayFeedback = 0.44f;
            p.fx.delayMix = 0.28f;
            p.fx.reverbMix = 0.54f;
            p.baseOctave = 3;
            break;
        case 13: // Ethnic
            p.volEnv = { 0.005f, 0.030f, 0.680f, 0.34f, 0.380f };
            p.fltEnv = { 0.005f, 0.020f, 0.340f, 0.48f, 0.280f };
            p.macros = { 0.66f, 0.68f, 0.56f, 0.50f, 0.58f, 0.52f, 0.40f, 0.36f };
            p.fx.reverbMix = 0.28f;
            p.baseOctave = 3;
            break;
        case 14: // Percussive
            p.volEnv = { 0.002f, 0.020f, 0.520f, 0.16f, 0.420f };
            p.fltEnv = { 0.002f, 0.015f, 0.320f, 0.36f, 0.280f };
            p.macros = { 0.74f, 0.50f, 0.60f, 0.54f, 0.62f, 0.48f, 0.42f, 0.24f };
            p.fx.reverbMix = 0.30f;
            p.baseOctave = 3;
            break;
        case 15: // Sound Effects
        default:
            p.volEnv = { 0.015f, 0.040f, 0.640f, 0.48f, 0.580f };
            p.fltEnv = { 0.020f, 0.030f, 0.500f, 0.50f, 0.480f };
            p.macros = { 0.58f, 0.52f, 0.50f, 0.62f, 0.46f, 0.56f, 0.54f, 0.28f };
            p.fx.reverbMix = 0.42f;
            p.fx.delayMix = 0.18f;
            p.baseOctave = 3;
            break;
    }

    return sanitize(p);
}

Patch factoryDrumKitPatch(int kitIndex) noexcept
{
    Patch p;
    p.mode = PresetType::drum;
    const auto& kit = drumKit(kitIndex);
    p.kitIndex = kit.index;
    p.program = 1;
    p.subIndex = 0;

    p.drum.roomMix = kit.roomMix;
    p.drum.overheadWidth = (kit.style == DrumKitStyle::orch) ? 0.90f : 0.75f;
    p.drum.tapeGlue = (kit.style == DrumKitStyle::power || kit.style == DrumKitStyle::analog808) ? 0.52f
                    : (kit.style == DrumKitStyle::jazz || kit.style == DrumKitStyle::brush) ? 0.22f
                    : 0.34f;
    p.drum.kitPitchSemi = kit.pitchSemi;
    p.drum.kitDecayScale = kit.decayScale;
    p.drum.snareWire = kit.wireLevel;

    p.macros = {
        0.66f,
        std::clamp(kit.wireLevel * 0.5f, 0.0f, 1.0f),
        0.62f,
        std::clamp(kit.roomMix / 0.8f, 0.0f, 1.0f),
        p.drum.overheadWidth,
        p.drum.tapeGlue,
        std::clamp((kit.pitchSemi + 12.0f) / 24.0f, 0.0f, 1.0f),
        std::clamp(1.0f - (kit.decayScale - 0.25f) / 2.75f, 0.0f, 1.0f)
    };

    p.volEnv = { 0.002f, 0.010f, 0.400f, 0.80f, 0.250f };
    p.fltEnv = { 0.002f, 0.010f, 0.300f, 0.70f, 0.200f };
    p.fx.chorusEnabled = false;
    p.fx.delayEnabled = false;
    p.fx.reverbEnabled = true;
    p.fx.reverbMix = kit.roomMix * 0.45f;
    p.fx.satDrive = (kit.style == DrumKitStyle::power) ? 0.30f : 0.16f;
    p.baseOctave = 2;

    return sanitize(p);
}

Patch factorySub808Patch(int subIndex) noexcept
{
    Patch p;
    p.mode = PresetType::sub808;
    const auto& sub = sub808Preset(subIndex);
    p.subIndex = sub.index;
    p.program = 1;
    p.kitIndex = 0;

    p.sub808.pitchDropSt = sub.pitchDropSt;
    p.sub808.punchMs = sub.punchMs;
    p.sub808.click = sub.click;
    p.sub808.decaySec = sub.decaySec;
    p.sub808.drive = sub.drive;
    p.sub808.toneHz = sub.toneHz;
    p.sub808.glideMs = sub.glideMs;
    p.sub808.fmGrit = sub.fmGrit;
    p.sub808.satMode = sub.satMode;
    p.sub808.monoCut4ms = true;
    p.sub808.subSafeXover90Hz = true;

    p.macros = {
        std::clamp(sub.pitchDropSt / 36.0f, 0.0f, 1.0f),
        std::clamp((sub.punchMs - 8.0f) / 52.0f, 0.0f, 1.0f),
        sub.click,
        std::clamp((sub.decaySec - 0.3f) / 2.2f, 0.0f, 1.0f),
        sub.drive,
        std::clamp((sub.toneHz - 240.0f) / 2960.0f, 0.0f, 1.0f),
        std::clamp((sub.glideMs - 10.0f) / 170.0f, 0.0f, 1.0f),
        std::clamp(sub.fmGrit / 0.6f, 0.0f, 1.0f)
    };

    p.volEnv = { 0.002f, 0.020f, sub.decaySec * 0.8f, 0.25f, 0.160f };
    p.fltEnv = { 0.002f, 0.015f, 0.220f, 0.45f, 0.120f };
    p.fx.satEnabled = true;
    p.fx.satDrive = sub.drive * 0.35f;
    p.fx.satToneHz = std::clamp(sub.toneHz * 2.5f, 1500.0f, 18000.0f);
    p.fx.chorusEnabled = false;
    p.fx.delayEnabled = false;
    p.fx.reverbEnabled = true;
    p.fx.reverbMix = 0.06f;
    p.fx.limiterEnabled = true;
    p.fx.limiterThresholdDb = -3.5f;
    p.baseOctave = 2;

    return sanitize(p);
}

Patch factoryPatch(int globalPresetIndex) noexcept
{
    const auto& entry = presetAt(globalPresetIndex);
    switch (entry.type)
    {
        case PresetType::melodic: return factoryMelodicPatch(entry.program);
        case PresetType::drum:    return factoryDrumKitPatch(entry.typeIndex);
        case PresetType::sub808:  return factorySub808Patch(entry.typeIndex);
    }
    return defaultPatch();
}

std::shared_ptr<const Patch> compile(Patch patch, const Patch* previous)
{
    patch = sanitize(patch);
    if (previous != nullptr && equalContent(patch, *previous))
        patch.revision = previous->revision;
    else
        patch.revision = globalRevisionCounter.fetch_add(1, std::memory_order_relaxed);
    return std::make_shared<const Patch>(std::move(patch));
}

juce::var encode(const Patch& patch)
{
    const Patch p = sanitize(patch);
    auto* root = new juce::DynamicObject();
    root->setProperty("version", patchSchemaVersion);
    root->setProperty("mode", static_cast<int>(p.mode));
    root->setProperty("program", p.program);
    root->setProperty("kitIndex", p.kitIndex);
    root->setProperty("subIndex", p.subIndex);

    juce::Array<juce::var> macros;
    macros.ensureStorageAllocated(macroCount);
    for (float m : p.macros)
        macros.add(m);
    root->setProperty("macros", macros);

    root->setProperty("volEnv", encodeAhdsr(p.volEnv));
    root->setProperty("fltEnv", encodeAhdsr(p.fltEnv));

    auto* cutout = new juce::DynamicObject();
    cutout->setProperty("enabled", p.cutout.enabled);
    cutout->setProperty("centerHz", p.cutout.centerHz);
    cutout->setProperty("qFactor", p.cutout.qFactor);
    root->setProperty("cutout", juce::var(cutout));

    auto* drum = new juce::DynamicObject();
    drum->setProperty("roomMix", p.drum.roomMix);
    drum->setProperty("overheadWidth", p.drum.overheadWidth);
    drum->setProperty("tapeGlue", p.drum.tapeGlue);
    drum->setProperty("kitPitchSemi", p.drum.kitPitchSemi);
    drum->setProperty("kitDecayScale", p.drum.kitDecayScale);
    drum->setProperty("snareWire", p.drum.snareWire);
    root->setProperty("drum", juce::var(drum));

    auto* sub = new juce::DynamicObject();
    sub->setProperty("pitchDropSt", p.sub808.pitchDropSt);
    sub->setProperty("punchMs", p.sub808.punchMs);
    sub->setProperty("click", p.sub808.click);
    sub->setProperty("decaySec", p.sub808.decaySec);
    sub->setProperty("drive", p.sub808.drive);
    sub->setProperty("toneHz", p.sub808.toneHz);
    sub->setProperty("glideMs", p.sub808.glideMs);
    sub->setProperty("fmGrit", p.sub808.fmGrit);
    sub->setProperty("satMode", static_cast<int>(p.sub808.satMode));
    sub->setProperty("monoCut4ms", p.sub808.monoCut4ms);
    sub->setProperty("subSafeXover90Hz", p.sub808.subSafeXover90Hz);
    root->setProperty("sub808", juce::var(sub));

    auto* fx = new juce::DynamicObject();
    fx->setProperty("satEnabled", p.fx.satEnabled);
    fx->setProperty("satDrive", p.fx.satDrive);
    fx->setProperty("satToneHz", p.fx.satToneHz);
    fx->setProperty("chorusEnabled", p.fx.chorusEnabled);
    fx->setProperty("chorusRateHz", p.fx.chorusRateHz);
    fx->setProperty("chorusMix", p.fx.chorusMix);
    fx->setProperty("delayEnabled", p.fx.delayEnabled);
    fx->setProperty("delayTimeSec", p.fx.delayTimeSec);
    fx->setProperty("delayFeedback", p.fx.delayFeedback);
    fx->setProperty("delayMix", p.fx.delayMix);
    fx->setProperty("reverbEnabled", p.fx.reverbEnabled);
    fx->setProperty("reverbMix", p.fx.reverbMix);
    fx->setProperty("limiterEnabled", p.fx.limiterEnabled);
    fx->setProperty("limiterThresholdDb", p.fx.limiterThresholdDb);
    fx->setProperty("masterGain", p.fx.masterGain);
    root->setProperty("fx", juce::var(fx));

    root->setProperty("sustainPedal", p.sustainPedal);
    root->setProperty("baseOctave", p.baseOctave);

    return juce::var(root);
}

std::shared_ptr<const Patch> decode(const juce::var& data)
{
    if (data.getDynamicObject() == nullptr)
        return nullptr;

    Patch p = defaultPatch();

    int modeInt = static_cast<int>(p.mode);
    if (readInt(data.getProperty("mode", {}), modeInt)
        && modeInt >= static_cast<int>(PresetType::melodic)
        && modeInt <= static_cast<int>(PresetType::sub808))
    {
        p.mode = static_cast<PresetType>(modeInt);
    }

    readInt(data.getProperty("program", {}), p.program);
    readInt(data.getProperty("kitIndex", {}), p.kitIndex);
    readInt(data.getProperty("subIndex", {}), p.subIndex);

    const auto macrosVar = data.getProperty("macros", {});
    if (const auto* arr = macrosVar.getArray())
    {
        const int count = std::min(macroCount, arr->size());
        for (int i = 0; i < count; ++i)
            readNumber((*arr)[i], p.macros[static_cast<std::size_t>(i)]);
    }

    decodeAhdsr(data.getProperty("volEnv", {}), p.volEnv);
    decodeAhdsr(data.getProperty("fltEnv", {}), p.fltEnv);

    const auto cutoutVar = data.getProperty("cutout", {});
    if (cutoutVar.getDynamicObject() != nullptr)
    {
        readBool(cutoutVar.getProperty("enabled", {}), p.cutout.enabled);
        readNumber(cutoutVar.getProperty("centerHz", {}), p.cutout.centerHz);
        readNumber(cutoutVar.getProperty("qFactor", {}), p.cutout.qFactor);
    }

    const auto drumVar = data.getProperty("drum", {});
    if (drumVar.getDynamicObject() != nullptr)
    {
        readNumber(drumVar.getProperty("roomMix", {}), p.drum.roomMix);
        readNumber(drumVar.getProperty("overheadWidth", {}), p.drum.overheadWidth);
        readNumber(drumVar.getProperty("tapeGlue", {}), p.drum.tapeGlue);
        readNumber(drumVar.getProperty("kitPitchSemi", {}), p.drum.kitPitchSemi);
        readNumber(drumVar.getProperty("kitDecayScale", {}), p.drum.kitDecayScale);
        readNumber(drumVar.getProperty("snareWire", {}), p.drum.snareWire);
    }

    const auto subVar = data.getProperty("sub808", {});
    if (subVar.getDynamicObject() != nullptr)
    {
        readNumber(subVar.getProperty("pitchDropSt", {}), p.sub808.pitchDropSt);
        readNumber(subVar.getProperty("punchMs", {}), p.sub808.punchMs);
        readNumber(subVar.getProperty("click", {}), p.sub808.click);
        readNumber(subVar.getProperty("decaySec", {}), p.sub808.decaySec);
        readNumber(subVar.getProperty("drive", {}), p.sub808.drive);
        readNumber(subVar.getProperty("toneHz", {}), p.sub808.toneHz);
        readNumber(subVar.getProperty("glideMs", {}), p.sub808.glideMs);
        readNumber(subVar.getProperty("fmGrit", {}), p.sub808.fmGrit);
        int satInt = static_cast<int>(p.sub808.satMode);
        if (readInt(subVar.getProperty("satMode", {}), satInt)
            && satInt >= static_cast<int>(SatMode::clean)
            && satInt <= static_cast<int>(SatMode::fold))
        {
            p.sub808.satMode = static_cast<SatMode>(satInt);
        }
        readBool(subVar.getProperty("monoCut4ms", {}), p.sub808.monoCut4ms);
        readBool(subVar.getProperty("subSafeXover90Hz", {}), p.sub808.subSafeXover90Hz);
    }

    const auto fxVar = data.getProperty("fx", {});
    if (fxVar.getDynamicObject() != nullptr)
    {
        readBool(fxVar.getProperty("satEnabled", {}), p.fx.satEnabled);
        readNumber(fxVar.getProperty("satDrive", {}), p.fx.satDrive);
        readNumber(fxVar.getProperty("satToneHz", {}), p.fx.satToneHz);
        readBool(fxVar.getProperty("chorusEnabled", {}), p.fx.chorusEnabled);
        readNumber(fxVar.getProperty("chorusRateHz", {}), p.fx.chorusRateHz);
        readNumber(fxVar.getProperty("chorusMix", {}), p.fx.chorusMix);
        readBool(fxVar.getProperty("delayEnabled", {}), p.fx.delayEnabled);
        readNumber(fxVar.getProperty("delayTimeSec", {}), p.fx.delayTimeSec);
        readNumber(fxVar.getProperty("delayFeedback", {}), p.fx.delayFeedback);
        readNumber(fxVar.getProperty("delayMix", {}), p.fx.delayMix);
        readBool(fxVar.getProperty("reverbEnabled", {}), p.fx.reverbEnabled);
        readNumber(fxVar.getProperty("reverbMix", {}), p.fx.reverbMix);
        readBool(fxVar.getProperty("limiterEnabled", {}), p.fx.limiterEnabled);
        readNumber(fxVar.getProperty("limiterThresholdDb", {}), p.fx.limiterThresholdDb);
        readNumber(fxVar.getProperty("masterGain", {}), p.fx.masterGain);
    }

    readBool(data.getProperty("sustainPedal", {}), p.sustainPedal);
    readInt(data.getProperty("baseOctave", {}), p.baseOctave);

    return compile(std::move(p));
}
} // namespace musika::octaform
