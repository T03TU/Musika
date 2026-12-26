# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 MusikaAudio

"""Deterministic Musika schema v13 generator for 'Midnight Ballroom'.

Produces ``samples/Midnight Ballroom.musika`` in Concert Ab Major at
168 BPM (100 bars, 960 PPQ) using 11 tuned OCTAFORM physical-modeling channels,
1 multi-target Coda Dynamics automation channel, a 15-bus big-band mixer with
Reeds/Brass submixes and a Ballroom Hall reverb return, and 5 labeled Playlist
lanes. Uses Python 3 standard library only.
"""

from __future__ import annotations

import json
import os
from pathlib import Path
from typing import Any

# ---------------------------------------------------------------------------
# Timing & Swing Constants (Musika engine: 960 PPQ, 4/4 = 3840 ticks/bar)
# ---------------------------------------------------------------------------
SCHEMA_VERSION = 13
BPM = 168.0
TICKS_PER_BEAT = 960
TICKS_PER_BAR = 4 * TICKS_PER_BEAT  # 3840
SWING_UPBEAT = 620  # ~64.6% classic medium-up big-band swing eighth
TRIPLET_STEP = 320  # Exact triplet subdivisions: 0, 320, 640

MAX_BUS_GAIN = 1.9054607
UNITY_BUS_NORM = round(1.0 / MAX_BUS_GAIN, 8)  # 0.52480746

# Channel IDs (1-based)
CH_CLARINET = 1
CH_ALTO = 2
CH_TENOR = 3
CH_BARI = 4
CH_LEAD_TPT = 5
CH_MUTED_TPT = 6
CH_TROMBONE = 7
CH_PIANO = 8
CH_GUITAR = 9
CH_BASS = 10
CH_DRUMS = 11
CH_AUTO_CODA = 12
ALL_CHANNEL_IDS = list(range(1, 13))

# GM47 Percussion notes (OCTAFORM Jazz Kit 5 / kit-6)
DR_KICK = 35        # Acoustic Bass Drum (feathered)
DR_KICK_PUNCH = 36  # Bass Drum 1 (accents)
DR_SIDESTICK = 37   # Side Stick (Coda whisper)
DR_SNARE = 38       # Acoustic Snare
DR_FLOOR_TOM = 41   # Low Floor Tom
DR_CLOSED_HH = 42   # Closed Hi-Hat
DR_PEDAL_HH = 44    # Pedal Hi-Hat (beats 2 & 4)
DR_LOW_TOM = 45     # Low Tom
DR_OPEN_HH = 46     # Open Hi-Hat
DR_MID_TOM = 47     # Low-Mid Tom
DR_CRASH1 = 49      # Crash Cymbal 1
DR_HI_TOM = 50      # High Tom
DR_RIDE = 51        # Ride Cymbal 1
DR_RIDE_BELL = 53   # Ride Bell
DR_CRASH2 = 57      # Crash Cymbal 2

# MIDI pitch helper for Concert Ab Major & chromatic jazz tones
_NOTE_OFFSETS = {
    "C": 0, "C#": 1, "Db": 1, "D": 2, "D#": 3, "Eb": 3,
    "E": 4, "Fb": 4, "F": 5, "F#": 6, "Gb": 6, "G": 7,
    "G#": 8, "Ab": 8, "A": 9, "A#": 10, "Bb": 10, "B": 11, "Cb": 11,
}


def midi(name: str) -> int:
    """Convert pitch name like 'Ab4', 'C5', 'Eb3' to MIDI note (C4=60)."""
    if len(name) >= 2 and name[1] in ("#", "b"):
        pc, oct_str = name[:2], name[2:]
    else:
        pc, oct_str = name[:1], name[1:]
    note = (int(oct_str) + 1) * 12 + _NOTE_OFFSETS[pc]
    assert 0 <= note <= 127, f"Out-of-range MIDI note: {name} -> {note}"
    return note


def swing_tick(bar: int, beat: int, upbeat: bool = False) -> int:
    """Return tick offset within a pattern for (0-based bar, 0-based beat, upbeat)."""
    return bar * TICKS_PER_BAR + beat * TICKS_PER_BEAT + (SWING_UPBEAT if upbeat else 0)


def slot_tick(bar: int, eighth_slot: int) -> int:
    """Return swung tick for 0-based eighth-note slot (0..7) within a 4/4 bar."""
    return swing_tick(bar, eighth_slot // 2, (eighth_slot % 2) == 1)


def triplet_tick(bar: int, beat: int, sub: int) -> int:
    """Return exact triplet tick (sub in 0, 1, 2 -> 0, 320, 640)."""
    return bar * TICKS_PER_BAR + beat * TICKS_PER_BEAT + sub * TRIPLET_STEP


# ---------------------------------------------------------------------------
# Pattern Builder Helper
# ---------------------------------------------------------------------------
class PatternBuilder:
    """Accumulates bounded, sorted MIDI notes per channel for one Musika pattern."""

    def __init__(self, pattern_id: int, name: str, bars: int) -> None:
        self.id = pattern_id
        self.name = name
        self.bars = bars
        self.length = bars * TICKS_PER_BAR
        self.notes: dict[int, list[dict[str, Any]]] = {cid: [] for cid in ALL_CHANNEL_IDS}

    def add(
        self,
        ch: int,
        pitch: int | str,
        start: int,
        duration: int,
        velocity: float,
    ) -> None:
        note_num = midi(pitch) if isinstance(pitch, str) else int(pitch)
        if start < 0 or start >= self.length:
            return
        dur = max(1, min(int(duration), self.length - start))
        vel = round(max(0.05, min(1.0, float(velocity))), 3)
        self.notes[ch].append({
            "noteNumber": note_num,
            "start": int(start),
            "duration": dur,
            "velocity": vel,
        })

    def add_chord(
        self,
        ch: int,
        pitches: list[int | str],
        start: int,
        duration: int,
        velocity: float,
    ) -> None:
        for p in pitches:
            self.add(ch, p, start, duration, velocity)

    def build(self) -> dict[str, Any]:
        mono_channels = {
            CH_CLARINET, CH_ALTO, CH_TENOR, CH_BARI,
            CH_LEAD_TPT, CH_MUTED_TPT, CH_TROMBONE, CH_BASS,
        }
        sequences = []
        for cid in ALL_CHANNEL_IDS:
            chan_notes = sorted(
                self.notes[cid],
                key=lambda n: (n["start"], n["noteNumber"]),
            )
            if cid in mono_channels:
                for i in range(len(chan_notes) - 1):
                    cur = chan_notes[i]
                    nxt = chan_notes[i + 1]
                    max_dur = nxt["start"] - cur["start"] - 25
                    if max_dur >= 1 and cur["duration"] > max_dur:
                        cur["duration"] = max_dur
            sequences.append({
                "channelId": cid,
                "steps": [],
                "notes": chan_notes,
            })
        return {
            "id": self.id,
            "name": self.name,
            "bars": self.bars,
            "sequences": sequences,
        }


# ---------------------------------------------------------------------------
# OCTAFORM Patch Builders (Exact Schema v13 Fields from Patch.cpp)
# ---------------------------------------------------------------------------
def _base_octaform_patch(
    *,
    mode: int = 0,
    program: int = 1,
    kit_index: int = 0,
    macros: list[float],
    vol_env: tuple[float, float, float, float, float],
    flt_env: tuple[float, float, float, float, float],
    fx_overrides: dict[str, Any],
    drum_overrides: dict[str, Any] | None = None,
    base_octave: int = 3,
) -> dict[str, Any]:
    drum = {
        "roomMix": 0.28,
        "overheadWidth": 0.75,
        "tapeGlue": 0.32,
        "kitPitchSemi": 0.0,
        "kitDecayScale": 1.0,
        "snareWire": 1.0,
    }
    if drum_overrides:
        drum.update(drum_overrides)

    fx = {
        "satEnabled": True,
        "satDrive": 0.14,
        "satToneHz": 12000.0,
        "chorusEnabled": False,
        "chorusRateHz": 0.8,
        "chorusMix": 0.0,
        "delayEnabled": False,
        "delayTimeSec": 0.28,
        "delayFeedback": 0.26,
        "delayMix": 0.0,
        "reverbEnabled": True,
        "reverbMix": 0.08,
        "limiterEnabled": True,
        "limiterThresholdDb": -4.0,
        "masterGain": 0.72,
    }
    fx.update(fx_overrides)

    return {
        "version": SCHEMA_VERSION,
        "mode": mode,
        "program": program,
        "kitIndex": kit_index,
        "subIndex": 0,
        "macros": [round(float(m), 4) for m in macros],
        "volEnv": {
            "attackSec": vol_env[0],
            "holdSec": vol_env[1],
            "decaySec": vol_env[2],
            "sustain": vol_env[3],
            "releaseSec": vol_env[4],
        },
        "fltEnv": {
            "attackSec": flt_env[0],
            "holdSec": flt_env[1],
            "decaySec": flt_env[2],
            "sustain": flt_env[3],
            "releaseSec": flt_env[4],
        },
        "cutout": {
            "enabled": True,
            "centerHz": 11000.0,
            "qFactor": 9.5,
        },
        "drum": drum,
        "sub808": {
            "pitchDropSt": 18.0,
            "punchMs": 26.0,
            "click": 0.22,
            "decaySec": 1.25,
            "drive": 0.18,
            "toneHz": 950.0,
            "glideMs": 35.0,
            "fmGrit": 0.0,
            "satMode": 0,
            "monoCut4ms": True,
            "subSafeXover90Hz": True,
        },
        "fx": fx,
        "sustainPedal": False,
        "baseOctave": base_octave,
    }


def _octaform_channel(
    ch_id: int,
    name: str,
    volume: float,
    pan: float,
    mixer_track: int,
    colour: int,
    icon: int,
    patch: dict[str, Any],
) -> dict[str, Any]:
    return {
        "id": ch_id,
        "file": "",
        "name": name,
        "muted": False,
        "volume": round(volume, 4),
        "pan": round(pan, 4),
        "mixerTrack": mixer_track,
        "colour": colour,
        "icon": icon,
        "instrument": {
            "kind": 10,  # ProcessorKind::octaform
            "name": "OCTAFORM",
            "description": "",
            "state": "",
            "amount": 0.5,
            "mix": 1.0,
            "bypass": False,
            "octaformPatch": patch,
        },
    }


def build_channels() -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    """Create all 12 channels (11 OCTAFORM + 1 Automation) and initializedControls."""
    reeds_target = {
        "domain": 3,       # AutomationDomain::bus
        "objectId": 12,    # Bus 12: Reeds Bus
        "slotIndex": -1,
        "paramIndex": 0,   # AutomationParam::busGain
        "auxIndex": -1,
        "displayName": "Mixer: Insert 12: Volume",
    }
    brass_target = {
        "domain": 3,       # AutomationDomain::bus
        "objectId": 13,    # Bus 13: Brass Bus
        "slotIndex": -1,
        "paramIndex": 0,   # AutomationParam::busGain
        "auxIndex": -1,
        "displayName": "Mixer: Insert 13: Volume",
    }

    channels = [
        # 1: Lead Clarinet (GM 72, conicalReed)
        _octaform_channel(
            CH_CLARINET, "Lead Clarinet", 0.74, 0.0, 1, 0xFFE5C07B, 18,
            _base_octaform_patch(
                program=72,
                macros=[0.46, 0.62, 0.58, 0.48, 0.56, 0.44, 0.42, 0.24],
                vol_env=(0.016, 0.012, 0.180, 0.78, 0.110),
                flt_env=(0.016, 0.012, 0.180, 0.62, 0.105),
                fx_overrides={"satDrive": 0.10, "reverbMix": 0.08, "masterGain": 0.70},
                base_octave=4,
            ),
        ),
        # 2: Alto Sax (GM 66, conicalReed)
        _octaform_channel(
            CH_ALTO, "Alto Sax", 0.78, 0.0, 2, 0xFFF6B95F, 18,
            _base_octaform_patch(
                program=66,
                macros=[0.50, 0.68, 0.60, 0.48, 0.58, 0.46, 0.42, 0.26],
                vol_env=(0.018, 0.015, 0.200, 0.80, 0.120),
                flt_env=(0.020, 0.015, 0.190, 0.64, 0.110),
                fx_overrides={"satDrive": 0.14, "reverbMix": 0.08, "masterGain": 0.74},
                base_octave=3,
            ),
        ),
        # 3: Tenor Sax (GM 67, conicalReed)
        _octaform_channel(
            CH_TENOR, "Tenor Sax", 0.80, 0.0, 3, 0xFFE59866, 18,
            _base_octaform_patch(
                program=67,
                macros=[0.56, 0.58, 0.66, 0.52, 0.62, 0.48, 0.44, 0.28],
                vol_env=(0.020, 0.018, 0.220, 0.80, 0.135),
                flt_env=(0.022, 0.018, 0.210, 0.60, 0.125),
                fx_overrides={"satDrive": 0.16, "reverbMix": 0.08, "masterGain": 0.74},
                base_octave=3,
            ),
        ),
        # 4: Baritone Sax (GM 68, conicalReed)
        _octaform_channel(
            CH_BARI, "Baritone Sax", 0.74, 0.0, 4, 0xFFD9A773, 18,
            _base_octaform_patch(
                program=68,
                macros=[0.48, 0.52, 0.68, 0.44, 0.64, 0.44, 0.40, 0.25],
                vol_env=(0.022, 0.018, 0.220, 0.78, 0.130),
                flt_env=(0.024, 0.018, 0.200, 0.56, 0.120),
                fx_overrides={"satDrive": 0.16, "reverbMix": 0.06, "masterGain": 0.72},
                base_octave=2,
            ),
        ),
        # 5: Lead Trumpet (GM 57, lipReedBrass)
        _octaform_channel(
            CH_LEAD_TPT, "Lead Trumpet", 0.76, 0.0, 5, 0xFFE06C75, 10,
            _base_octaform_patch(
                program=57,
                macros=[0.64, 0.74, 0.58, 0.50, 0.52, 0.70, 0.44, 0.28],
                vol_env=(0.018, 0.018, 0.200, 0.82, 0.125),
                flt_env=(0.022, 0.018, 0.200, 0.64, 0.120),
                fx_overrides={"satDrive": 0.18, "reverbMix": 0.08, "masterGain": 0.72},
                base_octave=3,
            ),
        ),
        # 6: Muted Trumpet (GM 60, lipReedBrass — resonant cup/Harmon mute Q=3.2)
        _octaform_channel(
            CH_MUTED_TPT, "Muted Trumpet", 0.76, 0.0, 6, 0xFFF07178, 10,
            _base_octaform_patch(
                program=60,
                macros=[0.54, 0.72, 0.62, 0.48, 0.50, 0.68, 0.42, 0.26],
                vol_env=(0.016, 0.015, 0.180, 0.78, 0.110),
                flt_env=(0.018, 0.015, 0.180, 0.62, 0.105),
                fx_overrides={"satDrive": 0.14, "reverbMix": 0.08, "masterGain": 0.72},
                base_octave=3,
            ),
        ),
        # 7: Trombone (GM 58, lipReedBrass)
        _octaform_channel(
            CH_TROMBONE, "Trombone", 0.74, 0.0, 7, 0xFFC678DD, 10,
            _base_octaform_patch(
                program=58,
                macros=[0.56, 0.60, 0.54, 0.50, 0.60, 0.68, 0.44, 0.30],
                vol_env=(0.024, 0.022, 0.240, 0.80, 0.150),
                flt_env=(0.028, 0.020, 0.220, 0.58, 0.140),
                fx_overrides={"satDrive": 0.16, "reverbMix": 0.08, "masterGain": 0.70},
                base_octave=3,
            ),
        ),
        # 8: Grand Piano (GM 1, fletcherPiano)
        _octaform_channel(
            CH_PIANO, "Grand Piano", 0.70, 0.0, 8, 0xFF5CB8E6, 1,
            _base_octaform_patch(
                program=1,
                macros=[0.72, 0.58, 0.28, 0.56, 0.50, 0.58, 0.40, 0.32],
                vol_env=(0.004, 0.030, 0.750, 0.22, 0.280),
                flt_env=(0.004, 0.015, 0.360, 0.46, 0.220),
                fx_overrides={"satDrive": 0.10, "reverbMix": 0.08, "masterGain": 0.70},
                base_octave=3,
            ),
        ),
        # 9: Jazz Guitar (GM 27, thiranWaveguide — Freddie Green short comping)
        _octaform_channel(
            CH_GUITAR, "Jazz Guitar", 0.68, 0.0, 9, 0xFF56C8A8, 8,
            _base_octaform_patch(
                program=27,
                macros=[0.58, 0.18, 0.56, 0.46, 0.58, 0.42, 0.32, 0.26],
                vol_env=(0.003, 0.015, 0.380, 0.14, 0.120),
                flt_env=(0.003, 0.010, 0.240, 0.38, 0.110),
                fx_overrides={"satDrive": 0.12, "reverbMix": 0.06, "masterGain": 0.68},
                base_octave=3,
            ),
        ),
        # 10: Upright Bass (GM 33, thiranWaveguide — tight dry acoustic pluck)
        _octaform_channel(
            CH_BASS, "Upright Bass", 0.82, 0.0, 10, 0xFF73D085, 7,
            _base_octaform_patch(
                program=33,
                macros=[0.74, 0.60, 0.40, 0.52, 0.38, 0.36, 0.50, 0.46],
                vol_env=(0.003, 0.020, 0.400, 0.44, 0.140),
                flt_env=(0.003, 0.010, 0.220, 0.36, 0.120),
                fx_overrides={
                    "satDrive": 0.20,
                    "reverbEnabled": False,
                    "reverbMix": 0.0,
                    "masterGain": 0.78,
                },
                base_octave=2,
            ),
        ),
        # 11: Jazz Drums (Kit 5 / kit-6 Jazz, besselDrum)
        _octaform_channel(
            CH_DRUMS, "Jazz Drums", 0.76, 0.0, 11, 0xFF9D86F2, 14,
            _base_octaform_patch(
                mode=1,
                program=1,
                kit_index=5,
                macros=[0.66, 0.44, 0.62, 0.30, 0.78, 0.22, 0.5917, 0.7491],
                vol_env=(0.002, 0.010, 0.400, 0.80, 0.250),
                flt_env=(0.002, 0.010, 0.300, 0.70, 0.200),
                drum_overrides={
                    "roomMix": 0.24,
                    "overheadWidth": 0.78,
                    "tapeGlue": 0.22,
                    "kitPitchSemi": 2.2,
                    "kitDecayScale": 0.94,
                    "snareWire": 0.88,
                },
                fx_overrides={"satDrive": 0.14, "reverbMix": 0.10, "masterGain": 0.74},
                base_octave=2,
            ),
        ),
        # 12: Coda Dynamics (Automation Clip — 1-to-N on Bus 12 Reeds + Bus 13 Brass)
        {
            "id": CH_AUTO_CODA,
            "file": "",
            "name": "Coda Dynamics",
            "muted": False,
            "volume": 0.8,
            "pan": 0.0,
            "mixerTrack": 0,
            "colour": 0xFF4EC9D6,
            "icon": 15,
            "instrument": {
                "kind": 9,  # ProcessorKind::automation
                "name": "Coda Dynamics",
                "description": "",
                "state": "",
                "amount": 0.5,
                "mix": 1.0,
                "bypass": False,
            },
            "automation": {
                "minRange": 0.0,
                "maxRange": 1.0,
                "timeMult": 1.0,
                "rootNote": 60,
                "lengthTicks": 20 * TICKS_PER_BAR,  # Bars 81..100 (76800 ticks)
                "loopStartTick": -1,
                "loopEndTick": -1,
                "colourArgb": 0xFF4EC9D6,
                "lfo": {
                    "enabled": False,
                    "mode": 0,
                    "speedBeats": 1.0,
                    "tension": 0.0,
                    "skew": 0.0,
                    "pulseWidth": 0.5,
                    "level": 0.4,
                },
                "nodes": [
                    # Song Bar 81 (local 0): unity -> quick drop to mp (False Ending 1)
                    {"tick": 0, "value": UNITY_BUS_NORM, "tension": 0.0, "curve": 0},
                    {"tick": 480, "value": 0.33, "tension": 0.0, "curve": 0},
                    {"tick": 3 * TICKS_PER_BAR + 1920, "value": 0.30, "tension": 0.0, "curve": 0},
                    # Song Bar 85 (local 4): dip to pp (False Ending 2)
                    {"tick": 4 * TICKS_PER_BAR, "value": 0.21, "tension": 0.0, "curve": 0},
                    {"tick": 7 * TICKS_PER_BAR + 1920, "value": 0.19, "tension": 0.0, "curve": 0},
                    # Song Bar 89 (local 8): dip to ppp (False Ending 3 whisper)
                    {"tick": 8 * TICKS_PER_BAR, "value": 0.12, "tension": 0.0, "curve": 0},
                    {"tick": 12 * TICKS_PER_BAR, "value": 0.10, "tension": 0.0, "curve": 0},
                    # Song Bar 93 (local 12..13): hold ppp through dead stop, snap to 0.57 for fff Finale!
                    {"tick": 12 * TICKS_PER_BAR + 2880, "value": 0.10, "tension": 0.0, "curve": 4},
                    {"tick": 13 * TICKS_PER_BAR - 240, "value": 0.57, "tension": 0.0, "curve": 0},
                    # Song Bars 94..100 (local 13..20): explosive fff Grand Finale (+0.7 dB)
                    {"tick": 20 * TICKS_PER_BAR, "value": 0.57, "tension": 0.0, "curve": 0},
                ],
                "targets": [
                    {"target": reeds_target, "formula": "Input", "smoothingMs": 10.0},
                    {"target": brass_target, "formula": "Input", "smoothingMs": 10.0},
                ],
            },
        },
    ]

    initialized_controls = [
        {"target": reeds_target, "normalizedValue": UNITY_BUS_NORM},
        {"target": brass_target, "normalizedValue": UNITY_BUS_NORM},
    ]
    return channels, initialized_controls


# ---------------------------------------------------------------------------
# 15-Bus Big-Band Mixer Architecture
# ---------------------------------------------------------------------------
def _eq_params(
    lf: float, lg: float, lq: float,
    mf: float, mg: float, mq: float,
    hf: float, hg: float, hq: float,
) -> dict[str, float]:
    return {
        "lowFrequency": lf, "lowGain": lg, "lowQ": lq,
        "midFrequency": mf, "midGain": mg, "midQ": mq,
        "highFrequency": hf, "highGain": hg, "highQ": hq,
    }


def _compressor_slot(
    threshold: float, ratio: float, attack: float, release: float,
    knee: float, makeup: float,
) -> dict[str, Any]:
    return {
        "kind": 3,  # ProcessorKind::compressor
        "name": "Compressor",
        "description": "",
        "state": "",
        "amount": 0.5,
        "mix": 1.0,
        "bypass": False,
        "parameters": {
            "threshold": threshold,
            "ratio": ratio,
            "attack": attack,
            "release": release,
            "knee": knee,
            "makeup": makeup,
        },
    }


def _reverb_slot(room: float, decay: float, pre_delay: float, damping: float, mix: float = 1.0) -> dict[str, Any]:
    return {
        "kind": 5,  # ProcessorKind::reverb
        "name": "Reverb",
        "description": "",
        "state": "",
        "amount": round(room / 100.0, 3),
        "mix": mix,
        "bypass": False,
        "parameters": {
            "room": room,
            "decay": decay,
            "preDelay": pre_delay,
            "damping": damping,
        },
    }


def _bus(
    name: str,
    gain: float,
    pan: float,
    sends: list[tuple[int, float]],
    *,
    stereo_width: float = 1.0,
    track_eq: dict[str, float] | None = None,
    effects: list[dict[str, Any]] | None = None,
    custom_name: bool = True,
) -> dict[str, Any]:
    obj: dict[str, Any] = {
        "gain": round(gain, 4),
        "pan": round(pan, 4),
        "muted": False,
        "sends": [{"destination": dst, "gain": round(g, 4)} for dst, g in sends],
        "effects": effects or [],
        "invertPolarity": False,
        "swapStereo": False,
        "circularPan": False,
        "bypassEffects": False,
        "stereoWidth": round(stereo_width, 4),
        "name": name,
        "customName": custom_name,
    }
    if track_eq is not None:
        obj["trackEQ"] = track_eq
    return obj


def build_buses() -> list[dict[str, Any]]:
    """Build strictly acyclic 15-bus big-band mixer (Bus 0 Master .. Bus 14 Ballroom Hall)."""
    return [
        # 0: Master — gentle glue compressor + warm subtle Track EQ
        _bus(
            "Master", 0.92, 0.0, [],
            track_eq=_eq_params(90.0, 0.6, 0.75, 1800.0, 0.0, 1.0, 10000.0, 0.5, 0.75),
            effects=[_compressor_slot(-14.0, 2.2, 12.0, 120.0, 8.0, 0.8)],
        ),
        # 1..4: Reeds Inserts -> Bus 12 (Reeds Bus) + Send to Bus 14 (Ballroom Hall)
        _bus("Lead Clarinet", 0.72, -0.18, [(12, 1.0), (14, 0.24)]),
        _bus("Alto Sax", 0.78, -0.35, [(12, 1.0), (14, 0.22)]),
        _bus("Tenor Sax", 0.80, 0.22, [(12, 1.0), (14, 0.24)]),
        _bus("Baritone Sax", 0.72, -0.50, [(12, 1.0), (14, 0.18)]),
        # 5..7: Brass Inserts -> Bus 13 (Brass Bus) + Send to Bus 14 (Ballroom Hall)
        _bus("Lead Trumpet", 0.74, 0.38, [(13, 1.0), (14, 0.26)]),
        _bus("Muted Trumpet", 0.76, 0.15, [(13, 1.0), (14, 0.28)]),
        _bus("Trombone", 0.72, -0.42, [(13, 1.0), (14, 0.25)]),
        # 8..11: Rhythm & Drums -> Bus 0 (Master) + Send to Bus 14 (Ballroom Hall)
        _bus("Grand Piano", 0.68, -0.28, [(0, 1.0), (14, 0.20)]),
        _bus("Jazz Guitar", 0.64, 0.32, [(0, 1.0), (14, 0.16)]),
        _bus("Upright Bass", 0.82, 0.0, [(0, 1.0), (14, 0.06)], stereo_width=0.60),
        _bus("Jazz Drums", 0.76, 0.0, [(0, 1.0), (14, 0.18)]),
        # 12: Reeds Bus -> Master (automated by Coda Dynamics, unity = 1.0)
        _bus(
            "Reeds Bus", 1.0, 0.0, [(0, 1.0)],
            track_eq=_eq_params(120.0, -2.5, 0.8, 2400.0, 1.2, 1.1, 7500.0, 0.8, 0.8),
        ),
        # 13: Brass Bus -> Master (automated by Coda Dynamics, unity = 1.0)
        _bus(
            "Brass Bus", 1.0, 0.0, [(0, 1.0)],
            track_eq=_eq_params(150.0, -3.0, 0.8, 3200.0, 1.5, 1.1, 9000.0, 0.5, 0.8),
            effects=[_compressor_slot(-16.0, 2.5, 10.0, 90.0, 6.0, 0.0)],
        ),
        # 14: Ballroom Hall (100% wet Reverb return + mud-clearing Track EQ) -> Master
        _bus(
            "Ballroom Hall", 0.70, 0.0, [(0, 1.0)],
            track_eq=_eq_params(200.0, -6.0, 0.8, 1000.0, 0.0, 1.0, 6500.0, -2.0, 0.8),
            effects=[_reverb_slot(68.0, 1.85, 22.0, 52.0, mix=1.0)],
        ),
    ]


# ---------------------------------------------------------------------------
# Musical Building Blocks (Ab Major Big-Band Swing Vocabularies)
# ---------------------------------------------------------------------------
def add_sax_hemiola_2bar(
    pb: PatternBuilder,
    start_bar: int,
    chord: str,
    *,
    vel_scale: float = 1.0,
    with_clarinet: bool = True,
    end_pickup: bool = False,
) -> None:
    """Write the iconic 2-bar 3-eighth-note hemiola arpeggio in 4-part reeds.

    chord == 'Ab6': Ab4-C5-Eb5 (I)
    chord == 'Db7': Ab4-Db5-F5 (IV)
    """
    if chord == "Ab6":
        # (Alto, Tenor, Bari) for the 3-note cycling arpeggio
        tri = [
            ("Ab4", "F4", "C4"),
            ("C5", "Ab4", "Eb4"),
            ("Eb5", "C5", "Ab4"),
        ]
        land_c = ("C5", "Ab4", "Eb4")
        land_ab = ("Ab4", "F4", "C4")
    elif chord == "Db7":
        tri = [
            ("Ab4", "F4", "Db4"),
            ("Db5", "Ab4", "F4"),
            ("F5", "B4", "Ab4"),  # B4 = Cb5 bluesy b7 in Db7
        ]
        land_c = ("Db5", "Ab4", "F4")
        land_ab = ("Ab4", "F4", "Db4")
    else:
        raise ValueError(f"Unsupported hemiola chord: {chord}")

    # 12 consecutive swung eighths across 1.5 bars = 4 repetitions of 3-note cell
    for idx in range(12):
        bar = start_bar + (idx // 8)
        slot = idx % 8
        t = slot_tick(bar, slot)
        # Duration fits neatly up to the next swung eighth without overlap
        next_t = slot_tick(start_bar + ((idx + 1) // 8), (idx + 1) % 8)
        dur = max(180, next_t - t - 45)
        pos = idx % 3
        accent = 1.06 if pos == 2 else (0.94 if pos == 0 else 0.98)
        v = min(0.96, 0.78 * accent * vel_scale)
        alto, tenor, bari = tri[pos]
        pb.add(CH_ALTO, alto, t, dur, v)
        pb.add(CH_TENOR, tenor, t, dur, v * 0.92)
        pb.add(CH_BARI, bari, t, dur, v * 0.88)
        if with_clarinet:
            pb.add(CH_CLARINET, midi(alto) + 12, t, dur, v * 0.86)

    # Bar+1 Beat 3 -> Beat 3& syncopated cadence landing
    t_c = swing_tick(start_bar + 1, 2, False)
    t_ab = swing_tick(start_bar + 1, 2, True)
    v_land = min(0.98, 0.84 * vel_scale)
    pb.add(CH_ALTO, land_c[0], t_c, 500, v_land * 0.90)
    pb.add(CH_TENOR, land_c[1], t_c, 500, v_land * 0.84)
    pb.add(CH_BARI, land_c[2], t_c, 500, v_land * 0.80)
    if with_clarinet:
        pb.add(CH_CLARINET, midi(land_c[0]) + 12, t_c, 500, v_land * 0.80)

    pb.add(CH_ALTO, land_ab[0], t_ab, 660, v_land)
    pb.add(CH_TENOR, land_ab[1], t_ab, 660, v_land * 0.92)
    pb.add(CH_BARI, land_ab[2], t_ab, 660, v_land * 0.88)
    if with_clarinet:
        pb.add(CH_CLARINET, midi(land_ab[0]) + 12, t_ab, 660, v_land * 0.88)

    if end_pickup:
        t_pu = swing_tick(start_bar + 1, 3, True)
        pb.add(CH_ALTO, "G4", t_pu, 280, v_land * 0.84)
        pb.add(CH_TENOR, "Eb4", t_pu, 280, v_land * 0.78)
        pb.add(CH_BARI, "Bb3", t_pu, 280, v_land * 0.74)
        if with_clarinet:
            pb.add(CH_CLARINET, midi("G4") + 12, t_pu, 280, v_land * 0.76)


def add_sax_turnaround_4bar(
    pb: PatternBuilder,
    start_bar: int,
    *,
    vel_scale: float = 1.0,
    with_clarinet: bool = True,
) -> None:
    """Bars 9..12 of the 12-bar blues (Eb7 -> Eb7 -> Ab6 -> Eb7 turnaround) in reeds."""
    # Bar 9-10 (Eb7): rising swing lick into syncopated blues release
    phrase_v = [
        # (bar_off, beat, up, dur, alto, tenor, bari, acc)
        (0, 0, False, 520, "Bb4", "G4", "Db4", 1.02),
        (0, 0, True, 280, "Db5", "Bb4", "Eb4", 0.92),
        (0, 1, False, 520, "Eb5", "Db5", "G4", 1.04),
        (0, 1, True, 280, "F5", "Db5", "Ab4", 0.98),
        (0, 2, False, 520, "Eb5", "Bb4", "G4", 1.00),
        (0, 2, True, 280, "Db5", "G4", "Eb4", 0.94),
        (0, 3, False, 520, "Bb4", "G4", "Db4", 0.96),
        (0, 3, True, 560, "G4", "Eb4", "Bb3", 1.04),
        # Bar 10 (Eb7 -> Ab): bluesy answer
        (1, 0, True, 300, "Bb4", "G4", "Db4", 0.94),
        (1, 1, False, 500, "Db5", "Bb4", "G4", 1.04),
        (1, 1, True, 280, "C5", "Ab4", "F4", 0.94),
        (1, 2, False, 500, "Bb4", "G4", "Db4", 0.98),
        (1, 2, True, 680, "G4", "Eb4", "Db4", 1.02),
        # Bar 11 (Ab6): triumphant resolution riff
        (2, 0, False, 500, "Ab4", "F4", "C4", 1.02),
        (2, 0, True, 280, "C5", "Ab4", "Eb4", 0.95),
        (2, 1, False, 500, "Eb5", "C5", "Ab4", 1.06),
        (2, 1, True, 280, "F5", "C5", "Ab4", 1.00),
        (2, 2, False, 500, "Eb5", "C5", "Ab4", 0.98),
        (2, 2, True, 640, "C5", "Ab4", "Eb4", 1.04),
        # Bar 12 (Ab6 -> Bbm7 -> Eb7): crisp turnaround punches
        (3, 0, False, 480, "Ab4", "F4", "C4", 1.00),
        (3, 1, True, 320, "Bb4", "F4", "Db4", 0.96),
        (3, 2, False, 460, "C5", "Ab4", "Eb4", 1.02),
        (3, 3, False, 460, "Db5", "G4", "Eb4", 1.04),
    ]
    for bo, beat, up, dur, a, tn, br, acc in phrase_v:
        t = swing_tick(start_bar + bo, beat, up)
        v = min(0.96, 0.78 * acc * vel_scale)
        pb.add(CH_ALTO, a, t, dur, v)
        pb.add(CH_TENOR, tn, t, dur, v * 0.92)
        pb.add(CH_BARI, br, t, dur, v * 0.88)
        if with_clarinet:
            pb.add(CH_CLARINET, midi(a) + 12, t, dur, v * 0.86)


def add_brass_stab(
    pb: PatternBuilder,
    tick: int,
    dur: int,
    tpt1: str,
    tpt2: str,
    tbn: str,
    vel: float,
) -> None:
    pb.add(CH_LEAD_TPT, tpt1, tick, dur, vel)
    pb.add(CH_MUTED_TPT, tpt2, tick, dur, vel * 0.90)
    pb.add(CH_TROMBONE, tbn, tick, dur, vel * 0.92)


def add_swing_drums_bar(
    pb: PatternBuilder,
    bar: int,
    *,
    vel_scale: float = 1.0,
    ride_note: int = DR_RIDE,
    kick_feathered: bool = True,
    crash_on_one: bool = False,
    snare_comp: str = "light",
    fill: str = "none",
) -> None:
    """Write 1 bar of classic 168 BPM big-band swing drums."""
    v = vel_scale

    if crash_on_one:
        pb.add(CH_DRUMS, DR_CRASH1, swing_tick(bar, 0), 480, min(0.95, 0.78 * v))

    # Ride cymbal swing pattern: 1, 2, 2&, 3, 4, 4&
    ride_beats = [
        (0, False, 0.68),
        (1, False, 0.74),
        (1, True, 0.58),
        (2, False, 0.66),
        (3, False, 0.74),
        (3, True, 0.60),
    ]
    for beat, up, rv in ride_beats:
        if fill != "none" and beat >= 2:
            continue
        pb.add(CH_DRUMS, ride_note, swing_tick(bar, beat, up), 260, min(0.95, rv * v))

    # Pedal hi-hat chick on beats 2 & 4 (0-indexed beats 1 & 3)
    pb.add(CH_DRUMS, DR_PEDAL_HH, swing_tick(bar, 1), 180, min(0.90, 0.66 * v))
    if fill == "none":
        pb.add(CH_DRUMS, DR_PEDAL_HH, swing_tick(bar, 3), 180, min(0.90, 0.68 * v))

    # Feathered acoustic bass drum on all 4 quarters
    if kick_feathered:
        for beat in range(4):
            if fill != "none" and beat >= 3:
                continue
            kv = 0.42 if beat in (0, 2) else 0.34
            pb.add(CH_DRUMS, DR_KICK, swing_tick(bar, beat), 240, min(0.88, kv * v))

    # Snare comping
    if fill == "none":
        if snare_comp == "light":
            if bar % 2 == 1:
                pb.add(CH_DRUMS, DR_SNARE, swing_tick(bar, 3, True), 200, min(0.82, 0.50 * v))
        elif snare_comp == "active":
            pb.add(CH_DRUMS, DR_SNARE, swing_tick(bar, 1, True), 180, min(0.84, 0.48 * v))
            if bar % 2 == 1:
                pb.add(CH_DRUMS, DR_SNARE, swing_tick(bar, 3, True), 200, min(0.88, 0.62 * v))
                pb.add(CH_DRUMS, DR_KICK_PUNCH, swing_tick(bar, 3, True), 220, min(0.86, 0.58 * v))
        elif snare_comp == "shout":
            pb.add(CH_DRUMS, DR_SNARE, swing_tick(bar, 1), 200, min(0.90, 0.64 * v))
            pb.add(CH_DRUMS, DR_SNARE, swing_tick(bar, 3), 200, min(0.92, 0.68 * v))
            pb.add(CH_DRUMS, DR_SNARE, swing_tick(bar, 3, True), 200, min(0.94, 0.72 * v))
            pb.add(CH_DRUMS, DR_KICK_PUNCH, swing_tick(bar, 0), 260, min(0.90, 0.66 * v))

    # Exact triplet fills (0, 320, 640 ticks per beat)
    if fill == "snare_triplet":
        for sub, sv in [(0, 0.62), (1, 0.56), (2, 0.68)]:
            pb.add(CH_DRUMS, DR_SNARE, triplet_tick(bar, 2, sub), 220, min(0.94, sv * v))
        pb.add(CH_DRUMS, DR_HI_TOM, triplet_tick(bar, 3, 0), 240, min(0.94, 0.72 * v))
        pb.add(CH_DRUMS, DR_MID_TOM, triplet_tick(bar, 3, 1), 240, min(0.94, 0.74 * v))
        pb.add(CH_DRUMS, DR_FLOOR_TOM, triplet_tick(bar, 3, 2), 260, min(0.96, 0.80 * v))
    elif fill == "big_tom_triplet":
        # Full 2-beat big-band swing triplet cascade
        seq = [
            (2, 0, DR_SNARE, 0.76), (2, 1, DR_SNARE, 0.68), (2, 2, DR_HI_TOM, 0.78),
            (3, 0, DR_MID_TOM, 0.80), (3, 1, DR_LOW_TOM, 0.82), (3, 2, DR_FLOOR_TOM, 0.88),
        ]
        for beat, sub, note, sv in seq:
            pb.add(CH_DRUMS, note, triplet_tick(bar, beat, sub), 240, min(0.96, sv * v))
        pb.add(CH_DRUMS, DR_KICK_PUNCH, swing_tick(bar, 2), 240, min(0.92, 0.72 * v))
        pb.add(CH_DRUMS, DR_KICK_PUNCH, swing_tick(bar, 3), 240, min(0.94, 0.76 * v))


def add_walking_bass_bar(pb: PatternBuilder, bar: int, notes: list[str], vel: float = 0.76) -> None:
    """Write 4 quarter-note walking upright bass notes with natural jazz phrasing."""
    for beat, p in enumerate(notes):
        accent = 1.04 if beat in (0, 2) else 0.95
        pb.add(CH_BASS, p, swing_tick(bar, beat), 780, min(0.95, vel * accent))


def add_freddie_green_bar(
    pb: PatternBuilder,
    bar: int,
    chord_pitches: list[str],
    vel: float = 0.62,
) -> None:
    """Write 4-to-the-bar dry staccato Freddie Green rhythm guitar chords."""
    for beat in range(4):
        accent = 1.08 if beat in (1, 3) else 0.92
        pb.add_chord(CH_GUITAR, chord_pitches, swing_tick(bar, beat), 280, min(0.90, vel * accent))


def add_piano_comp_bar(
    pb: PatternBuilder,
    bar: int,
    lh_shell: list[str],
    rh_voicing: list[str],
    vel: float = 0.64,
    pattern_style: str = "swing_a",
) -> None:
    """Write tasteful swing-era piano comping (stride root/shell + syncopated RH)."""
    if pattern_style == "swing_a":
        pb.add_chord(CH_PIANO, lh_shell, swing_tick(bar, 0), 420, vel * 0.90)
        pb.add_chord(CH_PIANO, rh_voicing, swing_tick(bar, 1), 360, vel * 0.96)
        pb.add_chord(CH_PIANO, rh_voicing, swing_tick(bar, 2, True), 520, vel * 1.02)
        pb.add_chord(CH_PIANO, lh_shell, swing_tick(bar, 3), 360, vel * 0.86)
    elif pattern_style == "swing_b":
        pb.add_chord(CH_PIANO, lh_shell, swing_tick(bar, 0), 440, vel * 0.92)
        pb.add_chord(CH_PIANO, rh_voicing, swing_tick(bar, 0, True), 340, vel * 0.94)
        pb.add_chord(CH_PIANO, rh_voicing, swing_tick(bar, 2), 420, vel * 0.98)
        pb.add_chord(CH_PIANO, rh_voicing, swing_tick(bar, 3, True), 320, vel * 0.92)
    elif pattern_style == "shout":
        for beat, up, dur, mult in [(0, False, 400, 1.02), (1, True, 340, 0.96), (2, False, 400, 1.00), (3, False, 380, 1.04)]:
            pb.add_chord(CH_PIANO, lh_shell, swing_tick(bar, beat, up), dur, vel * 0.92 * mult)
            pb.add_chord(CH_PIANO, rh_voicing, swing_tick(bar, beat, up), dur, vel * mult)


# Shared Jazz Chord Voicings in Ab Major
VOICINGS: dict[str, tuple[list[str], list[str], list[str]]] = {
    # chord: (guitar_3note, piano_lh, piano_rh)
    "Ab6": (["Ab3", "C4", "F4"], ["Ab2", "Eb3"], ["C4", "Eb4", "F4", "Ab4"]),
    "Ab7": (["Ab3", "C4", "Gb4"], ["Ab2", "Gb3"], ["C4", "Eb4", "Gb4", "Ab4"]),
    "Db7": (["Db4", "F4", "B4"], ["Db3", "Ab3"], ["F4", "Ab4", "B4", "Eb5"]),
    "Db6": (["Db4", "F4", "Bb4"], ["Db3", "Ab3"], ["F4", "Ab4", "Bb4", "Db5"]),
    "Eb7": (["G3", "Db4", "F4"], ["Eb3", "Bb3"], ["G4", "Bb4", "Db5", "F5"]),
    "Bb7": (["Ab3", "D4", "F4"], ["Bb2", "F3"], ["D4", "F4", "Ab4", "C5"]),
    "Bbm7": (["Ab3", "Db4", "F4"], ["Bb2", "F3"], ["Db4", "F4", "Ab4", "C5"]),
    "F7": (["A3", "Eb4", "G4"], ["F2", "C3"], ["A3", "C4", "Eb4", "G4"]),
    "C7": (["E3", "Bb3", "D4"], ["C3", "G3"], ["E4", "G4", "Bb4", "D5"]),
    "Fm7": (["Ab3", "C4", "Eb4"], ["F2", "C3"], ["Ab3", "C4", "Eb4", "G4"]),
    "Ab69": (["Ab3", "C4", "F4"], ["Ab2", "Eb3"], ["C4", "F4", "Bb4", "Eb5"]),
}

# Classic 12-Bar Blues Walking Basslines in Ab Major
WALKING_12BAR_A = [
    ["Ab2", "C3", "Eb3", "F3"],     # Bar 1: Ab6
    ["Ab2", "C3", "Eb3", "G3"],     # Bar 2: Ab6
    ["Ab2", "C3", "Eb3", "F3"],     # Bar 3: Ab6
    ["Ab2", "C3", "Eb3", "E3"],     # Bar 4: Ab7 -> Db7
    ["Db3", "F3", "Ab3", "Bb3"],    # Bar 5: Db7
    ["Db3", "F3", "Ab3", "G3"],     # Bar 6: Db7 -> Ab6
    ["Ab2", "C3", "Eb3", "F3"],     # Bar 7: Ab6
    ["Ab2", "C3", "D3", "Eb3"],     # Bar 8: Ab6 -> Eb7
    ["Eb3", "G3", "Bb3", "Db3"],    # Bar 9: Eb7
    ["Eb3", "G3", "Bb3", "G3"],     # Bar 10: Eb7
    ["Ab2", "C3", "F2", "A2"],      # Bar 11: Ab6 - F7
    ["Bb2", "Db3", "Eb3", "G3"],    # Bar 12: Bbm7 - Eb7
]

CHORDS_12BAR = [
    "Ab6", "Ab6", "Ab6", "Ab7",
    "Db7", "Db7", "Ab6", "Ab6",
    "Eb7", "Eb7", "Ab6", "Eb7",
]


# ---------------------------------------------------------------------------
# Modular Section Pattern Generators (22 Patterns, 100 Bars Total)
# ---------------------------------------------------------------------------
def build_patterns() -> list[dict[str, Any]]:
    patterns: list[dict[str, Any]] = []

    def new_pat(pid: int, name: str, bars: int) -> PatternBuilder:
        pb = PatternBuilder(pid, name, bars)
        patterns.append(pb)  # placeholder replaced on build
        return pb

    # --- 1. Intro - Sax Soli (4 bars, Lane 0 @ Bar 1) ---
    p1 = new_pat(1, "Intro - Sax Soli", 4)
    # Bars 1-2: Unaccompanied sax soli hemiola (Alto, Tenor, Bari)
    add_sax_hemiola_2bar(p1, 0, "Ab6", vel_scale=0.92, with_clarinet=False)
    # Bars 3-4: Clarinet joins +1 octave as rhythm enters!
    add_sax_hemiola_2bar(p1, 2, "Ab6", vel_scale=0.98, with_clarinet=True, end_pickup=True)

    # --- 2. Intro - Rhythm Pickup (4 bars, Lane 3 @ Bar 1) ---
    p2 = new_pat(2, "Intro - Rhythm Pickup", 4)
    # Bars 1-2 tacit; Bar 3-4 Upright Bass & Drums pick up cleanly
    add_walking_bass_bar(p2, 2, ["Ab2", "C3", "Eb3", "F3"], vel=0.72)
    add_walking_bass_bar(p2, 3, ["Ab2", "C3", "Eb3", "G3"], vel=0.78)
    add_freddie_green_bar(p2, 2, VOICINGS["Ab6"][0], vel=0.52)
    add_freddie_green_bar(p2, 3, VOICINGS["Ab6"][0], vel=0.58)
    add_swing_drums_bar(p2, 2, vel_scale=0.72, kick_feathered=False, snare_comp="none")
    add_swing_drums_bar(p2, 3, vel_scale=0.84, kick_feathered=True, fill="snare_triplet")

    # --- 3. Reeds - Head A1 (12 bars, Lane 0 @ Bar 5) ---
    p3 = new_pat(3, "Reeds - Head A1", 12)
    add_sax_hemiola_2bar(p3, 0, "Ab6", vel_scale=1.00, with_clarinet=True)
    add_sax_hemiola_2bar(p3, 2, "Ab6", vel_scale=1.02, with_clarinet=True)
    add_sax_hemiola_2bar(p3, 4, "Db7", vel_scale=1.02, with_clarinet=True)
    add_sax_hemiola_2bar(p3, 6, "Ab6", vel_scale=1.00, with_clarinet=True)
    add_sax_turnaround_4bar(p3, 8, vel_scale=1.02, with_clarinet=True)

    # --- 4. Brass - Head A1 Stabs (12 bars, Lane 1 @ Bar 5) ---
    p4 = new_pat(4, "Brass - Head A1 Stabs", 12)
    # Punchy call-and-response brass stabs answering the sax rests
    stabs_a1 = [
        # Bar 2 beat 4: Ab6 answer
        (1, 3, False, 300, "C5", "Ab4", "Eb4", 0.78),
        (1, 3, True, 300, "Eb5", "C5", "Ab4", 0.84),
        # Bar 4 beat 3& - 4: Ab7 push into IV
        (3, 3, False, 260, "Eb5", "C5", "Gb4", 0.80),
        (3, 3, True, 320, "F5", "Db5", "Ab4", 0.86),
        # Bar 6 beat 3& - 4: Db7 answer
        (5, 3, False, 280, "F5", "Db5", "Ab4", 0.80),
        (5, 3, True, 300, "Eb5", "B4", "Ab4", 0.84),
        # Bar 8 beat 3& - 4: Ab6 -> Eb7 kick
        (7, 3, False, 280, "C5", "Ab4", "Eb4", 0.80),
        (7, 3, True, 320, "Db5", "Bb4", "G4", 0.86),
        # Bar 10 beat 3& - 4: Eb7 punctuation
        (9, 3, False, 300, "F5", "Db5", "G4", 0.82),
        (9, 3, True, 300, "Eb5", "Bb4", "G4", 0.86),
        # Bar 12: Turnaround hits
        (11, 0, False, 420, "C5", "Ab4", "Eb4", 0.82),
        (11, 1, True, 300, "Db5", "Bb4", "F4", 0.82),
        (11, 2, False, 400, "Eb5", "C5", "Ab4", 0.86),
        (11, 3, False, 420, "F5", "Db5", "G4", 0.88),
    ]
    for bar, beat, up, dur, t1, t2, tb, v in stabs_a1:
        add_brass_stab(p4, swing_tick(bar, beat, up), dur, t1, t2, tb, v)

    # --- 5. Rhythm - 12-Bar Swing A (12 bars, Lane 3 @ Bar 5 & Bar 17) ---
    p5 = new_pat(5, "Rhythm - 12-Bar Swing A", 12)
    for b in range(12):
        gtr, plh, prh = VOICINGS[CHORDS_12BAR[b]]
        add_walking_bass_bar(p5, b, WALKING_12BAR_A[b], vel=0.78)
        add_freddie_green_bar(p5, b, gtr, vel=0.60)
        add_piano_comp_bar(p5, b, plh, prh, vel=0.62, pattern_style="swing_a" if b % 2 == 0 else "swing_b")
        add_swing_drums_bar(
            p5, b,
            vel_scale=0.84,
            crash_on_one=(b == 0),
            snare_comp="active" if b in (3, 7, 9) else "light",
            fill="snare_triplet" if b == 11 else "none",
        )

    # --- 6. Reeds - Head A2 (12 bars, Lane 0 @ Bar 17) ---
    p6 = new_pat(6, "Reeds - Head A2", 12)
    add_sax_hemiola_2bar(p6, 0, "Ab6", vel_scale=1.04, with_clarinet=True)
    add_sax_hemiola_2bar(p6, 2, "Ab6", vel_scale=1.05, with_clarinet=True)
    add_sax_hemiola_2bar(p6, 4, "Db7", vel_scale=1.06, with_clarinet=True)
    add_sax_hemiola_2bar(p6, 6, "Ab6", vel_scale=1.04, with_clarinet=True)
    add_sax_turnaround_4bar(p6, 8, vel_scale=1.06, with_clarinet=True)

    # --- 7. Brass - Head A2 Answers (12 bars, Lane 1 @ Bar 17) ---
    p7 = new_pat(7, "Brass - Head A2 Answers", 12)
    # Expanded harmonized call-and-response brass answers
    answers_a2 = [
        # Bar 2: crisp 3-note brass answer
        (1, 2, True, 260, "C5", "Ab4", "Eb4", 0.80),
        (1, 3, False, 300, "Eb5", "C5", "Ab4", 0.84),
        (1, 3, True, 320, "F5", "C5", "Ab4", 0.88),
        # Bar 3 beat 1 landing
        (2, 0, False, 480, "Eb5", "C5", "Ab4", 0.82),
        # Bar 4: bluesy Ab7 push
        (3, 2, True, 260, "Eb5", "C5", "Gb4", 0.82),
        (3, 3, False, 320, "Gb5", "Eb5", "C5", 0.86),
        (3, 3, True, 300, "F5", "Db5", "Ab4", 0.88),
        # Bar 6: Db7 brass shout figure
        (5, 2, False, 420, "F5", "Db5", "Ab4", 0.84),
        (5, 2, True, 260, "Ab5", "F5", "B4", 0.88),
        (5, 3, False, 320, "F5", "Db5", "Ab4", 0.84),
        (5, 3, True, 300, "Eb5", "C5", "Ab4", 0.86),
        # Bar 8: Ab6 syncopated tag
        (7, 2, True, 280, "C5", "Ab4", "Eb4", 0.82),
        (7, 3, False, 300, "Eb5", "C5", "Ab4", 0.86),
        (7, 3, True, 320, "G5", "Db5", "Bb4", 0.88),
        # Bar 9-10: Eb7 swinging brass counter-lick
        (8, 0, False, 520, "F5", "Db5", "G4", 0.84),
        (8, 2, True, 440, "Eb5", "Bb4", "G4", 0.82),
        (9, 1, False, 460, "Db5", "Bb4", "G4", 0.84),
        (9, 2, True, 320, "Eb5", "Bb4", "G4", 0.84),
        (9, 3, False, 420, "F5", "Db5", "G4", 0.88),
        # Bar 11-12: Full turnaround launch into Bridge
        (10, 0, False, 640, "Eb5", "C5", "Ab4", 0.88),
        (10, 2, True, 560, "C5", "Ab4", "F4", 0.84),
        (11, 0, False, 440, "Eb5", "C5", "Ab4", 0.86),
        (11, 1, True, 300, "F5", "Db5", "Bb4", 0.86),
        (11, 2, False, 420, "G5", "Eb5", "Bb4", 0.90),
        (11, 3, True, 320, "Eb5", "Bb4", "G4", 0.88),
    ]
    for bar, beat, up, dur, t1, t2, tb, v in answers_a2:
        add_brass_stab(p7, swing_tick(bar, beat, up), dur, t1, t2, tb, v)

    # --- 8 & 9. Bridge / Theme B (16 bars, Bars 29..44) ---
    # Two 8-bar contrasting swing phrases:
    # Phrase 1 (bars 0..7): Ab6 | Eb7 | Ab6 | Eb7 | Db6 | Bb7 | Eb7 | Eb7
    # Phrase 2 (bars 8..15): Ab6 | Eb7 | Ab6 | C7  | Fm7 | Bb7 | Eb7 | Ab6
    p8 = new_pat(8, "Reeds - Bridge Counterlines", 16)
    p9 = new_pat(9, "Brass - Bridge Theme B", 16)

    # Brass Theme B melody (harmonized 3-part brass)
    bridge_brass = [
        # Bars 0-1 (Ab6 -> Eb7)
        (0, 0, False, 760, "Eb5", "C5", "Ab4", 0.84),
        (0, 1, True, 300, "F5", "C5", "Ab4", 0.80),
        (0, 2, False, 640, "Eb5", "C5", "Ab4", 0.82),
        (0, 3, True, 520, "C5", "Ab4", "Eb4", 0.84),
        (1, 0, True, 480, "Db5", "Bb4", "G4", 0.82),
        (1, 1, True, 440, "Bb4", "G4", "Eb4", 0.80),
        (1, 2, False, 920, "G4", "Eb4", "Db4", 0.82),
        # Bars 2-3 (Ab6 -> Eb7)
        (2, 0, False, 760, "Eb5", "C5", "Ab4", 0.84),
        (2, 1, True, 300, "F5", "C5", "Ab4", 0.82),
        (2, 2, False, 640, "Ab5", "Eb5", "C5", 0.88),
        (2, 3, True, 520, "F5", "C5", "Ab4", 0.84),
        (3, 0, True, 500, "G5", "Db5", "Bb4", 0.86),
        (3, 2, False, 860, "Eb5", "Bb4", "G4", 0.84),
        # Bars 4-5 (Db6 -> Bb7)
        (4, 0, False, 760, "F5", "Db5", "Ab4", 0.86),
        (4, 1, True, 320, "Ab5", "F5", "Db5", 0.88),
        (4, 2, False, 640, "F5", "Db5", "Ab4", 0.84),
        (4, 3, True, 480, "Db5", "Bb4", "F4", 0.82),
        (5, 0, False, 760, "F5", "D5", "Ab4", 0.86),
        (5, 2, False, 680, "D5", "Ab4", "F4", 0.84),
        (5, 3, True, 440, "C5", "Ab4", "F4", 0.82),
        # Bars 6-7 (Eb7 turnaround)
        (6, 0, False, 1100, "Eb5", "Bb4", "G4", 0.86),
        (6, 2, True, 540, "Db5", "G4", "Eb4", 0.84),
        (7, 0, False, 520, "Bb4", "G4", "Db4", 0.82),
        (7, 1, True, 420, "Db5", "G4", "Eb4", 0.84),
        (7, 2, False, 680, "Eb5", "Bb4", "G4", 0.88),
        # Phrase 2: Bars 8-9 (Ab6 -> Eb7)
        (8, 0, False, 760, "Eb5", "C5", "Ab4", 0.86),
        (8, 1, True, 300, "F5", "C5", "Ab4", 0.82),
        (8, 2, False, 640, "Eb5", "C5", "Ab4", 0.84),
        (8, 3, True, 520, "C5", "Ab4", "Eb4", 0.86),
        (9, 0, True, 500, "Db5", "Bb4", "G4", 0.84),
        (9, 2, False, 920, "Bb4", "G4", "Db4", 0.82),
        # Bars 10-11 (Ab6 -> C7)
        (10, 0, False, 760, "Ab5", "Eb5", "C5", 0.88),
        (10, 1, True, 300, "G5", "Eb5", "C5", 0.84),
        (10, 2, False, 640, "F5", "C5", "Ab4", 0.84),
        (10, 3, True, 520, "Eb5", "C5", "Ab4", 0.84),
        (11, 0, False, 780, "E5", "Bb4", "G4", 0.86),
        (11, 2, False, 780, "G5", "D5", "Bb4", 0.88),
        # Bars 12-13 (Fm7 -> Bb7)
        (12, 0, False, 820, "Ab5", "Eb5", "C5", 0.88),
        (12, 2, False, 640, "F5", "C5", "Ab4", 0.84),
        (12, 3, True, 460, "Eb5", "C5", "Ab4", 0.82),
        (13, 0, False, 780, "F5", "D5", "Ab4", 0.86),
        (13, 2, False, 720, "D5", "Ab4", "F4", 0.84),
        # Bars 14-15 (Eb7 -> Ab6 resolution into Solos)
        (14, 0, False, 520, "Eb5", "Bb4", "G4", 0.86),
        (14, 1, True, 400, "F5", "Db5", "Bb4", 0.86),
        (14, 2, False, 640, "G5", "Db5", "Bb4", 0.90),
        (14, 3, True, 440, "F5", "Db5", "G4", 0.86),
        (15, 0, False, 1400, "Eb5", "C5", "Ab4", 0.88),
    ]
    for bar, beat, up, dur, t1, t2, tb, v in bridge_brass:
        add_brass_stab(p9, swing_tick(bar, beat, up), dur, t1, t2, tb, v)

    # Flowing Clarinet & Sax counterlines answering Brass in the Bridge
    bridge_reeds = [
        # Answering bars 1, 3, 5, 7, 9, 11, 13, 15
        (1, 2, True, 280, "G4", "Eb4", "Bb3"),
        (1, 3, False, 300, "Bb4", "G4", "Db4"),
        (1, 3, True, 300, "Db5", "Bb4", "G4"),
        (3, 2, True, 280, "Bb4", "G4", "Eb4"),
        (3, 3, False, 300, "C5", "Ab4", "Eb4"),
        (3, 3, True, 300, "Db5", "Bb4", "G4"),
        (5, 2, True, 280, "Ab4", "F4", "D4"),
        (5, 3, False, 300, "Bb4", "F4", "D4"),
        (5, 3, True, 300, "C5", "Ab4", "F4"),
        (7, 2, True, 280, "Bb4", "G4", "Db4"),
        (7, 3, False, 300, "C5", "Ab4", "Eb4"),
        (7, 3, True, 300, "Db5", "Bb4", "G4"),
        # Second 8 bars: flowing reed answers
        (9, 2, True, 280, "G4", "Eb4", "Db4"),
        (9, 3, False, 300, "Bb4", "G4", "Eb4"),
        (9, 3, True, 300, "Db5", "Bb4", "G4"),
        (11, 2, True, 280, "Bb4", "G4", "E4"),
        (11, 3, False, 300, "C5", "G4", "E4"),
        (11, 3, True, 300, "D5", "Bb4", "G4"),
        (13, 2, True, 280, "Ab4", "F4", "D4"),
        (13, 3, False, 300, "C5", "Ab4", "F4"),
        (13, 3, True, 300, "D5", "Ab4", "F4"),
        # Bar 15: warm reed cushion resolving to Ab6
        (15, 0, False, 1400, "C5", "Ab4", "Eb4"),
    ]
    for bar, beat, up, dur, a, tn, br in bridge_reeds:
        t = swing_tick(bar, beat, up)
        p8.add(CH_CLARINET, midi(a) + 12, t, dur, 0.72)
        p8.add(CH_ALTO, a, t, dur, 0.76)
        p8.add(CH_TENOR, tn, t, dur, 0.72)
        p8.add(CH_BARI, br, t, dur, 0.68)

    # --- 10. Rhythm - 16-Bar Bridge (16 bars, Lane 3 @ Bar 29) ---
    p10 = new_pat(10, "Rhythm - 16-Bar Bridge", 16)
    bridge_chords = [
        "Ab6", "Eb7", "Ab6", "Eb7", "Db6", "Bb7", "Eb7", "Eb7",
        "Ab6", "Eb7", "Ab6", "C7",  "Fm7", "Bb7", "Eb7", "Ab6",
    ]
    bridge_bass = [
        ["Ab2", "C3", "Eb3", "F3"],     # Ab6
        ["Eb3", "G3", "Bb3", "G3"],     # Eb7
        ["Ab2", "C3", "Eb3", "F3"],     # Ab6
        ["Eb3", "G3", "Bb3", "E3"],     # Eb7 -> Db6
        ["Db3", "F3", "Ab3", "F3"],     # Db6
        ["Bb2", "D3", "F3", "Ab3"],     # Bb7
        ["Eb3", "G3", "Bb3", "Db3"],    # Eb7
        ["Eb3", "Bb2", "G2", "Eb2"],    # Eb7
        ["Ab2", "C3", "Eb3", "F3"],     # Ab6
        ["Eb3", "G3", "Bb3", "G3"],     # Eb7
        ["Ab2", "C3", "Eb3", "D3"],     # Ab6 -> C7
        ["C3", "E3", "G3", "Bb3"],      # C7 -> Fm7
        ["F2", "Ab2", "C3", "Eb3"],     # Fm7
        ["Bb2", "D3", "F3", "Ab3"],     # Bb7
        ["Eb3", "G3", "Bb3", "Db3"],    # Eb7
        ["Ab2", "C3", "Eb3", "G3"],     # Ab6
    ]
    for b in range(16):
        gtr, plh, prh = VOICINGS[bridge_chords[b]]
        add_walking_bass_bar(p10, b, bridge_bass[b], vel=0.78)
        add_freddie_green_bar(p10, b, gtr, vel=0.60)
        add_piano_comp_bar(p10, b, plh, prh, vel=0.62, pattern_style="swing_b" if b % 2 == 0 else "swing_a")
        add_swing_drums_bar(
            p10, b,
            vel_scale=0.82,
            crash_on_one=(b in (0, 8)),
            snare_comp="active" if b in (3, 7, 11) else "light",
            fill="snare_triplet" if b == 15 else "none",
        )

    # --- 11, 12, 13. Solo 1: Tenor Sax (12 bars, Bars 45..56) ---
    # Lane 0: Reeds pads (Alto & Bari only — NO Tenor!)
    p11 = new_pat(11, "Reeds - Solo 1 Pads", 12)
    # Lane 1: Soft Trombone background pads
    p12 = new_pat(12, "Brass - Solo 1 Pads", 12)
    solo1_pads = [
        (0, 0, 1400, "C5", "Eb4", "Ab3"),
        (2, 0, 1400, "C5", "Eb4", "Ab3"),
        (4, 0, 1600, "Db5", "F4", "B3"),
        (6, 0, 1400, "C5", "Eb4", "Ab3"),
        (8, 0, 1600, "Db5", "G4", "Bb3"),
        (10, 0, 1400, "C5", "Eb4", "Ab3"),
        (11, 2, 1200, "Db5", "G4", "Bb3"),
    ]
    for bar, beat, dur, a, br, tb in solo1_pads:
        t = swing_tick(bar, beat)
        p11.add(CH_ALTO, a, t, dur, 0.50)
        p11.add(CH_BARI, br, t, dur, 0.48)
        p12.add(CH_TROMBONE, tb, t, dur, 0.52)

    # Lane 2: Expressive Swung Tenor Sax Solo
    p13 = new_pat(13, "Solo 1 - Tenor Sax", 12)
    tenor_solo = [
        # Bars 1-2 (Ab6): soulful opening pickup & blues bend
        (0, 0, True, 300, "Eb4", 0.76),
        (0, 1, False, 520, "F4", 0.80),
        (0, 1, True, 320, "Ab4", 0.84),
        (0, 2, False, 720, "C5", 0.88),
        (0, 3, True, 300, "B4", 0.80),   # blue b3
        (1, 0, False, 540, "C5", 0.86),
        (1, 0, True, 300, "Ab4", 0.82),
        (1, 1, False, 520, "F4", 0.80),
        (1, 2, False, 860, "Eb4", 0.84),
        # Bars 3-4 (Ab6 -> Ab7): ascending swing eighth run
        (2, 1, True, 300, "Ab4", 0.78),
        (2, 2, False, 520, "Bb4", 0.82),
        (2, 2, True, 300, "C5", 0.86),
        (2, 3, False, 520, "Eb5", 0.90),
        (2, 3, True, 300, "C5", 0.84),
        (3, 0, False, 540, "Db5", 0.88),
        (3, 0, True, 300, "C5", 0.84),
        (3, 1, False, 520, "Bb4", 0.82),
        (3, 1, True, 300, "Ab4", 0.80),
        (3, 2, False, 840, "Gb4", 0.86),  # b7 targeting Db7!
        # Bars 5-6 (Db7): lyrical blues cry on IV
        (4, 0, False, 820, "F4", 0.86),
        (4, 1, True, 300, "Ab4", 0.84),
        (4, 2, False, 540, "B4", 0.88),   # Cb5
        (4, 2, True, 300, "Db5", 0.90),
        (4, 3, False, 640, "F5", 0.92),
        (5, 0, True, 300, "Eb5", 0.88),
        (5, 1, False, 540, "Db5", 0.86),
        (5, 1, True, 300, "B4", 0.84),
        (5, 2, False, 760, "Ab4", 0.84),
        # Bars 7-8 (Ab6): playful syncopated riff
        (6, 0, True, 300, "C5", 0.82),
        (6, 1, False, 500, "Eb5", 0.88),
        (6, 1, True, 300, "C5", 0.84),
        (6, 2, False, 500, "Ab4", 0.82),
        (6, 2, True, 300, "F4", 0.80),
        (6, 3, False, 620, "Ab4", 0.86),
        (7, 1, False, 520, "C5", 0.86),
        (7, 1, True, 300, "D5", 0.88),
        (7, 2, False, 880, "Eb5", 0.90),
        # Bars 9-10 (Eb7): driving V7 triplet + swing peak
        (8, 0, False, 540, "F5", 0.92),
        (8, 0, True, 300, "Eb5", 0.88),
        (8, 1, False, 520, "Db5", 0.88),
        (8, 1, True, 300, "Bb4", 0.84),
        (8, 2, False, 520, "G4", 0.84),
        (8, 2, True, 300, "Bb4", 0.86),
        (8, 3, False, 660, "Db5", 0.90),
        (9, 0, True, 300, "C5", 0.86),
        (9, 1, False, 520, "Bb4", 0.84),
        (9, 1, True, 300, "Ab4", 0.82),
        (9, 2, False, 780, "G4", 0.84),
        # Bars 11-12 (Ab6 -> Eb7): swaggering handoff to Muted Trumpet
        (10, 0, False, 680, "Ab4", 0.86),
        (10, 1, True, 300, "C5", 0.86),
        (10, 2, False, 640, "Eb5", 0.90),
        (10, 3, True, 300, "C5", 0.84),
        (11, 0, False, 520, "Ab4", 0.84),
        (11, 1, False, 480, "Bb4", 0.84),
        (11, 2, False, 780, "C5", 0.88),
    ]
    for bar, beat, up, dur, pitch, vel in tenor_solo:
        p13.add(CH_TENOR, pitch, swing_tick(bar, beat, up), dur, vel)
    # Expressive triplet flourish in Bar 8 beat 3
    for sub, pitch, vel in [(0, "Eb5", 0.88), (1, "D5", 0.84), (2, "Db5", 0.88)]:
        p13.add(CH_TENOR, pitch, triplet_tick(7, 3, sub), 270, vel)

    # --- 14. Rhythm - Solo Backing (12 bars, Lane 3 @ Bar 45 & Bar 57) ---
    p14 = new_pat(14, "Rhythm - Solo Backing", 12)
    solo_bass = [
        ["Ab2", "Bb2", "C3", "Eb3"],
        ["F3", "Eb3", "C3", "Ab2"],
        ["Ab2", "C3", "Eb3", "F3"],
        ["Gb3", "F3", "Eb3", "D3"],
        ["Db3", "Eb3", "F3", "Ab3"],
        ["Bb3", "Ab3", "F3", "D3"],
        ["Ab2", "C3", "Eb3", "F3"],
        ["Eb3", "C3", "D3", "Eb3"],
        ["Eb3", "F3", "G3", "Bb3"],
        ["Db3", "Bb2", "G2", "Eb2"],
        ["Ab2", "C3", "F2", "Ab2"],
        ["Bb2", "D3", "Eb3", "G3"],
    ]
    for b in range(12):
        gtr, plh, prh = VOICINGS[CHORDS_12BAR[b]]
        add_walking_bass_bar(p14, b, solo_bass[b], vel=0.76)
        add_freddie_green_bar(p14, b, gtr, vel=0.56)
        add_piano_comp_bar(p14, b, plh, prh, vel=0.56, pattern_style="swing_a" if b % 2 == 0 else "swing_b")
        add_swing_drums_bar(
            p14, b,
            vel_scale=0.76,
            crash_on_one=(b == 0),
            snare_comp="light",
            fill="snare_triplet" if b == 11 else "none",
        )

    # --- 15 & 16. Solo 2: Muted Trumpet (12 bars, Bars 57..68) ---
    # Lane 0: Rhythmic sax background punches
    p15 = new_pat(15, "Reeds - Solo 2 Punches", 12)
    reed_punches = [
        (1, 1, True, 280, "C5", "Ab4", "Eb4"),
        (1, 2, False, 420, "Eb5", "C5", "Ab4"),
        (3, 1, True, 280, "Eb5", "C5", "Gb4"),
        (3, 2, False, 420, "Db5", "Bb4", "Gb4"),
        (5, 1, True, 280, "F5", "Db5", "Ab4"),
        (5, 2, False, 420, "Db5", "B4", "F4"),
        (7, 1, True, 280, "C5", "Ab4", "Eb4"),
        (7, 2, False, 420, "Eb5", "C5", "Ab4"),
        (9, 1, True, 280, "F5", "Db5", "G4"),
        (9, 2, False, 420, "Eb5", "Bb4", "G4"),
        (11, 0, False, 380, "C5", "Ab4", "Eb4"),
        (11, 2, False, 420, "Db5", "G4", "Eb4"),
        (11, 3, False, 440, "Eb5", "Bb4", "G4"),
    ]
    for bar, beat, up, dur, a, tn, br in reed_punches:
        t = swing_tick(bar, beat, up)
        p15.add(CH_CLARINET, midi(a) + 12, t, dur, 0.54)
        p15.add(CH_ALTO, a, t, dur, 0.62)
        p15.add(CH_TENOR, tn, t, dur, 0.58)
        p15.add(CH_BARI, br, t, dur, 0.56)

    # Lane 2: Cup-Muted Trumpet (GM 60) solo
    p16 = new_pat(16, "Solo 2 - Muted Trumpet", 12)
    muted_solo = [
        # Bars 1-2 (Ab6): crisp staccato muted swing phrases
        (0, 0, False, 420, "Eb5", 0.86),
        (0, 0, True, 260, "C5", 0.80),
        (0, 1, False, 420, "Eb5", 0.88),
        (0, 2, False, 520, "F5", 0.90),
        (0, 2, True, 280, "Eb5", 0.84),
        (0, 3, False, 540, "C5", 0.82),
        (1, 0, False, 640, "Ab4", 0.84),
        (1, 3, True, 280, "C5", 0.80),
        # Bars 3-4 (Ab6 -> Ab7): sparkling upper-register bite
        (2, 0, False, 440, "Eb5", 0.86),
        (2, 0, True, 260, "F5", 0.84),
        (2, 1, False, 520, "Ab5", 0.92),
        (2, 2, False, 480, "F5", 0.86),
        (2, 2, True, 280, "Eb5", 0.84),
        (2, 3, False, 520, "Gb5", 0.90),
        (3, 0, False, 760, "Eb5", 0.86),
        # Bars 5-6 (Db7): bluesy muted call
        (4, 0, False, 460, "F5", 0.90),
        (4, 0, True, 260, "Ab5", 0.92),
        (4, 1, False, 520, "F5", 0.86),
        (4, 1, True, 280, "Db5", 0.84),
        (4, 2, False, 520, "B4", 0.86),
        (4, 2, True, 280, "Db5", 0.86),
        (4, 3, False, 640, "F5", 0.90),
        (5, 0, False, 620, "Eb5", 0.86),
        # Bars 7-8 (Ab6): rhythmic trading with reeds
        (6, 0, False, 460, "C5", 0.84),
        (6, 0, True, 260, "Eb5", 0.86),
        (6, 1, False, 480, "F5", 0.88),
        (6, 1, True, 260, "Ab5", 0.92),
        (6, 2, False, 680, "Eb5", 0.88),
        (7, 0, False, 500, "C5", 0.84),
        (7, 3, True, 280, "Db5", 0.84),
        # Bars 9-10 (Eb7): high-energy climax leading to Shout Chorus
        (8, 0, False, 500, "Eb5", 0.88),
        (8, 0, True, 260, "F5", 0.88),
        (8, 1, False, 520, "G5", 0.92),
        (8, 1, True, 260, "F5", 0.88),
        (8, 2, False, 520, "Eb5", 0.88),
        (8, 2, True, 260, "Db5", 0.86),
        (8, 3, False, 620, "Bb4", 0.86),
        (9, 0, False, 680, "G4", 0.84),
        # Bars 11-12 (Ab6 -> Eb7): launching into Shout Chorus!
        (10, 0, False, 500, "Ab4", 0.86),
        (10, 0, True, 260, "C5", 0.86),
        (10, 1, False, 500, "Eb5", 0.90),
        (10, 1, True, 260, "F5", 0.90),
        (10, 2, False, 820, "Ab5", 0.94),
        (11, 1, False, 440, "G5", 0.90),
        (11, 2, False, 520, "F5", 0.92),
        (11, 3, True, 300, "Eb5", 0.94),
    ]
    for bar, beat, up, dur, pitch, vel in muted_solo:
        p16.add(CH_MUTED_TPT, pitch, swing_tick(bar, beat, up), dur, vel)
    # Triplet flourish into Shout Chorus (Bar 11 beat 0)
    for sub, pitch, vel in [(0, "Ab5", 0.92), (1, "G5", 0.88), (2, "F5", 0.90)]:
        p16.add(CH_MUTED_TPT, pitch, triplet_tick(11, 0, sub), 260, vel)

    # --- 17, 18, 19. Shout Chorus (Tutti, 12 bars, Bars 69..80) ---
    p17 = new_pat(17, "Reeds - Shout Chorus", 12)
    add_sax_hemiola_2bar(p17, 0, "Ab6", vel_scale=1.12, with_clarinet=True)
    add_sax_hemiola_2bar(p17, 2, "Ab6", vel_scale=1.14, with_clarinet=True)
    add_sax_hemiola_2bar(p17, 4, "Db7", vel_scale=1.14, with_clarinet=True)
    add_sax_hemiola_2bar(p17, 6, "Ab6", vel_scale=1.14, with_clarinet=True)
    add_sax_turnaround_4bar(p17, 8, vel_scale=1.16, with_clarinet=True)

    p18 = new_pat(18, "Brass - Shout Chorus Tutti", 12)
    shout_brass = [
        # Bars 1-2: Soaring Lead Trumpet ff tutti riffs
        (0, 0, False, 640, "Ab5", "Eb5", "C5", 0.92),
        (0, 1, True, 320, "Ab5", "Eb5", "C5", 0.90),
        (0, 2, False, 620, "F5", "C5", "Ab4", 0.90),
        (0, 3, True, 440, "Eb5", "C5", "Ab4", 0.92),
        (1, 1, False, 480, "F5", "C5", "Ab4", 0.90),
        (1, 2, False, 520, "Ab5", "Eb5", "C5", 0.94),
        (1, 3, True, 320, "Ab5", "Eb5", "C5", 0.92),
        # Bars 3-4: Driving brass syncopation into IV
        (2, 0, False, 620, "Bb5", "F5", "C5", 0.94),
        (2, 2, False, 540, "Ab5", "Eb5", "C5", 0.92),
        (2, 3, True, 420, "F5", "C5", "Ab4", 0.90),
        (3, 1, False, 480, "Gb5", "Eb5", "C5", 0.92),
        (3, 2, False, 500, "Ab5", "Eb5", "C5", 0.94),
        (3, 3, True, 340, "Ab5", "F5", "B4", 0.94),
        # Bars 5-6 (Db7): Roaring IV chord brass tutti
        (4, 0, False, 780, "Bb5", "F5", "Db5", 0.95),
        (4, 2, False, 540, "Ab5", "F5", "B4", 0.92),
        (4, 3, True, 420, "F5", "Db5", "Ab4", 0.92),
        (5, 1, False, 500, "Ab5", "F5", "Db5", 0.94),
        (5, 2, True, 440, "F5", "Db5", "Ab4", 0.92),
        (5, 3, False, 500, "Eb5", "B4", "Ab4", 0.92),
        # Bars 7-8 (Ab6): Call-and-response tutti punch
        (6, 0, False, 680, "Ab5", "Eb5", "C5", 0.94),
        (6, 2, False, 560, "F5", "C5", "Ab4", 0.92),
        (6, 3, True, 440, "Eb5", "C5", "Ab4", 0.92),
        (7, 1, False, 520, "F5", "C5", "Ab4", 0.92),
        (7, 2, True, 480, "Ab5", "Eb5", "C5", 0.95),
        # Bars 9-10 (Eb7): High brass fanfare peak
        (8, 0, False, 760, "Bb5", "F5", "Db5", 0.95),
        (8, 2, False, 560, "G5", "Db5", "Bb4", 0.92),
        (8, 3, True, 420, "F5", "Db5", "G4", 0.92),
        (9, 0, False, 540, "G5", "Eb5", "Bb4", 0.94),
        (9, 1, True, 340, "F5", "Db5", "Bb4", 0.92),
        (9, 2, False, 680, "Eb5", "Bb4", "G4", 0.94),
        # Bars 11-12 (Ab6 -> Eb7): Tutti climax into Coda!
        (10, 0, False, 780, "Ab5", "Eb5", "C5", 0.95),
        (10, 2, True, 560, "F5", "C5", "Ab4", 0.92),
        (11, 0, False, 480, "Ab5", "Eb5", "C5", 0.94),
        (11, 1, True, 340, "Bb5", "F5", "Db5", 0.94),
        (11, 2, False, 520, "C6", "G5", "Eb5", 0.96),
        (11, 3, False, 440, "Bb5", "F5", "Db5", 0.94),
    ]
    for bar, beat, up, dur, t1, t2, tb, v in shout_brass:
        add_brass_stab(p18, swing_tick(bar, beat, up), dur, t1, t2, tb, v)

    p19 = new_pat(19, "Rhythm - Shout Chorus", 12)
    for b in range(12):
        gtr, plh, prh = VOICINGS[CHORDS_12BAR[b]]
        add_walking_bass_bar(p19, b, WALKING_12BAR_A[b], vel=0.84)
        add_freddie_green_bar(p19, b, gtr, vel=0.68)
        add_piano_comp_bar(p19, b, plh, prh, vel=0.72, pattern_style="shout")
        add_swing_drums_bar(
            p19, b,
            vel_scale=0.92,
            ride_note=DR_RIDE_BELL,
            crash_on_one=(b in (0, 4, 8)),
            snare_comp="shout",
            fill="big_tom_triplet" if b in (7, 11) else "none",
        )
        if b in (0, 4, 8):
            p19.add(CH_DRUMS, DR_CRASH2, swing_tick(b, 0), 500, 0.78)

    # --- 20, 21, 22. Coda & Grand Finale (20 bars, Bars 81..100) ---
    # Local bars 0..19 map to Song Bars 81..100:
    #   0..3  (Bars 81-84): False Ending 1 (mp) — 2-bar riff + cheeky cadence & pause
    #   4..7  (Bars 85-88): False Ending 2 (pp) — softer riff + whisper cadence & pause
    #   8..12 (Bars 89-93): False Ending 3 (ppp) — hushed whisper + dramatic dead stop (bar 11-12) + drum pickup (bar 12 beats 3-4)
    #   13..19 (Bars 94-100): Explosive fff Grand Finale fanfare, snare/tom buildup, soaring Ab6/9 climax!
    p20 = new_pat(20, "Reeds - Coda & Finale", 20)
    p21 = new_pat(21, "Brass - Coda & Finale", 20)
    p22 = new_pat(22, "Rhythm - Coda & Finale", 20)

    # False Ending 1 (local bars 0..3, Song Bars 81..84 — mp)
    add_sax_hemiola_2bar(p20, 0, "Ab6", vel_scale=0.68, with_clarinet=True)
    # Cheeky cadence on bar 2 (Song Bar 83), pause bar 3 (Song Bar 84)
    p20.add(CH_CLARINET, "Eb6", swing_tick(2, 0), 420, 0.56)
    p20.add(CH_ALTO, "Eb5", swing_tick(2, 0), 420, 0.62)
    p20.add(CH_TENOR, "C5", swing_tick(2, 0), 420, 0.58)
    p20.add(CH_BARI, "Ab4", swing_tick(2, 0), 420, 0.54)
    p20.add(CH_CLARINET, "C6", swing_tick(2, 1, True), 620, 0.54)
    p20.add(CH_ALTO, "C5", swing_tick(2, 1, True), 620, 0.60)
    p20.add(CH_TENOR, "Ab4", swing_tick(2, 1, True), 620, 0.56)
    p20.add(CH_BARI, "Eb4", swing_tick(2, 1, True), 620, 0.52)
    # Soft brass whisper punctuation bar 2
    add_brass_stab(p21, swing_tick(2, 0), 360, "C5", "Ab4", "Eb4", 0.56)
    add_brass_stab(p21, swing_tick(2, 1, True), 520, "Eb5", "C5", "Ab4", 0.54)
    # Two-beat bass + Side Stick + light pedal hat
    for b in (0, 1, 2):
        p22.add(CH_BASS, "Ab2", swing_tick(b, 0), 900, 0.58)
        p22.add(CH_BASS, "Eb3", swing_tick(b, 2), 900, 0.54)
        p22.add(CH_DRUMS, DR_SIDESTICK, swing_tick(b, 1), 180, 0.50)
        p22.add(CH_DRUMS, DR_SIDESTICK, swing_tick(b, 3), 180, 0.50)
        p22.add(CH_DRUMS, DR_PEDAL_HH, swing_tick(b, 1), 160, 0.44)
        p22.add(CH_DRUMS, DR_PEDAL_HH, swing_tick(b, 3), 160, 0.44)
        p22.add_chord(CH_GUITAR, VOICINGS["Ab6"][0], swing_tick(b, 0), 260, 0.42)
        p22.add_chord(CH_GUITAR, VOICINGS["Ab6"][0], swing_tick(b, 2), 260, 0.42)
    # Pause bar 3 (Song Bar 84): just a quiet pickup bass note on beat 4
    p22.add(CH_BASS, "Eb3", swing_tick(3, 3), 500, 0.44)

    # False Ending 2 (local bars 4..7, Song Bars 85..88 — pp)
    add_sax_hemiola_2bar(p20, 4, "Ab6", vel_scale=0.52, with_clarinet=True)
    p20.add(CH_CLARINET, "C6", swing_tick(6, 0), 420, 0.44)
    p20.add(CH_ALTO, "C5", swing_tick(6, 0), 420, 0.48)
    p20.add(CH_TENOR, "Ab4", swing_tick(6, 0), 420, 0.44)
    p20.add(CH_BARI, "Eb4", swing_tick(6, 0), 420, 0.42)
    add_brass_stab(p21, swing_tick(6, 0), 380, "C5", "Ab4", "Eb4", 0.44)
    for b in (4, 5, 6):
        p22.add(CH_BASS, "Ab2", swing_tick(b, 0), 860, 0.42)
        p22.add(CH_BASS, "Eb3", swing_tick(b, 2), 860, 0.38)
        p22.add(CH_DRUMS, DR_SIDESTICK, swing_tick(b, 1), 160, 0.38)
        p22.add(CH_DRUMS, DR_SIDESTICK, swing_tick(b, 3), 160, 0.36)
    # Pause bar 7 (Song Bar 88): hushed breath
    p22.add(CH_BASS, "Eb3", swing_tick(7, 3), 460, 0.30)

    # False Ending 3 (local bars 8..12, Song Bars 89..93 — ppp + Dramatic Dead Stop)
    add_sax_hemiola_2bar(p20, 8, "Ab6", vel_scale=0.38, with_clarinet=True)
    p20.add(CH_CLARINET, "Ab5", swing_tick(10, 0), 420, 0.32)
    p20.add(CH_ALTO, "Ab4", swing_tick(10, 0), 420, 0.34)
    p20.add(CH_TENOR, "F4", swing_tick(10, 0), 420, 0.32)
    p20.add(CH_BARI, "C4", swing_tick(10, 0), 420, 0.30)
    for b in (8, 9):
        p22.add(CH_BASS, "Ab2", swing_tick(b, 0), 760, 0.28)
        p22.add(CH_BASS, "Eb3", swing_tick(b, 2), 760, 0.26)
        p22.add(CH_DRUMS, DR_SIDESTICK, swing_tick(b, 1), 160, 0.26)
        p22.add(CH_DRUMS, DR_SIDESTICK, swing_tick(b, 3), 160, 0.24)
    p22.add(CH_BASS, "Ab2", swing_tick(10, 0), 640, 0.24)
    # Local bar 11 (Song Bar 92): DRAMATIC DEAD STOP (pure silence / tail decay)
    # Local bar 12 (Song Bar 93): Silence beats 1-2, then explosive solo snare/tom pickup beats 3-4!
    for sub, sv in [(0, 0.55), (1, 0.64), (2, 0.74)]:
        p22.add(CH_DRUMS, DR_SNARE, triplet_tick(12, 2, sub), 220, sv)
    p22.add(CH_DRUMS, DR_HI_TOM, triplet_tick(12, 3, 0), 240, 0.80)
    p22.add(CH_DRUMS, DR_MID_TOM, triplet_tick(12, 3, 1), 240, 0.84)
    p22.add(CH_DRUMS, DR_FLOOR_TOM, triplet_tick(12, 3, 2), 260, 0.90)
    p22.add(CH_DRUMS, DR_KICK_PUNCH, swing_tick(12, 3), 240, 0.80)

    # Grand Finale (local bars 13..19, Song Bars 94..100 — Explosive fff!)
    # Bars 13-14 (Song Bars 94-95): Blazing Brass Fanfare & Roaring Reeds on Ab6 -> Db7
    add_sax_hemiola_2bar(p20, 13, "Ab6", vel_scale=1.18, with_clarinet=True)
    finale_brass_1 = [
        (13, 0, False, 760, "Ab5", "Eb5", "C5", 0.96),
        (13, 1, True, 360, "Bb5", "F5", "C5", 0.94),
        (13, 2, False, 740, "C6", "Ab5", "Eb5", 0.98),
        (13, 3, True, 440, "Bb5", "F5", "C5", 0.94),
        (14, 0, False, 760, "Ab5", "F5", "Db5", 0.96),
        (14, 1, True, 360, "Bb5", "F5", "Db5", 0.95),
        (14, 2, False, 760, "C6", "Ab5", "F5", 0.98),
        (14, 3, True, 420, "Bb5", "F5", "Db5", 0.94),
    ]
    for bar, beat, up, dur, t1, t2, tb, v in finale_brass_1:
        add_brass_stab(p21, swing_tick(bar, beat, up), dur, t1, t2, tb, v)

    # Bars 15-16 (Song Bars 96-97): Driving syncopated brass/reed escalation + snare roll buildup
    # Bar 15 (Ab6 -> Bb7 -> Eb7)
    escalation = [
        (15, 0, False, 520, "Ab5", "Eb5", "C5", "Ab4", "F4", "C4"),
        (15, 1, True, 360, "Bb5", "F5", "D5", "Bb4", "Ab4", "D4"),
        (15, 2, False, 540, "C6", "G5", "Eb5", "C5", "Ab4", "Eb4"),
        (15, 3, False, 560, "Bb5", "F5", "Db5", "Db5", "G4", "Eb4"),
        # Bar 16 (Eb7 buildup triplets into final Ab6/9!)
        (16, 0, False, 520, "Bb5", "G5", "Db5", "Eb5", "Bb4", "G4"),
        (16, 1, False, 520, "Bb5", "G5", "Db5", "F5", "Db5", "G4"),
        (16, 2, False, 520, "C6", "G5", "Eb5", "G5", "Db5", "Bb4"),
        (16, 3, False, 540, "Bb5", "G5", "Db5", "F5", "Db5", "G4"),
    ]
    for bar, beat, up, dur, t1, t2, tb, a, tn, br in escalation:
        t = swing_tick(bar, beat, up)
        add_brass_stab(p21, t, dur, t1, t2, tb, 0.96)
        p20.add(CH_CLARINET, midi(a) + 12, t, dur, 0.92)
        p20.add(CH_ALTO, a, t, dur, 0.95)
        p20.add(CH_TENOR, tn, t, dur, 0.92)
        p20.add(CH_BARI, br, t, dur, 0.90)

    # Bars 17-18 (Song Bars 98-99): Soaring sustained Ab6/9 big-band chord (2 bars)!
    t_climax = swing_tick(17, 0)
    dur_climax = 2 * TICKS_PER_BAR - 360
    p20.add(CH_CLARINET, "Eb6", t_climax, dur_climax, 0.94)
    p20.add(CH_ALTO, "F5", t_climax, dur_climax, 0.94)
    p20.add(CH_TENOR, "C5", t_climax, dur_climax, 0.92)
    p20.add(CH_BARI, "Ab3", t_climax, dur_climax, 0.92)
    add_brass_stab(p21, t_climax, dur_climax, "C6", "Bb5", "Eb4", 0.96)

    # Bar 19 (Song Bar 100): Iconic final big-band stinger button on Beat 1!
    t_btn = swing_tick(19, 0)
    p20.add(CH_CLARINET, "Ab5", t_btn, 1200, 0.95)
    p20.add(CH_ALTO, "F5", t_btn, 1200, 0.96)
    p20.add(CH_TENOR, "C5", t_btn, 1200, 0.94)
    p20.add(CH_BARI, "Ab3", t_btn, 1200, 0.94)
    add_brass_stab(p21, t_btn, 1200, "C6", "Bb5", "Eb4", 0.98)

    # Finale Rhythm Section (local bars 13..19, Song Bars 94..100)
    finale_chords = ["Ab6", "Db7", "Ab6", "Eb7", "Ab69", "Ab69", "Ab69"]
    finale_bass = [
        ["Ab2", "C3", "Eb3", "F3"],
        ["Db3", "F3", "Ab3", "G3"],
        ["Ab2", "Bb2", "C3", "Eb3"],
        ["Eb3", "G3", "Bb3", "G3"],
    ]
    for idx, b in enumerate(range(13, 17)):
        gtr, plh, prh = VOICINGS[finale_chords[idx]]
        add_walking_bass_bar(p22, b, finale_bass[idx], vel=0.88)
        add_freddie_green_bar(p22, b, gtr, vel=0.72)
        add_piano_comp_bar(p22, b, plh, prh, vel=0.76, pattern_style="shout")
        add_swing_drums_bar(
            p22, b,
            vel_scale=0.95,
            ride_note=DR_RIDE_BELL,
            crash_on_one=(b in (13, 15)),
            snare_comp="shout",
            fill="big_tom_triplet" if b == 16 else "none",
        )
        if b == 13:
            p22.add(CH_DRUMS, DR_CRASH2, swing_tick(b, 0), 540, 0.88)

    # Bar 16 extra snare roll buildup in beats 0-1 before tom triplet
    for beat in (0, 1):
        for sub in range(3):
            p22.add(CH_DRUMS, DR_SNARE, triplet_tick(16, beat, sub), 200, 0.72 + 0.04 * (beat * 3 + sub))

    # Bars 17-18 (Song Bars 98-99): Sustained Ab6/9 bass + piano + cymbal swell + snare roll
    p22.add(CH_BASS, "Ab2", t_climax, dur_climax, 0.92)
    p22.add_chord(CH_PIANO, VOICINGS["Ab69"][1], t_climax, dur_climax, 0.82)
    p22.add_chord(CH_PIANO, VOICINGS["Ab69"][2], t_climax, dur_climax, 0.86)
    p22.add_chord(CH_GUITAR, VOICINGS["Ab69"][0], t_climax, 1600, 0.76)
    p22.add(CH_DRUMS, DR_CRASH1, t_climax, 900, 0.94)
    p22.add(CH_DRUMS, DR_CRASH2, t_climax, 900, 0.90)
    p22.add(CH_DRUMS, DR_KICK_PUNCH, t_climax, 400, 0.92)
    # Triplet snare roll across bar 18 leading to final button!
    for beat in range(4):
        for sub in range(3):
            sv = min(0.95, 0.56 + 0.032 * (beat * 3 + sub))
            p22.add(CH_DRUMS, DR_SNARE, triplet_tick(18, beat, sub), 200, sv)

    # Bar 19 (Song Bar 100): Final explosive stinger button on Beat 1
    p22.add(CH_BASS, "Ab2", t_btn, 1200, 0.94)
    p22.add_chord(CH_PIANO, VOICINGS["Ab69"][1], t_btn, 1200, 0.86)
    p22.add_chord(CH_PIANO, VOICINGS["Ab69"][2], t_btn, 1200, 0.90)
    p22.add_chord(CH_GUITAR, VOICINGS["Ab69"][0], t_btn, 900, 0.80)
    p22.add(CH_DRUMS, DR_KICK_PUNCH, t_btn, 480, 0.96)
    p22.add(CH_DRUMS, DR_SNARE, t_btn, 360, 0.94)
    p22.add(CH_DRUMS, DR_CRASH1, t_btn, 1600, 0.96)
    p22.add(CH_DRUMS, DR_CRASH2, t_btn, 1600, 0.92)

    return [pb.build() for pb in patterns]


# ---------------------------------------------------------------------------
# Playlist Lanes & Clips (5 Lanes, 100 Bars)
# ---------------------------------------------------------------------------
def build_arrangement() -> tuple[list[str], list[dict[str, Any]]]:
    lanes = [
        "Reeds (Clarinet & Saxes)",
        "Brass (Trumpets & Trombone)",
        "Soloists (Tenor & Muted Tpt)",
        "Rhythm Section (Piano, Guitar, Bass, Drums)",
        "Dynamics Automation",
    ]

    # (lane, start_bar_0based, pattern_id)
    pattern_placements = [
        # Intro (Bars 1-4)
        (0, 0, 1),    # Intro - Sax Soli
        (3, 0, 2),    # Intro - Rhythm Pickup
        # Chorus A1 (Bars 5-16)
        (0, 4, 3),    # Reeds - Head A1
        (1, 4, 4),    # Brass - Head A1 Stabs
        (3, 4, 5),    # Rhythm - 12-Bar Swing A
        # Chorus A2 (Bars 17-28)
        (0, 16, 6),   # Reeds - Head A2
        (1, 16, 7),   # Brass - Head A2 Answers
        (3, 16, 5),   # Rhythm - 12-Bar Swing A (reused)
        # Bridge / Theme B (Bars 29-44)
        (0, 28, 8),   # Reeds - Bridge Counterlines
        (1, 28, 9),   # Brass - Bridge Theme B
        (3, 28, 10),  # Rhythm - 16-Bar Bridge
        # Solo 1: Tenor Sax (Bars 45-56)
        (0, 44, 11),  # Reeds - Solo 1 Pads
        (1, 44, 12),  # Brass - Solo 1 Pads
        (2, 44, 13),  # Solo 1 - Tenor Sax
        (3, 44, 14),  # Rhythm - Solo Backing
        # Solo 2: Muted Trumpet (Bars 57-68)
        (0, 56, 15),  # Reeds - Solo 2 Punches
        (2, 56, 16),  # Solo 2 - Muted Trumpet
        (3, 56, 14),  # Rhythm - Solo Backing (reused)
        # Shout Chorus (Bars 69-80)
        (0, 68, 17),  # Reeds - Shout Chorus
        (1, 68, 18),  # Brass - Shout Chorus Tutti
        (3, 68, 19),  # Rhythm - Shout Chorus
        # Coda & Grand Finale (Bars 81-100)
        (0, 80, 20),  # Reeds - Coda & Finale
        (1, 80, 21),  # Brass - Coda & Finale
        (3, 80, 22),  # Rhythm - Coda & Finale
    ]

    clips: list[dict[str, Any]] = []
    for clip_id, (lane, start_bar, pat_id) in enumerate(pattern_placements, start=1):
        clips.append({
            "id": clip_id,
            "lane": lane,
            "start": start_bar * TICKS_PER_BAR,
            "kind": "pattern",
            "patternId": pat_id,
        })

    # Automation Clip: Coda Dynamics on Lane 4 spanning Bars 81..100
    clips.append({
        "id": len(clips) + 1,
        "lane": 4,
        "start": 80 * TICKS_PER_BAR,
        "kind": "automation",
        "automationChannelId": CH_AUTO_CODA,
        "automationStart": 0,
        "automationLength": 20 * TICKS_PER_BAR,
    })

    return lanes, clips


# ---------------------------------------------------------------------------
# Assemble & Validate Full Schema v13 Project
# ---------------------------------------------------------------------------
def build_project() -> dict[str, Any]:
    channels, initialized_controls = build_channels()
    patterns = build_patterns()
    lanes, clips = build_arrangement()
    buses = build_buses()

    project = {
        "schemaVersion": SCHEMA_VERSION,
        "bpm": BPM,
        "channels": channels,
        "patterns": patterns,
        "lanes": lanes,
        "assets": [],
        "clips": clips,
        "buses": buses,
        "midiRoutes": [],
        "midiLinks": [],
        "autoInitializeControls": True,
        "initializedControls": initialized_controls,
    }
    validate_project(project)
    return project


def validate_project(project: dict[str, Any]) -> None:
    """Self-verify key schema v13 bounds and acyclic mixer routing before writing."""
    assert project["schemaVersion"] == 13
    assert project["bpm"] == 168.0
    assert len(project["channels"]) == 12
    assert len(project["buses"]) == 15
    assert project["buses"][0]["sends"] == []
    assert len(project["lanes"]) == 5

    # Verify acyclic bus routing via Kahn's algorithm
    bus_count = len(project["buses"])
    indeg = [0] * bus_count
    for src, bus in enumerate(project["buses"]):
        seen = set()
        for send in bus["sends"]:
            dst = send["destination"]
            assert 0 <= dst < bus_count and dst != src and dst not in seen
            assert 0.0 < send["gain"] <= 1.25
            seen.add(dst)
            indeg[dst] += 1
    queue = [i for i in range(bus_count) if indeg[i] == 0]
    visited = 0
    while queue:
        u = queue.pop()
        visited += 1
        for send in project["buses"][u]["sends"]:
            v = send["destination"]
            indeg[v] -= 1
            if indeg[v] == 0:
                queue.append(v)
    assert visited == bus_count, "Mixer routing contains a cycle!"

    # Verify patterns and note bounds
    pat_lengths: dict[int, int] = {}
    for pat in project["patterns"]:
        pat_len = pat["bars"] * TICKS_PER_BAR
        pat_lengths[pat["id"]] = pat_len
        assert len(pat["sequences"]) == len(project["channels"])
        for seq in pat["sequences"]:
            for note in seq["notes"]:
                assert 0 <= note["noteNumber"] <= 127
                assert 0 <= note["start"] < pat_len
                assert 1 <= note["duration"] and note["start"] + note["duration"] <= pat_len
                assert 0.0 <= note["velocity"] <= 1.0

    # Verify clips reach exactly 100 bars
    max_end = 0
    for clip in project["clips"]:
        assert 0 <= clip["lane"] < len(project["lanes"])
        if clip["kind"] == "pattern":
            end = clip["start"] + pat_lengths[clip["patternId"]]
        else:
            end = clip["start"] + clip["automationLength"]
        max_end = max(max_end, end)
    assert max_end == 100 * TICKS_PER_BAR, f"Expected 100 bars, got {max_end / TICKS_PER_BAR}"


def main() -> None:
    repo_root = Path(__file__).resolve().parent.parent
    out_path = repo_root / "samples" / "Midnight Ballroom.musika"
    out_path.parent.mkdir(parents=True, exist_ok=True)

    project = build_project()
    encoded = json.dumps(project, indent=2) + "\n"
    out_path.write_text(encoded, encoding="utf-8", newline="\n")

    total_notes = sum(
        len(seq["notes"])
        for pat in project["patterns"]
        for seq in pat["sequences"]
    )
    size_kb = os.path.getsize(out_path) / 1024.0
    print(
        f"Wrote {out_path} ({size_kb:.1f} KB): "
        f"{len(project['channels'])} channels, {len(project['buses'])} buses, "
        f"{len(project['patterns'])} patterns, {len(project['clips'])} clips, "
        f"{total_notes} notes, 100 bars @ {BPM:.1f} BPM."
    )


if __name__ == "__main__":
    main()
