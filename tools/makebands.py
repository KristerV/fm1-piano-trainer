#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The BAND game's built-in grooves, written readably, turned into C (firmware/src/trainer_bands.h, between the
makebands markers). Edit a groove here, then: python3 tools/makebands.py && ~/fm1/rebuild.sh fw

Each groove is a style's own beat, with a bass line and chords in that style (written for the trainer, no song's
melody): learn the drums, then the bass, then the keys.

A groove: name, tempo (quarters a minute), steps a bar (16 in 4/4), parts in the order they are learned.
  drums  {lane: "x...x..."}: one character a sixteenth, x a hit; the lanes are SLOOP's sixteen sounds, each on its
         white key from F3: KICK F3, SNARE A3, CLAP B3, HAT C4, OPEN D4, RIM F4, LOWTOM A4, HITOM B4, CRASH C5,
         RIDE D5, SHAKER E5, CONGA F5, BELL G5. A part's loop is its pattern's length.
  notes  "C4:4 E4:4 -:8 Am:16": a note (C D E F G A B, # or b, octave) or a chord (CHORDS below: its notes together)
         and its length in sixteenths, - a rest. Every note on the keys (F3 .. G5); oct: the sound that many octaves
         away (a bass -1 or -2).
  sound  Felucca's engine and preset (engines.c): drums (10, kit 0 DRUM, 1 DEEP, 2 TIGHT, 3 PERC).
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
PCS = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
CHORDS = {                                              # triads, close together on the keys
    "Am": "A3 C4 E4", "F": "F3 A3 C4", "C": "C4 E4 G4", "G": "G3 B3 D4", "Em": "E4 G4 B4", "Dm": "D4 F4 A4",
    "D": "D4 F#4 A4", "E": "E4 G#4 B4", "Bb": "Bb3 D4 F4",
}
DRUM, DEEP, TIGHT, PERC = (10, 0), (10, 1), (10, 2), (10, 3)
SUB_BASS, FM_BASS = (0, 7), (12, 2)
PIANO, EPIANO, ORGAN, STRINGS, SOFT_PAD = (4, 0), (12, 0), (7, 0), (0, 11), (0, 1)


def bars(*b):
    return " ".join(b)


def each(pattern, roots):                               # a bar's pattern on each root: "R:2" -> "A3:2"
    return " ".join(pattern.replace("R", r) for r in roots)


SONGS = [
    dict(name="ROCK", bpm=115, bar=16, key="A minor", parts=[       # the backbeat: kick 1 and 3, snare 2 and 4, eighth hats
        ("DRUMS", DRUM, 0, {"KICK": "x.......x.x.....", "SNARE": "....x.......x...", "HAT": "x.x.x.x.x.x.x.x."}),
        ("BASS", FM_BASS, -1, each("R:2 R:2 R:2 R:2 R:2 R:2 R:2 R:2", ["A3", "F3", "C4", "G3"])),
        ("KEYS", PIANO, 0, "Am:8 Am:8 F:8 F:8 C:8 C:8 G:8 G:8"),
    ]),
    dict(name="FUNK", bpm=100, bar=16, key="E minor", parts=[       # the one, syncopated kicks, short chord stabs
        ("DRUMS", TIGHT, 0, {"KICK": "x..x......x.....", "SNARE": "....x.......x...", "HAT": "x.x.x.x.x.x.x.x."}),
        ("BASS", FM_BASS, -2, bars("E4:2 -:1 E4:1 -:2 E5:1 -:1 D5:2 -:2 G4:1 A4:1 B4:2",
                                   "E4:2 -:1 E4:1 -:2 E5:1 -:1 D5:2 -:1 B4:1 -:1 A4:1 G4:2")),
        ("KEYS", EPIANO, 0, bars("-:2 Em:1 -:3 Em:1 -:5 Em:2 -:2", "-:2 Em:1 -:3 Em:1 -:5 Em:2 -:2")),
    ]),
    dict(name="HIP HOP", bpm=88, bar=16, key="D minor", parts=[     # boom bap: a lazy kick, a hard snare on 2 and 4
        ("DRUMS", DEEP, 0, {"KICK": "x......x..x.....", "SNARE": "....x.......x...", "HAT": "x.x.x.x.x.x.x.x."}),
        ("BASS", SUB_BASS, -1, bars("D4:6 -:2 D4:2 F4:2 A4:4", "A3:6 -:2 A3:2 C4:2 E4:4")),
        ("KEYS", EPIANO, 0, "Dm:16 Am:16"),
    ]),
    dict(name="REGGAETON", bpm=95, bar=16, key="A minor", parts=[   # the dembow: kick on every beat, the snare's 3-3-2
        ("DRUMS", DEEP, 0, {"KICK": "x...x...x...x...", "SNARE": "...x..x....x..x."}),
        ("BASS", SUB_BASS, -1, each("R:3 R:3 R:2 R:3 R:3 R:2", ["A3", "F3", "C4", "G3"])),
        ("KEYS", SOFT_PAD, 0, "Am:16 F:16 C:16 G:16"),
    ]),
    dict(name="BOSSA NOVA", bpm=125, bar=16, key="C major", parts=[  # Brazil: the rim's clave, a soft kick, root and fifth
        ("DRUMS", PERC, 0, {"KICK": "x.....x.x.....x.", "RIM": "x..x..x...x..x..", "HAT": "x.x.x.x.x.x.x.x."}),
        ("BASS", SUB_BASS, -1, bars("D4:6 A3:2 D4:6 A3:2", "G3:6 D4:2 G3:6 D4:2", "C4:6 G3:2 C4:6 G3:2",
                                    "C4:6 G3:2 C4:6 G3:2")),
        ("KEYS", EPIANO, 0, "Dm:6 Dm:10 G:6 G:10 C:6 C:10 C:6 C:10"),
    ]),
    dict(name="DISCO", bpm=120, bar=16, key="A minor", parts=[      # four on the floor, open hats between, the octave bass
        ("DRUMS", TIGHT, 0, {"KICK": "x...x...x...x...", "CLAP": "....x.......x...", "OPEN": "..x...x...x...x."}),
        ("BASS", FM_BASS, -1, bars(*[" ".join([f"{r}:2 {r[:-1]}{int(r[-1]) + 1}:2"] * 4) for r in ("A3", "D4")])),
        ("KEYS", STRINGS, 0, "Am:16 Dm:16"),
    ]),
    dict(name="REGGAE", bpm=78, bar=16, key="C major", parts=[      # the one drop: kick and rim on 3 only; the keys' chop on 2 and 4
        ("DRUMS", DRUM, 0, {"KICK": "........x.......", "RIM": "........x.......", "HAT": "..x...x...x...x."}),
        ("BASS", SUB_BASS, -1, bars("C4:6 -:2 E4:2 G4:2 -:4", "F3:6 -:2 A3:2 C4:2 -:4", "G3:6 -:2 B3:2 D4:2 -:4",
                                    "F3:6 -:2 A3:2 C4:2 -:4")),
        ("KEYS", ORGAN, 0, bars("-:4 C:2 -:6 C:2 -:2", "-:4 F:2 -:6 F:2 -:2", "-:4 G:2 -:6 G:2 -:2",
                                "-:4 F:2 -:6 F:2 -:2")),
    ]),
]


def key_of(n, tok):
    m = re.fullmatch(r"([A-G])([#b]?)(\d)", n)
    if not m:
        sys.exit(f"makebands: cannot read {tok}")
    key = 12 * (int(m.group(3)) + 1) + NN[m.group(1)] + {"#": 1, "b": -1, "": 0}[m.group(2)]
    if not 53 <= key <= 79:
        sys.exit(f"makebands: {tok} is not on the keys (F3 .. G5)")
    return key


def note_events(text):
    ev, t = [], 0
    for tok in text.split():
        n, d = tok.split(":")
        d = int(d)
        if n in CHORDS:
            ev += [(t, key_of(c, tok), d) for c in CHORDS[n].split()]
        elif n != "-":
            ev.append((t, key_of(n, tok), d))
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
                          " ".join(f"{s},{k},{d}," for s, k, d in sorted(ev)) + "};")
            parts.append(f'TRN_PART("{role}", {1 if isinstance(data, dict) else 0}, {eng}, {pre}, {oct_}, {steps}, '
                         f'{ident}_{role})')
        pad = " " * (len(song["name"]) + 13)
        root, kind = song["key"].split()
        beats = f", {0 if song['bar'] == 16 else song['bar'] // 4}, {PCS.index(root)}, {1 if kind == 'minor' else 0}"
        entries.append(f'    {{"{song["name"]}", {song["bpm"]}, {len(parts)}, {{' + (",\n" + pad + "  ").join(parts) + "}" + beats + "},")
    h = BANDS.read_text()
    a0, a1 = h.index(BEGIN), h.index(END)
    e0, e1 = h.index(BEGIN, a1), h.index(END, a1 + 1)
    h = h[:e0 + len(BEGIN)] + "\n" + "\n".join(entries) + "\n    " + h[e1:]
    h = h[:a0 + len(BEGIN)] + "\n" + "\n".join(arrays) + "\n" + h[a1:]
    BANDS.write_text(h)
    print(f"{len(SONGS)} grooves -> {BANDS}")


if __name__ == "__main__":
    main()
