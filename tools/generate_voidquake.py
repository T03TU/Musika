# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 MusikaAudio

"""Deterministic Musika schema v13 generator for the dubstep demo 'Voidquake'.

Produces ``samples/Voidquake.musika``: 64 bars of half-time dubstep at 140 BPM
in F minor (intro, build, drop, breakdown, build, drop 2). Uses OCTAFORM only
(808 Sub Lab, GM synth programs, Analog 808 drum kit) so no external samples are
needed. Re-uses the validated patch/bus helpers from
``generate_midnight_ballroom.py``. Python 3 standard library only.
"""

from __future__ import annotations

import json
import os
import sys
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
from generate_midnight_ballroom import (  # noqa: E402
    TICKS_PER_BAR,
    _base_octaform_patch,
    _bus,
    _compressor_slot,
    _eq_params,
    _octaform_channel,
    _reverb_slot,
    midi,
)

SCHEMA_VERSION = 13
BPM = 140.0
STEP = 240  # 16th note at 960 PPQ
BAR = TICKS_PER_BAR

CH_SUB, CH_WOBBLE, CH_GROWL, CH_PAD, CH_LEAD, CH_DRUMS, CH_RISER = range(1, 8)
CHANNELS = list(range(1, 8))
MONO = {CH_SUB, CH_WOBBLE, CH_GROWL, CH_LEAD}

KICK, CLAP, SNARE, CHH, OHH, CRASH, TOM_LO, TOM_MID, TOM_HI = 36, 39, 38, 42, 46, 49, 45, 47, 50

# Four-bar F minor loop: Fm | Fm | Db | Eb
ROOTS = ["F", "F", "Db", "Eb"]
SUB_NOTE = {"F": "F1", "Db": "Db1", "Eb": "Eb1"}
BASS_NOTE = {"F": "F2", "Db": "Db2", "Eb": "Eb2"}
PAD_CHORD = {
    "F": ["F3", "Ab3", "C4", "Eb4"],
    "Db": ["Db3", "F3", "Ab3", "C4"],
    "Eb": ["Eb3", "G3", "Bb3", "D4"],
}


class Pat:
    def __init__(self, pid: int, name: str, bars: int) -> None:
        self.id, self.name, self.bars = pid, name, bars
        self.length = bars * BAR
        self.notes: dict[int, list[dict[str, Any]]] = {c: [] for c in CHANNELS}

    def add(self, ch: int, pitch: int | str, start: int, dur: int, vel: float) -> None:
        n = midi(pitch) if isinstance(pitch, str) else int(pitch)
        if start < 0 or start >= self.length:
            return
        dur = max(1, min(int(dur), self.length - start))
        self.notes[ch].append({
            "noteNumber": n, "start": int(start), "duration": dur,
            "velocity": round(max(0.05, min(1.0, vel)), 3),
        })

    def build(self) -> dict[str, Any]:
        seqs = []
        for c in CHANNELS:
            ns = sorted(self.notes[c], key=lambda x: (x["start"], x["noteNumber"]))
            if c in MONO:
                for a, b in zip(ns, ns[1:]):
                    room = b["start"] - a["start"] - 10
                    if room >= 1 and a["duration"] > room:
                        a["duration"] = room
            seqs.append({"channelId": c, "steps": [], "notes": ns})
        return {"id": self.id, "name": self.name, "bars": self.bars, "sequences": seqs}


# ---------------------------------------------------------------------------
# Drums (half-time: kick on 1, snare+clap on beat 3)
# ---------------------------------------------------------------------------
def hats(p: Pat, bar: int, every: int = 2, vel: float = 0.5) -> None:
    for s in range(0, 16, every):
        accent = 1.0 if s % 4 == 0 else 0.78
        p.add(CH_DRUMS, CHH, bar * BAR + s * STEP, 110, vel * accent)


def halftime(p: Pat, bar: int, *, kick2: bool = False, vel: float = 1.0) -> None:
    t = bar * BAR
    p.add(CH_DRUMS, KICK, t, 400, 0.98 * vel)
    if kick2:
        p.add(CH_DRUMS, KICK, t + 10 * STEP, 360, 0.88 * vel)
    p.add(CH_DRUMS, SNARE, t + 8 * STEP, 420, 0.98 * vel)
    p.add(CH_DRUMS, CLAP, t + 8 * STEP, 380, 0.80 * vel)


def drum_fill(p: Pat, bar: int) -> None:
    t = bar * BAR
    for i, (tom, v) in enumerate([(TOM_HI, .8), (TOM_HI, .82), (TOM_MID, .85), (TOM_MID, .88),
                                  (TOM_LO, .92), (TOM_LO, .94), (SNARE, .96), (SNARE, 1.0)]):
        p.add(CH_DRUMS, tom, t + 8 * STEP + i * STEP, 220, v)
    p.add(CH_DRUMS, KICK, t, 400, 0.98)


def drums_intro() -> Pat:
    p = Pat(1, "Drums - Intro", 8)
    for b in range(8):
        hats(p, b, 2, 0.34 if b < 4 else 0.42)
        if b >= 4:
            halftime(p, b, vel=0.80)
    return p


def drums_build() -> Pat:
    p = Pat(2, "Drums - Build", 8)
    for b in range(8):
        hats(p, b, 2 if b < 6 else 1, 0.46 + 0.03 * b)
        p.add(CH_DRUMS, KICK, b * BAR, 400, 0.95)
        if b < 4:
            p.add(CH_DRUMS, SNARE, b * BAR + 8 * STEP, 420, 0.92)
            p.add(CH_DRUMS, CLAP, b * BAR + 8 * STEP, 380, 0.76)
    # accelerating snare roll: 1/4 -> 1/8 -> 1/16 -> 1/32
    rolls = {4: (480, 8), 5: (480, 8), 6: (240, 16), 7: (120, 32)}
    for b, (gap, count) in rolls.items():
        start = b * BAR + (BAR - gap * count)
        for i in range(count):
            v = 0.55 + 0.45 * ((b - 4) * 0.25 + i / count * 0.25)
            p.add(CH_DRUMS, SNARE, start + i * gap, min(gap, 200), min(1.0, v))
    return p


def drums_drop(pid: int, name: str, variant: int) -> Pat:
    p = Pat(pid, name, 16)
    p.add(CH_DRUMS, CRASH, 0, 1800, 0.95)
    for b in range(16):
        hats(p, b, 2, 0.52)
        if b % 4 == 3 and variant == 2:
            hats(p, b, 1, 0.5)
        halftime(p, b, kick2=(b % 2 == 1) or variant == 2)
        p.add(CH_DRUMS, OHH, b * BAR + 14 * STEP, 200, 0.55)
        if b == 7:
            drum_fill(p, b)
        if b == 15:
            drum_fill(p, b)
        if b % 8 == 0 and b > 0:
            p.add(CH_DRUMS, CRASH, b * BAR, 1500, 0.85)
    return p


def drums_break() -> Pat:
    p = Pat(4, "Drums - Breakdown", 8)
    for b in range(4, 8):
        hats(p, b, 4, 0.3 + 0.04 * (b - 4))
        if b >= 6:
            p.add(CH_DRUMS, KICK, b * BAR, 400, 0.85)
            p.add(CH_DRUMS, KICK, b * BAR + 8 * STEP, 400, 0.80)
    return p


# ---------------------------------------------------------------------------
# Sub-bass, wobble, growl
# ---------------------------------------------------------------------------
def sub_drop(pid: int, name: str, bars: int) -> Pat:
    p = Pat(pid, name, bars)
    for b in range(bars):
        root = ROOTS[b % 4]
        t = b * BAR
        note = SUB_NOTE[root]
        p.add(CH_SUB, note, t, 3 * 480 + 1500, 0.95)  # hold, short gap before beat 4&
        if b % 2 == 1:
            p.add(CH_SUB, note, t + 14 * STEP, 440, 0.88)
    return p


def sub_pad_break() -> Pat:
    p = Pat(5, "Sub - Breakdown", 8)
    for b in range(4, 8):
        p.add(CH_SUB, SUB_NOTE[ROOTS[b % 4]], b * BAR, BAR - 80, 0.8)
    return p


# wobble rhythms per bar: list of (start tick offset, dur, octave_up?)
def _eighths() -> list[tuple[int, int, bool]]:
    return [(i * 480, 400, False) for i in range(8)]


def _triplets() -> list[tuple[int, int, bool]]:
    return [(i * 320, 270, i % 6 == 5) for i in range(12)]


def _syncopated() -> list[tuple[int, int, bool]]:
    return [(0, 1440, False), (1440, 480, True), (1920, 960, False),
            (2880, 480, False), (3360, 240, True), (3600, 240, True)]


def _gallop() -> list[tuple[int, int, bool]]:
    r = [(0, 700, False), (720, 220, False), (960, 700, False), (1680, 220, False)]
    r += [(1920 + i * 240, 200, i % 4 == 3) for i in range(8)]
    return r


def _machine() -> list[tuple[int, int, bool]]:
    return [(i * 480, 400, False) for i in range(6)] + [(2880 + i * 240, 200, i == 3) for i in range(4)]


def wobble_drop(pid: int, name: str, variant: int) -> Pat:
    p = Pat(pid, name, 16)
    rhythms = [_eighths, _triplets, _eighths, _syncopated,
               _eighths, _gallop, _triplets, _machine]
    if variant == 2:
        rhythms = [_triplets, _eighths, _gallop, _syncopated,
                   _machine, _triplets, _gallop, _machine]
    for b in range(16):
        root = ROOTS[b % 4]
        note = BASS_NOTE[root]
        base = midi(note)
        for i, (off, dur, up) in enumerate(rhythms[b // 2]()):
            pitch = base + (12 if up else 0)
            vel = 0.92 if i % 2 == 0 else 0.80
            p.add(CH_WOBBLE, pitch, b * BAR + off, dur, vel)
    return p


def growl_drop(pid: int, name: str, variant: int) -> Pat:
    """Upper reese/growl layer: sparse call-and-response answers."""
    p = Pat(pid, name, 16)
    for b in range(16):
        if b % 4 not in (1, 3) and variant == 1:
            continue
        root = ROOTS[b % 4]
        base = midi(BASS_NOTE[root]) + 12
        t = b * BAR
        for k, off in enumerate([2400, 2880, 3120, 3360, 3600] if variant == 1 else [1920, 2160, 2400, 2880, 3120, 3360]):
            p.add(CH_GROWL, base + (7 if k == 3 else 0) + (12 if k == 4 else 0), t + off, 200, 0.85)
    return p


def wobble_build() -> Pat:
    p = Pat(6, "Wobble - Build", 8)
    for b in range(4, 8):
        base = midi("F2")
        step = 480 if b < 6 else 240
        for t in range(0, BAR, step):
            p.add(CH_WOBBLE, base + (b - 4) * 2, b * BAR + t, step - 60, 0.70 + 0.05 * (b - 4))
    return p


# ---------------------------------------------------------------------------
# Pad, lead, riser
# ---------------------------------------------------------------------------
def pad_pat(pid: int, name: str, bars: int, vel: float, start_bar: int = 0) -> Pat:
    p = Pat(pid, name, bars)
    for b in range(start_bar, bars):
        for n in PAD_CHORD[ROOTS[b % 4]]:
            p.add(CH_PAD, n, b * BAR, BAR - 60, vel)
    return p


# Breakdown melody (bar offset within 4-bar phrase, tick, note, dur)
MELODY = [
    (0, 0, "C5", 1440), (0, 1440, "Eb5", 480), (0, 1920, "F5", 1920),
    (1, 0, "G5", 960), (1, 960, "F5", 960), (1, 1920, "Eb5", 1920),
    (2, 0, "Db5", 1440), (2, 1440, "F5", 480), (2, 1920, "Ab5", 1920),
    (3, 0, "G5", 960), (3, 960, "Eb5", 960), (3, 1920, "D5", 960), (3, 2880, "Eb5", 960),
]


def lead_break() -> Pat:
    p = Pat(8, "Lead - Breakdown", 8)
    for rep in range(2):
        for bo, tk, note, dur in MELODY:
            hi = 12 if rep == 1 and note in ("C5", "Db5") else 0
            p.add(CH_LEAD, midi(note) + hi, (rep * 4 + bo) * BAR + tk, dur - 40, 0.78 + 0.08 * rep)
    return p


def lead_drop2() -> Pat:
    p = Pat(9, "Lead - Drop 2 Stabs", 16)
    for b in range(0, 16, 2):
        root = midi(BASS_NOTE[ROOTS[b % 4]]) + 24
        for off in (0, 1440, 2400):
            p.add(CH_LEAD, root + (7 if off == 1440 else 0), b * BAR + off, 360, 0.82)
    return p


def riser_pat(pid: int, name: str, bars: int, vel: float) -> Pat:
    p = Pat(pid, name, bars)
    p.add(CH_RISER, "C4", 0, bars * BAR - 20, vel)
    return p


# ---------------------------------------------------------------------------
# Channels & mixer
# ---------------------------------------------------------------------------
def build_channels() -> list[dict[str, Any]]:
    fx_dry = {"reverbEnabled": False, "reverbMix": 0.0}
    return [
        _octaform_channel(
            CH_SUB, "808 Sub", 0.90, 0.0, 1, 0xFF7B5CF0, 7,
            _base_octaform_patch(
                mode=2, program=1, kit_index=0,
                macros=[0.6, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5],
                vol_env=(0.002, 0.010, 0.400, 0.90, 0.120),
                flt_env=(0.002, 0.010, 0.300, 0.80, 0.120),
                fx_overrides={**fx_dry, "satDrive": 0.28, "masterGain": 0.78},
                base_octave=1,
            ),
        ),
        _octaform_channel(
            CH_WOBBLE, "Wobble Bass", 0.82, 0.0, 2, 0xFFE06C75, 7,
            _base_octaform_patch(
                program=39,  # Synth Bass 1
                macros=[0.85, 0.80, 0.30, 0.60, 0.40, 0.70, 0.50, 0.60],
                vol_env=(0.003, 0.010, 0.250, 0.85, 0.060),
                flt_env=(0.002, 0.010, 0.180, 0.55, 0.060),
                fx_overrides={**fx_dry, "satDrive": 0.55, "chorusEnabled": True,
                              "chorusRateHz": 0.6, "chorusMix": 0.25, "masterGain": 0.72},
                base_octave=2,
            ),
        ),
        _octaform_channel(
            CH_GROWL, "Growl Layer", 0.66, 0.0, 3, 0xFFF6B95F, 18,
            _base_octaform_patch(
                program=40,  # Synth Bass 2
                macros=[0.80, 0.85, 0.40, 0.70, 0.50, 0.75, 0.50, 0.60],
                vol_env=(0.003, 0.010, 0.220, 0.80, 0.060),
                flt_env=(0.002, 0.010, 0.150, 0.50, 0.060),
                fx_overrides={"satDrive": 0.65, "delayEnabled": True, "delayTimeSec": 0.2143,
                              "delayFeedback": 0.30, "delayMix": 0.18, "reverbMix": 0.10,
                              "masterGain": 0.68},
                base_octave=3,
            ),
        ),
        _octaform_channel(
            CH_PAD, "Dark Pad", 0.58, 0.0, 4, 0xFF5CB8E6, 5,
            _base_octaform_patch(
                program=89,  # Pad 2 (warm)
                macros=[0.55, 0.40, 0.50, 0.50, 0.50, 0.45, 0.40, 0.50],
                vol_env=(0.350, 0.050, 0.600, 0.85, 0.800),
                flt_env=(0.400, 0.050, 0.600, 0.60, 0.700),
                fx_overrides={"satDrive": 0.08, "chorusEnabled": True, "chorusMix": 0.35,
                              "reverbMix": 0.30, "masterGain": 0.66},
                base_octave=3,
            ),
        ),
        _octaform_channel(
            CH_LEAD, "Saw Lead", 0.64, 0.0, 5, 0xFF73D085, 12,
            _base_octaform_patch(
                program=82,  # Lead 2 (sawtooth)
                macros=[0.70, 0.60, 0.40, 0.55, 0.50, 0.55, 0.45, 0.50],
                vol_env=(0.010, 0.020, 0.300, 0.80, 0.250),
                flt_env=(0.010, 0.020, 0.300, 0.60, 0.200),
                fx_overrides={"satDrive": 0.22, "delayEnabled": True, "delayTimeSec": 0.4286,
                              "delayFeedback": 0.38, "delayMix": 0.26, "reverbMix": 0.22,
                              "masterGain": 0.66},
                base_octave=4,
            ),
        ),
        _octaform_channel(
            CH_DRUMS, "Analog 808 Kit", 0.84, 0.0, 6, 0xFF9D86F2, 14,
            _base_octaform_patch(
                mode=1, program=1, kit_index=4,
                macros=[0.66, 0.44, 0.62, 0.30, 0.78, 0.22, 0.5, 0.5],
                vol_env=(0.002, 0.010, 0.400, 0.80, 0.200),
                flt_env=(0.002, 0.010, 0.300, 0.70, 0.200),
                drum_overrides={"roomMix": 0.14, "overheadWidth": 0.8, "tapeGlue": 0.45,
                                "kitPitchSemi": -1.0, "kitDecayScale": 1.1, "snareWire": 0.9},
                fx_overrides={"satDrive": 0.30, "reverbMix": 0.08, "masterGain": 0.76},
                base_octave=2,
            ),
        ),
        _octaform_channel(
            CH_RISER, "Riser FX", 0.48, 0.0, 7, 0xFF4EC9D6, 15,
            _base_octaform_patch(
                program=120,  # Reverse Cymbal
                macros=[0.5] * 8,
                vol_env=(0.050, 0.050, 0.500, 0.90, 0.300),
                flt_env=(0.050, 0.050, 0.500, 0.70, 0.300),
                fx_overrides={"reverbMix": 0.35, "masterGain": 0.62},
                base_octave=3,
            ),
        ),
    ]


def build_buses() -> list[dict[str, Any]]:
    return [
        _bus("Master", 0.90, 0.0, [],
             track_eq=_eq_params(60.0, 0.5, 0.8, 2000.0, 0.0, 1.0, 11000.0, 0.8, 0.75),
             effects=[_compressor_slot(-10.0, 3.0, 8.0, 90.0, 6.0, 1.0)]),
        _bus("808 Sub", 0.88, 0.0, [(0, 1.0)], stereo_width=0.0),
        _bus("Wobble Bass", 0.80, 0.0, [(0, 1.0), (8, 0.06)], stereo_width=0.70,
             track_eq=_eq_params(90.0, -2.5, 0.8, 900.0, 1.5, 1.0, 6000.0, 0.5, 0.8)),
        _bus("Growl Layer", 0.66, 0.12, [(0, 1.0), (8, 0.18)], stereo_width=1.30),
        _bus("Dark Pad", 0.58, -0.10, [(0, 1.0), (8, 0.35)], stereo_width=1.35,
             track_eq=_eq_params(200.0, -4.0, 0.8, 1000.0, 0.0, 1.0, 8000.0, 0.0, 0.8)),
        _bus("Saw Lead", 0.64, 0.08, [(0, 1.0), (8, 0.30)], stereo_width=1.20),
        _bus("Analog 808 Kit", 0.84, 0.0, [(0, 1.0), (8, 0.12)],
             effects=[_compressor_slot(-14.0, 3.5, 6.0, 80.0, 4.0, 1.5)]),
        _bus("Riser FX", 0.46, 0.0, [(0, 1.0), (8, 0.30)], stereo_width=1.40),
        _bus("Void Hall", 0.72, 0.0, [(0, 1.0)],
             track_eq=_eq_params(250.0, -6.0, 0.8, 1000.0, 0.0, 1.0, 6500.0, -2.0, 0.8),
             effects=[_reverb_slot(78.0, 2.4, 28.0, 55.0, mix=1.0)]),
    ]


# ---------------------------------------------------------------------------
# Arrangement
# ---------------------------------------------------------------------------
def build_patterns_and_clips() -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    pats: list[Pat] = [
        drums_intro(),                                  # 1
        drums_build(),                                  # 2
        drums_drop(3, "Drums - Drop 1", 1),             # 3
        drums_break(),                                  # 4
        sub_pad_break(),                                # 5
        wobble_build(),                                 # 6
        pad_pat(7, "Pad - 8 bar", 8, 0.62),             # 7
        lead_break(),                                   # 8
        lead_drop2(),                                   # 9
        sub_drop(10, "Sub - Drop", 16),                 # 10
        wobble_drop(11, "Wobble - Drop 1", 1),          # 11
        growl_drop(12, "Growl - Drop 1", 1),            # 12
        riser_pat(13, "Riser - Build", 8, 0.80),        # 13
        drums_drop(14, "Drums - Drop 2", 2),            # 14
        wobble_drop(15, "Wobble - Drop 2", 2),          # 15
        growl_drop(16, "Growl - Drop 2", 2),            # 16
        pad_pat(17, "Pad - Drop", 16, 0.50),            # 17
    ]
    lanes = ["Drums", "Sub", "Wobble & Growl", "Pads & Lead", "FX Risers"]
    # (lane, start_bar, pattern_id). Sections: Intro 0-7, Build 8-15, Drop1 16-31,
    # Break 32-39, Build2 40-47, Drop2 48-63.
    place = [
        (0, 0, 1), (3, 0, 7),
        (0, 8, 2), (2, 8, 6), (3, 8, 7), (4, 8, 13),
        (0, 16, 3), (1, 16, 10), (2, 16, 11), (2, 16, 12), (3, 16, 17),
        (0, 32, 4), (1, 32, 5), (3, 32, 7), (3, 32, 8),
        (0, 40, 2), (2, 40, 6), (3, 40, 7), (4, 40, 13),
        (0, 48, 14), (1, 48, 10), (2, 48, 15), (2, 48, 16), (3, 48, 17), (3, 48, 9),
    ]
    clips = [{"id": i, "lane": lane, "start": bar * BAR, "kind": "pattern", "patternId": pid}
             for i, (lane, bar, pid) in enumerate(place, start=1)]
    return lanes, [p.build() for p in pats], clips


def validate(project: dict[str, Any]) -> None:
    assert len(project["channels"]) == 7
    nbus = len(project["buses"])
    for src, bus in enumerate(project["buses"]):
        for s in bus["sends"]:
            assert s["destination"] != src and 0 <= s["destination"] < nbus
            assert s["destination"] == 0 or project["buses"][s["destination"]]["sends"][0]["destination"] == 0
    lens = {}
    for pat in project["patterns"]:
        lens[pat["id"]] = pat["bars"] * BAR
        for seq in pat["sequences"]:
            for n in seq["notes"]:
                assert 0 <= n["noteNumber"] <= 127 and 0 <= n["start"] < lens[pat["id"]]
                assert n["start"] + n["duration"] <= lens[pat["id"]]
    end = max(c["start"] + lens[c["patternId"]] for c in project["clips"])
    assert end == 64 * BAR, end
    for c in project["clips"]:
        assert 0 <= c["lane"] < len(project["lanes"])


def main() -> None:
    lanes, patterns, clips = build_patterns_and_clips()
    project = {
        "schemaVersion": SCHEMA_VERSION,
        "bpm": BPM,
        "channels": build_channels(),
        "patterns": patterns,
        "lanes": lanes,
        "assets": [],
        "clips": clips,
        "buses": build_buses(),
        "midiRoutes": [],
        "midiLinks": [],
        "autoInitializeControls": True,
        "initializedControls": [],
    }
    validate(project)
    out = Path(__file__).resolve().parent.parent / "samples" / "Voidquake.musika"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(project, indent=2) + "\n", encoding="utf-8", newline="\n")
    notes = sum(len(s["notes"]) for p in patterns for s in p["sequences"])
    print(f"Wrote {out} ({os.path.getsize(out) / 1024:.1f} KB): {notes} notes, 64 bars @ {BPM} BPM.")


if __name__ == "__main__":
    main()
