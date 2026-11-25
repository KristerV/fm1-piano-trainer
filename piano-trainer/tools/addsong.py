#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Add a song to the piano trainer (firmware/src/trainer.c), made simple enough for a beginner.

From note letters (what beginner sheets show):
  tools/addsong.py --letters "E E E - C E G - G3" "MY SONG" [--insert]
      a note: C D E F G A B, then # or b, then the octave (4 = middle, the default), then :N for its length
      in eighths (default 2, a quarter); "-" a quarter rest. E.g. "C:4" a half note, "F#5:1" a short F#.

From a MIDI file:
  tools/addsong.py --midi FILE.mid "MY SONG" [--track N | --list] [--grid 2] [--bars 8] [--insert]
      only the melody: the track with the most notes (or --track N), the top note where notes overlap,
      every note snapped to the grid (--grid 1 sixteenths, 2 eighths: the default, 4 quarters; a note that
      falls on the same grid step as another is dropped), only the first --bars bars (default 8).

Both: one note at a time, moved by octaves onto the FM-1's keys (F3 53 .. G5 79), a note still outside folded in
an octave. --key C / --minor: the key shown on the screen; --bpm: the tempo. Without --insert it prints the C
to paste into trainer.c; with --insert it adds the song itself (then: ~/fm1/rebuild.sh fw). No packages needed.
"""
import argparse
import re
import struct
import sys
from pathlib import Path

LO, HI = 53, 79
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
TRAINER = Path(__file__).resolve().parents[1] / "firmware/src/trainer.c"


# ------------------------------------------------------------------ MIDI
def varlen(d, i):
    v = 0
    while True:
        b = d[i]
        i += 1
        v = (v << 7) | (b & 0x7F)
        if not b & 0x80:
            return v, i


def read_midi(path):
    d = Path(path).read_bytes()
    if d[:4] != b"MThd":
        sys.exit("addsong: not a MIDI file")
    _, ntrk, div = struct.unpack(">HHH", d[8:14])
    if div & 0x8000:
        sys.exit("addsong: SMPTE time is not supported")
    i, tracks, tempo = 8 + struct.unpack(">I", d[4:8])[0], [], None
    for _ in range(ntrk):
        if d[i:i + 4] != b"MTrk":
            break
        n = struct.unpack(">I", d[i + 4:i + 8])[0]
        j, end, t, run, on, notes, name = i + 8, i + 8 + n, 0, 0, {}, [], ""
        while j < end:
            dt, j = varlen(d, j)
            t += dt
            st = d[j]
            if st == 0xFF:
                typ = d[j + 1]
                ln, j = varlen(d, j + 2)
                if typ == 0x51 and tempo is None:
                    tempo = int.from_bytes(d[j:j + 3], "big")
                if typ == 0x03:
                    name = d[j:j + ln].decode("latin-1", "replace")
                j += ln
                continue
            if st in (0xF0, 0xF7):
                ln, j = varlen(d, j + 1)
                j += ln
                continue
            if st & 0x80:
                run = st
                j += 1
            hi = run & 0xF0
            if hi in (0xC0, 0xD0):
                j += 1
                continue
            a, b = d[j], d[j + 1]
            j += 2
            ch = run & 0x0F
            if hi == 0x90 and b:
                on[(ch, a)] = t
            elif hi == 0x80 or (hi == 0x90 and not b):
                if (ch, a) in on:
                    notes.append((on.pop((ch, a)), t, a, ch))
        tracks.append((name, notes))
        i = end
    return div, tracks, tempo


def midi_melody(notes, div, grid, bars, tpq=4):
    """[(start, end, pitch)] in units (tpq a quarter) on the grid: the top note per grid step, the first `bars` bars"""
    q = div / float(tpq)
    by = {}
    for s, e, p, ch in notes:
        if ch == 9:                                  # GM drums: never a melody
            continue
        s16 = int(round(s / q / grid)) * grid
        e16 = max(s16 + grid, int(round(e / q / grid)) * grid)
        if s16 not in by or p > by[s16][1]:
            by[s16] = (e16, p)
    mel = [(s, by[s][0], by[s][1]) for s in sorted(by)]
    if mel and bars:
        t0 = mel[0][0]
        mel = [m for m in mel if m[0] - t0 < bars * 4 * tpq]
    return mel


# --------------------------------------------------------------- letters
LETTER = re.compile(r"^([A-Ga-g])([#b]?)(\d?)(?::(\d+))?$")


def letters_melody(text):
    mel, t = [], 0
    for tok in text.replace(",", " ").split():
        if re.fullmatch(r"-+", tok):
            t += 4 * len(tok)
            continue
        m = LETTER.match(tok)
        if not m:
            sys.exit(f"addsong: cannot read '{tok}' (a note is like C, F#, Bb5, E:4; a rest is -)")
        pc = NAMES.index(m.group(1).upper()) + {"#": 1, "b": -1, "": 0}[m.group(2)]
        p = 12 * (int(m.group(3) or 4) + 1) + pc
        d = 2 * int(m.group(4) or 2)
        mel.append((t, t + d, p))
        t += d
    return mel


# ------------------------------------------------------------------ out
def fit(pitches):
    """the octave shift that puts the most notes on the keys, then the rest folded in"""
    best = max(range(-6, 7), key=lambda o: (sum(LO <= p + 12 * o <= HI for p in pitches), -abs(o)))
    out = []
    for p in pitches:
        p += 12 * best
        while p < LO:
            p += 12
        while p > HI:
            p -= 12
        out.append(p)
    return out


def song_pairs(mel, octaves=False):
    pairs, t = [], mel[0][0]
    pitches = [m[2] for m in mel] if octaves else fit([m[2] for m in mel])
    for k, ((s, e, _), p) in enumerate(zip(mel, pitches)):
        if s > t:
            pairs.append((0, s - t))                 # a rest before it
        nxt = mel[k + 1][0] if k + 1 < len(mel) else e
        end = min(e, nxt)                            # to its end, or where the next note starts
        pairs.append((p, max(1, end - s)))
        t = end
    out = []
    for n, d in pairs:                               # lengths are bytes: a long one goes on as a rest
        while d > 255:
            out.append((n, 255))
            d -= 255
            n = 0
        out.append((n, d))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--letters", help='the notes, e.g. "E E E - C E G"')
    src.add_argument("--midi", help="a MIDI file")
    ap.add_argument("name", nargs="?", default="MY SONG")
    ap.add_argument("--track", help="MIDI: the track to take, or several to merge: 1,4 (see --list)")
    ap.add_argument("--triplets", action="store_true", help="MIDI: a swung song: lengths in twelfths of a quarter")
    ap.add_argument("--octaves", action="store_true",
                    help="keep every note where it is: past the keys, it lights an octave in and OCT shows it")
    ap.add_argument("--list", action="store_true", help="MIDI: list the tracks and stop")
    ap.add_argument("--grid", type=int, choices=(1, 2, 4), default=2, help="MIDI: 1 sixteenths, 2 eighths, 4 quarters")
    ap.add_argument("--bars", type=int, default=8, help="MIDI: only the first N bars (0: all)")
    ap.add_argument("--key", default="C", help="the song's key for the screen, e.g. C, F#, A")
    ap.add_argument("--minor", action="store_true")
    ap.add_argument("--bpm", type=int, help="the tempo (default: the file's, or 100)")
    ap.add_argument("--insert", action="store_true", help="add it to trainer.c")
    a = ap.parse_intermixed_args()
    tempo, where, tpq, lead = None, "letters", 4, 0
    if a.midi:
        div, tracks, tempo = read_midi(a.midi)
        if a.list:
            for i, (nm, ns) in enumerate(tracks):
                print(f"track {i}: {len(ns):4} notes  {nm}")
            return
        tis = [int(x) for x in a.track.split(",")] if a.track else \
            [max(range(len(tracks)), key=lambda i: len(tracks[i][1]))]
        tpq = 12 if a.triplets else 4
        notes = [n for ti in tis for n in tracks[ti][1] if n[3] != 9]
        mel = midi_melody(notes, div, 1 if a.triplets else a.grid, a.bars, tpq)
        if notes:                                    # a pickup: the first downbeat (4/4) after the first note
            first = min(n[0] for n in notes)
            lead = int(round(((4 * div - first % (4 * div)) % (4 * div)) / (div / float(tpq))))
        where = f"{Path(a.midi).name}, track {','.join(map(str, tis))}"
    else:
        mel = letters_melody(a.letters)
    if not mel:
        sys.exit("addsong: no notes")
    pairs = song_pairs(mel, a.octaves)
    if a.octaves and any(n and not 24 <= n <= 108 for n, _ in pairs):
        sys.exit("addsong: a note is more than two octaves past the keys")
    bpm = max(30, min(200, a.bpm or (round(60000000 / tempo) if tempo else 100)))
    root = NAMES.index(a.key.upper()) if a.key.upper() in NAMES else 0
    name = re.sub(r"[^A-Z0-9 '!.-]", "", a.name.upper())[:16] or "MY SONG"
    ident = "S_" + (re.sub(r"[^A-Z0-9]", "_", name).strip("_") or "MINE")
    body = "\n".join("    " + " ".join(f"{n},{d}," for n, d in pairs[i:i + 12]) for i in range(0, len(pairs), 12))
    arr = f"static const uint8_t {ident}[] = {{             /* {where} */\n{body}\n}};\n"
    entry = (f'    TRN_SONGM("{name}", {root}, {1 if a.minor else 0}, {bpm}, {tpq}, 0, 0, {lead}, {ident}),\n' if lead else
             f'    TRN_SONGT("{name}", {root}, {1 if a.minor else 0}, {bpm}, {tpq}, {ident}),\n' if tpq != 4 else
             f'    TRN_SONG("{name}", {root}, {1 if a.minor else 0}, {bpm}, {ident}),\n')
    print(f"{name}: {sum(1 for n, _ in pairs if n)} notes, {bpm} BPM", file=sys.stderr)
    if not a.insert:
        sys.stdout.write(arr + "/* and in TRN_SONGS: */\n" + entry)
        return
    src = TRAINER.read_text()
    if f" {ident}[]" in src:
        sys.exit(f"addsong: {ident} is in trainer.c already (remove it first, or pick another name)")
    anchor = "static const trn_song_t TRN_SONGS[] = {"
    if anchor not in src:
        sys.exit("addsong: cannot find TRN_SONGS in trainer.c")
    src = src.replace(anchor, arr + "\n" + anchor, 1)
    m = re.search(r"static const trn_song_t TRN_SONGS\[\] = \{\n(.*?)\n\};", src, re.S)
    src = src[:m.end(1) + 1] + entry + src[m.end(1) + 1:]
    TRAINER.write_text(src)
    print(f"added to {TRAINER} (now: ~/fm1/rebuild.sh fw)", file=sys.stderr)


if __name__ == "__main__":
    main()
