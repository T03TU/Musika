// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ProjectSerializer.h"
#include "../engine/SamplerCache.h"
#include "../engine/StreamSource.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace musika::storage
{
namespace
{
using namespace engine;
using Array = juce::Array<juce::var>;
inline constexpr int laneColourSchemaVersion = 15;

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> properties)
{
    auto* result = new juce::DynamicObject();
    for (const auto& [name, value] : properties)
        result->setProperty(name, value);
    return juce::var(result);
}

double number(const juce::var& value, double min, double max, double fallback)
{
    if (!(value.isDouble() || value.isInt() || value.isInt64()))
        return fallback;
    const auto n = static_cast<double>(value);
    return std::isfinite(n) && n >= min && n <= max ? n : fallback;
}

int integer(const juce::var& value, int min, int max, int fallback = -1)
{
    const auto n = number(value, min, max, fallback);
    return n == std::floor(n) ? static_cast<int>(n) : fallback;
}

juce::String relativePath(const juce::File& source, const juce::File& parent)
{
    return source.isAChildOf(parent) ? source.getRelativePathFrom(parent) : source.getFullPathName();
}

juce::File resolvePath(const juce::var& path, const juce::File& parent)
{
    const auto name = path.toString();
    return name.isNotEmpty() ? parent.getChildFile(name) : juce::File();
}

juce::var parameterData(ProcessorKind kind, const EffectParameters& values)
{
    auto parameters = object({});
    const auto specs = effectParameters(kind);
    for (std::size_t i = 0; i < specs.size(); ++i)
        parameters.getDynamicObject()->setProperty(specs[i].id, values[i]);
    return parameters;
}

bool readParameters(const juce::var& parameters, ProcessorKind kind, std::optional<EffectParameters>& output)
{
    const auto specs = effectParameters(kind);
    if (!parameters.isObject() || specs.empty())
        return false;
    auto values = defaultEffectParameters(kind);
    for (std::size_t i = 0; i < specs.size(); ++i)
    {
        const auto& spec = specs[i];
        const auto value = number(parameters.getProperty(spec.id, spec.initial), spec.minimum, spec.maximum, -1000.0);
        const bool discrete = (kind == ProcessorKind::filter && i == lowpass::slope)
            || (kind == ProcessorKind::delay && (i == delay::sync || i == delay::division));
        if (value < spec.minimum || (discrete && value != std::floor(value)))
            return false;
        values[i] = static_cast<float>(value);
    }
    output = values;
    return true;
}

bool readMidiAssignments(const juce::var& root, Project& project, const std::set<int>& channels)
{
    const auto routes = root.getProperty("midiRoutes", Array {});
    const auto links = root.getProperty("midiLinks", Array {});
    if (!routes.isArray() || routes.size() > maxMidiAssignments || !links.isArray() || links.size() > maxMidiAssignments)
        return false;
    for (const auto& item : *routes.getArray())
    {
        MidiRoute route { item.getProperty("device", {}).toString(), integer(item.getProperty("channel", {}), 0, 16),
                          integer(item.getProperty("target", {}), 1, maxId) };
        if (!item.isObject() || route.device.isEmpty() || route.device.length() > 1024 || route.channel < 0
            || !channels.contains(route.target) || std::any_of(project.midiRoutes.begin(), project.midiRoutes.end(),
                [&](const auto& other) { return other.device == route.device && other.channel == route.channel; }))
            return false;
        project.midiRoutes.push_back(std::move(route));
    }
    for (const auto& item : *links.getArray())
    {
        const MidiControl control { item.getProperty("device", {}).toString(),
            integer(item.getProperty("channel", {}), 1, 16), integer(item.getProperty("cc", {}), 0, 119) };
        const auto parameter = integer(item.getProperty("parameter", {}), 0, static_cast<int>(MidiParameter::masterGain));
        const auto target = integer(item.getProperty("target", {}), 0, maxId);
        if (!item.isObject() || control.device.isEmpty() || control.device.length() > 1024 || control.channel < 1
            || control.number < 0 || parameter < 0 || (parameter == static_cast<int>(MidiParameter::masterGain)
                ? target != 0 : !channels.contains(target))
            || std::any_of(project.midiLinks.begin(), project.midiLinks.end(),
                [&](const auto& other) { return other.control == control; }))
            return false;
        project.midiLinks.push_back({ control, static_cast<MidiParameter>(parameter), target });
    }
    return true;
}

juce::var processorData(const ProcessorSlot& slot)
{
    auto entry = object({ { "kind", static_cast<int>(slot.kind) }, { "name", slot.name }, { "description", slot.description },
                          { "state", slot.state }, { "amount", slot.amount }, { "mix", slot.mix }, { "bypass", slot.bypass } });
    if (slot.parameters)
        entry.getDynamicObject()->setProperty("parameters", parameterData(slot.kind, *slot.parameters));
    if (slot.sidechainSource >= 0)
        entry.getDynamicObject()->setProperty("sidechainSource", slot.sidechainSource);
    if (slot.hexionPatch)
        entry.getDynamicObject()->setProperty("hexionPatch", hexion::encode(*slot.hexionPatch));
    if (slot.octaformPatch)
        entry.getDynamicObject()->setProperty("octaformPatch", octaform::encode(*slot.octaformPatch));
    if (slot.kinetikPatch)
        entry.getDynamicObject()->setProperty("kinetikPatch", kinetik::encode(*slot.kinetikPatch));
    return entry;
}

bool readProcessor(const juce::var& item, ProcessorSlot& slot, bool instrument, int version)
{
    const auto lastKind = version >= 14 ? ProcessorKind::kinetik
        : version >= 13 ? ProcessorKind::octaform
        : version >= 11 ? ProcessorKind::automation
        : version >= 8 ? ProcessorKind::hexion
        : version >= 4 ? ProcessorKind::equalizer
        : ProcessorKind::vst3;
    const auto kind = integer(item.getProperty("kind", {}), 1, static_cast<int>(lastKind));
    const auto amount = number(item.getProperty("amount", {}), 0, 1, -1);
    const auto mix = number(item.getProperty("mix", {}), 0, 1, -1);
    const auto bypass = item.getProperty("bypass", {});
    if (kind < 1 || amount < 0 || mix < 0 || !bypass.isBool())
        return false;
    slot.kind = static_cast<ProcessorKind>(kind);
    if (slot.kind != ProcessorKind::vst3
        && instrument != (slot.kind == ProcessorKind::tone || slot.kind == ProcessorKind::hexion
                          || slot.kind == ProcessorKind::automation || slot.kind == ProcessorKind::octaform
                          || slot.kind == ProcessorKind::kinetik))
        return false;
    slot.name = item.getProperty("name", {}).toString().substring(0, 200);
    slot.description = item.getProperty("description", {}).toString();
    slot.state = item.getProperty("state", {}).toString();
    slot.amount = static_cast<float>(amount);
    slot.mix = static_cast<float>(mix);
    slot.bypass = static_cast<bool>(bypass);
    if (version >= 6 && item.hasProperty("sidechainSource"))
    {
        slot.sidechainSource = integer(item.getProperty("sidechainSource", {}), 1, maxBusCount - 1);
        if (instrument || slot.kind != ProcessorKind::compressor || slot.sidechainSource < 0)
            return false;
    }
    if (item.hasProperty("parameters"))
    {
        if (version < 4 || !readParameters(item.getProperty("parameters", {}), slot.kind, slot.parameters))
            return false;
    }
    else if (slot.kind == ProcessorKind::equalizer)
        return false;
    if (slot.kind == ProcessorKind::hexion)
    {
        slot.hexionPatch = hexion::decode(item.getProperty("hexionPatch", {}));
        if (!slot.hexionPatch)
            return false;
    }
    if (slot.kind == ProcessorKind::octaform)
    {
        slot.octaformPatch = octaform::decode(item.getProperty("octaformPatch", {}));
        if (!slot.octaformPatch)
            return false;
    }
    if (slot.kind == ProcessorKind::kinetik)
    {
        slot.kinetikPatch = kinetik::decode(item.getProperty("kinetikPatch", {}));
        if (!slot.kinetikPatch)
            return false;
    }
    return slot.name.isNotEmpty() && (slot.kind != ProcessorKind::vst3 || slot.description.isNotEmpty());
}

juce::var articulatorData(const SamplerArticulator& art)
{
    return object({
        { "envEnabled", art.env.enabled },
        { "delayMs", art.env.delayMs },
        { "attackMs", art.env.attackMs },
        { "holdMs", art.env.holdMs },
        { "decayMs", art.env.decayMs },
        { "sustain", art.env.sustain },
        { "releaseMs", art.env.releaseMs },
        { "envAmount", art.env.amount },
        { "lfoEnabled", art.lfo.enabled },
        { "lfoSpeedHz", art.lfo.speedHz },
        { "lfoAmount", art.lfo.amount },
        { "lfoAttackMs", art.lfo.attackMs },
        { "lfoTempoSync", art.lfo.tempoSync }
    });
}

bool readArticulator(const juce::var& v, SamplerArticulator& art)
{
    if (!v.isObject())
        return false;
    const auto envEnabled = v.getProperty("envEnabled", false);
    const auto lfoEnabled = v.getProperty("lfoEnabled", false);
    const auto lfoTempoSync = v.getProperty("lfoTempoSync", false);
    if (!envEnabled.isBool() || !lfoEnabled.isBool() || !lfoTempoSync.isBool())
        return false;

    const auto delayMs = number(v.getProperty("delayMs", 0.0), 0.0, 5000.0, -1.0);
    const auto attackMs = number(v.getProperty("attackMs", 0.0), 0.0, 5000.0, -1.0);
    const auto holdMs = number(v.getProperty("holdMs", 0.0), 0.0, 5000.0, -1.0);
    const auto decayMs = number(v.getProperty("decayMs", 200.0), 0.0, 10000.0, -1.0);
    const auto sustain = number(v.getProperty("sustain", 1.0), 0.0, 1.0, -1.0);
    const auto releaseMs = number(v.getProperty("releaseMs", 20.0), 0.0, 10000.0, -1.0);
    const auto envAmount = number(v.getProperty("envAmount", 0.0), -1.0, 1.0, -2.0);
    const auto lfoSpeedHz = number(v.getProperty("lfoSpeedHz", 4.0), 0.05, 50.0, -1.0);
    const auto lfoAmount = number(v.getProperty("lfoAmount", 0.0), -1.0, 1.0, -2.0);
    const auto lfoAttackMs = number(v.getProperty("lfoAttackMs", 0.0), 0.0, 5000.0, -1.0);

    if (delayMs < 0 || attackMs < 0 || holdMs < 0 || decayMs < 0 || sustain < 0 || releaseMs < 0
        || envAmount < -1.0 || lfoSpeedHz < 0 || lfoAmount < -1.0 || lfoAttackMs < 0)
        return false;

    art.env = {
        static_cast<bool>(envEnabled),
        static_cast<float>(delayMs), static_cast<float>(attackMs),
        static_cast<float>(holdMs), static_cast<float>(decayMs),
        static_cast<float>(sustain), static_cast<float>(releaseMs),
        static_cast<float>(envAmount)
    };
    art.lfo = {
        static_cast<bool>(lfoEnabled),
        static_cast<float>(lfoSpeedHz), static_cast<float>(lfoAmount),
        static_cast<float>(lfoAttackMs), static_cast<bool>(lfoTempoSync)
    };
    return true;
}

juce::var samplerData(const SamplerSettings& s)
{
    auto tools = object({
        { "removeDcOffset", s.tools.removeDcOffset },
        { "reversePolarity", s.tools.reversePolarity },
        { "normalize", s.tools.normalize },
        { "fadeStereo", s.tools.fadeStereo },
        { "reverse", s.tools.reverse },
        { "swapStereo", s.tools.swapStereo },
        { "smpStart", s.tools.smpStart },
        { "smpLength", s.tools.smpLength },
        { "fadeIn", s.tools.fadeIn },
        { "fadeOut", s.tools.fadeOut },
        { "crossfade", s.tools.crossfade },
        { "trimThreshold", s.tools.trimThreshold }
    });
    auto valve = object({
        { "boost", s.valve.boost },
        { "clip", s.valve.clip },
        { "eqTilt", s.valve.eqTilt },
        { "rmMix", s.valve.rmMix },
        { "rmFreq", s.valve.rmFreq },
        { "cut", s.valve.cut },
        { "res", s.valve.res },
        { "reverbMix", s.valve.reverbMix },
        { "reverbHall", s.valve.reverbHall },
        { "stereoDelay", s.valve.stereoDelay },
        { "pogo", s.valve.pogo }
    });
    auto ins = object({
        { "pan", articulatorData(s.instrument.pan) },
        { "volume", articulatorData(s.instrument.volume) },
        { "modX", articulatorData(s.instrument.modX) },
        { "modY", articulatorData(s.instrument.modY) },
        { "pitch", articulatorData(s.instrument.pitch) },
        { "filterEnabled", s.instrument.filterEnabled },
        { "filterType", static_cast<int>(s.instrument.filterType) },
        { "filterCutoff", s.instrument.filterCutoff },
        { "filterResonance", s.instrument.filterResonance }
    });
    auto misc = object({
        { "cutGroup", s.misc.cutGroup },
        { "cutByGroup", s.misc.cutByGroup },
        { "maxPolyphony", s.misc.maxPolyphony },
        { "portamento", s.misc.portamento },
        { "slideTimeMs", s.misc.slideTimeMs },
        { "rootNote", s.misc.rootNote }
    });

    return object({
        { "pitchKnob", s.pitchKnob },
        { "pitchRangeSemitones", s.pitchRangeSemitones },
        { "circularPan", s.circularPan },
        { "keepOnDisk", s.keepOnDisk },
        { "loadRegions", s.loadRegions },
        { "autoResample", s.autoResample },
        { "loadSliceMarkers", s.loadSliceMarkers },
        { "declickMode", static_cast<int>(s.declickMode) },
        { "startOffset", s.startOffset },
        { "loopStart", s.loopStart },
        { "loopEnd", s.loopEnd },
        { "useLoopPoints", s.useLoopPoints },
        { "pingPongLoop", s.pingPongLoop },
        { "stretchPitchCents", s.stretchPitchCents },
        { "stretchMul", s.stretchMul },
        { "stretchTimeBeats", s.stretchTimeBeats },
        { "stretchMode", static_cast<int>(s.stretchMode) },
        { "formantShift", s.formantShift },
        { "stepLength", s.stepLength },
        { "tempoSyncLoop", s.tempoSyncLoop },
        { "tools", tools },
        { "valve", valve },
        { "instrument", ins },
        { "misc", misc }
    });
}

bool readSampler(const juce::var& v, SamplerSettings& s, int version)
{
    if (!v.isObject())
        return false;

    const auto pitchKnob = number(v.getProperty("pitchKnob", 0.0), -1.0, 1.0, -2.0);
    const auto pitchRange = integer(v.getProperty("pitchRangeSemitones", 2), 1, 48);
    const auto declick = integer(v.getProperty("declickMode", 0), 0, 5);
    const auto stretchMode = integer(v.getProperty("stretchMode", 0), 0, 6);
    const auto startOffset = number(v.getProperty("startOffset", 0.0), 0.0, 1.0, -1.0);
    const auto loopStart = number(v.getProperty("loopStart", 0.0), 0.0, 1.0, -1.0);
    const auto loopEnd = number(v.getProperty("loopEnd", 1.0), 0.0, 1.0, -1.0);
    const auto stretchPitch = number(v.getProperty("stretchPitchCents", 0.0), -1200.0, 1200.0, -2000.0);
    const auto stretchMul = number(v.getProperty("stretchMul", 1.0), 0.25, 4.0, -1.0);
    const auto stretchTime = number(v.getProperty("stretchTimeBeats", 0.0), 0.0, 256.0, -1.0);
    const auto formant = number(v.getProperty("formantShift", 0.0), -1.0, 1.0, -2.0);
    const auto stepLength = integer(v.getProperty("stepLength", 16), 1, 256);

    if (pitchKnob < -1.0 || pitchRange < 1 || declick < 0 || stretchMode < 0
        || startOffset < 0.0 || loopStart < 0.0 || loopEnd < 0.0
        || stretchPitch < -1200.0 || stretchMul < 0.25 || stretchTime < 0.0
        || formant < -1.0 || stepLength < 1)
        return false;

    for (const auto& [key, field] : std::initializer_list<std::pair<const char*, bool SamplerSettings::*>> {
             { "circularPan", &SamplerSettings::circularPan },
             { "keepOnDisk", &SamplerSettings::keepOnDisk },
             { "loadRegions", &SamplerSettings::loadRegions },
             { "autoResample", &SamplerSettings::autoResample },
             { "loadSliceMarkers", &SamplerSettings::loadSliceMarkers },
             { "useLoopPoints", &SamplerSettings::useLoopPoints },
             { "pingPongLoop", &SamplerSettings::pingPongLoop },
             { "tempoSyncLoop", &SamplerSettings::tempoSyncLoop } })
    {
        const auto flag = v.getProperty(key, s.*field);
        if (!flag.isBool())
            return false;
        s.*field = static_cast<bool>(flag);
    }

    s.pitchKnob = static_cast<float>(pitchKnob);
    s.pitchRangeSemitones = pitchRange;
    s.declickMode = static_cast<DeclickMode>(declick);
    s.startOffset = static_cast<float>(startOffset);
    s.loopStart = static_cast<float>(loopStart);
    s.loopEnd = static_cast<float>(loopEnd);
    s.stretchPitchCents = static_cast<float>(stretchPitch);
    s.stretchMul = static_cast<float>(stretchMul);
    s.stretchTimeBeats = stretchTime;
    s.stretchMode = static_cast<StretchMode>(stretchMode);
    s.formantShift = static_cast<float>(formant);
    s.stepLength = stepLength;

    if (v.hasProperty("tools"))
    {
        const auto tv = v.getProperty("tools", {});
        if (!tv.isObject())
            return false;
        for (const auto& [key, field] : std::initializer_list<std::pair<const char*, bool PrecomputedTools::*>> {
                 { "removeDcOffset", &PrecomputedTools::removeDcOffset },
                 { "reversePolarity", &PrecomputedTools::reversePolarity },
                 { "normalize", &PrecomputedTools::normalize },
                 { "fadeStereo", &PrecomputedTools::fadeStereo },
                 { "reverse", &PrecomputedTools::reverse },
                 { "swapStereo", &PrecomputedTools::swapStereo } })
        {
            const auto flag = tv.getProperty(key, false);
            if (!flag.isBool())
                return false;
            s.tools.*field = static_cast<bool>(flag);
        }
        const auto smpStart = number(tv.getProperty("smpStart", 0.0), 0.0, 1.0, -1.0);
        const auto smpLength = number(tv.getProperty("smpLength", 1.0), 0.0, 1.0, -1.0);
        const auto fadeIn = number(tv.getProperty("fadeIn", 0.0), 0.0, 1.0, -1.0);
        const auto fadeOut = number(tv.getProperty("fadeOut", 0.0), 0.0, 1.0, -1.0);
        const auto crossfade = number(tv.getProperty("crossfade", 0.0), 0.0, 1.0, -1.0);
        const auto trim = number(tv.getProperty("trimThreshold", 0.0), 0.0, 1.0, -1.0);
        if (smpStart < 0 || smpLength < 0 || fadeIn < 0 || fadeOut < 0 || crossfade < 0 || trim < 0)
            return false;
        s.tools.smpStart = static_cast<float>(smpStart);
        s.tools.smpLength = static_cast<float>(smpLength);
        s.tools.fadeIn = static_cast<float>(fadeIn);
        s.tools.fadeOut = static_cast<float>(fadeOut);
        s.tools.crossfade = static_cast<float>(crossfade);
        s.tools.trimThreshold = static_cast<float>(trim);
    }

    if (v.hasProperty("valve"))
    {
        const auto vv = v.getProperty("valve", {});
        if (!vv.isObject())
            return false;
        const auto clip = vv.getProperty("clip", false);
        const auto reverbHall = vv.getProperty("reverbHall", false);
        if (!clip.isBool() || !reverbHall.isBool())
            return false;
        const auto boost = number(vv.getProperty("boost", 0.0), 0.0, 1.0, -1.0);
        const auto eqTilt = number(vv.getProperty("eqTilt", 0.0), -1.0, 1.0, -2.0);
        const auto rmMix = number(vv.getProperty("rmMix", 0.0), 0.0, 1.0, -1.0);
        const auto rmFreq = number(vv.getProperty("rmFreq", 0.25), 0.0, 1.0, -1.0);
        const auto cut = number(vv.getProperty("cut", 1.0), 0.0, 1.0, -1.0);
        const auto res = number(vv.getProperty("res", 0.0), 0.0, 1.0, -1.0);
        const auto reverbMix = number(vv.getProperty("reverbMix", 0.0), 0.0, 1.0, -1.0);
        const auto stereoDelay = number(vv.getProperty("stereoDelay", 0.0), -1.0, 1.0, -2.0);
        const auto pogo = number(vv.getProperty("pogo", 0.0), -1.0, 1.0, -2.0);
        if (boost < 0 || eqTilt < -1 || rmMix < 0 || rmFreq < 0 || cut < 0 || res < 0
            || reverbMix < 0 || stereoDelay < -1 || pogo < -1)
            return false;
        s.valve = {
            static_cast<float>(boost), static_cast<bool>(clip), static_cast<float>(eqTilt),
            static_cast<float>(rmMix), static_cast<float>(rmFreq), static_cast<float>(cut),
            static_cast<float>(res), static_cast<float>(reverbMix), static_cast<bool>(reverbHall),
            static_cast<float>(stereoDelay), static_cast<float>(pogo)
        };
    }

    if (v.hasProperty("instrument"))
    {
        const auto iv = v.getProperty("instrument", {});
        if (!iv.isObject())
            return false;
        if ((iv.hasProperty("pan") && !readArticulator(iv.getProperty("pan", {}), s.instrument.pan))
            || (iv.hasProperty("volume") && !readArticulator(iv.getProperty("volume", {}), s.instrument.volume))
            || (iv.hasProperty("modX") && !readArticulator(iv.getProperty("modX", {}), s.instrument.modX))
            || (iv.hasProperty("modY") && !readArticulator(iv.getProperty("modY", {}), s.instrument.modY))
            || (iv.hasProperty("pitch") && !readArticulator(iv.getProperty("pitch", {}), s.instrument.pitch)))
            return false;
        const auto filterEnabled = iv.getProperty("filterEnabled", false);
        const auto filterType = integer(iv.getProperty("filterType", 0), 0, 2);
        const auto filterCutoff = number(iv.getProperty("filterCutoff", 1.0), 0.0, 1.0, -1.0);
        const auto filterResonance = number(iv.getProperty("filterResonance", 0.0), 0.0, 1.0, -1.0);
        if (!filterEnabled.isBool() || filterType < 0 || filterCutoff < 0 || filterResonance < 0)
            return false;
        s.instrument.filterEnabled = static_cast<bool>(filterEnabled);
        s.instrument.filterType = static_cast<SamplerFilterType>(filterType);
        s.instrument.filterCutoff = static_cast<float>(filterCutoff);
        s.instrument.filterResonance = static_cast<float>(filterResonance);
    }

    if (v.hasProperty("misc"))
    {
        const auto mv = v.getProperty("misc", {});
        if (!mv.isObject())
            return false;
        const auto cutGroup = integer(mv.getProperty("cutGroup", 0), 0, 64);
        const auto cutByGroup = integer(mv.getProperty("cutByGroup", 0), 0, 64);
        const auto maxPoly = integer(mv.getProperty("maxPolyphony", 0), 0, 64);
        const auto portamento = mv.getProperty("portamento", false);
        const auto slideMs = number(mv.getProperty("slideTimeMs", 0.0), 0.0, 2000.0, -1.0);
        const auto defaultRoot = version >= 12 ? 72 : 60;
        const auto rootNote = integer(mv.getProperty("rootNote", defaultRoot), 0, 127);
        if (cutGroup < 0 || cutByGroup < 0 || maxPoly < 0 || !portamento.isBool() || slideMs < 0 || rootNote < 0)
            return false;
        s.misc = { cutGroup, cutByGroup, maxPoly, static_cast<bool>(portamento), static_cast<float>(slideMs), rootNote };
    }
    else if (version < 12)
    {
        s.misc.rootNote = 60;
    }
    return true;
}

bool readEvents(const juce::var& item, Pattern& pattern, ChannelData& row, int version)
{
    const auto steps = item.getProperty("steps", {});
    const auto notes = item.getProperty("notes", {});
    if (!steps.isArray() || steps.size() > pattern.stepCount() || !notes.isArray() || notes.size() > maxNotesPerChannel)
        return false;

    for (int i = 0; i < steps.size(); ++i)
    {
        if (!steps[i].isBool())
            return false;
        row.steps[static_cast<std::size_t>(i)] = static_cast<bool>(steps[i]);
    }

    for (const auto& value : *notes.getArray())
    {
        MidiNoteEvent note;
        note.noteNumber = integer(value.getProperty("noteNumber", {}), 0, 127);
        note.velocity = static_cast<float>(number(value.getProperty("velocity", {}), 0.0, 1.0, -1.0));
        note.pan = static_cast<float>(number(value.getProperty("pan", 0.0), -1.0, 1.0, 2.0));
        note.colorGroup = static_cast<std::uint8_t>(integer(value.getProperty("colorGroup", 0), 0, 15));
        note.release = static_cast<float>(number(value.getProperty("release", 0.5), 0.0, 1.0, 0.5));
        note.modX = static_cast<float>(number(value.getProperty("modX", 0.5), 0.0, 1.0, 0.5));
        note.modY = static_cast<float>(number(value.getProperty("modY", 0.5), 0.0, 1.0, 0.5));
        note.finePitchSemi = static_cast<float>(number(value.getProperty("finePitchSemi", 0.0), -1.2, 1.2, 0.0));
        note.flags = static_cast<std::uint16_t>(integer(value.getProperty("flags", 0), 0, 65535));
        if (version >= 2)
        {
            note.start = integer(value.getProperty("start", {}), 0, pattern.length() - 1);
            note.duration = integer(value.getProperty("duration", {}), 1, pattern.length());
        }
        else
        {
            const auto start = number(value.getProperty("startBeat", {}), 0.0, 4.0, -1.0);
            const auto duration = number(value.getProperty("lengthBeats", {}), 0.0, 4.0, -1.0);
            if (start < 0.0 || start >= 4.0 || duration <= 0.0 || start + duration > 4.0)
                return false;
            note.start = std::clamp(toTicks(start), 0, pattern.length() - 1);
            note.duration = std::clamp(toTicks(duration), 1, pattern.length() - note.start);
        }
        if (note.noteNumber < 0 || note.velocity < 0.0f || note.pan > 1.0f || note.start < 0 || note.duration < 1
            || note.start + note.duration > pattern.length())
            return false;
        row.notes.push_back(note);
    }
    return true;
}

bool readBuses(const juce::var& array, Project& project, int version)
{
    if (!array.isArray() || array.size() < 1 || array.size() > maxBusCount
        || (version == 1 && array.size() != defaultBusCount))
        return false;
    project.buses.resize(static_cast<std::size_t>(array.size()));
    for (int i = 0; i < array.size(); ++i)
    {
        const auto& item = array[i];
        const auto gain = number(item.getProperty("gain", {}), 0, version >= 6 ? maxBusGain : 1.25, -1);
        const auto pan = number(item.getProperty("pan", {}), -1, 1, -2);
        const auto mute = item.getProperty("muted", {});
        if (gain < 0 || pan < -1 || !mute.isBool())
            return false;

        auto& bus = project.buses[static_cast<std::size_t>(i)];
        static_cast<MixSettings&>(bus) = { static_cast<float>(gain), static_cast<float>(pan), static_cast<bool>(mute) };
        if (version >= 2)
        {
            const auto sends = item.getProperty("sends", {});
            if (!sends.isArray() || sends.size() >= array.size())
                return false;
            bus.sends.clear();
            for (const auto& send : *sends.getArray())
            {
                const auto sidechain = version >= 6 ? send.getProperty("sidechain", false) : juce::var(false);
                if (!sidechain.isBool())
                    return false;
                bus.sends.push_back({ integer(send.getProperty("destination", {}), 0, array.size() - 1),
                                      static_cast<float>(number(send.getProperty("gain", {}), 0, 1.25, -1)),
                                      static_cast<bool>(sidechain) });
            }
        }
        if (version >= 3)
        {
            const auto effects = item.getProperty("effects", {});
            if (!effects.isArray() || effects.size() > maxEffects)
                return false;
            for (const auto& effect : *effects.getArray())
                if (!readProcessor(effect, bus.effects.emplace_back(), false, version))
                    return false;
        }
        if (version >= 6)
        {
            for (const auto& [key, field] : std::initializer_list<std::pair<const char*, bool Bus::*>> {
                     { "invertPolarity", &Bus::invertPolarity }, { "swapStereo", &Bus::swapStereo },
                     { "circularPan", &Bus::circularPan }, { "bypassEffects", &Bus::bypassEffects } })
            {
                const auto flag = item.getProperty(key, false);
                if (!flag.isBool())
                    return false;
                bus.*field = static_cast<bool>(flag);
            }
            bus.stereoWidth = static_cast<float>(number(item.getProperty("stereoWidth", 1.0), 0, 2, -1));
            if (bus.stereoWidth < 0 || (item.hasProperty("trackEQ")
                && !readParameters(item.getProperty("trackEQ", {}), ProcessorKind::equalizer, bus.trackEQ)))
                return false;
        }
        if (version >= 9 && item.hasProperty("inputBinding"))
        {
            const auto binding = item.getProperty("inputBinding", {});
            if (!binding.isObject())
                return false;
            const int leftChannel = integer(binding.getProperty("leftChannel", -1), -1, maxInputChannels - 1, -2);
            const int rightChannel = integer(binding.getProperty("rightChannel", -1), -1, maxInputChannels - 1, -2);
            const auto recordArmed = binding.getProperty("recordArmed", false);
            const int pickup = integer(binding.getProperty("pickup", 0), 0, 4, -1);
            const int monitorMode = integer(binding.getProperty("monitorMode", 1), 0, 2, -1);
            const auto alwaysMeterExt = binding.getProperty("alwaysMeterExt", false);
            const int manualIdcSamples = integer(binding.getProperty("manualIdcSamples", 0),
                                                 -maxManualIdcSamples, maxManualIdcSamples, maxManualIdcSamples + 1);
            if (leftChannel < -1 || rightChannel < -1
                || (leftChannel == -1 && rightChannel != -1)
                || (i == 0 && (leftChannel != -1 || rightChannel != -1))
                || !recordArmed.isBool() || pickup < 0 || monitorMode < 0 || !alwaysMeterExt.isBool()
                || std::abs(manualIdcSamples) > maxManualIdcSamples)
                return false;
            bus.inputBinding = {
                leftChannel,
                rightChannel,
                static_cast<bool>(recordArmed),
                static_cast<RecordingPickup>(pickup),
                static_cast<MonitorMode>(monitorMode),
                static_cast<bool>(alwaysMeterExt),
                manualIdcSamples
            };
        }
        if (version >= 12)
        {
            if (item.hasProperty("name"))
                bus.name = item.getProperty("name", {}).toString().trim().substring(0, 80);
            if (item.hasProperty("customName"))
            {
                const auto customFlag = item.getProperty("customName", false);
                if (!customFlag.isBool())
                    return false;
                bus.customName = static_cast<bool>(customFlag);
            }
        }
    }
    std::vector<int> order;
    if (!routingOrder(project.buses, order))
        return false;
    for (int i = 0; i < array.size(); ++i)
        for (const auto& effect : project.buses[static_cast<std::size_t>(i)].effects)
            if (effect.sidechainSource >= 0 && !hasSidechain(project.buses, effect.sidechainSource, i))
                return false;
    return true;
}

bool readArrangement(const juce::var& root, const juce::File& parent, Project& project, int version)
{
    const auto clips = root.getProperty("clips", {});
    if (!clips.isArray() || clips.size() > maxClips)
        return false;

    if (version >= 2)
    {
        const auto lanes = root.getProperty("lanes", {});
        const auto assets = root.getProperty("assets", {});
        if (!lanes.isArray() || lanes.size() < 1 || lanes.size() > maxLanes
            || !assets.isArray() || assets.size() > maxAudioAssets)
            return false;
        project.lanes.clear();
        for (const auto& lane : *lanes.getArray())
        {
            if (!lane.isString() || lane.toString().trim().isEmpty() || lane.toString().length() > 80)
                return false;
            project.lanes.add(lane.toString());
        }
        if (root.hasProperty("laneColours"))
        {
            if (version < laneColourSchemaVersion)
                return false;
            const auto laneColours = root.getProperty("laneColours", {});
            if (!laneColours.isArray() || laneColours.size() > project.lanes.size())
                return false;
            project.laneColours.reserve(static_cast<std::size_t>(project.lanes.size()));
            for (const auto& entry : *laneColours.getArray())
            {
                if (!entry.isInt() && !entry.isInt64())
                    return false;
                const auto val = static_cast<juce::int64>(entry);
                if (val < 0 || val > static_cast<juce::int64>(0xffffffffu))
                    return false;
                project.laneColours.push_back(static_cast<std::uint32_t>(val));
            }
            project.laneColours.resize(static_cast<std::size_t>(project.lanes.size()), 0);
        }

        std::set<int> ids;
        for (const auto& asset : *assets.getArray())
        {
            const auto id = integer(asset.getProperty("id", {}), 1, maxId);
            const auto file = resolvePath(asset.getProperty("file", {}), parent);
            const auto sampleRate = number(asset.getProperty("sampleRate", {}), 1000, 384000, -1.0);
            const auto frames = integer(asset.getProperty("frames", {}), 1, 2'000'000'000);
            if (id < 1 || !ids.insert(id).second || file == juce::File() || sampleRate < 0.0 || frames < 1)
                return false;
            const auto keepInRack = version >= 5 ? asset.getProperty("keepInRack", false) : juce::var(false);
            if (!keepInRack.isBool())
                return false;
            project.assets.push_back({ id, file, sampleRate, frames, {}, static_cast<bool>(keepInRack) });
        }
    }

    std::set<int> ids;
    std::set<std::pair<int, int>> legacyCells;
    for (const auto& item : *clips.getArray())
    {
        Clip clip;
        clip.id = version == 1 ? static_cast<int>(project.clips.size()) + 1 : integer(item.getProperty("id", {}), 1, maxId);
        clip.lane = integer(item.getProperty("lane", {}), 0, project.lanes.size() - 1);
        clip.start = version == 1 ? integer(item.getProperty("bar", {}), 0, 15) * ticksPerBar
                                   : integer(item.getProperty("start", {}), 0, timelineLimit - 1);
        if (clip.id < 1 || !ids.insert(clip.id).second || clip.lane < 0 || clip.start < 0)
            return false;
        if (version == 1 && !legacyCells.emplace(clip.lane, clip.start).second)
            return false;

        const auto kind = version == 1 ? juce::String("pattern") : item.getProperty("kind", {}).toString();
        if (kind == "pattern")
        {
            clip.patternId = integer(item.getProperty("patternId", {}), 1, maxId);
            const auto* pattern = project.findPattern(clip.patternId);
            if (pattern == nullptr || clip.start + pattern->data.length() > timelineLimit)
                return false;
        }
        else if (kind == "audio")
        {
            clip.assetId = integer(item.getProperty("assetId", {}), 1, maxId);
            const auto* asset = project.findAsset(clip.assetId);
            if (asset == nullptr)
                return false;
            const auto assetFrames = static_cast<int>(asset->frames);
            clip.sourceStart = integer(item.getProperty("sourceStart", {}), 0, assetFrames - 1);
            clip.sourceLength = integer(item.getProperty("sourceLength", {}), 1, assetFrames);
            clip.fadeIn = integer(item.getProperty("fadeIn", {}), 0, assetFrames);
            clip.fadeOut = integer(item.getProperty("fadeOut", {}), 0, assetFrames);
            clip.fadeInOffset = integer(item.getProperty("fadeInOffset", 0), 0, assetFrames);
            clip.fadeOutOffset = integer(item.getProperty("fadeOutOffset", 0), 0, assetFrames);
            clip.destination = integer(item.getProperty("destination", {}), 0, static_cast<int>(project.buses.size()) - 1);
            if (clip.sourceStart < 0 || clip.sourceLength < 1 || clip.sourceStart + clip.sourceLength > asset->frames
                || clip.fadeIn < 0 || clip.fadeOut < 0 || clip.fadeInOffset < 0 || clip.fadeOutOffset < 0 || clip.destination < 0
                || toBeats(clip.start) + project.clipBeats(clip) > toBeats(timelineLimit) + 1.0e-9)
                return false;
        }
        else if (version >= 11 && kind == "automation")
        {
            clip.automationChannelId = integer(item.getProperty("automationChannelId", {}), 1, maxId);
            if (project.findAutomationChannel(clip.automationChannelId) == nullptr)
                return false;
            clip.automationStart = integer(item.getProperty("automationStart", 0), 0, timelineLimit - 1);
            clip.automationLength = integer(item.getProperty("automationLength", {}), 1, timelineLimit);
            if (clip.automationStart < 0 || clip.automationLength < 1 || clip.start + clip.automationLength > timelineLimit)
                return false;
        }
        else
            return false;

        project.clips.push_back(clip);
    }
    return true;
}
}

std::shared_ptr<const engine::Sample> ProjectSerializer::decodeSample(const juce::File& file, juce::int64 maxSamples)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    const juce::int64 sampleLimit = std::clamp<juce::int64>(maxSamples, 1, 200'000'000);
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > sampleLimit
        || reader->numChannels == 0 || !std::isfinite(reader->sampleRate) || reader->sampleRate <= 0.0)
        return {};

    auto sample = std::make_shared<engine::Sample>();
    sample->sampleRate = reader->sampleRate;
    sample->bitDepth = reader->bitsPerSample > 0 ? static_cast<int>(reader->bitsPerSample) : 24;
    if (const auto cues = reader->metadataValues.getValue("NumCuePoints", "").getIntValue(); cues > 0)
    {
        for (int i = 0; i < std::min(cues, 512); ++i)
        {
            const auto key = "Cue" + juce::String(i) + "Offset";
            if (reader->metadataValues.containsKey(key))
            {
                const int offset = reader->metadataValues.getValue(key, "0").getIntValue();
                if (offset >= 0 && offset < reader->lengthInSamples)
                    sample->cueMarkers.push_back(offset);
            }
        }
        std::sort(sample->cueMarkers.begin(), sample->cueMarkers.end());
        sample->cueMarkers.erase(std::unique(sample->cueMarkers.begin(), sample->cueMarkers.end()), sample->cueMarkers.end());
    }
    if (reader->metadataValues.containsKey("Loop0Start") && reader->metadataValues.containsKey("Loop0End"))
    {
        const int ls = reader->metadataValues.getValue("Loop0Start", "-1").getIntValue();
        const int le = reader->metadataValues.getValue("Loop0End", "-1").getIntValue();
        if (ls >= 0 && le > ls && le <= reader->lengthInSamples)
        {
            sample->embeddedLoopStart = ls;
            sample->embeddedLoopEnd = le;
        }
    }
    sample->audio.setSize(reader->numChannels == 1 ? 1 : 2, static_cast<int>(reader->lengthInSamples));
    if (!reader->read(&sample->audio, 0, sample->audio.getNumSamples(), 0, true, true))
        return {};
    for (int channel = 0; channel < sample->audio.getNumChannels(); ++channel)
        for (int frame = 0; frame < sample->audio.getNumSamples(); ++frame)
            if (!std::isfinite(sample->audio.getSample(channel, frame)))
                sample->audio.setSample(channel, frame, 0.0f);
    return sample;
}

juce::Result ProjectSerializer::serialiseToMemory(const engine::Project& state, const juce::File& baseDirectory,
                                                  juce::MemoryBlock& out)
{
    Array channels, patterns, lanes, assets, clips, buses;
    const auto parent = baseDirectory;
    int version = 2;
    bool usesSamplerSettings = false;
    bool usesAutomation = !state.initializedControls.empty() || !state.autoInitializeControls;
    bool usesV12 = false;
    for (const auto& channel : state.channels)
    {
        auto entry = object({ { "id", channel.id }, { "file", relativePath(channel.file, parent) }, { "name", channel.name },
                              { "muted", channel.mix.muted }, { "volume", channel.mix.gain }, { "pan", channel.mix.pan },
                              { "mixerTrack", channel.destination } });
        if (channel.instrument.kind != ProcessorKind::none)
        {
            entry.getDynamicObject()->setProperty("instrument", processorData(channel.instrument));
            version = 3;
        }
        if (channel.isAutomation())
        {
            entry.getDynamicObject()->setProperty("automation", encodeAutomationClipData(*channel.automation));
            usesAutomation = true;
        }
        if (!channel.sampler.isDefault())
        {
            entry.getDynamicObject()->setProperty("sampler", samplerData(channel.sampler));
            usesSamplerSettings = true;
        }
        if (channel.colourArgb != 0)
        {
            entry.getDynamicObject()->setProperty("colour", static_cast<juce::int64>(channel.colourArgb));
            usesV12 = true;
        }
        if (channel.iconId != 0)
        {
            entry.getDynamicObject()->setProperty("icon", static_cast<int>(channel.iconId));
            usesV12 = true;
        }
        channels.add(entry);
    }

    for (const auto& pattern : state.patterns)
    {
        Array sequences;
        const auto& rows = pattern.data.getChannels();
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            Array steps, notes;
            const int stepWriteCount = pattern.data.getBars() <= 16
                ? pattern.data.stepCount()
                : (rows[i].steps.lastActive() + 1);
            for (int step = 0; step < stepWriteCount; ++step)
                steps.add(static_cast<bool>(rows[i].steps[static_cast<std::size_t>(step)]));
            for (const auto& note : rows[i].notes)
            {
                auto entry = object({ { "noteNumber", note.noteNumber }, { "start", note.start },
                                      { "duration", note.duration }, { "velocity", note.velocity } });
                if (note.pan != 0.0f)
                    entry.getDynamicObject()->setProperty("pan", note.pan);
                if (note.colorGroup != 0)
                    entry.getDynamicObject()->setProperty("colorGroup", static_cast<int>(note.colorGroup));
                if (note.release != 0.5f)
                    entry.getDynamicObject()->setProperty("release", note.release);
                if (note.modX != 0.5f)
                    entry.getDynamicObject()->setProperty("modX", note.modX);
                if (note.modY != 0.5f)
                    entry.getDynamicObject()->setProperty("modY", note.modY);
                if (note.finePitchSemi != 0.0f)
                    entry.getDynamicObject()->setProperty("finePitchSemi", note.finePitchSemi);
                if (note.flags != 0)
                    entry.getDynamicObject()->setProperty("flags", static_cast<int>(note.flags));
                notes.add(entry);
            }
            sequences.add(object({ { "channelId", state.channels[i].id }, { "steps", steps }, { "notes", notes } }));
        }
        patterns.add(object({ { "id", pattern.id }, { "name", pattern.data.getName() }, { "bars", pattern.data.getBars() },
                              { "sequences", sequences } }));
    }

    for (const auto& lane : state.lanes)
        lanes.add(lane);
    for (const auto& asset : state.assets)
    {
        auto entry = object({ { "id", asset.id }, { "file", relativePath(asset.file, parent) },
                              { "sampleRate", asset.sampleRate }, { "frames", asset.frames } });
        if (asset.keepInRack)
        {
            entry.getDynamicObject()->setProperty("keepInRack", true);
            version = 5;
        }
        assets.add(entry);
    }
    for (const auto& clip : state.clips)
    {
        const char* kindStr = clip.isAudio() ? "audio" : clip.isAutomation() ? "automation" : "pattern";
        auto entry = object({ { "id", clip.id }, { "lane", clip.lane }, { "start", clip.start },
                              { "kind", kindStr } });
        auto& details = *entry.getDynamicObject();
        if (clip.isAudio())
        {
            details.setProperty("assetId", clip.assetId);
            details.setProperty("sourceStart", clip.sourceStart);
            details.setProperty("sourceLength", clip.sourceLength);
            details.setProperty("fadeIn", clip.fadeIn);
            details.setProperty("fadeOut", clip.fadeOut);
            details.setProperty("fadeInOffset", clip.fadeInOffset);
            details.setProperty("fadeOutOffset", clip.fadeOutOffset);
            details.setProperty("destination", clip.destination);
        }
        else if (clip.isAutomation())
        {
            details.setProperty("automationChannelId", clip.automationChannelId);
            details.setProperty("automationStart", clip.automationStart);
            details.setProperty("automationLength", clip.automationLength);
            usesAutomation = true;
        }
        else
            details.setProperty("patternId", clip.patternId);
        clips.add(entry);
    }
    bool usesInputBinding = false;
    for (const auto& bus : state.buses)
    {
        Array sends;
        for (const auto& send : bus.sends)
        {
            auto data = object({ { "destination", send.destination }, { "gain", send.gain } });
            if (send.sidechain)
            {
                data.getDynamicObject()->setProperty("sidechain", true);
                version = 6;
            }
            sends.add(data);
        }
        Array effects;
        for (const auto& effect : bus.effects)
        {
            effects.add(processorData(effect));
            if (effect.parameters)
                version = std::max(version, 4);
            if (effect.sidechainSource >= 0)
                version = 6;
        }
        if (!bus.effects.empty())
            version = std::max(version, 3);
        auto data = object({ { "gain", bus.gain }, { "pan", bus.pan }, { "muted", bus.muted },
                             { "sends", sends }, { "effects", effects } });
        if (bus.invertPolarity || bus.swapStereo || bus.circularPan || bus.bypassEffects
            || bus.stereoWidth != 1.0f || bus.trackEQ || bus.gain > 1.25f)
        {
            version = 6;
            auto& properties = *data.getDynamicObject();
            properties.setProperty("invertPolarity", bus.invertPolarity);
            properties.setProperty("swapStereo", bus.swapStereo);
            properties.setProperty("circularPan", bus.circularPan);
            properties.setProperty("bypassEffects", bus.bypassEffects);
            properties.setProperty("stereoWidth", bus.stereoWidth);
            if (bus.trackEQ)
                properties.setProperty("trackEQ", parameterData(ProcessorKind::equalizer, *bus.trackEQ));
        }
        if (bus.inputBinding != MixerInputBinding{})
        {
            usesInputBinding = true;
            data.getDynamicObject()->setProperty("inputBinding", object({
                { "leftChannel", bus.inputBinding.leftChannel },
                { "rightChannel", bus.inputBinding.rightChannel },
                { "recordArmed", bus.inputBinding.recordArmed },
                { "pickup", static_cast<int>(bus.inputBinding.pickup) },
                { "monitorMode", static_cast<int>(bus.inputBinding.monitorMode) },
                { "alwaysMeterExt", bus.inputBinding.alwaysMeterExt },
                { "manualIdcSamples", bus.inputBinding.manualIdcSamples }
            }));
        }
        if (bus.name.isNotEmpty())
        {
            data.getDynamicObject()->setProperty("name", bus.name);
            usesV12 = true;
        }
        if (bus.customName)
        {
            data.getDynamicObject()->setProperty("customName", true);
            usesV12 = true;
        }
        buses.add(data);
    }

    const bool usesMidi = !state.midiRoutes.empty() || !state.midiLinks.empty();
    const bool usesHexion = std::any_of(state.channels.begin(), state.channels.end(),
        [](const auto& channel) { return channel.instrument.kind == ProcessorKind::hexion; });
    const bool usesOctaform = std::any_of(state.channels.begin(), state.channels.end(),
        [](const auto& channel) { return channel.instrument.kind == ProcessorKind::octaform; });
    const bool usesKinetik = std::any_of(state.channels.begin(), state.channels.end(),
        [](const auto& channel) { return channel.instrument.kind == ProcessorKind::kinetik; });
    bool usesLaneColours = false;
    for (int i = 0; i < state.lanes.size(); ++i)
        if (state.laneColour(i) != 0)
        {
            usesLaneColours = true;
            break;
        }
    const int schemaVersion = usesLaneColours ? laneColourSchemaVersion
        : usesKinetik ? kinetik::patchSchemaVersion
        : usesOctaform ? octaform::patchSchemaVersion
        : usesV12 ? 12 : usesAutomation ? 11 : usesSamplerSettings ? 10 : usesInputBinding ? 9 : usesHexion ? 8 : usesMidi ? 7 : version;
    const auto root = object({ { "schemaVersion", schemaVersion }, { "bpm", state.bpm }, { "channels", channels },
                               { "patterns", patterns }, { "lanes", lanes }, { "assets", assets },
                               { "clips", clips }, { "buses", buses } });
    if (usesLaneColours)
    {
        Array laneColours;
        for (int i = 0; i < state.lanes.size(); ++i)
            laneColours.add(static_cast<juce::int64>(state.laneColour(i)));
        root.getDynamicObject()->setProperty("laneColours", laneColours);
    }
    if (usesMidi || usesHexion || usesOctaform || usesKinetik)
    {
        Array routes, links;
        for (const auto& route : state.midiRoutes)
            routes.add(object({ { "device", route.device }, { "channel", route.channel }, { "target", route.target } }));
        for (const auto& link : state.midiLinks)
            links.add(object({ { "device", link.control.device }, { "channel", link.control.channel },
                { "cc", link.control.number }, { "parameter", static_cast<int>(link.parameter) }, { "target", link.target } }));
        root.getDynamicObject()->setProperty("midiRoutes", routes);
        root.getDynamicObject()->setProperty("midiLinks", links);
    }
    if (usesAutomation)
    {
        root.getDynamicObject()->setProperty("autoInitializeControls", state.autoInitializeControls);
        Array icArray;
        for (const auto& ic : state.initializedControls)
        {
            auto tObj = object({
                { "domain", static_cast<int>(ic.target.domain) },
                { "objectId", ic.target.objectId },
                { "slotIndex", ic.target.slotIndex },
                { "paramIndex", ic.target.paramIndex },
                { "auxIndex", ic.target.auxIndex }
            });
            if (ic.target.displayName.isNotEmpty())
                tObj.getDynamicObject()->setProperty("displayName", ic.target.displayName);
            icArray.add(object({ { "target", tObj }, { "normalizedValue", ic.normalizedValue } }));
        }
        root.getDynamicObject()->setProperty("initializedControls", icArray);
    }
    const auto json = juce::JSON::toString(root);
    out.replaceAll(json.toRawUTF8(), static_cast<std::size_t>(json.getNumBytesAsUTF8()));
    return juce::Result::ok();
}

juce::Result ProjectSerializer::saveProject(const juce::File& file, const engine::Project& state)
{
    juce::MemoryBlock bytes;
    if (const auto res = serialiseToMemory(state, file.getParentDirectory(), bytes); res.failed())
        return res;
    juce::TemporaryFile temporary(file);
    if (!temporary.getFile().replaceWithData(bytes.getData(), bytes.getSize())
        || !temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail("Could not save " + file.getFileName());
    return juce::Result::ok();
}

juce::Result ProjectSerializer::loadProject(const juce::File& file, engine::Project& state)
{
    const auto invalid = juce::Result::fail("The project is incomplete or contains invalid data.");
    const auto root = juce::JSON::parse(file);
    if (!root.isObject())
        return invalid;

    const bool legacy = !root.hasProperty("schemaVersion") && root.getProperty("version", {}).toString() == "0.1.0";
    const int version = legacy ? 0 : integer(root.getProperty("schemaVersion", {}), 1, laneColourSchemaVersion);
    if (version < 0)
        return juce::Result::fail("Unsupported Musika project format.");

    Project loaded;
    loaded.bpm = number(root.getProperty("bpm", {}), 20, 999, -1);
    const auto channels = root.getProperty("channels", {});
    if (loaded.bpm < 0 || !channels.isArray() || channels.size() > maxChannels
        || (!legacy && !readBuses(root.getProperty("buses", {}), loaded, version)))
        return invalid;

    std::set<int> channelIds;
    const auto parent = file.getParentDirectory();
    for (const auto& entry : *channels.getArray())
    {
        if (!entry.isObject())
            return invalid;
        const int id = legacy ? static_cast<int>(loaded.channels.size()) + 1 : integer(entry.getProperty("id", {}), 1, maxId);
        if (id < 1 || !channelIds.insert(id).second)
            return invalid;
        auto& channel = loaded.channels.emplace_back();
        channel.id = id;
        channel.name = entry.getProperty("name", "Channel").toString();
        channel.file = legacy ? juce::File() : resolvePath(entry.getProperty("file", {}), parent);
        const auto muted = entry.getProperty("muted", false);
        if (!muted.isBool())
            return invalid;
        channel.mix.muted = static_cast<bool>(muted);
        channel.mix.gain = static_cast<float>(number(entry.getProperty("volume", {}), 0, 1.25, 0.8));
        channel.mix.pan = static_cast<float>(number(entry.getProperty("pan", {}), -1, 1, 0));
        channel.destination = integer(entry.getProperty("mixerTrack", {}), 0, static_cast<int>(loaded.buses.size()) - 1, 0);
        if (version >= 3 && entry.hasProperty("instrument")
            && !readProcessor(entry.getProperty("instrument", {}), channel.instrument, true, version))
            return invalid;
        if (channel.instrument.kind == ProcessorKind::automation)
        {
            if (version < 11 || !entry.hasProperty("automation"))
                return invalid;
            AutomationClipData autoData;
            if (!decodeAutomationClipData(entry.getProperty("automation", {}), autoData))
                return invalid;
            channel.automation = std::move(autoData);
        }
        else if (entry.hasProperty("automation"))
            return invalid;
        if (version >= 10 && entry.hasProperty("sampler")
            && !readSampler(entry.getProperty("sampler", {}), channel.sampler, version))
            return invalid;
        if (version >= 12)
        {
            if (entry.hasProperty("colour"))
            {
                const auto col = entry.getProperty("colour", 0);
                if (!col.isInt() && !col.isInt64())
                    return invalid;
                channel.colourArgb = static_cast<std::uint32_t>(static_cast<juce::int64>(col));
            }
            if (entry.hasProperty("icon"))
            {
                const int iconVal = integer(entry.getProperty("icon", 0), 0, 64);
                if (iconVal < 0)
                    return invalid;
                channel.iconId = static_cast<std::uint16_t>(iconVal);
            }
        }
    }

    if (version >= 7 && !readMidiAssignments(root, loaded, channelIds))
        return invalid;

    if (legacy)
    {
        auto& pattern = loaded.patterns.front().data;
        pattern.setName(root.getProperty("patternName", "Pattern 1").toString());
        for (int i = 0; i < channels.size(); ++i)
        {
            pattern.addChannel(loaded.channels[static_cast<std::size_t>(i)].name);
            if (!readEvents(channels[i], pattern, pattern.getChannels().back(), version))
                return invalid;
        }
    }
    else
    {
        const auto patterns = root.getProperty("patterns", {});
        if (!patterns.isArray() || patterns.size() == 0 || patterns.size() > maxPatterns)
            return invalid;

        loaded.patterns.clear();
        std::set<int> patternIds;
        for (const auto& item : *patterns.getArray())
        {
            const int id = integer(item.getProperty("id", {}), 1, maxId);
            const auto sequences = item.getProperty("sequences", {});
            if (id < 1 || !patternIds.insert(id).second || !sequences.isArray() || sequences.size() != channels.size())
                return invalid;

            NamedPattern pattern { id, Pattern(item.getProperty("name", "Pattern").toString()) };
            if (version >= 2 && !pattern.data.setBars(integer(item.getProperty("bars", {}), 1, maxPatternBars)))
                return invalid;
            for (const auto& channel : loaded.channels)
                pattern.data.addChannel(channel.name);

            std::set<int> referencedChannels;
            for (const auto& sequence : *sequences.getArray())
            {
                const auto channelId = integer(sequence.getProperty("channelId", {}), 1, maxId);
                const auto found = std::find_if(loaded.channels.begin(), loaded.channels.end(),
                                                [channelId](const auto& channel) { return channel.id == channelId; });
                if (found == loaded.channels.end() || !referencedChannels.insert(channelId).second)
                    return invalid;
                auto& row = pattern.data.getChannels()[static_cast<std::size_t>(found - loaded.channels.begin())];
                if (!readEvents(sequence, pattern.data, row, version))
                    return invalid;
            }
            loaded.patterns.push_back(std::move(pattern));
        }
        if (!readArrangement(root, parent, loaded, version))
            return invalid;
    }

    if (version >= 11)
    {
        if (root.hasProperty("autoInitializeControls"))
        {
            const auto flag = root.getProperty("autoInitializeControls", true);
            if (!flag.isBool())
                return invalid;
            loaded.autoInitializeControls = static_cast<bool>(flag);
        }
        if (root.hasProperty("initializedControls"))
        {
            const auto icVar = root.getProperty("initializedControls", {});
            if (!icVar.isArray() || icVar.size() > maxInitializedControls)
                return invalid;
            for (const auto& item : *icVar.getArray())
            {
                if (!item.isObject())
                    return invalid;
                const auto tVar = item.getProperty("target", {});
                if (!tVar.isObject())
                    return invalid;
                const int domainInt = integer(tVar.getProperty("domain", {}), 0, static_cast<int>(AutomationDomain::transportBpm));
                const int objectId = integer(tVar.getProperty("objectId", 0), -1, maxId, -2);
                const int slotIndex = integer(tVar.getProperty("slotIndex", -1), -1, maxEffects - 1, -2);
                const int paramIndex = integer(tVar.getProperty("paramIndex", 0), 0, 100000);
                const int auxIndex = integer(tVar.getProperty("auxIndex", -1), -1, maxBusCount, -2);
                const double normVal = number(item.getProperty("normalizedValue", {}), 0.0, 1.0, -1.0);
                if (domainInt < 0 || objectId < -1 || slotIndex < -1 || paramIndex < 0 || auxIndex < -1 || normVal < 0.0)
                    return invalid;
                const auto domain = static_cast<AutomationDomain>(domainInt);
                if ((domain == AutomationDomain::busEffect || domain == AutomationDomain::vst3Effect)
                    && (slotIndex < 0 || slotIndex >= maxEffects))
                    return invalid;
                AutomationTarget t {
                    static_cast<AutomationDomain>(domainInt),
                    objectId, slotIndex, paramIndex, auxIndex,
                    tVar.getProperty("displayName", {}).toString().substring(0, 200)
                };
                loaded.initializedControls.push_back({ std::move(t), normVal });
            }
        }
    }

    for (auto& channel : loaded.channels)
    {
        if (channel.instrument.kind == ProcessorKind::tone)
            channel.sample = makeTone();
        else if (channel.instrument.kind == ProcessorKind::none && channel.file != juce::File())
        {
            channel.sample = decodeSample(channel.file, 48'000'000);
            if (channel.sample)
                channel.cachedSample = rebuildPrecomputedCache(*channel.sample, channel.sampler,
                                                               loaded.bpm, channel.sample->sampleRate);
        }
    }
    for (auto& asset : loaded.assets)
        if (auto stream = StreamSource::open(asset.file);
            stream && stream->sampleRate() == asset.sampleRate && stream->length() >= asset.frames)
            asset.stream = std::move(stream);

    state = std::move(loaded);
    return juce::Result::ok();
}
}
