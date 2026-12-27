// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Patch.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>

namespace musika::kinetik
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

void readString(const juce::var& v, juce::String& out)
{
    if (v.isString())
        out = v.toString();
}

struct PadTemplate
{
    const char* label;
    const char* roleId;
    PadCategory category;
    int chokeGroup;
    float decayMs;
    float gain;
    float pan;
    float filterCutoffHz;
    bool filterEnabled;
    float drive;
};

constexpr std::array<PadTemplate, totalPads> kPadTemplates {{
    // Bank A (0..15) — MPC bottom-to-top layout
    { "Kick",      "kick",           PadCategory::kick,      0, 420.0f,  1.05f,  0.00f, 16000.0f, false, 0.08f },
    { "Snare",     "snare",          PadCategory::snare,     0, 320.0f,  0.96f,  0.00f, 16000.0f, false, 0.06f },
    { "Clap",      "clap",           PadCategory::clap,      0, 290.0f,  0.90f,  0.04f, 15000.0f, false, 0.05f },
    { "808 Sub",   "sub808",         PadCategory::sub808,    2, 1250.0f, 1.00f,  0.00f, 2400.0f,  false, 0.14f },
    { "Closed HH", "closed_hat",     PadCategory::closedHat, 1, 110.0f,  0.72f, -0.14f, 17000.0f, false, 0.00f },
    { "Open HH",   "open_hat",       PadCategory::openHat,   1, 680.0f,  0.74f,  0.14f, 17000.0f, false, 0.00f },
    { "Perc 1",    "perc_1",         PadCategory::perc,      0, 260.0f,  0.82f, -0.22f, 16000.0f, false, 0.02f },
    { "Perc 2",    "perc_2",         PadCategory::perc,      0, 280.0f,  0.80f,  0.22f, 16000.0f, false, 0.02f },
    { "Crash",     "crash",          PadCategory::crash,     0, 1800.0f, 0.68f, -0.30f, 17500.0f, false, 0.00f },
    { "Ride",      "ride",           PadCategory::ride,      0, 1400.0f, 0.66f,  0.30f, 17500.0f, false, 0.00f },
    { "FX 1",      "fx_1",           PadCategory::fx,        0, 1200.0f, 0.72f, -0.15f, 16000.0f, false, 0.05f },
    { "FX 2",      "fx_2",           PadCategory::fx,        0, 950.0f,  0.70f,  0.18f, 16000.0f, false, 0.05f },
    { "Rim",       "rim",            PadCategory::rim,       0, 180.0f,  0.84f, -0.10f, 16000.0f, false, 0.04f },
    { "Kick Alt",  "kick_alt",       PadCategory::kick,      0, 380.0f,  1.00f,  0.00f, 16000.0f, false, 0.12f },
    { "Snare Alt", "snare_alt",      PadCategory::snare,     0, 260.0f,  0.94f,  0.03f, 16000.0f, false, 0.08f },
    { "Alt HH",    "closed_hat_alt", PadCategory::closedHat, 1, 90.0f,   0.68f,  0.08f, 17000.0f, false, 0.00f },

    // Bank B (16..31) — Toms, alternates, extra perc/FX & custom slots
    { "Tom Low",     "tom_low",        PadCategory::tom,     0, 520.0f,  0.92f, -0.25f, 14000.0f, false, 0.04f },
    { "Tom Mid",     "tom_mid",        PadCategory::tom,     0, 440.0f,  0.90f,  0.00f, 14500.0f, false, 0.04f },
    { "Tom High",    "tom_high",       PadCategory::tom,     0, 360.0f,  0.88f,  0.25f, 15000.0f, false, 0.04f },
    { "808 Alt",     "sub808_alt",     PadCategory::sub808,  2, 1600.0f, 0.98f,  0.00f, 2000.0f,  false, 0.22f },
    { "Clap Alt",    "clap_alt",       PadCategory::clap,    0, 340.0f,  0.88f, -0.06f, 15000.0f, false, 0.06f },
    { "Open HH Alt", "open_hat_alt",   PadCategory::openHat, 1, 820.0f,  0.72f, -0.18f, 17000.0f, false, 0.00f },
    { "Perc 3",      "perc_3",         PadCategory::perc,    0, 240.0f,  0.78f, -0.32f, 16000.0f, false, 0.02f },
    { "Perc 4",      "perc_4",         PadCategory::perc,    0, 320.0f,  0.78f,  0.32f, 16000.0f, false, 0.02f },
    { "Crash Alt",   "crash_alt",      PadCategory::crash,   0, 2100.0f, 0.65f,  0.28f, 17500.0f, false, 0.00f },
    { "Ride Alt",    "ride_alt",       PadCategory::ride,    0, 1550.0f, 0.64f, -0.28f, 17500.0f, false, 0.00f },
    { "FX 3",        "fx_3",           PadCategory::fx,      0, 1400.0f, 0.72f,  0.20f, 16000.0f, false, 0.06f },
    { "FX 4",        "fx_4",           PadCategory::fx,      0, 880.0f,  0.72f, -0.20f, 16000.0f, false, 0.06f },
    { "Rim Alt",     "rim_alt",        PadCategory::rim,     0, 210.0f,  0.82f,  0.12f, 16000.0f, false, 0.05f },
    { "Custom 1",    "custom_1",       PadCategory::custom,  0, 450.0f,  0.85f,  0.00f, 16000.0f, false, 0.00f },
    { "Custom 2",    "custom_2",       PadCategory::custom,  0, 450.0f,  0.85f,  0.00f, 16000.0f, false, 0.00f },
    { "Custom 3",    "custom_3",       PadCategory::custom,  0, 450.0f,  0.85f,  0.00f, 16000.0f, false, 0.00f },
}};

constexpr std::array<const char*, factoryKitCount> kKitNames {
    "Kinetic Analog",
    "Tight Punch",
    "Deep Sub"
};

constexpr std::array<const char*, factoryKitCount> kKitTags {
    "analog",
    "punch",
    "sub"
};

constexpr std::array<const char*, padsPerBank> kPadKeyLabels {
    "Z", "X", "C", "V",
    "A", "S", "D", "F",
    "Q", "W", "E", "R",
    "1", "2", "3", "4"
};

std::atomic<std::uint64_t> globalRevisionCounter { 1 };

juce::var encodeVariant(const SampleVariant& v)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("displayName", v.displayName);
    obj->setProperty("sourcePath", v.sourcePath);
    obj->setProperty("builtinId", v.builtinId);
    obj->setProperty("noteLabel", v.noteLabel);
    obj->setProperty("inferredCategory", static_cast<int>(v.inferredCategory));
    obj->setProperty("confidence", static_cast<int>(v.confidence));
    return juce::var(obj);
}

SampleVariant decodeVariant(const juce::var& data)
{
    SampleVariant v;
    if (data.getDynamicObject() == nullptr)
        return v;
    readString(data.getProperty("displayName", {}), v.displayName);
    readString(data.getProperty("sourcePath", {}), v.sourcePath);
    readString(data.getProperty("builtinId", {}), v.builtinId);
    readString(data.getProperty("noteLabel", {}), v.noteLabel);

    int cat = static_cast<int>(v.inferredCategory);
    if (readInt(data.getProperty("inferredCategory", {}), cat)
        && cat >= static_cast<int>(PadCategory::kick)
        && cat <= static_cast<int>(PadCategory::custom))
    {
        v.inferredCategory = static_cast<PadCategory>(cat);
    }

    int conf = static_cast<int>(v.confidence);
    if (readInt(data.getProperty("confidence", {}), conf)
        && conf >= static_cast<int>(MatchConfidence::high)
        && conf <= static_cast<int>(MatchConfidence::unrecognized))
    {
        v.confidence = static_cast<MatchConfidence>(conf);
    }
    return v;
}

juce::var encodePad(const PadSettings& p)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("label", p.label);
    obj->setProperty("category", static_cast<int>(p.category));
    obj->setProperty("midiNote", p.midiNote);
    obj->setProperty("chokeGroup", p.chokeGroup);

    juce::Array<juce::var> vars;
    for (const auto& v : p.variants)
        vars.add(encodeVariant(v));
    obj->setProperty("variants", vars);
    obj->setProperty("selectedVariantIndex", p.selectedVariantIndex);

    obj->setProperty("gain", p.gain);
    obj->setProperty("pan", p.pan);
    obj->setProperty("tuneSemitones", p.tuneSemitones);
    obj->setProperty("fineCents", p.fineCents);
    obj->setProperty("startNorm", p.startNorm);
    obj->setProperty("endNorm", p.endNorm);
    obj->setProperty("reverse", p.reverse);

    obj->setProperty("attackMs", p.attackMs);
    obj->setProperty("holdMs", p.holdMs);
    obj->setProperty("decayMs", p.decayMs);
    obj->setProperty("sustain", p.sustain);
    obj->setProperty("releaseMs", p.releaseMs);
    obj->setProperty("oneShot", p.oneShot);

    obj->setProperty("filterEnabled", p.filterEnabled);
    obj->setProperty("filterType", static_cast<int>(p.filterType));
    obj->setProperty("filterCutoffHz", p.filterCutoffHz);
    obj->setProperty("filterReso", p.filterReso);

    obj->setProperty("drive", p.drive);
    obj->setProperty("velocitySensitivity", p.velocitySensitivity);
    obj->setProperty("muted", p.muted);
    obj->setProperty("solo", p.solo);
    obj->setProperty("isFallbackDefault", p.isFallbackDefault);
    return juce::var(obj);
}

void decodePad(const juce::var& data, PadSettings& p)
{
    if (data.getDynamicObject() == nullptr)
        return;

    readString(data.getProperty("label", {}), p.label);

    int cat = static_cast<int>(p.category);
    if (readInt(data.getProperty("category", {}), cat)
        && cat >= static_cast<int>(PadCategory::kick)
        && cat <= static_cast<int>(PadCategory::custom))
    {
        p.category = static_cast<PadCategory>(cat);
    }

    readInt(data.getProperty("midiNote", {}), p.midiNote);
    readInt(data.getProperty("chokeGroup", {}), p.chokeGroup);

    if (const auto* arr = data.getProperty("variants", {}).getArray())
    {
        constexpr int kMaxDecodedVariants = 2000;
        const int count = std::min(arr->size(), kMaxDecodedVariants);
        p.variants.clear();
        p.variants.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i)
        {
            const auto& item = (*arr)[i];
            if (item.getDynamicObject() != nullptr)
                p.variants.push_back(decodeVariant(item));
        }
    }

    readInt(data.getProperty("selectedVariantIndex", {}), p.selectedVariantIndex);

    readNumber(data.getProperty("gain", {}), p.gain);
    readNumber(data.getProperty("pan", {}), p.pan);
    readNumber(data.getProperty("tuneSemitones", {}), p.tuneSemitones);
    readNumber(data.getProperty("fineCents", {}), p.fineCents);
    readNumber(data.getProperty("startNorm", {}), p.startNorm);
    readNumber(data.getProperty("endNorm", {}), p.endNorm);
    readBool(data.getProperty("reverse", {}), p.reverse);

    readNumber(data.getProperty("attackMs", {}), p.attackMs);
    readNumber(data.getProperty("holdMs", {}), p.holdMs);
    readNumber(data.getProperty("decayMs", {}), p.decayMs);
    readNumber(data.getProperty("sustain", {}), p.sustain);
    readNumber(data.getProperty("releaseMs", {}), p.releaseMs);
    readBool(data.getProperty("oneShot", {}), p.oneShot);

    readBool(data.getProperty("filterEnabled", {}), p.filterEnabled);
    int ftype = static_cast<int>(p.filterType);
    if (readInt(data.getProperty("filterType", {}), ftype)
        && ftype >= static_cast<int>(FilterType::lowPass)
        && ftype <= static_cast<int>(FilterType::bandPass))
    {
        p.filterType = static_cast<FilterType>(ftype);
    }
    readNumber(data.getProperty("filterCutoffHz", {}), p.filterCutoffHz);
    readNumber(data.getProperty("filterReso", {}), p.filterReso);

    readNumber(data.getProperty("drive", {}), p.drive);
    readNumber(data.getProperty("velocitySensitivity", {}), p.velocitySensitivity);
    readBool(data.getProperty("muted", {}), p.muted);
    readBool(data.getProperty("solo", {}), p.solo);
    readBool(data.getProperty("isFallbackDefault", {}), p.isFallbackDefault);
}

juce::var encodeIssue(const ImportIssue& issue)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("sourcePath", issue.sourcePath);
    obj->setProperty("displayName", issue.displayName);
    obj->setProperty("inferredCategory", static_cast<int>(issue.inferredCategory));
    obj->setProperty("reason", issue.reason);
    obj->setProperty("assignedPadIndex", issue.assignedPadIndex);

    juce::Array<juce::var> cands;
    for (const auto cat : issue.candidateCategories)
        cands.add(static_cast<int>(cat));
    obj->setProperty("candidateCategories", cands);
    return juce::var(obj);
}

ImportIssue decodeIssue(const juce::var& data)
{
    ImportIssue issue;
    if (data.getDynamicObject() == nullptr)
        return issue;

    readString(data.getProperty("sourcePath", {}), issue.sourcePath);
    readString(data.getProperty("displayName", {}), issue.displayName);
    readString(data.getProperty("reason", {}), issue.reason);
    readInt(data.getProperty("assignedPadIndex", {}), issue.assignedPadIndex);

    int cat = static_cast<int>(issue.inferredCategory);
    if (readInt(data.getProperty("inferredCategory", {}), cat)
        && cat >= static_cast<int>(PadCategory::kick)
        && cat <= static_cast<int>(PadCategory::custom))
    {
        issue.inferredCategory = static_cast<PadCategory>(cat);
    }

    if (const auto* arr = data.getProperty("candidateCategories", {}).getArray())
    {
        constexpr int kMaxCandidates = 16;
        const int count = std::min(arr->size(), kMaxCandidates);
        for (int i = 0; i < count; ++i)
        {
            int c = 0;
            if (readInt((*arr)[i], c)
                && c >= static_cast<int>(PadCategory::kick)
                && c <= static_cast<int>(PadCategory::custom))
            {
                issue.candidateCategories.push_back(static_cast<PadCategory>(c));
            }
        }
    }
    return issue;
}
} // namespace

const char* categoryName(PadCategory category) noexcept
{
    switch (category)
    {
        case PadCategory::kick:      return "Kick";
        case PadCategory::sub808:    return "808 Sub";
        case PadCategory::snare:     return "Snare";
        case PadCategory::clap:      return "Clap";
        case PadCategory::closedHat: return "Closed HH";
        case PadCategory::openHat:   return "Open HH";
        case PadCategory::crash:     return "Crash";
        case PadCategory::ride:      return "Ride";
        case PadCategory::perc:      return "Perc";
        case PadCategory::fx:        return "FX";
        case PadCategory::tom:       return "Tom";
        case PadCategory::rim:       return "Rim";
        case PadCategory::custom:    return "Custom";
    }
    return "Custom";
}

const char* confidenceName(MatchConfidence confidence) noexcept
{
    switch (confidence)
    {
        case MatchConfidence::high:         return "High";
        case MatchConfidence::medium:       return "Medium";
        case MatchConfidence::ambiguous:    return "Ambiguous";
        case MatchConfidence::unrecognized: return "Unrecognized";
    }
    return "Unrecognized";
}

const char* padKeyLabel(int bankPadIdx) noexcept
{
    if (bankPadIdx < 0 || bankPadIdx >= padsPerBank)
        return "";
    return kPadKeyLabels[static_cast<std::size_t>(bankPadIdx)];
}

juce::String factoryKitName(int index)
{
    const int clamped = std::clamp(index, 0, factoryKitCount - 1);
    return juce::String(kKitNames[static_cast<std::size_t>(clamped)]);
}

float applyVelocityCurve(float vel01, VelocityCurve curve) noexcept
{
    const float v = clampFinite(vel01, 0.0f, 1.0f, 0.8f);
    switch (curve)
    {
        case VelocityCurve::linear: return v;
        case VelocityCurve::soft:   return std::sqrt(v);
        case VelocityCurve::hard:   return v * v;
        case VelocityCurve::fixed:  return v > 0.0f ? 0.85f : 0.0f;
    }
    return v;
}

Patch factoryPatch(int index)
{
    const int kitIdx = std::clamp(index, 0, factoryKitCount - 1);
    const juce::String tag = kKitTags[static_cast<std::size_t>(kitIdx)];

    Patch patch;
    patch.kitName = kKitNames[static_cast<std::size_t>(kitIdx)];
    patch.isCustomPack = false;
    patch.activeBank = 0;

    if (kitIdx == 0) // Kinetic Analog
    {
        patch.velocityCurve = VelocityCurve::linear;
        patch.bus = { 0.85f, 0.0f, 0.14f, 0.0f, 0.22f, 0.18f, true, -2.0f };
    }
    else if (kitIdx == 1) // Tight Punch
    {
        patch.velocityCurve = VelocityCurve::hard;
        patch.bus = { 0.88f, 0.0f, 0.20f, 0.10f, 0.34f, 0.12f, true, -1.5f };
    }
    else // Deep Sub
    {
        patch.velocityCurve = VelocityCurve::soft;
        patch.bus = { 0.86f, 0.0f, 0.18f, -0.18f, 0.26f, 0.22f, true, -2.5f };
    }

    for (int i = 0; i < totalPads; ++i)
    {
        const auto& tpl = kPadTemplates[static_cast<std::size_t>(i)];
        auto& pad = patch.pads[static_cast<std::size_t>(i)];
        pad.label = tpl.label;
        pad.category = tpl.category;
        pad.midiNote = 36 + i;
        pad.chokeGroup = tpl.chokeGroup;
        pad.gain = tpl.gain;
        pad.pan = tpl.pan;
        pad.decayMs = tpl.decayMs;
        pad.filterCutoffHz = tpl.filterCutoffHz;
        pad.filterEnabled = tpl.filterEnabled;
        pad.drive = tpl.drive;
        pad.oneShot = true;
        pad.isFallbackDefault = false;

        if (kitIdx == 1) // Tight Punch: snappier decays
            pad.decayMs *= 0.72f;
        else if (kitIdx == 2) // Deep Sub: deeper low end / longer tails
        {
            if (tpl.category == PadCategory::sub808 || tpl.category == PadCategory::kick)
                pad.decayMs *= 1.28f;
            if (tpl.category == PadCategory::sub808)
                pad.drive = std::min(1.0f, pad.drive + 0.10f);
        }

        SampleVariant v;
        v.displayName = juce::String(tpl.label) + " (" + patch.kitName + ")";
        v.builtinId = "builtin:" + tag + ":" + tpl.roleId;
        v.inferredCategory = tpl.category;
        v.confidence = MatchConfidence::high;
        if (tpl.category == PadCategory::sub808)
            v.noteLabel = (kitIdx == 2) ? "E" : "F";
        pad.variants.push_back(std::move(v));
        pad.selectedVariantIndex = 0;
    }

    return sanitize(std::move(patch));
}

Patch defaultPatch()
{
    return factoryPatch(0);
}

Patch sanitize(Patch patch)
{
    if (patch.kitName.isEmpty())
        patch.kitName = kKitNames[0];
    if (patch.kitName.length() > 128)
        patch.kitName = patch.kitName.substring(0, 128);

    patch.activeBank = std::clamp(patch.activeBank, 0, bankCount - 1);

    const int curveVal = static_cast<int>(patch.velocityCurve);
    if (curveVal < static_cast<int>(VelocityCurve::linear) || curveVal > static_cast<int>(VelocityCurve::fixed))
        patch.velocityCurve = VelocityCurve::linear;

    for (int i = 0; i < totalPads; ++i)
    {
        auto& pad = patch.pads[static_cast<std::size_t>(i)];
        if (pad.label.isEmpty())
            pad.label = kPadTemplates[static_cast<std::size_t>(i)].label;

        const int catVal = static_cast<int>(pad.category);
        if (catVal < static_cast<int>(PadCategory::kick) || catVal > static_cast<int>(PadCategory::custom))
            pad.category = kPadTemplates[static_cast<std::size_t>(i)].category;

        pad.midiNote = std::clamp(pad.midiNote, 0, 127);
        pad.chokeGroup = std::clamp(pad.chokeGroup, 0, 4);

        if (pad.variants.empty())
            pad.selectedVariantIndex = 0;
        else
            pad.selectedVariantIndex = std::clamp(pad.selectedVariantIndex, 0, static_cast<int>(pad.variants.size()) - 1);

        pad.gain = clampFinite(pad.gain, 0.0f, 2.0f, 1.0f);
        pad.pan = clampFinite(pad.pan, -1.0f, 1.0f, 0.0f);
        pad.tuneSemitones = clampFinite(pad.tuneSemitones, -24.0f, 24.0f, 0.0f);
        pad.fineCents = clampFinite(pad.fineCents, -100.0f, 100.0f, 0.0f);

        pad.startNorm = clampFinite(pad.startNorm, 0.0f, 0.99f, 0.0f);
        pad.endNorm = clampFinite(pad.endNorm, 0.01f, 1.0f, 1.0f);
        if (pad.endNorm <= pad.startNorm + 0.005f)
        {
            if (pad.startNorm < 0.98f)
                pad.endNorm = std::min(1.0f, pad.startNorm + 0.01f);
            else
                pad.startNorm = std::max(0.0f, pad.endNorm - 0.01f);
        }

        pad.attackMs = clampFinite(pad.attackMs, 0.1f, 2000.0f, 0.5f);
        pad.holdMs = clampFinite(pad.holdMs, 0.0f, 2000.0f, 0.0f);
        pad.decayMs = clampFinite(pad.decayMs, 5.0f, 8000.0f, 450.0f);
        pad.sustain = clampFinite(pad.sustain, 0.0f, 1.0f, 0.0f);
        pad.releaseMs = clampFinite(pad.releaseMs, 2.0f, 4000.0f, 40.0f);

        const int fVal = static_cast<int>(pad.filterType);
        if (fVal < static_cast<int>(FilterType::lowPass) || fVal > static_cast<int>(FilterType::bandPass))
            pad.filterType = FilterType::lowPass;
        pad.filterCutoffHz = clampFinite(pad.filterCutoffHz, 20.0f, 20000.0f, 16000.0f);
        pad.filterReso = clampFinite(pad.filterReso, 0.0f, 0.95f, 0.1f);

        pad.drive = clampFinite(pad.drive, 0.0f, 1.0f, 0.0f);
        pad.velocitySensitivity = clampFinite(pad.velocitySensitivity, 0.0f, 1.0f, 0.85f);
    }

    patch.bus.gain = clampFinite(patch.bus.gain, 0.0f, 1.5f, 0.85f);
    patch.bus.pan = clampFinite(patch.bus.pan, -1.0f, 1.0f, 0.0f);
    patch.bus.drive = clampFinite(patch.bus.drive, 0.0f, 1.0f, 0.12f);
    patch.bus.toneTilt = clampFinite(patch.bus.toneTilt, -1.0f, 1.0f, 0.0f);
    patch.bus.glueComp = clampFinite(patch.bus.glueComp, 0.0f, 1.0f, 0.20f);
    patch.bus.roomMix = clampFinite(patch.bus.roomMix, 0.0f, 0.8f, 0.18f);
    patch.bus.limiterThresholdDb = clampFinite(patch.bus.limiterThresholdDb, -24.0f, 0.0f, -2.0f);

    for (auto& issue : patch.unmappedItems)
    {
        if (issue.assignedPadIndex < -1 || issue.assignedPadIndex >= totalPads)
            issue.assignedPadIndex = -1;
    }

    return patch;
}

std::shared_ptr<const Patch> compile(Patch patch, const Patch* previous)
{
    Patch clean = sanitize(std::move(patch));
    if (previous != nullptr && clean == *previous)
        clean.revision = previous->revision;
    else
        clean.revision = globalRevisionCounter.fetch_add(1, std::memory_order_relaxed);
    return std::make_shared<const Patch>(std::move(clean));
}

juce::var encode(const Patch& patch)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("schemaVersion", patchSchemaVersion);
    obj->setProperty("kitName", patch.kitName);
    obj->setProperty("sourceFolder", patch.sourceFolder);
    obj->setProperty("isCustomPack", patch.isCustomPack);
    obj->setProperty("activeBank", patch.activeBank);
    obj->setProperty("velocityCurve", static_cast<int>(patch.velocityCurve));

    juce::Array<juce::var> padsArr;
    for (const auto& pad : patch.pads)
        padsArr.add(encodePad(pad));
    obj->setProperty("pads", padsArr);

    auto* busObj = new juce::DynamicObject();
    busObj->setProperty("gain", patch.bus.gain);
    busObj->setProperty("pan", patch.bus.pan);
    busObj->setProperty("drive", patch.bus.drive);
    busObj->setProperty("toneTilt", patch.bus.toneTilt);
    busObj->setProperty("glueComp", patch.bus.glueComp);
    busObj->setProperty("roomMix", patch.bus.roomMix);
    busObj->setProperty("limiterEnabled", patch.bus.limiterEnabled);
    busObj->setProperty("limiterThresholdDb", patch.bus.limiterThresholdDb);
    obj->setProperty("bus", juce::var(busObj));

    juce::Array<juce::var> issuesArr;
    for (const auto& issue : patch.unmappedItems)
        issuesArr.add(encodeIssue(issue));
    obj->setProperty("unmappedItems", issuesArr);

    return juce::var(obj);
}

std::shared_ptr<const Patch> decode(const juce::var& data)
{
    if (data.getDynamicObject() == nullptr)
        return nullptr;

    Patch p = defaultPatch();
    readString(data.getProperty("kitName", {}), p.kitName);
    readString(data.getProperty("sourceFolder", {}), p.sourceFolder);
    readBool(data.getProperty("isCustomPack", {}), p.isCustomPack);
    readInt(data.getProperty("activeBank", {}), p.activeBank);

    int curveInt = static_cast<int>(p.velocityCurve);
    if (readInt(data.getProperty("velocityCurve", {}), curveInt)
        && curveInt >= static_cast<int>(VelocityCurve::linear)
        && curveInt <= static_cast<int>(VelocityCurve::fixed))
    {
        p.velocityCurve = static_cast<VelocityCurve>(curveInt);
    }

    if (const auto* padsArr = data.getProperty("pads", {}).getArray())
    {
        const int count = std::min(totalPads, padsArr->size());
        for (int i = 0; i < count; ++i)
            decodePad((*padsArr)[i], p.pads[static_cast<std::size_t>(i)]);
    }

    const auto busVar = data.getProperty("bus", {});
    if (busVar.getDynamicObject() != nullptr)
    {
        readNumber(busVar.getProperty("gain", {}), p.bus.gain);
        readNumber(busVar.getProperty("pan", {}), p.bus.pan);
        readNumber(busVar.getProperty("drive", {}), p.bus.drive);
        readNumber(busVar.getProperty("toneTilt", {}), p.bus.toneTilt);
        readNumber(busVar.getProperty("glueComp", {}), p.bus.glueComp);
        readNumber(busVar.getProperty("roomMix", {}), p.bus.roomMix);
        readBool(busVar.getProperty("limiterEnabled", {}), p.bus.limiterEnabled);
        readNumber(busVar.getProperty("limiterThresholdDb", {}), p.bus.limiterThresholdDb);
    }

    if (const auto* issuesArr = data.getProperty("unmappedItems", {}).getArray())
    {
        constexpr int kMaxDecodedIssues = 2000;
        const int count = std::min(issuesArr->size(), kMaxDecodedIssues);
        p.unmappedItems.clear();
        p.unmappedItems.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i)
        {
            const auto& item = (*issuesArr)[i];
            if (item.getDynamicObject() != nullptr)
                p.unmappedItems.push_back(decodeIssue(item));
        }
    }

    return compile(std::move(p));
}
} // namespace musika::kinetik
