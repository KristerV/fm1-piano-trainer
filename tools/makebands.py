#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The BAND game's built-in songs, written readably, turned into C (firmware/src/trainer_bands.h, between the
makebands markers). Edit a song here, then: python3 tools/makebands.py && ~/fm1/rebuild.sh fw

A song: name, tempo (quarters a minute), steps a bar (16 in 4/4, 12 in 3/4), parts in the order they are learned.
  drums  {lane: "x...x..."}: one character a sixteenth, x a hit; the lanes are SLOOP's sixteen sounds, each on its
         white key from F3: KICK F3, SNARE A3, CLAP B3, HAT C4, OPEN D4, RIM F4, LOWTOM A4, HITOM B4, CRASH C5,
         RIDE D5, SHAKER E5, CONGA F5, BELL G5. A part's loop is its pattern's length.
  notes  "C4:4 E4:4 -:8": a note (C D E F G A B, # or b, octave) and its length in sixteenths, - a rest. Every
         note on the keys (F3 .. G5); oct: the sound that many octaves away (a bass -1).
  sound  Felucca's engine and preset (engines.c): drums (10, kit 0 DRUM, 1 DEEP, 2 TIGHT, 3 PERC).
The melodies are old public domain tunes.
"""
import re
import sys
from pathlib import Path

BANDS = Path(__file__).resolve().parents[1] / "firmware/src/trainer_bands.h"
BEGIN, END = "/* makebands.py: begin */", "/* makebands.py: end */"
LANES = {"KICK": 0, "KICK2": 1, "SNARE": 2, "CLAP": 3, "HAT": 4, "OPEN": 5, "PEDAL": 6, "RIM": 7, "SNARE2": 8,
         "LOWTOM": 9, "HITOM": 10, "CRASH": 11, "RIDE": 12, "SHAKER": 13, "CONGA": 14, "BELL": 15}
WHITE = [0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26]
NN = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
DRUM, DEEP, TIGHT, PERC = (10, 0), (10, 1), (10, 2), (10, 3)
SUB_BASS, FM_BASS = (0, 7), (12, 2)
PIANO, EPIANO, ORGAN, BELLS, MARIMBA, STRINGS, BRASS = (4, 0), (12, 0), (7, 0), (12, 1), (9, 1), (0, 11), (0, 9)


def bars(*b):
    return " ".join(b)


def boogie(root):                                       # the boogie-woogie walk, eighths: 1 3 5 6 b7 6 5 3
    r = {"C": "C4 E4 G4 A4 A#4 A4 G4 E4", "F": "F3 A3 C4 D4 D#4 D4 C4 A3", "G": "G3 B3 D4 E4 F4 E4 D4 B3"}[root]
    return " ".join(n + ":2" for n in r.split())


SONGS = [
    dict(name="ROCK N ROLL", bpm=110, bar=16, parts=[
        ("DRUMS", DRUM, 0, {"KICK": "x.......x.......", "SNARE": "....x.......x...", "HAT": "x.x.x.x.x.x.x.x."}),
        ("BASS", FM_BASS, -1, bars(*[boogie("C")] * 7, boogie("G"))),
        ("MELODY", BRASS, 0, bars(                      # When the Saints Go Marching In
            "-:4 C4:4 E4:4 F4:4", "G4:16", "-:4 C4:4 E4:4 F4:4", "G4:16",
            "-:4 C4:4 E4:4 F4:4", "G4:8 E4:8", "C4:8 E4:8", "D4:16")),
    ]),
    dict(name="REGGAE", bpm=80, bar=16, parts=[
        ("DRUMS", DRUM, 0, {"KICK": "........x.......", "RIM": "........x.......", "HAT": "..x...x...x...x."}),
        ("BASS", SUB_BASS, -1, bars(*[{"C": "C4:6 -:2 E4:2 G4:2 -:4", "F": "F3:6 -:2 A3:2 C4:2 -:4",
                                       "G": "G3:6 -:2 B3:2 D4:2 -:4"}[c] for c in "CCFCCGCC"])),
        ("MELODY", ORGAN, 0, bars(                      # Michael, Row the Boat Ashore
            "C4:4 E4:4 G4:6 E4:2", "G4:4 A4:4 G4:8", "E4:4 G4:4 A4:8", "G4:16",
            "E4:4 G4:4 G4:6 E4:2", "F4:4 E4:4 D4:8", "C4:4 D4:4 E4:6 D4:2", "C4:16")),
    ]),
    dict(name="HIP HOP", bpm=90, bar=16, parts=[
        ("DRUMS", DEEP, 0, {"KICK": "x.........x.....", "SNARE": "....x.......x...", "HAT": "x.x.x.x.x.x.x.x."}),
        ("BASS", SUB_BASS, -1, bars("D4:6 -:2 D4:2 -:2 D4:4", "A3:6 -:2 A3:2 -:2 E4:4",
                                    "D4:6 -:2 D4:2 -:2 D4:4", "F3:6 -:2 F3:2 -:2 C4:4")),
        ("MELODY", EPIANO, 0, bars(                     # Grieg, In the Hall of the Mountain King (in D minor)
            "D4:2 E4:2 F4:2 G4:2 A4:2 F4:2 A4:4", "G#4:2 E4:2 G#4:4 G4:2 D#4:2 G4:4",
            "D4:2 E4:2 F4:2 G4:2 A4:2 F4:2 A4:2 D5:2", "C5:2 A4:2 F4:2 A4:2 C5:8")),
    ]),
    dict(name="LATIN", bpm=100, bar=16, parts=[
        ("DRUMS", PERC, 0, {"KICK": "x.......x.......", "RIM": "....x.......x...", "SHAKER": "x.x.x.x.x.x.x.x."}),
        ("BASS", SUB_BASS, -1, bars(*[{"C": "C4:4 -:4 G3:4 -:4", "G": "G3:4 -:4 D4:4 -:4"}[c] for c in "CCGC"])),
        ("MELODY", MARIMBA, 0, bars(                    # La Cucaracha
            "G4:2 G4:2 G4:2 C5:6 E5:4", "G4:2 G4:2 G4:2 C5:6 E5:4",
            "C5:2 C5:2 B4:2 B4:2 A4:2 A4:2 G4:4", "G4:8 -:8")),
    ]),
    dict(name="DISCO", bpm=115, bar=16, parts=[
        ("DRUMS", TIGHT, 0, {"KICK": "x...x...x...x...", "CLAP": "....x.......x...", "OPEN": "..x...x...x...x."}),
        ("BASS", FM_BASS, -1, bars(*[(" ".join([f"{c}:2 {c[0]}{int(c[1]) + 1}:2"] * 4))
                                     for c in ("C4", "G3", "C4", "G3")])),
        ("MELODY", STRINGS, 0, bars(                    # Oh! Susanna
            "C4:2 D4:2 E4:2 G4:2 G4:3 A4:1 G4:2 E4:2", "C4:3 D4:1 E4:2 E4:2 D4:2 C4:2 D4:4",
            "C4:2 D4:2 E4:2 G4:2 G4:3 A4:1 G4:2 E4:2", "C4:3 D4:1 E4:2 E4:2 D4:2 D4:2 C4:4")),
    ]),
    dict(name="WALTZ", bpm=110, bar=12, parts=[
        ("DRUMS", DRUM, 0, {"KICK": "x...........", "HAT": "....x...x..."}),
        ("BASS", SUB_BASS, -1, bars(*[f"{c}:4 -:8" for c in ("C4", "C4", "G3", "G3", "C4", "C4", "F3", "G3", "C4")])),
        ("MELODY", BELLS, 0, bars(                      # Happy Birthday
            "-:8 G4:3 G4:1", "A4:4 G4:4 C5:4", "B4:8 G4:3 G4:1", "A4:4 G4:4 D5:4", "C5:8 G4:3 G4:1",
            "G5:4 E5:4 C5:4", "B4:4 A4:4 F5:3 F5:1", "E5:4 C5:4 D5:4", "C5:8 -:4")),
    ]),
]


def note_events(text):
    ev, t = [], 0
    for tok in text.split():
        n, d = tok.split(":")
        d = int(d)
        if n != "-":
            m = re.fullmatch(r"([A-G])([#b]?)(\d)", n)
            if not m:
                sys.exit(f"makebands: cannot read {tok}")
            key = 12 * (int(m.group(3)) + 1) + NN[m.group(1)] + {"#": 1, "b": -1, "": 0}[m.group(2)]
            if not 53 <= key <= 79:
                sys.exit(f"makebands: {tok} is not on the keys (F3 .. G5)")
            ev.append((t, key, d))
        t += d
    return ev, t


def drum_events(grid):
    n = max(len(p) for p in grid.values())
    ev = [(s, 53 + WHITE[LANES[lane]], 1) for lane, p in grid.items() for s, c in enumerate(p) if c == "x"]
    return sorted(ev), n


def main():
    arrays, entries = [], []
    for song in SONGS:
        ident = "B_" + re.sub(r"[^A-Z0-9]", "_", song["name"])
        parts = []
        for role, (eng, pre), oct_, data in song["parts"]:
            ev, steps = drum_events(data) if isinstance(data, dict) else note_events(data)
            if steps % song["bar"] or steps > 255:
                sys.exit(f"makebands: {song['name']} {role}: {steps} steps, not whole bars or too long")
            arrays.append(f"static const uint8_t {ident}_{role}[] = {{" +
                          " ".join(f"{s},{k},{d}," for s, k, d in ev) + "};")
            parts.append(f'TRN_PART("{role}", {1 if isinstance(data, dict) else 0}, {eng}, {pre}, {oct_}, {steps}, '
                         f'{ident}_{role})')
        pad = " " * (len(song["name"]) + 13)
        beats = "" if song["bar"] == 16 else f", {song['bar'] // 4}"
        entries.append(f'    {{"{song["name"]}", {song["bpm"]}, {len(parts)}, {{' + (",\n" + pad + "  ").join(parts) + "}" + beats + "},")
    h = BANDS.read_text()
    a0, a1 = h.index(BEGIN), h.index(END)
    e0, e1 = h.index(BEGIN, a1), h.index(END, a1 + 1)
    h = h[:e0 + len(BEGIN)] + "\n" + "\n".join(entries) + "\n    " + h[e1:]
    h = h[:a0 + len(BEGIN)] + "\n" + "\n".join(arrays) + "\n" + h[a1:]
    BANDS.write_text(h)
    print(f"{len(SONGS)} songs -> {BANDS}")


if __name__ == "__main__":
    main()
