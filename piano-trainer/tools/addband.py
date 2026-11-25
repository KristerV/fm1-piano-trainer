#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Add a SLOOP loop to the piano trainer's BAND game (firmware/src/trainer_bands.h).

  tools/addband.py FILE.sloopsong|SLOOP-backup.json --list
  tools/addband.py FILE --section A "MY BAND" [--insert] [--all-drums] [--bpm N]
  tools/addband.py SONG.mid --list
  tools/addband.py SONG.mid "MY BAND" [--from-bar N] [--bars 4] [--drums T] [--bass T] [--melody T] [--insert]

From a MIDI file: --bars bars (default 4) from bar --from-bar (default: the first with notes): DRUMS from the drum
channel (10; or --drums T), BASS the lowest track's line (or --bass T), MELODY the highest's (or --melody T), one
note a sixteenth (the bass its lowest, the melody its top). --list shows the tracks.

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
LANE_OF_GM = [1, 0, 7, 2, 3, 8, 9, 4, 9, 6, 9, 5, 10, 10, 11, 10, 12, 11, 12, 13, 11, 15, 11, 13, 12, 14, 14, 14,
              14, 14, 14, 14, 15, 15, 13, 13, 15, 15, 13, 13, 7, 7, 7, 14, 14, 15, 15]   # GM 35..81 -> a lane (SLOOP drums.c)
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


def midi_parts(a):
    """DRUMS, BASS, MELODY from bars of a MIDI file (4/4), every step a sixteenth"""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from addsong import read_midi
    div, tracks, tempo = read_midi(a.file)
    bar, q = 4 * div, div / 4.0
    if a.list:
        for ti, (nm, ns) in enumerate(tracks):
            if ns:
                chs = sorted({n[3] + 1 for n in ns})
                avg = sum(n[2] for n in ns) / len(ns)
                print(f"track {ti}: {len(ns):4} notes, channel {','.join(map(str, chs))}, "
                      f"{'drums' if chs == [10] else f'pitch {avg:.0f}'}  {nm}")
        print(f"{max((n[1] for _, ns in tracks for n in ns), default=0) / bar:.0f} bars")
        return None
    notes = [(ti, n) for ti, (_, ns) in enumerate(tracks) for n in ns]
    if not notes:
        sys.exit("addband: no notes in that file")
    fb = a.from_bar or min(n[0] for _, n in notes) // bar + 1
    nb = max(1, min(15, a.bars))
    t0, t1, steps = (fb - 1) * bar, (fb - 1 + nb) * bar, nb * 16
    step = lambda t: int(round((t - t0) / q))
    inside = lambda n: t0 <= n[0] < t1 and step(n[0]) < steps
    dtr = {int(x) for x in a.drums.split(",")} if a.drums else None
    dev = set()
    for ti, n in notes:
        if (ti in dtr) if dtr else n[3] == 9:
            if inside(n):
                lane = LANE_OF_GM[n[2] - 35] if 35 <= n[2] <= 81 else (0 if n[2] < 35 else 13)
                lane = lane if a.all_drums else SIMPLE_LANE.get(lane)
                if lane is not None:
                    dev.add((step(n[0]), KEY0 + WHITE[lane], 1))
    cands = []
    for ti, (nm, ns) in enumerate(tracks):
        w = [n for n in ns if n[3] != 9 and inside(n) and not (dtr and ti in dtr)]
        if len(w) >= 4:
            cands.append((sum(n[2] for n in w) / len(w), ti))
    cands.sort()
    bt = a.bass if a.bass is not None else (cands[0][1] if cands else None)
    mt = a.melody if a.melody is not None else (cands[-1][1] if len(cands) > 1 else None)

    def line(ti, low):
        by = {}
        for n in tracks[ti][1]:
            if n[3] == 9 or not inside(n):
                continue
            s0 = step(n[0])
            e = max(s0 + 1, step(n[1]))
            if s0 not in by or (n[2] < by[s0][1] if low else n[2] > by[s0][1]):
                by[s0] = (e, n[2])
        ks = sorted(by)
        return [(s0, by[s0][1], max(1, min(by[s0][0], ks[i + 1] if i + 1 < len(ks) else steps) - s0))
                for i, s0 in enumerate(ks)]
    parts = []
    if dev:
        parts.append(("DRUMS", 1, 10, 0, 0, steps, sorted(dev)))
    if bt is not None:
        ev, oc = fit(line(bt, True))
        oc = max(oc, -((min(e[1] for e in ev) - 33) // 12))
        parts.append(("BASS", 0, 0, 7, oc, steps, ev))
    if mt is not None and mt != bt:
        ev, oc = fit(line(mt, False))
        parts.append(("MELODY", 0, 12, 0, oc, steps, ev))
    bpm = a.bpm or (round(60000000 / tempo) if tempo else 100)
    print(f"bars {fb}-{fb + nb - 1}: drums {'channel 10' if not dtr else a.drums}, bass track {bt}, melody track {mt}",
          file=sys.stderr)
    return bpm, parts, f"bars {fb}-{fb + nb - 1}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("file")
    ap.add_argument("name", nargs="?", default="MY BAND")
    ap.add_argument("--section", default="A", help="A B C D or LOOP")
    ap.add_argument("--list", action="store_true", help="what each section holds")
    ap.add_argument("--all-drums", action="store_true", help="keep every drum sound (not only kick, snare, hat)")
    ap.add_argument("--bpm", type=int, help="the tempo (default: the section's)")
    ap.add_argument("--insert", action="store_true", help="add it to trainer_bands.h")
    ap.add_argument("--key", help="the song's key for the screen, e.g. A (default: a guess from the bass)")
    ap.add_argument("--minor", action="store_true", help="with --key: minor")
    ap.add_argument("--from-bar", type=int, help="MIDI: the first bar (1 ..)")
    ap.add_argument("--bars", type=int, default=4, help="MIDI: how many bars (default 4, at most 15)")
    ap.add_argument("--drums", help="MIDI: the drum track(s), e.g. 3 or 3,4 (default: channel 10)")
    ap.add_argument("--bass", type=int, help="MIDI: the bass track")
    ap.add_argument("--melody", type=int, help="MIDI: the melody track")
    a = ap.parse_intermixed_args()
    if a.file.lower().endswith((".mid", ".midi")):
        r = midi_parts(a)
        if r:
            emit(a, *r)
        return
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
    emit(a, bpm, parts, f"section {a.section.upper()}")


def key_of(a, parts):
    """the key: --key (and --minor), or the bass's (else the melody's) most common note, minor if its minor third
    sounds more than its major one"""
    if a.key and a.key.upper() in NN:
        return NN.index(a.key.upper()), 1 if a.minor else 0
    notes = [e[1] for p in parts if not p[1] for e in p[6]]
    bass = [e[1] for p in parts if p[0] == "BASS" for e in p[6]] or notes
    if not bass:
        return 0, 0
    root = max(range(12), key=lambda pc: sum(1 for n in bass if n % 12 == pc))
    m3 = sum(1 for n in notes if n % 12 == (root + 3) % 12)
    M3 = sum(1 for n in notes if n % 12 == (root + 4) % 12)
    return root, 1 if m3 > M3 else 0


def emit(a, bpm, parts, where):
    if not parts:
        sys.exit("addband: nothing to play there")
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
    root, minor = key_of(a, parts)
    entry = f'    {{"{name}", {bpm}, {len(parts)}, {{' + (",\n" + pad + "  ").join(entries) + f"}}, 0, {root}, {minor}}},"
    src = "\n".join([f"/* {Path(a.file).name}, {where} (addband.py) */"] + arrays) + "\n"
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
