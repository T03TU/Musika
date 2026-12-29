# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 MusikaAudio

"""Deterministic Musika schema v13 generator for the chiptune demo 'Pixel Plains'.

An original 8-bit platformer overworld theme (not a copy of any existing game
music): 156 BPM, C major with a flat-VII bridge, square-wave lead, off-beat
harmony stabs, bouncing octave bass, arpeggios, bell sparkle and electro
drums. Writes ``samples/Pixel Plains.musika`` (44 bars). Python 3 stdlib only.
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
    _octaform_channel,
    _reverb_slot,
    midi,
)

BPM = 156.0
BAR = TICKS_PER_BAR
E8 = BAR // 8  # eighth note = 480 ticks
S16 = BAR // 16

CH_LEAD, CH_HARM, CH_BASS, CH_ARP, CH_DRUMS, CH_BELL = range(1, 7)
CHANNELS = list(range(1, 7))
MONO = {CH_LEAD, CH_BASS}
KICK, SNARE, CHH, OHH = 36, 38, 42, 46

# chord name -> (bass root midi at octave 2, intervals)
MAJ, MIN = (0, 4, 7), (0, 3, 7)
CHORDS = {
    "C": (midi("C2"), MAJ), "F": (midi("F2"), MAJ), "G": (midi("G2"), MAJ),
    "Am": (midi("A2"), MIN), "Em": (midi("E2"), MIN),
    "Bb": (midi("Bb2"), MAJ), "Ab": (midi("Ab2"), MAJ),
}

# Melodies: per bar, list of (eighth slot, note, length in eighths)
A_MEL = [
    [(0, "E5", 1), (1, "G5", 1), (2, "E5", 1), (3, "C5", 1), (4, "D5", 2), (6, "E5", 2)],
    [(0, "A4", 1), (1, "C5", 1), (2, "E5", 1), (3, "C5", 1), (4, "A5", 2), (6, "G5", 2)],
    [(0, "A5", 1), (1, "G5", 1), (2, "F5", 1), (3, "A5", 1), (4, "G5", 2), (6, "F5", 2)],
    [(0, "D5", 1), (1, "E5", 1), (2, "F5", 1), (3, "G5", 1), (4, "G5", 4)],
    [(0, "E5", 1), (1, "G5", 1), (2, "C6", 2), (4, "B5", 1), (5, "G5", 1), (6, "E5", 2)],
    [(0, "A5", 2), (2, "E5", 1), (3, "A5", 1), (4, "C6", 2), (6, "B5", 1), (7, "A5", 1)],
    [(0, "F5", 1), (1, "A5", 1), (2, "C6", 1), (3, "A5", 1), (4, "G5", 1), (5, "F5", 1), (6, "E5", 1), (7, "D5", 1)],
    [(0, "D5", 2), (2, "G5", 2), (4, "G5", 1), (5, "B5", 1), (6, "D6", 2)],
]
A_CHORDS = ["C", "Am", "F", "G", "C", "Am", "F", "G"]

B_MEL = [
    [(0, "C6", 2), (2, "A5", 2), (4, "F5", 4)],
    [(0, "D6", 2), (2, "B5", 2), (4, "G5", 4)],
    [(0, "E5", 1), (1, "G5", 1), (2, "B5", 2), (4, "G5", 2), (6, "E5", 2)],
    [(0, "A5", 2), (2, "C6", 2), (4, "E6", 2), (6, "D6", 2)],
    [(0, "C6", 1), (1, "A5", 1), (2, "F5", 1), (3, "A5", 1), (4, "C6", 2), (6, "A5", 2)],
    [(0, "B5", 1), (1, "D6", 1), (2, "G6", 2), (4, "F6", 2), (6, "D6", 2)],
    [(0, "E6", 2), (2, "C6", 2), (4, "G5", 2), (6, "E5", 2)],
    [(0, "C5", 1), (1, "E5", 1), (2, "G5", 1), (3, "C6", 1), (4, "C6", 4)],
]
B_CHORDS = ["F", "G", "Em", "Am", "F", "G", "C", "C"]

BR_HALF = [
    [(0, "D5", 1), (1, "F5", 1), (2, "Bb5", 2), (4, "A5", 2), (6, "F5", 2)],
    [(0, "C5", 1), (1, "Eb5", 1), (2, "Ab5", 2), (4, "G5", 2), (6, "Eb5", 2)],
    [(0, "B4", 1), (1, "D5", 1), (2, "G5", 2), (4, "F5", 2), (6, "D5", 2)],
    [(0, "G5", 1), (1, "F5", 1), (2, "D5", 1), (3, "B4", 1), (4, "G4", 4)],
]
BR_MEL = BR_HALF + BR_HALF
BR_CHORDS = ["Bb", "Ab", "G", "G"] * 2

INTRO_MEL = [
    [(0, "G5", 1), (1, "E5", 1), (2, "C5", 1), (3, "E5", 1), (4, "G5", 4)],
    [(0, "F5", 1), (1, "D5", 1), (2, "B4", 1), (3, "D5", 1), (4, "G5", 1), (5, "B5", 1), (6, "D6", 2)],
]
INTRO_CHORDS = ["C", "G"]


class Pat:
    def __init__(self, pid: int, name: str, bars: int) -> None:
        self.id, self.name, self.bars = pid, name, bars
        self.length = bars * BAR
        self.notes: dict[int, list[dict[str, Any]]] = {c: [] for c in CHANNELS}

    def add(self, ch: int, pitch: int | str, start: int, dur: int, vel: float) -> None:
        n = midi(pitch) if isinstance(pitch, str) else int(pitch)
        if not 0 <= start < self.length:
            return
        dur = max(1, min(int(dur), self.length - start))
        self.notes[ch].append({"noteNumber": n, "start": int(start), "duration": dur,
                               "velocity": round(max(0.05, min(1.0, vel)), 3)})

    def build(self) -> dict[str, Any]:
        seqs = []
        for c in CHANNELS:
            ns = sorted(self.notes[c], key=lambda x: (x["start"], x["noteNumber"]))
            if c in MONO:
                for a, b in zip(ns, ns[1:]):
                    room = b["start"] - a["start"] - 8
                    if room >= 1 and a["duration"] > room:
                        a["duration"] = room
            seqs.append({"channelId": c, "steps": [], "notes": ns})
        return {"id": self.id, "name": self.name, "bars": self.bars, "sequences": seqs}


def lead(p: Pat, mel: list, vel: float = 0.86) -> None:
    for b, bar in enumerate(mel):
        for slot, note, ln in bar:
            p.add(CH_LEAD, note, b * BAR + slot * E8, ln * E8 - 40, vel)


def harmony(p: Pat, chords: list[str], vel: float = 0.55) -> None:
    """Off-beat stabs on the 'and' of every beat (classic platformer pump)."""
    for b, name in enumerate(chords):
        root, iv = CHORDS[name]
        for slot in (1, 3, 5, 7):
            for i in iv[1:]:
                p.add(CH_HARM, root + 24 + i, b * BAR + slot * E8, E8 - 60, vel)


def bass(p: Pat, chords: list[str], vel: float = 0.88, walking: bool = False) -> None:
    for b, name in enumerate(chords):
        root, iv = CHORDS[name]
        for slot in range(8):
            if walking:
                pitch = root + [0, 7, 12, 7][slot // 2 % 4]
                if slot % 2:
                    continue
                p.add(CH_BASS, pitch, b * BAR + slot * E8, 2 * E8 - 60, vel)
            else:
                pitch = root + (12 if slot % 2 else 0)
                p.add(CH_BASS, pitch, b * BAR + slot * E8, E8 - 50, vel if slot % 2 == 0 else vel * 0.85)


def arp(p: Pat, chords: list[str], vel: float = 0.5) -> None:
    for b, name in enumerate(chords):
        root, iv = CHORDS[name]
        cyc = [0, iv[1], iv[2], 12, iv[2], iv[1]]
        for i in range(16):
            p.add(CH_ARP, root + 24 + cyc[i % 6], b * BAR + i * S16, S16 - 30, vel * (1.0 if i % 4 == 0 else 0.8))


def drums(p: Pat, bars: int, start: int = 0, fill_last: bool = False) -> None:
    for b in range(start, bars):
        t = b * BAR
        for slot in range(8):
            p.add(CH_DRUMS, CHH, t + slot * E8, 120, 0.50 if slot % 2 == 0 else 0.38)
        for slot in (0, 4):
            p.add(CH_DRUMS, KICK, t + slot * E8, 300, 0.95)
        p.add(CH_DRUMS, KICK, t + 3 * E8, 300, 0.7) if b % 2 == 1 else None
        for slot in (2, 6):
            p.add(CH_DRUMS, SNARE, t + slot * E8, 300, 0.88)
        if fill_last and b == bars - 1:
            for i in range(4):
                p.add(CH_DRUMS, SNARE, t + 6 * E8 + i * S16 // 1 * 1 // 2 * 2, 120, 0.7 + 0.08 * i)


def bell(p: Pat, mel: list, vel: float = 0.5) -> None:
    """Glockenspiel doubling the lead two octaves up on beat-landing notes."""
    for b, bar in enumerate(mel):
        for slot, note, ln in bar:
            if slot % 4 == 0 and ln >= 2:
                p.add(CH_BELL, midi(note) + 12, b * BAR + slot * E8, 700, vel)


def section_intro() -> Pat:
    p = Pat(1, "Intro - Level Start", 2)
    lead(p, INTRO_MEL)
    bass(p, INTRO_CHORDS, walking=True)
    harmony(p, INTRO_CHORDS)
    return p


def section_a(pid: int, name: str, sparkle: bool) -> Pat:
    p = Pat(pid, name, 8)
    lead(p, A_MEL)
    harmony(p, A_CHORDS)
    bass(p, A_CHORDS)
    drums(p, 8, fill_last=True)
    if sparkle:
        arp(p, A_CHORDS, 0.34)
        bell(p, A_MEL)
    return p


def section_b() -> Pat:
    p = Pat(3, "B - Sky Run", 8)
    lead(p, B_MEL, 0.88)
    arp(p, B_CHORDS, 0.40)
    bass(p, B_CHORDS)
    drums(p, 8, fill_last=True)
    bell(p, B_MEL)
    return p


def section_bridge() -> Pat:
    p = Pat(4, "Bridge - Underground", 8)
    lead(p, BR_MEL, 0.80)
    harmony(p, BR_CHORDS, 0.45)
    bass(p, BR_CHORDS, vel=0.85, walking=True)
    for b in range(8):
        t = b * BAR
        p.add(CH_DRUMS, KICK, t, 300, 0.9)
        p.add(CH_DRUMS, SNARE, t + 4 * E8, 300, 0.8)
        for slot in range(0, 8, 2):
            p.add(CH_DRUMS, CHH, t + slot * E8, 120, 0.4)
    return p


def section_coda() -> Pat:
    p = Pat(6, "Coda - Flagpole", 2)
    seq = [("C5", 0), ("E5", 1), ("G5", 2), ("C6", 3), ("E6", 4), ("G6", 5), ("C7", 6)]
    for note, slot in seq:
        p.add(CH_LEAD, note, slot * E8 // 2 * 1, E8 // 2 - 20, 0.9)
        p.add(CH_BELL, midi(note) + 0, slot * E8 // 2, E8, 0.6)
    for slot, note in [(8, "C6"), (8, "E6"), (8, "G6")]:
        p.add(CH_ARP, note, slot * E8 // 2 * 2 // 2, 2 * BAR - 4 * E8 - 200, 0.6)
    p.add(CH_LEAD, "C6", BAR, BAR + BAR // 2, 0.92)
    p.add(CH_BASS, "C2", 0, 2 * BAR - 400, 0.92)
    p.add(CH_DRUMS, KICK, BAR, 300, 0.95)
    p.add(CH_DRUMS, SNARE, BAR, 400, 0.95)
    return p


def channels() -> list[dict[str, Any]]:
    dry = {"reverbEnabled": False, "reverbMix": 0.0, "satDrive": 0.06}
    sq = lambda **kw: _base_octaform_patch(program=81, **kw)  # noqa: E731
    return [
        _octaform_channel(CH_LEAD, "Square Lead", 0.80, 0.0, 1, 0xFFE06C75, 12, sq(
            macros=[0.75, 0.30, 0.55, 0.50, 0.50, 0.50, 0.45, 0.50],
            vol_env=(0.002, 0.010, 0.150, 0.90, 0.060), flt_env=(0.002, 0.010, 0.150, 0.80, 0.060),
            fx_overrides={**dry, "reverbEnabled": True, "reverbMix": 0.06, "masterGain": 0.70},
            base_octave=5)),
        _octaform_channel(CH_HARM, "Pulse Harmony", 0.52, -0.25, 2, 0xFFF6B95F, 12, sq(
            macros=[0.60, 0.30, 0.50, 0.50, 0.50, 0.50, 0.45, 0.50],
            vol_env=(0.002, 0.010, 0.090, 0.40, 0.040), flt_env=(0.002, 0.010, 0.090, 0.40, 0.040),
            fx_overrides={**dry, "masterGain": 0.64}, base_octave=4)),
        _octaform_channel(CH_BASS, "Triangle Bass", 0.84, 0.0, 3, 0xFF73D085, 7, _base_octaform_patch(
            program=39, macros=[0.60, 0.35, 0.40, 0.50, 0.40, 0.40, 0.50, 0.50],
            vol_env=(0.002, 0.010, 0.140, 0.75, 0.050), flt_env=(0.002, 0.010, 0.120, 0.60, 0.050),
            fx_overrides={**dry, "reverbEnabled": False, "masterGain": 0.76}, base_octave=2)),
        _octaform_channel(CH_ARP, "Arp Chip", 0.46, 0.25, 4, 0xFF5CB8E6, 12, sq(
            macros=[0.55, 0.25, 0.50, 0.50, 0.50, 0.50, 0.45, 0.50],
            vol_env=(0.002, 0.005, 0.070, 0.35, 0.030), flt_env=(0.002, 0.005, 0.070, 0.35, 0.030),
            fx_overrides={**dry, "masterGain": 0.62}, base_octave=4)),
        _octaform_channel(CH_DRUMS, "Noise Drums", 0.78, 0.0, 5, 0xFF9D86F2, 14, _base_octaform_patch(
            mode=1, program=1, kit_index=3, macros=[0.66, 0.44, 0.62, 0.30, 0.78, 0.22, 0.5, 0.5],
            vol_env=(0.002, 0.010, 0.300, 0.80, 0.150), flt_env=(0.002, 0.010, 0.300, 0.70, 0.150),
            drum_overrides={"roomMix": 0.04, "overheadWidth": 0.4, "tapeGlue": 0.30,
                            "kitPitchSemi": 2.0, "kitDecayScale": 0.7, "snareWire": 1.1},
            fx_overrides={**dry, "satDrive": 0.18, "masterGain": 0.72}, base_octave=2)),
        _octaform_channel(CH_BELL, "Coin Bells", 0.50, 0.15, 6, 0xFFE5C07B, 18, _base_octaform_patch(
            program=10, macros=[0.60, 0.40, 0.50, 0.50, 0.50, 0.50, 0.45, 0.50],
            vol_env=(0.002, 0.010, 0.400, 0.30, 0.250), flt_env=(0.002, 0.010, 0.300, 0.40, 0.200),
            fx_overrides={"reverbMix": 0.12, "masterGain": 0.62}, base_octave=5)),
    ]


def buses() -> list[dict[str, Any]]:
    return [
        _bus("Master", 0.90, 0.0, [], effects=[_compressor_slot(-12.0, 2.5, 8.0, 100.0, 6.0, 0.8)]),
        _bus("Square Lead", 0.80, 0.0, [(0, 1.0), (7, 0.08)]),
        _bus("Pulse Harmony", 0.52, -0.25, [(0, 1.0)]),
        _bus("Triangle Bass", 0.84, 0.0, [(0, 1.0)], stereo_width=0.0),
        _bus("Arp Chip", 0.46, 0.25, [(0, 1.0), (7, 0.10)]),
        _bus("Noise Drums", 0.78, 0.0, [(0, 1.0)]),
        _bus("Coin Bells", 0.50, 0.15, [(0, 1.0), (7, 0.20)]),
        _bus("Cartridge Room", 0.50, 0.0, [(0, 1.0)], effects=[_reverb_slot(30.0, 0.8, 8.0, 60.0, mix=1.0)]),
    ]


def main() -> None:
    pats = [section_intro(), section_a(2, "A - Overworld Theme", False), section_b(),
            section_bridge(), section_a(5, "A' - Theme with Sparkle", True), section_coda()]
    lanes = ["Level Theme"]
    # intro 0-1, A 2-9, B 10-17, A 18-25, Bridge 26-33, A' 34-41, coda 42-43
    order = [(0, 1), (2, 2), (10, 3), (18, 2), (26, 4), (34, 5), (42, 6)]
    clips = [{"id": i, "lane": 0, "start": bar * BAR, "kind": "pattern", "patternId": pid}
             for i, (bar, pid) in enumerate(order, start=1)]
    project = {
        "schemaVersion": 13, "bpm": BPM, "channels": channels(),
        "patterns": [p.build() for p in pats], "lanes": lanes, "assets": [],
        "clips": clips, "buses": buses(), "midiRoutes": [], "midiLinks": [],
        "autoInitializeControls": True, "initializedControls": [],
    }
    lens = {p["id"]: p["bars"] * BAR for p in project["patterns"]}
    for p in project["patterns"]:
        for s in p["sequences"]:
            for n in s["notes"]:
                assert 0 <= n["noteNumber"] <= 127 and n["start"] + n["duration"] <= lens[p["id"]]
    assert max(c["start"] + lens[c["patternId"]] for c in clips) == 44 * BAR
    out = Path(__file__).resolve().parent.parent / "samples" / "Pixel Plains.musika"
    out.write_text(json.dumps(project, indent=2) + "\n", encoding="utf-8", newline="\n")
    notes = sum(len(s["notes"]) for p in project["patterns"] for s in p["sequences"])
    print(f"Wrote {out} ({os.path.getsize(out) / 1024:.1f} KB): {notes} notes, 44 bars @ {BPM} BPM.")


if __name__ == "__main__":
    main()
