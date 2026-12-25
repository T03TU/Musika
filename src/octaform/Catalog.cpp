// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Catalog.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace musika::octaform
{
namespace
{
constexpr std::array<const char*, gmProgramCount> gmPresetIds {{
    "gm-1",   "gm-2",   "gm-3",   "gm-4",   "gm-5",   "gm-6",   "gm-7",   "gm-8",
    "gm-9",   "gm-10",  "gm-11",  "gm-12",  "gm-13",  "gm-14",  "gm-15",  "gm-16",
    "gm-17",  "gm-18",  "gm-19",  "gm-20",  "gm-21",  "gm-22",  "gm-23",  "gm-24",
    "gm-25",  "gm-26",  "gm-27",  "gm-28",  "gm-29",  "gm-30",  "gm-31",  "gm-32",
    "gm-33",  "gm-34",  "gm-35",  "gm-36",  "gm-37",  "gm-38",  "gm-39",  "gm-40",
    "gm-41",  "gm-42",  "gm-43",  "gm-44",  "gm-45",  "gm-46",  "gm-47",  "gm-48",
    "gm-49",  "gm-50",  "gm-51",  "gm-52",  "gm-53",  "gm-54",  "gm-55",  "gm-56",
    "gm-57",  "gm-58",  "gm-59",  "gm-60",  "gm-61",  "gm-62",  "gm-63",  "gm-64",
    "gm-65",  "gm-66",  "gm-67",  "gm-68",  "gm-69",  "gm-70",  "gm-71",  "gm-72",
    "gm-73",  "gm-74",  "gm-75",  "gm-76",  "gm-77",  "gm-78",  "gm-79",  "gm-80",
    "gm-81",  "gm-82",  "gm-83",  "gm-84",  "gm-85",  "gm-86",  "gm-87",  "gm-88",
    "gm-89",  "gm-90",  "gm-91",  "gm-92",  "gm-93",  "gm-94",  "gm-95",  "gm-96",
    "gm-97",  "gm-98",  "gm-99",  "gm-100", "gm-101", "gm-102", "gm-103", "gm-104",
    "gm-105", "gm-106", "gm-107", "gm-108", "gm-109", "gm-110", "gm-111", "gm-112",
    "gm-113", "gm-114", "gm-115", "gm-116", "gm-117", "gm-118", "gm-119", "gm-120",
    "gm-121", "gm-122", "gm-123", "gm-124", "gm-125", "gm-126", "gm-127", "gm-128"
}};

constexpr std::array<const char*, 12> pitchClasses {{
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
}};

constexpr std::array<PresetEntry, totalPresetCount> buildPresetTable() noexcept
{
    std::array<PresetEntry, totalPresetCount> entries {};
    int idx = 0;

    for (int i = 0; i < gmProgramCount; ++i)
    {
        const auto& prog = gmPrograms[static_cast<std::size_t>(i)];
        const auto& fam = gmFamilies[static_cast<std::size_t>(prog.familyIndex)];
        entries[static_cast<std::size_t>(idx)] = {
            idx,
            PresetType::melodic,
            prog.program,
            prog.wire,
            i,
            prog.familyIndex,
            gmPresetIds[static_cast<std::size_t>(i)],
            prog.name,
            fam.name,
            fam.modelName,
            fam.macroLabels
        };
        ++idx;
    }

    for (int k = 0; k < drumKitCount; ++k)
    {
        const auto& kit = drumKits[static_cast<std::size_t>(k)];
        entries[static_cast<std::size_t>(idx)] = {
            idx,
            PresetType::drum,
            0,
            0,
            k,
            -1,
            kit.id,
            kit.name,
            "Drum Kits",
            "Bessel / B20 Bronze",
            kit.macroLabels
        };
        ++idx;
    }

    for (int s = 0; s < sub808PresetCount; ++s)
    {
        const auto& sub = sub808Presets[static_cast<std::size_t>(s)];
        entries[static_cast<std::size_t>(idx)] = {
            idx,
            PresetType::sub808,
            0,
            0,
            s,
            -1,
            sub.id,
            sub.name,
            "808 Sub",
            "Bridged-T 808 Sub",
            sub808MacroLabels
        };
        ++idx;
    }

    return entries;
}

inline constexpr auto presetTable = buildPresetTable();
static_assert(presetTable.size() == totalPresetCount);
} // namespace

const GmFamilyInfo& gmFamily(int familyIndex) noexcept
{
    const auto clamped = std::clamp(familyIndex, 0, gmFamilyCount - 1);
    return gmFamilies[static_cast<std::size_t>(clamped)];
}

const GmProgramInfo& gmProgram(int program1Based) noexcept
{
    const auto clamped = std::clamp(program1Based, 1, gmProgramCount);
    return gmPrograms[static_cast<std::size_t>(clamped - 1)];
}

const GmProgramInfo& gmProgramByWire(int wire0Based) noexcept
{
    const auto clamped = std::clamp(wire0Based, 0, gmProgramCount - 1);
    return gmPrograms[static_cast<std::size_t>(clamped)];
}

const DrumKitInfo& drumKit(int kitIndex) noexcept
{
    const auto clamped = std::clamp(kitIndex, 0, drumKitCount - 1);
    return drumKits[static_cast<std::size_t>(clamped)];
}

const DrumKeyInfo* findDrumKey(int midiNote) noexcept
{
    if (midiNote < gm47MinNote || midiNote > gm47MaxNote)
        return nullptr;
    return &gm47DrumMap[static_cast<std::size_t>(midiNote - gm47MinNote)];
}

ChokeGroup drumChokeGroup(int midiNote) noexcept
{
    if (const auto* key = findDrumKey(midiNote))
        return key->chokeGroup;
    return ChokeGroup::none;
}

const Sub808PresetInfo& sub808Preset(int index) noexcept
{
    const auto clamped = std::clamp(index, 0, sub808PresetCount - 1);
    return sub808Presets[static_cast<std::size_t>(clamped)];
}

std::span<const PresetEntry> allPresets() noexcept
{
    return presetTable;
}

const PresetEntry& presetAt(int globalIndex) noexcept
{
    const auto clamped = std::clamp(globalIndex, 0, totalPresetCount - 1);
    return presetTable[static_cast<std::size_t>(clamped)];
}

int findPresetById(std::string_view id) noexcept
{
    for (int i = 0; i < totalPresetCount; ++i)
    {
        if (id == presetTable[static_cast<std::size_t>(i)].id)
            return i;
    }
    return -1;
}

int presetIndexForMelodic(int program1Based) noexcept
{
    return std::clamp(program1Based, 1, gmProgramCount) - 1;
}

int presetIndexForDrumKit(int kitIndex) noexcept
{
    return gmProgramCount + std::clamp(kitIndex, 0, drumKitCount - 1);
}

int presetIndexForSub808(int subIndex) noexcept
{
    return gmProgramCount + drumKitCount + std::clamp(subIndex, 0, sub808PresetCount - 1);
}

const char* satModeName(SatMode mode) noexcept
{
    switch (mode)
    {
        case SatMode::clean: return "Clean";
        case SatMode::tape:  return "Tape";
        case SatMode::tube:  return "Tube";
        case SatMode::clip:  return "Clip";
        case SatMode::fold:  return "Fold";
    }
    return "Clean";
}

const char* synthModelName(SynthModel model) noexcept
{
    switch (model)
    {
        case SynthModel::fletcherPiano:      return "Fletcher Piano";
        case SynthModel::modalIdiophone:     return "Modal Idiophone";
        case SynthModel::drawbarOrgan:       return "9-Drawbar Organ";
        case SynthModel::thiranWaveguide:    return "Thiran Waveguide";
        case SynthModel::waveguideBass:      return "Waveguide / Sub";
        case SynthModel::helmholtzBowed:     return "Helmholtz 7-Band";
        case SynthModel::multiVoiceEnsemble: return "Multi-Voice Ensemble";
        case SynthModel::lipReedBrass:       return "Lip-Reed Brass";
        case SynthModel::conicalReed:        return "Conical Reed";
        case SynthModel::airJetPipe:         return "Air-Jet Pipe";
        case SynthModel::analogFmLead:       return "Analog / FM Lead";
        case SynthModel::evolvingPad:        return "Evolving Pad";
        case SynthModel::spectralFx:         return "FM / Spectral FX";
        case SynthModel::worldWaveguide:     return "World Waveguide";
        case SynthModel::tunedMembraneBar:   return "Tuned Membrane/Bar";
        case SynthModel::proceduralSfx:      return "Procedural SFX";
        case SynthModel::besselDrum:         return "Bessel / B20 Bronze";
        case SynthModel::bridgedT808:        return "Bridged-T 808 Sub";
    }
    return "Unknown";
}

const char* pitchClassName(int midiNote) noexcept
{
    const int wrapped = ((midiNote % 12) + 12) % 12;
    return pitchClasses[static_cast<std::size_t>(wrapped)];
}

std::vector<engine::MidiNoteEvent> drumPatternToMidiNotes(
    const std::array<std::array<std::uint8_t, seqSteps>, drumSeqLanes>& steps,
    std::array<int, drumSeqLanes> laneNotes,
    float normalVelocity,
    float accentVelocity,
    float swingAmount)
{
    const float swing = std::isfinite(swingAmount) ? std::clamp(swingAmount, 0.0f, 0.60f) : 0.0f;
    const float normVel = std::isfinite(normalVelocity) ? std::clamp(normalVelocity, 0.0f, 1.0f) : 0.70f;
    const float accVel = std::isfinite(accentVelocity) ? std::clamp(accentVelocity, 0.0f, 1.0f) : 0.96f;
    const auto swingTicks = static_cast<engine::Tick>(
        std::lround(static_cast<double>(swing) * 0.45 * static_cast<double>(engine::ticksPerStep)));

    std::vector<engine::MidiNoteEvent> notes;
    notes.reserve(drumSeqLanes * seqSteps / 2);

    for (int lane = 0; lane < drumSeqLanes; ++lane)
    {
        const int midiNote = std::clamp(laneNotes[static_cast<std::size_t>(lane)], 0, 127);
        const auto& row = steps[static_cast<std::size_t>(lane)];
        for (int step = 0; step < seqSteps; ++step)
        {
            const std::uint8_t cell = row[static_cast<std::size_t>(step)];
            if (cell == 0)
                continue;

            engine::Tick start = step * engine::ticksPerStep;
            if ((step & 1) != 0)
                start += swingTicks;
            start = std::clamp(start, 0, engine::ticksPerBar - 1);

            engine::MidiNoteEvent ev;
            ev.noteNumber = midiNote;
            ev.start = start;
            ev.duration = engine::ticksPerStep;
            ev.velocity = cell >= 2 ? accVel : normVel;
            if (const auto* key = findDrumKey(midiNote))
                ev.pan = key->defaultPan;
            notes.push_back(ev);
        }
    }

    std::sort(notes.begin(), notes.end(), [](const engine::MidiNoteEvent& a, const engine::MidiNoteEvent& b)
    {
        if (a.start != b.start)
            return a.start < b.start;
        return a.noteNumber < b.noteNumber;
    });

    return notes;
}

std::vector<engine::MidiNoteEvent> sub808PatternToMidiNotes(
    const std::array<Sub808Step, seqSteps>& steps,
    float velocity,
    int baseDurationSteps)
{
    const float vel = std::isfinite(velocity) ? std::clamp(velocity, 0.0f, 1.0f) : 0.92f;
    std::array<int, seqSteps> activeIndices {};
    int activeCount = 0;
    for (int s = 0; s < seqSteps; ++s)
    {
        if (steps[static_cast<std::size_t>(s)].active)
            activeIndices[static_cast<std::size_t>(activeCount++)] = s;
    }

    std::vector<engine::MidiNoteEvent> notes;
    notes.reserve(static_cast<std::size_t>(activeCount));

    for (int i = 0; i < activeCount; ++i)
    {
        const int s = activeIndices[static_cast<std::size_t>(i)];
        const auto& step = steps[static_cast<std::size_t>(s)];
        const engine::Tick start = s * engine::ticksPerStep;
        engine::Tick duration = engine::ticksPerStep;

        if (baseDurationSteps <= 0)
        {
            const engine::Tick endTick = (i + 1 < activeCount)
                ? activeIndices[static_cast<std::size_t>(i + 1)] * engine::ticksPerStep
                : engine::ticksPerBar;
            duration = std::max<engine::Tick>(1, endTick - start);
        }
        else
        {
            const engine::Tick requested = static_cast<engine::Tick>(baseDurationSteps) * engine::ticksPerStep;
            duration = std::max<engine::Tick>(1, std::min(requested, engine::ticksPerBar - start));
        }

        engine::MidiNoteEvent ev;
        ev.noteNumber = std::clamp(static_cast<int>(step.midiNote), 0, 127);
        ev.start = start;
        ev.duration = duration;
        ev.velocity = vel;
        ev.flags = step.slide ? static_cast<std::uint16_t>(engine::NoteFlags::slide) : std::uint16_t { 0 };
        notes.push_back(ev);
    }

    return notes;
}
} // namespace musika::octaform
