#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Add a SLOOP loop to the piano trainer's BAND game (firmware/src/trainer_bands.h).

  tools/addband.py FILE.sloopsong|SLOOP-backup.json --list
  tools/addband.py FILE --section A "MY BAND" [--insert] [--all-drums] [--bpm N]

FILE is a song exported by SLOOP's web editor (Export this song) or a full backup (Save a backup).
--section: A B C D (SLOOP's sections) or LOOP (the music being worked on). The parts, learned in this order:
DRUMS (if any), then the synth tracks from the lowest to the highest (BASS, CHORDS, MELODY). Made for a beginner:
one note at a time on a synth part (a bass its lowest, the others their top note), every note moved by octaves
onto the FM-1's keys (the sound stays where it was), and the drums simplified to kick, snare and hat (clap, rim
and snare 2 play as snare; open hat, pedal, ride and shaker as hat; toms, crash, conga and bell left out) unless
--all-drums. The sounds are Felucca's nearest to the SLOOP ones. Without --insert it prints the C.
"""
import argparse
import base64
import json
import re
import struct
import sys
from pathlib import Path

LO, HI, KEY0 = 53, 79, 53
WHITE = [0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26]
BANDS = Path(__file__).resolve().parents[1] / "firmware/src/trainer_bands.h"
MARK = "    /* addband.py: new songs go here */"
NC6, NSTEP, NLOCK = 53, 64, 24                         # SLOOP project format 6 ("FUN6", project.c)
TRK = NC6 * 2 + 16 + 10 + 2 + NSTEP * 10 + NSTEP + NLOCK * 4
P_TRANS, P_SLEN, P_SDIV = 28, 29, 30
SDIV_16THS = {0: 4, 1: 2, 2: 1}                        # 1/4, 1/8, 1/16 (others: not for a beginner)
SECTIONS = {"LOOP": 0, "A": 2, "B": 3, "C": 4, "D": 5}
SIMPLE_LANE = {0: 0, 1: 0, 2: 2, 3: 2, 7: 2, 8: 2, 4: 4, 5: 4, 6: 4, 12: 4, 13: 4}   # kick, snare, hat
SENG = ["ANALOG", "DIGITAL", "PHASE", "LOFI", "SAMPLE", "FORMANT", "TRIO", "DRAWBAR", "GRAIN", "FM6", "PHYS",
        "NOISE", "SLICE"]
SPRESET = {                                             # SLOOP's preset names (eng_*.c), for picking a sound
    "ANALOG": "808 BOOM,808 DIRTY,SUB BASS,808 SLIDE,ACID 303,PLUGG BASS,REESE,WOBBLE,FUNK BASS,G-FUNK LD,TRAP PLUCK,"
              "SYN BRASS,SUPERSAW,WARM PAD,DARK STR,ATMOS PAD,PAN FLUTE,FAT LEAD,MONO BASS,PWM LEAD,SAW BASS,SINE PAD",
    "DIGITAL": "RHODES,DX RHODES,WURLI,CLAV,M1 PIANO,AFRO KEYS,TRAP BELL,MUSIC BOX,MARIMBA,KALIMBA,PLUGG BELL,GLASS PAD,"
               "FM BASS,STEEL DRUM,GLOCKEN,CELESTA,XYLOPHONE,HARP,BASS GTR,TUBE BELL,FM PLUCK,FM GRAND",
    "PHASE": "CZ BASS,SOFT KEYS,CZ STRING,RESO PLUCK,CZ BRASS,CZ LEAD,CZ PAD,CZ RESO",
    "TRIO": "FAT BASS,MIN STAB,MIN7 STAB,RAVE STAB,DUB CHORD,SAW PAD,SYNC LEAD,HOOVER,ACCORDION,ENSEMBLE,80S POLY,"
            "SQR LEAD,POWER STAB,PULSE PAD",
}
# Felucca's sounds (engines.c index, preset): by a word of the SLOOP name, then by the SLOOP engine
SOUND_BY_WORD = [
    (("BASS", "808", "REESE", "WOBBLE", "303"), (0, 7, "SUB BASS")),
    (("RHODES", "WURLI", "PIANO", "KEYS", "GRAND", "CLAV"), (12, 0, "E-PIANO")),
    (("XYLO", "MARIMBA", "KALIMBA", "GLOCK", "CELESTA", "MUSIC BOX", "STEEL"), (9, 1, "MARIMBA")),
    (("BELL",), (12, 1, "BELLS")),
    (("HARP",), (9, 8, "HARP")),
    (("FLUTE",), (4, 2, "FLUTE")),
    (("BRASS",), (0, 9, "BRASS")),
    (("STR", "ENSEMBLE", "SUPERSAW", "ACCORDION"), (0, 11, "STRINGS")),
    (("PAD", "STAB", "CHORD", "POLY"), (0, 1, "SOFT PAD")),
    (("PLUCK",), (0, 8, "PLUCK")),
    (("LEAD", "HOOVER"), (0, 0, "SAW LEAD")),
]
SOUND_BY_ENGINE = {"SAMPLE": (4, 0, "PIANO"), "DRAWBAR": (7, 0, "ORGAN"), "FORMANT": (5, 0, "CHOIR"),
                   "LOFI": (3, 0, "8-BIT"), "PHYS": (9, 1, "MARIMBA"), "FM6": (12, 0, "E-PIANO")}
NN = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def load(path):
    j = json.loads(Path(path).read_text())
    if j.get("format") not in ("sloop-song", "sloop-backup"):
        sys.exit("addband: not a SLOOP song or backup file")
    objs = {}
    for ob in j["objects"]:
        b = base64.b64decode(ob["data"])
        if b[:4] == b"6NUF":
            objs[ob["id"]] = b
    return objs


def tracks(b):
    bpm = struct.unpack_from("<h", b, 8)[0]
    out = []
    for i in range(4):
        o = 76 + i * TRK
        p = struct.unpack_from(f"<{NC6}h", b, o)
        eng, pre = b[o + NC6 * 2 + 26], b[o + NC6 * 2 + 27]
        so = o + NC6 * 2 + 28
        out.append(dict(p=p, eng=eng, pre=pre, steps=[b[so + 10 * s: so + 10 * s + 10] for s in range(NSTEP)]))
    return bpm, out


def synth_events(t, low):
    """[(step, note, length)] in sixteenths: one note a step (a bass its lowest, else its top), ties joined"""
    p, st = t["p"], t["steps"]
    n, mul, tr = max(1, min(NSTEP, p[P_SLEN])), SDIV_16THS.get(p[P_SDIV]), p[P_TRANS]
    if mul is None:
        sys.exit(f"addband: a track steps in 1/32 or triplets: not for this game")
    ev = []
    for s in range(n):
        x = st[s]
        if x[4] and x[5] == 0:                          # a note (not a tie, not a rest)
            d = 1
            while s + d < n and st[s + d][5] == 1:
                d += 1
            notes = list(x[0:min(4, x[4])])
            ev.append((s * mul, (min if low else max)(notes) + tr, d * mul))
    return ev, n * mul


def drum_events(t, all_drums):
    p, st = t["p"], t["steps"]
    n, mul = max(1, min(NSTEP, p[P_SLEN])), SDIV_16THS.get(p[P_SDIV], 1)
    ev = []
    for s in range(n):
        bits = st[s][0] | st[s][1] << 8
        lanes = sorted({(k if all_drums else SIMPLE_LANE.get(k)) for k in range(16) if bits >> k & 1} - {None})
        ev += [(s * mul, KEY0 + WHITE[k], 1) for k in lanes]
    return ev, n * mul


def fit(ev):
    """the octave the most notes are on the keys in; a note still outside folded in. -> events, sound octave"""
    best = max(range(-6, 7), key=lambda o: (sum(LO <= e[1] + 12 * o <= HI for e in ev), -abs(o)))
    out = []
    for s, n, d in ev:
        n += 12 * best
        while n < LO:
            n += 12
        while n > HI:
            n -= 12
        out.append((s, n, min(d, 255)))
    return out, -best


def sound(eng, pre, role):
    if role == "BASS":
        return SOUND_BY_WORD[0][1]
    e = SENG[eng] if eng < len(SENG) else ""
    names = SPRESET.get(e, "").split(",")
    name = names[pre] if pre < len(names) else ""
    for words, s in SOUND_BY_WORD[1:]:
        if any(w in name for w in words):
            return s
    return SOUND_BY_ENGINE.get(e, (12, 0, "E-PIANO"))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("file")
    ap.add_argument("name", nargs="?", default="MY BAND")
    ap.add_argument("--section", default="A", help="A B C D or LOOP")
    ap.add_argument("--list", action="store_true", help="what each section holds")
    ap.add_argument("--all-drums", action="store_true", help="keep every drum sound (not only kick, snare, hat)")
    ap.add_argument("--bpm", type=int, help="the tempo (default: the section's)")
    ap.add_argument("--insert", action="store_true", help="add it to trainer_bands.h")
    a = ap.parse_intermixed_args()
    objs = load(a.file)
    if a.list:
        for sec, oid in SECTIONS.items():
            if oid not in objs:
                continue
            bpm, T = tracks(objs[oid])
            parts = []
            for i, t in enumerate(T):
                ev = drum_events(t, True)[0] if i == 3 else synth_events(t, False)[0]
                if ev:
                    parts.append(("DRUMS" if i == 3 else f"T{i + 1}") + f" {len(ev)}")
            print(f"{sec:4} {bpm:3} BPM  " + (", ".join(parts) if parts else "empty"))
        return
    oid = SECTIONS.get(a.section.upper())
    if oid not in objs:
        sys.exit(f"addband: no section {a.section} in that file (try --list)")
    bpm, T = tracks(objs[oid])
    synths = []
    for i in range(3):
        ev, steps = synth_events(T[i], False)
        if ev:
            synths.append((sum(e[1] for e in ev) / len(ev), i, steps))
    synths.sort()
    roles = {1: ["MELODY"], 2: ["BASS", "MELODY"], 3: ["BASS", "CHORDS", "MELODY"]}.get(len(synths), [])
    if len(synths) == 1 and synths[0][0] < 48:
        roles = ["BASS"]
    parts = []
    dev, dsteps = drum_events(T[3], a.all_drums)
    if dev:
        parts.append(("DRUMS", 1, 10, 0, 0, dsteps, dev))
    for (avg, i, steps), role in zip(synths, roles):
        ev, _ = synth_events(T[i], role == "BASS")
        ev, oc = fit(ev)
        oc = max(oc, -((min(e[1] for e in ev) - 33) // 12))   # no lower than A1: a small speaker plays nothing under it
        eng, pre, _ = sound(T[i]["eng"], T[i]["pre"], role)
        parts.append((role, 0, eng, pre, oc, steps, ev))
    if not parts:
        sys.exit("addband: that section is empty")
    if len(parts) > 4:
        parts = parts[:4]
    name = re.sub(r"[^A-Z0-9 '!.-]", "", a.name.upper())[:16] or "MY BAND"
    ident = "B_" + (re.sub(r"[^A-Z0-9]", "_", name).strip("_") or "MINE")
    arrays, entries = [], []
    for role, drums, eng, pre, oc, steps, ev in parts:
        body = " ".join(f"{s},{n},{d}," for s, n, d in ev)
        arrays.append(f"static const uint8_t {ident}_{role}[] = {{{body}}};")
        entries.append(f'TRN_PART("{role}", {drums}, {eng}, {pre}, {oc}, {min(255, steps)}, {ident}_{role})')
    bpm = max(40, min(200, a.bpm or bpm or 100))
    pad = " " * (len(name) + 13)
    entry = f'    {{"{name}", {bpm}, {len(parts)}, {{' + (",\n" + pad + "  ").join(entries) + "}},"
    src = "\n".join([f"/* {Path(a.file).name}, section {a.section.upper()} (addband.py) */"] + arrays) + "\n"
    for role, drums, eng, pre, oc, steps, ev in parts:
        print(f"{role:7} {len(ev):3} notes, {steps} steps" + ("" if drums else f", sound {eng}/{pre}, octave {oc:+d}"),
              file=sys.stderr)
    if not a.insert:
        print(src + entry)
        return
    h = BANDS.read_text()
    if f" {ident}_" in h:
        sys.exit(f"addband: {name} is in trainer_bands.h already")
    h = h.replace("\nstatic const trn_band_t TRN_BANDS[] = {", "\n" + src + "\nstatic const trn_band_t TRN_BANDS[] = {", 1)
    h = h.replace(MARK, entry + "\n" + MARK, 1)
    BANDS.write_text(h)
    print(f"added {name} to {BANDS} (now: ~/fm1/rebuild.sh fw)", file=sys.stderr)


if __name__ == "__main__":
    main()
