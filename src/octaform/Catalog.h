// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/Pattern.h"
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace musika::octaform
{
inline constexpr int gmFamilyCount = 16;
inline constexpr int gmPerFamilyCount = 8;
inline constexpr int gmProgramCount = 128;
inline constexpr int drumKitCount = 8;
inline constexpr int sub808PresetCount = 12;
inline constexpr int totalPresetCount = gmProgramCount + drumKitCount + sub808PresetCount; // 148

inline constexpr int gm47MinNote = 35;
inline constexpr int gm47MaxNote = 81;
inline constexpr int gm47Count = gm47MaxNote - gm47MinNote + 1; // 47
inline constexpr int drumCorePadCount = 12;
inline constexpr int drumSeqLanes = 6;
inline constexpr int seqSteps = 16;
inline constexpr int drumPatternCount = 6;
inline constexpr int sub808PatternCount = 4;
inline constexpr int macroCount = 8;
inline constexpr int chokeGroupCount = 4; // 1=Hats, 2=Whistle, 3=Guiro, 4=Cuica

enum class PresetType : std::uint8_t
{
    melodic = 0,
    drum    = 1,
    sub808  = 2
};

enum class SynthModel : std::uint8_t
{
    fletcherPiano = 0,
    modalIdiophone,
    drawbarOrgan,
    thiranWaveguide,
    waveguideBass,
    helmholtzBowed,
    multiVoiceEnsemble,
    lipReedBrass,
    conicalReed,
    airJetPipe,
    analogFmLead,
    evolvingPad,
    spectralFx,
    worldWaveguide,
    tunedMembraneBar,
    proceduralSfx,
    besselDrum,
    bridgedT808
};

enum class DrumCategory : std::uint8_t
{
    kickSnare = 0,
    cymbal    = 1,
    tom       = 2,
    latin     = 3,
    aux       = 4
};

enum class DrumKitStyle : std::uint8_t
{
    acoustic = 0,
    room,
    power,
    electro,
    analog808,
    jazz,
    brush,
    orch
};

enum class SatMode : std::uint8_t
{
    clean = 0,
    tape  = 1,
    tube  = 2,
    clip  = 3,
    fold  = 4
};

// GM1 Ch.10 choke groups:
// 1 = Hats (notes 42, 44, 46)
// 2 = Whistle (notes 71, 72)
// 3 = Guiro (notes 73, 74)
// 4 = Cuica (notes 78, 79)
enum class ChokeGroup : std::uint8_t
{
    none    = 0,
    hats    = 1,
    whistle = 2,
    guiro   = 3,
    cuica   = 4
};

struct GmFamilyInfo
{
    int index {};
    const char* name {};
    const char* modelName {};
    SynthModel model { SynthModel::fletcherPiano };
    const char* excitation {};
    const char* resonator {};
    const char* harmonics {};
    std::array<const char*, macroCount> macroLabels {};
};

struct GmProgramInfo
{
    int program {};     // 1-based GM1 program number (1..128)
    int wire {};        // 0-based MIDI wire byte (0..127)
    int familyIndex {}; // 0..15
    const char* name {};
    SynthModel model { SynthModel::fletcherPiano };
};

struct DrumKitInfo
{
    int index {};        // 0..7
    const char* id {};
    const char* name {};
    DrumKitStyle style { DrumKitStyle::acoustic };
    float pitchSemi {};  // semitones (-12..+12)
    float decayScale {}; // multiplier (0.25..3.0)
    float roomMix {};    // wet mix (0.0..0.8)
    float wireLevel {};  // snare wire multiplier (0.0..2.0)
    std::array<const char*, macroCount> macroLabels {};
};

struct DrumKeyInfo
{
    int note {};         // GM1 Ch.10 MIDI note (35..81)
    const char* name {};
    DrumCategory category { DrumCategory::aux };
    ChokeGroup chokeGroup { ChokeGroup::none };
    const char* description {};
    float defaultPan {}; // -1.0 (left) .. +1.0 (right)
};

struct CorePadInfo
{
    int note {};
    const char* name {};
    const char* sublabel {};
};

struct Sub808PresetInfo
{
    int index {};         // 0..11
    const char* id {};
    const char* name {};
    float pitchDropSt {}; // 0..36 semitones
    float punchMs {};     // 8..60 ms pitch envelope time
    float click {};       // 0..1 transient click level
    float decaySec {};    // 0.3..2.5 seconds
    float drive {};       // 0..1 saturation drive
    float toneHz {};      // 240..3200 Hz low-pass cutoff
    float glideMs {};     // 10..180 ms slide/portamento time
    float fmGrit {};      // 0..0.6 FM modulation index
    SatMode satMode { SatMode::clean };
};

struct PresetEntry
{
    int globalIndex {};   // 0..127 melodic, 128..135 drum kits, 136..147 808 subs
    PresetType type { PresetType::melodic };
    int program {};       // 1..128 for melodic, 0 otherwise
    int wire {};          // 0..127 for melodic, 0 otherwise
    int typeIndex {};     // 0..127 melodic, 0..7 drum kit, 0..11 808 sub
    int familyIndex {};   // 0..15 for melodic, -1 otherwise
    const char* id {};
    const char* name {};
    const char* familyName {};
    const char* modelName {};
    std::array<const char*, macroCount> macroLabels {};
};

struct DrumSeqLaneInfo
{
    int note {};
    const char* label {};
};

struct DrumPatternInfo
{
    int index {};
    const char* id {};
    const char* name {};
    double defaultBpm { 110.0 };
    float defaultSwing { 0.0f }; // 0.0..0.60
    // Cell value: 0 = off, 1 = normal hit, 2 = accent hit
    std::array<std::array<std::uint8_t, seqSteps>, drumSeqLanes> steps {};
};

struct Sub808Step
{
    bool active {};
    std::uint8_t midiNote { 29 };
    bool slide {};
};

struct Sub808PatternInfo
{
    int index {};
    const char* id {};
    const char* name {};
    double defaultBpm { 140.0 };
    std::array<Sub808Step, seqSteps> steps {};
};

// ============================================================================
// Canonical Clean-Room Preset & Map Tables
// ============================================================================

inline constexpr std::array<const char*, macroCount> drumKitMacroLabels {
    "Kick Punch", "Snare Wire", "Hat Crisp", "Room Mic", "OH Width", "Tape Glue", "Kit Tune", "Tight"
};

inline constexpr std::array<const char*, macroCount> sub808MacroLabels {
    "Pitch Drop", "Punch Time", "Click", "Decay Tail", "Drive", "Tone LPF", "Glide", "FM Grit"
};

inline constexpr std::array<GmFamilyInfo, gmFamilyCount> gmFamilies {{
    { 0,  "Piano", "Fletcher Piano", SynthModel::fletcherPiano,
      "Velocity-coupled nonlinear felt hammer strike + keybed thump",
      "32 stiff-string partials + spruce soundboard transfer",
      "Weinreich dual-decay & trichord unison beating",
      { "Brightness", "Hammer", "Detune", "Stereo", "Body", "Sustain", "Air", "Softness" } },
    { 1,  "Chromatic Percussion", "Modal Idiophone", SynthModel::modalIdiophone,
      "Hard/soft mallet impact transient",
      "Inharmonic bar/bell eigenfrequency resonator bank",
      "Strong upper modal overtones with rapid high-mode damping",
      { "Mallet", "Brightness", "Decay", "Shimmer", "Stereo", "Body", "Air", "Release" } },
    { 2,  "Organ", "9-Drawbar Additive", SynthModel::drawbarOrgan,
      "Key-click transient + continuous tonewheel drive",
      "9 harmonic drawbars + rotary speaker horn/rotor",
      "Phase-locked harmonic partials with rotary doppler modulation",
      { "Drawbar", "Click", "Rotary", "Drive", "Warmth", "Body", "Hall", "Release" } },
    { 3,  "Guitar", "Thiran Waveguide", SynthModel::thiranWaveguide,
      "Smoothed triangular pluck displacement at ratio beta",
      "Dual-polarization Thiran all-pass string + guitar body modes",
      "Natural pick-position comb notches & woody top resonance",
      { "Pick Bite", "Drive", "Tone", "Stereo", "Body", "Damping", "Air", "Release" } },
    { 4,  "Bass", "Waveguide / Sub", SynthModel::waveguideBass,
      "Finger/pick/slap transient impulse",
      "Low-tension Thiran string or resonant subtractive ladder",
      "Dense fundamental with controlled 2nd-5th harmonic warmth",
      { "Sub", "Punch", "Growl", "Filter", "Drive", "Mono", "Tail", "Tight" } },
    { 5,  "Strings", "Helmholtz 7-Band", SynthModel::helmholtzBowed,
      "Stick-slip bow friction + band-shaped rosin noise",
      "7-band measured wood-body modal bank (A0, B1-, B1+, Bridge Hill)",
      "Delayed natural wrist vibrato & warm spruce body formants",
      { "Bow Attack", "Expression", "Ensemble", "Warmth", "Vibrato", "Air", "Hall", "Release" } },
    { 6,  "Ensemble", "Multi-Voice Choir/Str", SynthModel::multiVoiceEnsemble,
      "Staggered multi-player bow or 5-formant vocal excitation",
      "Stereo ensemble spread + Concert Hall reverb",
      "Rich chorused micro-detuning & formant vowel shaping",
      { "Attack", "Expression", "Width", "Warmth", "Vibrato", "Air", "Hall", "Release" } },
    { 7,  "Brass", "Lip-Reed Brass", SynthModel::lipReedBrass,
      "Lip-reed pressure pulse with micro pitch-scoop",
      "Conical/cylindrical brass bore + bell radiation filter",
      "Velocity-driven brassy odd/even harmonic bloom",
      { "Blat", "Brightness", "Bite", "Stereo", "Warmth", "Sustain", "Hall", "Release" } },
    { 8,  "Reed", "Conical Reed", SynthModel::conicalReed,
      "Single/double cane reed vibration + breath noise",
      "Conical/cylindrical woodwind bore resonance",
      "Distinct odd-harmonic clarinet or warm sax formant profile",
      { "Breath", "Reed Bite", "Warmth", "Vibrato", "Body", "Air", "Hall", "Release" } },
    { 9,  "Pipe", "Air-Jet Pipe", SynthModel::airJetPipe,
      "Edge-tone air-jet chiff + breath turbulence",
      "Open/stopped cylindrical pipe resonator",
      "Pure fundamental with airy chiff transient & gentle vibrato",
      { "Breath", "Air", "Warmth", "Vibrato", "Width", "Chiff", "Hall", "Release" } },
    { 10, "Synth Lead", "Analog / FM Lead", SynthModel::analogFmLead,
      "Detuned saw/square/FM carrier oscillators",
      "24 dB resonant ladder filter",
      "Focused monophonic/polyphonic lead harmonic presence",
      { "Cutoff", "Reso", "Unison", "Wave", "Drift", "Bite", "Space", "Release" } },
    { 11, "Synth Pad", "Evolving Pad", SynthModel::evolvingPad,
      "Multi-voice detuned wavetable / analog bank",
      "Slowly sweeping low-pass filter + stereo hall",
      "Lush wide stereo texture with slow attack & long tail",
      { "Cutoff", "Reso", "Unison", "Morph", "Drift", "Air", "Space", "Release" } },
    { 12, "Synth Effects", "FM / Spectral FX", SynthModel::spectralFx,
      "Inharmonic FM operators & filtered noise",
      "Band-pass resonant sweeps & delay trails",
      "Cinematic metallic, atmospheric, and sci-fi textures",
      { "Motion", "Filter", "Detune", "Echo", "Color", "Bite", "Space", "Tail" } },
    { 13, "Ethnic", "World Waveguide", SynthModel::worldWaveguide,
      "Plucked bridge/plectrum or double-reed excitation",
      "Jawari nonlinear sitar bridge, banjo membrane, or wood body",
      "Authentic cultural micro-resonances & sympathetic buzz",
      { "Pluck", "Twang", "Body", "Stereo", "Buzz", "Sustain", "Room", "Release" } },
    { 14, "Percussive", "Tuned Membrane/Bar", SynthModel::tunedMembraneBar,
      "Mallet/stick strike impulse",
      "Tuned Bessel membrane or metallic bar modes",
      "Pitched percussive attack with fast harmonic decay",
      { "Transient", "Pitch", "Tone", "Stereo", "Body", "Decay", "Room", "Drive" } },
    { 15, "Sound Effects", "Procedural SFX", SynthModel::proceduralSfx,
      "Filtered noise bursts, FM rings & pitch sweeps",
      "Formant/band-pass acoustic environment filters",
      "Procedural foley & environmental soundscapes",
      { "Tone", "Filter", "Pitch", "Width", "Grit", "Decay", "Space", "Drive" } }
}};

inline constexpr std::array<GmProgramInfo, gmProgramCount> gmPrograms {{
    // 0: Piano (1-8)
    { 1,   0,  0, "Acoustic Grand Piano",     SynthModel::fletcherPiano },
    { 2,   1,  0, "Bright Acoustic Piano",    SynthModel::fletcherPiano },
    { 3,   2,  0, "Electric Grand Piano",     SynthModel::fletcherPiano },
    { 4,   3,  0, "Honky-tonk Piano",         SynthModel::fletcherPiano },
    { 5,   4,  0, "Electric Piano 1",         SynthModel::fletcherPiano },
    { 6,   5,  0, "Electric Piano 2",         SynthModel::fletcherPiano },
    { 7,   6,  0, "Harpsichord",              SynthModel::thiranWaveguide },
    { 8,   7,  0, "Clavi",                    SynthModel::thiranWaveguide },
    // 1: Chromatic Percussion (9-16)
    { 9,   8,  1, "Celesta",                  SynthModel::modalIdiophone },
    { 10,  9,  1, "Glockenspiel",             SynthModel::modalIdiophone },
    { 11,  10, 1, "Music Box",                SynthModel::modalIdiophone },
    { 12,  11, 1, "Vibraphone",               SynthModel::modalIdiophone },
    { 13,  12, 1, "Marimba",                  SynthModel::modalIdiophone },
    { 14,  13, 1, "Xylophone",                SynthModel::modalIdiophone },
    { 15,  14, 1, "Tubular Bells",            SynthModel::modalIdiophone },
    { 16,  15, 1, "Dulcimer",                 SynthModel::modalIdiophone },
    // 2: Organ (17-24)
    { 17,  16, 2, "Drawbar Organ",            SynthModel::drawbarOrgan },
    { 18,  17, 2, "Percussive Organ",         SynthModel::drawbarOrgan },
    { 19,  18, 2, "Rock Organ",               SynthModel::drawbarOrgan },
    { 20,  19, 2, "Church Organ",             SynthModel::drawbarOrgan },
    { 21,  20, 2, "Reed Organ",               SynthModel::drawbarOrgan },
    { 22,  21, 2, "Accordion",                SynthModel::drawbarOrgan },
    { 23,  22, 2, "Harmonica",                SynthModel::drawbarOrgan },
    { 24,  23, 2, "Tango Accordion",          SynthModel::drawbarOrgan },
    // 3: Guitar (25-32)
    { 25,  24, 3, "Acoustic Guitar (nylon)",  SynthModel::thiranWaveguide },
    { 26,  25, 3, "Acoustic Guitar (steel)",  SynthModel::thiranWaveguide },
    { 27,  26, 3, "Electric Guitar (jazz)",   SynthModel::thiranWaveguide },
    { 28,  27, 3, "Electric Guitar (clean)",  SynthModel::thiranWaveguide },
    { 29,  28, 3, "Electric Guitar (muted)",  SynthModel::thiranWaveguide },
    { 30,  29, 3, "Overdriven Guitar",        SynthModel::thiranWaveguide },
    { 31,  30, 3, "Distortion Guitar",        SynthModel::thiranWaveguide },
    { 32,  31, 3, "Guitar Harmonics",         SynthModel::thiranWaveguide },
    // 4: Bass (33-40)
    { 33,  32, 4, "Acoustic Bass",            SynthModel::thiranWaveguide },
    { 34,  33, 4, "Electric Bass (finger)",   SynthModel::waveguideBass },
    { 35,  34, 4, "Electric Bass (pick)",     SynthModel::waveguideBass },
    { 36,  35, 4, "Fretless Bass",            SynthModel::waveguideBass },
    { 37,  36, 4, "Slap Bass 1",              SynthModel::waveguideBass },
    { 38,  37, 4, "Slap Bass 2",              SynthModel::waveguideBass },
    { 39,  38, 4, "Synth Bass 1",             SynthModel::waveguideBass },
    { 40,  39, 4, "Synth Bass 2",             SynthModel::waveguideBass },
    // 5: Strings (41-48)
    { 41,  40, 5, "Violin",                   SynthModel::helmholtzBowed },
    { 42,  41, 5, "Viola",                    SynthModel::helmholtzBowed },
    { 43,  42, 5, "Cello",                    SynthModel::helmholtzBowed },
    { 44,  43, 5, "Contrabass",               SynthModel::helmholtzBowed },
    { 45,  44, 5, "Tremolo Strings",          SynthModel::helmholtzBowed },
    { 46,  45, 5, "Pizzicato Strings",        SynthModel::thiranWaveguide },
    { 47,  46, 5, "Orchestral Harp",          SynthModel::thiranWaveguide },
    { 48,  47, 5, "Timpani",                  SynthModel::modalIdiophone },
    // 6: Ensemble (49-56)
    { 49,  48, 6, "String Ensemble 1",        SynthModel::multiVoiceEnsemble },
    { 50,  49, 6, "String Ensemble 2",        SynthModel::multiVoiceEnsemble },
    { 51,  50, 6, "Synth Strings 1",          SynthModel::multiVoiceEnsemble },
    { 52,  51, 6, "Synth Strings 2",          SynthModel::multiVoiceEnsemble },
    { 53,  52, 6, "Choir Aahs",               SynthModel::multiVoiceEnsemble },
    { 54,  53, 6, "Voice Oohs",               SynthModel::multiVoiceEnsemble },
    { 55,  54, 6, "Synth Voice",              SynthModel::multiVoiceEnsemble },
    { 56,  55, 6, "Orchestra Hit",            SynthModel::multiVoiceEnsemble },
    // 7: Brass (57-64)
    { 57,  56, 7, "Trumpet",                  SynthModel::lipReedBrass },
    { 58,  57, 7, "Trombone",                 SynthModel::lipReedBrass },
    { 59,  58, 7, "Tuba",                     SynthModel::lipReedBrass },
    { 60,  59, 7, "Muted Trumpet",            SynthModel::lipReedBrass },
    { 61,  60, 7, "French Horn",              SynthModel::lipReedBrass },
    { 62,  61, 7, "Brass Section",            SynthModel::lipReedBrass },
    { 63,  62, 7, "Synth Brass 1",            SynthModel::lipReedBrass },
    { 64,  63, 7, "Synth Brass 2",            SynthModel::lipReedBrass },
    // 8: Reed (65-72)
    { 65,  64, 8, "Soprano Sax",              SynthModel::conicalReed },
    { 66,  65, 8, "Alto Sax",                 SynthModel::conicalReed },
    { 67,  66, 8, "Tenor Sax",                SynthModel::conicalReed },
    { 68,  67, 8, "Baritone Sax",             SynthModel::conicalReed },
    { 69,  68, 8, "Oboe",                     SynthModel::conicalReed },
    { 70,  69, 8, "English Horn",             SynthModel::conicalReed },
    { 71,  70, 8, "Bassoon",                  SynthModel::conicalReed },
    { 72,  71, 8, "Clarinet",                 SynthModel::conicalReed },
    // 9: Pipe (73-80)
    { 73,  72, 9, "Piccolo",                  SynthModel::airJetPipe },
    { 74,  73, 9, "Flute",                    SynthModel::airJetPipe },
    { 75,  74, 9, "Recorder",                 SynthModel::airJetPipe },
    { 76,  75, 9, "Pan Flute",                SynthModel::airJetPipe },
    { 77,  76, 9, "Blown Bottle",             SynthModel::airJetPipe },
    { 78,  77, 9, "Shakuhachi",               SynthModel::airJetPipe },
    { 79,  78, 9, "Whistle",                  SynthModel::airJetPipe },
    { 80,  79, 9, "Ocarina",                  SynthModel::airJetPipe },
    // 10: Synth Lead (81-88)
    { 81,  80, 10, "Lead 1 (square)",         SynthModel::analogFmLead },
    { 82,  81, 10, "Lead 2 (sawtooth)",       SynthModel::analogFmLead },
    { 83,  82, 10, "Lead 3 (calliope)",       SynthModel::analogFmLead },
    { 84,  83, 10, "Lead 4 (chiff)",          SynthModel::analogFmLead },
    { 85,  84, 10, "Lead 5 (charang)",        SynthModel::analogFmLead },
    { 86,  85, 10, "Lead 6 (voice)",          SynthModel::analogFmLead },
    { 87,  86, 10, "Lead 7 (fifths)",         SynthModel::analogFmLead },
    { 88,  87, 10, "Lead 8 (bass+lead)",      SynthModel::analogFmLead },
    // 11: Synth Pad (89-96)
    { 89,  88, 11, "Pad 1 (new age)",         SynthModel::evolvingPad },
    { 90,  89, 11, "Pad 2 (warm)",            SynthModel::evolvingPad },
    { 91,  90, 11, "Pad 3 (polysynth)",       SynthModel::evolvingPad },
    { 92,  91, 11, "Pad 4 (choir)",           SynthModel::evolvingPad },
    { 93,  92, 11, "Pad 5 (bowed)",           SynthModel::evolvingPad },
    { 94,  93, 11, "Pad 6 (metallic)",        SynthModel::evolvingPad },
    { 95,  94, 11, "Pad 7 (halo)",            SynthModel::evolvingPad },
    { 96,  95, 11, "Pad 8 (sweep)",           SynthModel::evolvingPad },
    // 12: Synth Effects (97-104)
    { 97,  96,  12, "FX 1 (rain)",            SynthModel::spectralFx },
    { 98,  97,  12, "FX 2 (soundtrack)",      SynthModel::spectralFx },
    { 99,  98,  12, "FX 3 (crystal)",         SynthModel::spectralFx },
    { 100, 99,  12, "FX 4 (atmosphere)",      SynthModel::spectralFx },
    { 101, 100, 12, "FX 5 (brightness)",      SynthModel::spectralFx },
    { 102, 101, 12, "FX 6 (goblins)",         SynthModel::spectralFx },
    { 103, 102, 12, "FX 7 (echoes)",          SynthModel::spectralFx },
    { 104, 103, 12, "FX 8 (sci-fi)",          SynthModel::spectralFx },
    // 13: Ethnic (105-112)
    { 105, 104, 13, "Sitar",                  SynthModel::worldWaveguide },
    { 106, 105, 13, "Banjo",                  SynthModel::worldWaveguide },
    { 107, 106, 13, "Shamisen",               SynthModel::worldWaveguide },
    { 108, 107, 13, "Koto",                   SynthModel::worldWaveguide },
    { 109, 108, 13, "Kalimba",                SynthModel::modalIdiophone },
    { 110, 109, 13, "Bag pipe",               SynthModel::worldWaveguide },
    { 111, 110, 13, "Fiddle",                 SynthModel::helmholtzBowed },
    { 112, 111, 13, "Shanai",                 SynthModel::worldWaveguide },
    // 14: Percussive (113-120)
    { 113, 112, 14, "Tinkle Bell",            SynthModel::tunedMembraneBar },
    { 114, 113, 14, "Agogo",                  SynthModel::tunedMembraneBar },
    { 115, 114, 14, "Steel Drums",            SynthModel::tunedMembraneBar },
    { 116, 115, 14, "Woodblock",              SynthModel::tunedMembraneBar },
    { 117, 116, 14, "Taiko Drum",             SynthModel::tunedMembraneBar },
    { 118, 117, 14, "Melodic Tom",            SynthModel::tunedMembraneBar },
    { 119, 118, 14, "Synth Drum",             SynthModel::tunedMembraneBar },
    { 120, 119, 14, "Reverse Cymbal",         SynthModel::tunedMembraneBar },
    // 15: Sound Effects (121-128)
    { 121, 120, 15, "Guitar Fret Noise",      SynthModel::proceduralSfx },
    { 122, 121, 15, "Breath Noise",           SynthModel::proceduralSfx },
    { 123, 122, 15, "Seashore",               SynthModel::proceduralSfx },
    { 124, 123, 15, "Bird Tweet",             SynthModel::proceduralSfx },
    { 125, 124, 15, "Telephone Ring",         SynthModel::proceduralSfx },
    { 126, 125, 15, "Helicopter",             SynthModel::proceduralSfx },
    { 127, 126, 15, "Applause",               SynthModel::proceduralSfx },
    { 128, 127, 15, "Gunshot",                SynthModel::proceduralSfx }
}};

inline constexpr std::array<DrumKitInfo, drumKitCount> drumKits {{
    { 0, "kit-1", "Standard",   DrumKitStyle::acoustic,  0.0f,  1.00f, 0.28f, 1.00f, drumKitMacroLabels },
    { 1, "kit-2", "Room",       DrumKitStyle::room,     -0.5f,  1.18f, 0.54f, 1.12f, drumKitMacroLabels },
    { 2, "kit-3", "Power",      DrumKitStyle::power,    -1.5f,  1.14f, 0.42f, 1.25f, drumKitMacroLabels },
    { 3, "kit-4", "Electronic", DrumKitStyle::electro,   1.0f,  0.82f, 0.12f, 0.85f, drumKitMacroLabels },
    { 4, "kit-5", "Analog 808", DrumKitStyle::analog808,-2.5f,  1.48f, 0.10f, 0.75f, drumKitMacroLabels },
    { 5, "kit-6", "Jazz",       DrumKitStyle::jazz,      2.2f,  0.94f, 0.32f, 0.88f, drumKitMacroLabels },
    { 6, "kit-7", "Brush",      DrumKitStyle::brush,     0.8f,  0.92f, 0.36f, 1.35f, drumKitMacroLabels },
    { 7, "kit-8", "Orchestra",  DrumKitStyle::orch,     -2.2f,  1.68f, 0.62f, 0.95f, drumKitMacroLabels }
}};

inline constexpr std::array<CorePadInfo, drumCorePadCount> coreDrumPads {{
    { 36, "Kick",       "Bessel Batter" },
    { 38, "Snare",      "3.5ms Wires"   },
    { 37, "Side Stick", "Wood Rim"      },
    { 39, "Hand Clap",  "5-Flam"        },
    { 42, "Closed Hat", "B20 CH1"       },
    { 44, "Pedal Hat",  "B20 CH1"       },
    { 46, "Open Hat",   "B20 CH1"       },
    { 41, "Low Tom",    "Bessel"        },
    { 45, "Mid Tom",    "Bessel"        },
    { 50, "High Tom",   "Bessel"        },
    { 49, "Crash",      "B20 Swell"     },
    { 51, "Ride",       "B20 Ping"      }
}};

// Complete 47-key GM1 Ch.10 Percussion Map (MIDI notes 35..81)
inline constexpr std::array<DrumKeyInfo, gm47Count> gm47DrumMap {{
    { 35, "Acoustic Bass Drum", DrumCategory::kickSnare, ChokeGroup::none,    "Bessel Membrane + Felt Beater",  0.00f },
    { 36, "Bass Drum 1",        DrumCategory::kickSnare, ChokeGroup::none,    "Punchy Batter + Cavity",         0.00f },
    { 37, "Side Stick",         DrumCategory::kickSnare, ChokeGroup::none,    "Hollow Wood Rim Knock",          0.00f },
    { 38, "Acoustic Snare",     DrumCategory::kickSnare, ChokeGroup::none,    "Bessel Shell + 3.5ms Wires",     0.00f },
    { 39, "Hand Clap",          DrumCategory::kickSnare, ChokeGroup::none,    "5-Flam Palm Cavity",             0.00f },
    { 40, "Electric Snare",     DrumCategory::kickSnare, ChokeGroup::none,    "Rimshot + Snare Wires",          0.00f },
    { 41, "Low Floor Tom",      DrumCategory::tom,       ChokeGroup::none,    "Bessel Membrane Droop",          0.58f },
    { 42, "Closed Hi-Hat",      DrumCategory::cymbal,    ChokeGroup::hats,    "B20 Bronze (CH1)",              -0.35f },
    { 43, "High Floor Tom",     DrumCategory::tom,       ChokeGroup::none,    "Bessel Membrane Droop",          0.38f },
    { 44, "Pedal Hi-Hat",       DrumCategory::cymbal,    ChokeGroup::hats,    "B20 Bronze Foot (CH1)",         -0.35f },
    { 45, "Low Tom",            DrumCategory::tom,       ChokeGroup::none,    "Bessel Membrane Droop",          0.15f },
    { 46, "Open Hi-Hat",        DrumCategory::cymbal,    ChokeGroup::hats,    "B20 Bronze Open (CH1)",         -0.35f },
    { 47, "Low-Mid Tom",        DrumCategory::tom,       ChokeGroup::none,    "Bessel Membrane Droop",         -0.10f },
    { 48, "Hi-Mid Tom",         DrumCategory::tom,       ChokeGroup::none,    "Bessel Membrane Droop",         -0.32f },
    { 49, "Crash Cymbal 1",     DrumCategory::cymbal,    ChokeGroup::none,    "22-Partial B20 Swell",          -0.48f },
    { 50, "High Tom",           DrumCategory::tom,       ChokeGroup::none,    "Bessel Membrane Droop",         -0.55f },
    { 51, "Ride Cymbal 1",      DrumCategory::cymbal,    ChokeGroup::none,    "B20 Bronze Tip Ping",            0.48f },
    { 52, "Chinese Cymbal",     DrumCategory::cymbal,    ChokeGroup::none,    "Trashy B20 Mid Modes",           0.00f },
    { 53, "Ride Bell",          DrumCategory::cymbal,    ChokeGroup::none,    "Bronze Bell Harmonics",          0.48f },
    { 54, "Tambourine",         DrumCategory::latin,     ChokeGroup::none,    "Stochastic Jingle Grains",       0.00f },
    { 55, "Splash Cymbal",      DrumCategory::cymbal,    ChokeGroup::none,    "Fast B20 Bronze Splash",         0.00f },
    { 56, "Cowbell",            DrumCategory::latin,     ChokeGroup::none,    "Dual Square Metallic",           0.00f },
    { 57, "Crash Cymbal 2",     DrumCategory::cymbal,    ChokeGroup::none,    "Bright B20 Bronze Crash",        0.42f },
    { 58, "Vibraslap",          DrumCategory::aux,       ChokeGroup::none,    "Rattling Wood Cavity",           0.00f },
    { 59, "Ride Cymbal 2",      DrumCategory::cymbal,    ChokeGroup::none,    "Warm B20 Ride Wash",             0.00f },
    { 60, "Hi Bongo",           DrumCategory::latin,     ChokeGroup::none,    "Tight Hand Membrane",            0.00f },
    { 61, "Low Bongo",          DrumCategory::latin,     ChokeGroup::none,    "Warm Hand Membrane",             0.00f },
    { 62, "Mute Hi Conga",      DrumCategory::latin,     ChokeGroup::none,    "Damped Conga Slap",              0.00f },
    { 63, "Open Hi Conga",      DrumCategory::latin,     ChokeGroup::none,    "Resonant Conga Shell",           0.00f },
    { 64, "Low Conga",          DrumCategory::latin,     ChokeGroup::none,    "Deep Conga Cavity",              0.00f },
    { 65, "High Timbale",       DrumCategory::latin,     ChokeGroup::none,    "Metallic Rim Timbale",           0.00f },
    { 66, "Low Timbale",        DrumCategory::latin,     ChokeGroup::none,    "Resonant Timbale Shell",         0.00f },
    { 67, "High Agogo",         DrumCategory::latin,     ChokeGroup::none,    "Metallic Bell Modes",            0.00f },
    { 68, "Low Agogo",          DrumCategory::latin,     ChokeGroup::none,    "Low Bell Modes",                 0.00f },
    { 69, "Cabasa",             DrumCategory::latin,     ChokeGroup::none,    "Stochastic Bead Scrape",         0.00f },
    { 70, "Maracas",            DrumCategory::latin,     ChokeGroup::none,    "Stochastic Bead Shake",          0.00f },
    { 71, "Short Whistle",      DrumCategory::aux,       ChokeGroup::whistle, "Pea Whistle FM (CH2)",           0.00f },
    { 72, "Long Whistle",       DrumCategory::aux,       ChokeGroup::whistle, "Pea Whistle FM (CH2)",           0.00f },
    { 73, "Short Guiro",        DrumCategory::latin,     ChokeGroup::guiro,   "Wood Notch Scrape (CH3)",        0.00f },
    { 74, "Long Guiro",         DrumCategory::latin,     ChokeGroup::guiro,   "Wood Notch Scrape (CH3)",        0.00f },
    { 75, "Claves",             DrumCategory::latin,     ChokeGroup::none,    "Euler-Bernoulli Woodbar",        0.00f },
    { 76, "Hi Wood Block",      DrumCategory::latin,     ChokeGroup::none,    "Euler-Bernoulli Woodbar",        0.00f },
    { 77, "Low Wood Block",     DrumCategory::latin,     ChokeGroup::none,    "Euler-Bernoulli Woodbar",        0.00f },
    { 78, "Mute Cuica",         DrumCategory::aux,       ChokeGroup::cuica,   "Friction Drum (CH4)",            0.00f },
    { 79, "Open Cuica",         DrumCategory::aux,       ChokeGroup::cuica,   "Friction Drum (CH4)",            0.00f },
    { 80, "Mute Triangle",      DrumCategory::aux,       ChokeGroup::none,    "Damped Steel Bar",               0.00f },
    { 81, "Open Triangle",      DrumCategory::aux,       ChokeGroup::none,    "Ring Steel Bar Modes",           0.00f }
}};

inline constexpr std::array<Sub808PresetInfo, sub808PresetCount> sub808Presets {{
    { 0,  "sub-1",  "OF-808 Classic Bridged-T", 18.0f, 26.0f, 0.22f, 1.25f, 0.18f,  950.0f,  35.0f, 0.00f, SatMode::clean },
    { 1,  "sub-2",  "Punchy Sub",               24.0f, 22.0f, 0.42f, 1.05f, 0.48f, 1450.0f,  25.0f, 0.06f, SatMode::tape  },
    { 2,  "sub-3",  "Short Thump",              28.0f, 18.0f, 0.55f, 0.58f, 0.52f, 1650.0f,  20.0f, 0.08f, SatMode::clip  },
    { 3,  "sub-4",  "Drill Glide",              20.0f, 24.0f, 0.30f, 1.45f, 0.44f, 1300.0f, 115.0f, 0.12f, SatMode::tube  },
    { 4,  "sub-5",  "Warm Sub",                 12.0f, 30.0f, 0.12f, 1.35f, 0.24f,  680.0f,  45.0f, 0.00f, SatMode::tape  },
    { 5,  "sub-6",  "Tube Overdrive",           19.0f, 24.0f, 0.34f, 1.15f, 0.68f, 1850.0f,  30.0f, 0.05f, SatMode::tube  },
    { 6,  "sub-7",  "Wavefold Fuzz",            22.0f, 20.0f, 0.38f, 1.10f, 0.78f, 2400.0f,  35.0f, 0.18f, SatMode::fold  },
    { 7,  "sub-8",  "Dark Boom",                16.0f, 32.0f, 0.18f, 1.65f, 0.32f,  520.0f,  40.0f, 0.02f, SatMode::tape  },
    { 8,  "sub-9",  "West Coast Slap",          30.0f, 16.0f, 0.62f, 0.72f, 0.45f, 1700.0f,  20.0f, 0.04f, SatMode::clip  },
    { 9,  "sub-10", "Metallic FM Grit",         21.0f, 22.0f, 0.40f, 1.08f, 0.56f, 2100.0f,  30.0f, 0.42f, SatMode::fold  },
    { 10, "sub-11", "Concert Long Sub",         10.0f, 36.0f, 0.08f, 2.10f, 0.12f,  480.0f,  55.0f, 0.00f, SatMode::clean },
    { 11, "sub-12", "Pure Sub Sine",             6.0f, 20.0f, 0.02f, 1.50f, 0.00f,  420.0f,  25.0f, 0.00f, SatMode::clean }
}};

inline constexpr std::array<DrumSeqLaneInfo, drumSeqLanes> drumSeqLanesInfo {{
    { 36, "Kick (36)"      },
    { 38, "Snare (38)"     },
    { 42, "Closed HH (42)" },
    { 46, "Open HH (46)"   },
    { 45, "Mid Tom (45)"   },
    { 39, "Clap (39)"      }
}};

constexpr std::array<int, drumSeqLanes> defaultDrumLaneNotes() noexcept
{
    return { drumSeqLanesInfo[0].note, drumSeqLanesInfo[1].note, drumSeqLanesInfo[2].note,
             drumSeqLanesInfo[3].note, drumSeqLanesInfo[4].note, drumSeqLanesInfo[5].note };
}

inline constexpr std::array<DrumPatternInfo, drumPatternCount> drumPatterns {{
    { 0, "rock", "Rock", 110.0, 0.12f, {{
        { 2,0,0,0,0,0,1,0,2,0,1,0,0,0,0,0 },
        { 0,0,0,0,2,0,0,0,0,0,0,0,2,0,0,1 },
        { 2,0,1,0,2,0,1,0,2,0,1,0,2,0,0,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 }
    }} },
    { 1, "jazz", "Jazz Swing", 132.0, 0.36f, {{
        { 2,0,0,0,0,0,0,0,1,0,0,0,0,0,1,0 },
        { 0,0,0,0,1,0,0,1,0,0,0,0,1,0,0,0 },
        { 2,0,0,1,2,0,1,0,2,0,0,1,2,0,1,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 }
    }} },
    { 2, "boombap", "Boom-Bap", 92.0, 0.22f, {{
        { 2,0,0,0,0,0,0,1,0,0,2,0,0,0,0,0 },
        { 0,0,0,0,2,0,0,0,0,0,0,0,2,0,0,0 },
        { 2,0,1,0,2,0,1,0,2,0,1,0,2,0,1,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
        { 0,0,0,0,1,0,0,0,0,0,0,0,1,0,0,0 }
    }} },
    { 3, "funk", "Funk", 106.0, 0.16f, {{
        { 2,0,0,1,0,0,0,0,0,0,2,0,0,0,0,0 },
        { 0,0,0,0,2,0,0,1,0,1,0,0,2,0,0,1 },
        { 2,1,1,1,2,1,1,1,2,1,1,1,2,1,0,1 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
        { 0,0,0,0,1,0,0,0,0,0,0,0,1,0,0,0 }
    }} },
    { 4, "trap808", "808 Trap", 140.0, 0.00f, {{
        { 2,0,0,0,0,0,2,0,0,0,2,0,0,0,0,0 },
        { 0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0 },
        { 2,1,1,1,2,1,2,1,2,1,1,1,2,1,0,1 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
        { 0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0 }
    }} },
    { 5, "brush", "Brush Ballad", 76.0, 0.18f, {{
        { 2,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0 },
        { 0,0,0,0,2,0,0,0,0,0,0,0,2,0,0,0 },
        { 1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
        { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 }
    }} }
}};

inline constexpr std::array<Sub808PatternInfo, sub808PatternCount> sub808Patterns {{
    { 0, "trap", "Trap", 140.0, {{
        { true,29,false },  { false,29,false }, { false,29,false }, { false,29,false },
        { false,29,false }, { false,29,false }, { true,29,false },  { false,29,false },
        { false,29,false }, { false,29,false }, { true,32,false },  { false,32,false },
        { false,32,false }, { true,41,true },   { false,29,false }, { false,29,false }
    }} },
    { 1, "drill", "Drill Slides", 144.0, {{
        { true,28,false },  { false,28,false }, { false,28,false }, { true,28,false },
        { false,28,false }, { false,28,false }, { true,40,true },   { false,40,false },
        { false,28,false }, { true,31,false },  { false,31,false }, { false,31,false },
        { true,35,true },   { false,35,false }, { true,43,true },   { false,28,false }
    }} },
    { 2, "boombap", "Boom-Bap Sub", 94.0, {{
        { true,31,false },  { false,31,false }, { false,31,false }, { false,31,false },
        { false,31,false }, { false,31,false }, { false,31,false }, { true,31,false },
        { false,31,false }, { false,31,false }, { true,34,false },  { false,34,false },
        { false,34,false }, { false,34,false }, { true,36,false },  { false,31,false }
    }} },
    { 3, "phonk", "Heavy Phonk", 136.0, {{
        { true,29,false },  { false,29,false }, { true,29,false },  { false,29,false },
        { false,29,false }, { true,34,false },  { false,34,false }, { false,34,false },
        { true,29,false },  { false,29,false }, { true,41,true },   { false,41,false },
        { false,29,false }, { true,36,false },  { false,36,false }, { true,32,false }
    }} }
}};

static_assert(gmFamilies.size() == gmFamilyCount);
static_assert(gmPrograms.size() == gmProgramCount);
static_assert(drumKits.size() == drumKitCount);
static_assert(coreDrumPads.size() == drumCorePadCount);
static_assert(gm47DrumMap.size() == gm47Count);
static_assert(sub808Presets.size() == sub808PresetCount);
static_assert(drumSeqLanesInfo.size() == drumSeqLanes);
static_assert(drumPatterns.size() == drumPatternCount);
static_assert(sub808Patterns.size() == sub808PatternCount);

// ============================================================================
// Catalog Lookup & Pure Conversion Contracts (implemented in Catalog.cpp)
// ============================================================================

const GmFamilyInfo& gmFamily(int familyIndex) noexcept;
const GmProgramInfo& gmProgram(int program1Based) noexcept;
const GmProgramInfo& gmProgramByWire(int wire0Based) noexcept;
const DrumKitInfo& drumKit(int kitIndex) noexcept;
const DrumKeyInfo* findDrumKey(int midiNote) noexcept;
ChokeGroup drumChokeGroup(int midiNote) noexcept;
const Sub808PresetInfo& sub808Preset(int index) noexcept;

std::span<const PresetEntry> allPresets() noexcept;
const PresetEntry& presetAt(int globalIndex) noexcept;
int findPresetById(std::string_view id) noexcept;
int presetIndexForMelodic(int program1Based) noexcept;
int presetIndexForDrumKit(int kitIndex) noexcept;
int presetIndexForSub808(int subIndex) noexcept;

const char* satModeName(SatMode mode) noexcept;
const char* synthModelName(SynthModel model) noexcept;
const char* pitchClassName(int midiNote) noexcept;

// Pure conversion helpers for "Send pattern to Piano Roll".
// drumPatternToMidiNotes:
//   - Maps each active cell (1=normalVelocity, 2=accentVelocity) in a 6x16 drum grid
//     to engine::MidiNoteEvent at start = step * engine::ticksPerStep (odd steps shifted
//     forward by round(swingAmount * 0.45 * engine::ticksPerStep), clamped to [0, ticksPerBar - 1]).
//   - Duration is engine::ticksPerStep. swingAmount is clamped to [0.0, 0.60].
std::vector<engine::MidiNoteEvent> drumPatternToMidiNotes(
    const std::array<std::array<std::uint8_t, seqSteps>, drumSeqLanes>& steps,
    std::array<int, drumSeqLanes> laneNotes = defaultDrumLaneNotes(),
    float normalVelocity = 0.70f,
    float accentVelocity = 0.96f,
    float swingAmount = 0.0f);

// sub808PatternToMidiNotes:
//   - Maps each active step in a 16-step 808 pattern to engine::MidiNoteEvent with
//     noteNumber = step.midiNote and start = step * engine::ticksPerStep.
//   - Sets engine::NoteFlags::slide on step.flags when step.slide is true.
//   - When baseDurationSteps <= 0, each note sustains until the next active step
//     (or end of bar); otherwise uses baseDurationSteps * engine::ticksPerStep
//     clamped to engine::ticksPerBar - start.
std::vector<engine::MidiNoteEvent> sub808PatternToMidiNotes(
    const std::array<Sub808Step, seqSteps>& steps,
    float velocity = 0.92f,
    int baseDurationSteps = 0);
} // namespace musika::octaform
