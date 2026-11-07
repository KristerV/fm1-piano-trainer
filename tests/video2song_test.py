#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Renders a falling-notes piano video from known notes (an 88-key keyboard, the two hands in two colours, the bars
falling onto the keys, compressed with x264 like a YouTube video) and checks that tools/video2song.py reads the same
notes back: the pitches, the hands, the tempo, and the song addsong.py makes from it.

  python3 tests/video2song_test.py [--keep DIR]      (needs ffmpeg, numpy, pillow)
"""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import video2song as v2s          # noqa: E402
import addsong                    # noqa: E402

# two looks: a full 88-key piano at 720p30 like most channels, and a 61-key one at 1080p60 with a title card first,
# a gradient background, other hand colours and black keys left dark when pressed (only the white keys show a colour)
LOOKS = {
    "88": dict(W=1280, H=720, FPS=30, kb=(21, 108), kb_top=590, kb_h=120, cols=[(90, 220, 90), (80, 150, 240)],
               intro=0, gradient=False),
    "61": dict(W=1920, H=1080, FPS=60, kb=(36, 96), kb_top=850, kb_h=200, cols=[(250, 150, 40), (190, 80, 230)],
               intro=2.0, gradient=True),
}
BPM = 96
# Ode to Joy (Beethoven, public domain): the melody in the right hand, quarters, a half at the phrase ends.
RH = "E4 E4 F4 G4 G4 F4 E4 D4 C4 C4 D4 E4 E4:3 D4:1 D4:4 E4 E4 F4 G4 G4 F4 E4 D4 C4 C4 D4 E4 D4:3 C4:1 C4:4"
LH = "C3:8 G2:8 C3:8 G2:4 C3:4 C3:8 G2:8 C3:8 G2:4 C3:4"      # half and whole notes, an octave and more down
LEAD = 1.0                                                    # seconds of empty keyboard before the first note


def parse(text, bpm):
    q = 60.0 / bpm
    out, t = [], LEAD
    for tok in text.split():
        nm, _, ln = tok.partition(":")
        pc = v2s.NAMES.index(nm[:-1])
        note = 12 * (int(nm[-1]) + 1) + pc
        d = q * int(ln or 2) / 2
        out.append((t, t + d, note))
        t += d
    return out


def layout(L):
    """note -> (x0, x1, is_black) on the keyboard, filling the width"""
    lo, hi = L["kb"]
    wk = L["W"] / sum(n % 12 in v2s.WHITE_PC for n in range(lo, hi + 1))
    keys, wi = {}, 0
    for n in range(lo, hi + 1):
        if n % 12 in v2s.WHITE_PC:
            keys[n] = (wi * wk, (wi + 1) * wk, False)
            wi += 1
    for n in range(lo, hi + 1):
        if n % 12 not in v2s.WHITE_PC:
            c = keys[n - 1][1]
            keys[n] = (c - wk * 0.3, c + wk * 0.3, True)
    return keys


def render(path, notes, dur, L):
    W, H, FPS, KB_TOP, KB_H, cols = L["W"], L["H"], L["FPS"], L["kb_top"], L["kb_h"], L["cols"]
    keys = layout(L)
    speed = 260.0 * H / 720                          # px a second the bars fall
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}",
                          "-r", str(FPS), "-i", "-", "-c:v", "libx264", "-crf", "28", "-pix_fmt", "yuv420p",
                          str(path)], stdin=subprocess.PIPE)
    bg = Image.new("RGB", (W, H), (30, 30, 36))
    if L["gradient"]:
        g = np.linspace(0, 1, H)[:, None, None]
        bg = Image.fromarray(np.broadcast_to((20 + 40 * g) * np.array([0.6, 0.5, 1.0]), (H, W, 3)).astype(np.uint8))
    for f in range(int((dur + L["intro"]) * FPS)):
        t = f / FPS - L["intro"]
        if t < 0:                                    # the title card
            im = Image.new("RGB", (W, H), (200, 60, 60))
            ImageDraw.Draw(im).rectangle([W // 4, H // 3, 3 * W // 4, 2 * H // 3], fill=(250, 250, 250))
            p.stdin.write(im.tobytes())
            continue
        im = bg.copy()
        d = ImageDraw.Draw(im)
        d.rectangle([0, 40, W, 70], fill=(60, 60, 70))            # a title bar, as these videos have
        down = {}
        for s, e, n, hd in notes:
            x0, x1, _ = keys[n]
            yb, yt = KB_TOP - (s - t) * speed, KB_TOP - (e - t) * speed
            top, bot = max(0, yt + 3), min(KB_TOP - 1, yb)
            if bot > top:
                d.rectangle([x0 + 1, top, x1 - 1, bot], fill=cols[hd])
            if s <= t < e - 0.02:
                down[n] = hd
        d.rectangle([0, KB_TOP - 4, W, KB_TOP - 1], fill=(150, 20, 20))   # the felt line
        for n, (x0, x1, blk) in keys.items():
            if not blk:
                d.rectangle([x0, KB_TOP, x1 - 1, KB_TOP + KB_H], fill=cols[down[n]] if n in down else (245, 245, 245),
                            outline=(120, 120, 120))
        for n, (x0, x1, blk) in keys.items():
            if blk:
                d.rectangle([x0, KB_TOP, x1, KB_TOP + KB_H * 0.62],
                            fill=tuple(int(c * 0.8) for c in cols[down[n]]) if n in down else (20, 20, 20))
        p.stdin.write(im.tobytes())
    p.stdin.close()
    p.wait()


def check(look, work):
    L = LOOKS[look]
    rh, lh = parse(RH, BPM), parse(LH, BPM)
    notes = [(s, e, n, 0) for s, e, n in rh] + [(s, e, n, 1) for s, e, n in lh]
    dur = max(e for _, e, *_ in notes) + 1.0
    vid, mid = work / f"synth{look}.mp4", work / f"synth{look}.mid"
    render(vid, notes, dur, L)
    r = subprocess.run([sys.executable, str(ROOT / "tools/video2song.py"), str(vid), "-o", str(mid),
                        "--debug", str(work / f"calib{look}.png")], capture_output=True, text=True)
    print(r.stderr, end="")
    fails = []
    if r.returncode:
        return ["video2song.py failed"]
    div, tracks, tempo = addsong.read_midi(mid)
    bpm = 60e6 / tempo
    if abs(bpm - BPM) > 1.5:
        fails.append(f"tempo {bpm:.1f}, wanted {BPM}")
    for ti, (want, label) in enumerate([(rh, "right hand"), (lh, "left hand")]):
        got = sorted(tracks[ti][1]) if ti < len(tracks) else []
        gp, wp = [n[2] for n in got], [n[2] for n in want]
        if gp != wp:
            fails.append(f"{label}: {len(gp)} notes {gp}\n   wanted {len(wp)} {wp}")
            continue
        g = [round(n[0] / (div / 2)) for n in got]           # starts on the eighth grid where they should be
        w = [round((s - rh[0][0]) / (30.0 / BPM)) for s, _, _ in want]
        if g != w:
            fails.append(f"{label}: starts {g}\n   wanted {w}")
    r = subprocess.run([sys.executable, str(ROOT / "tools/addsong.py"), "--midi", str(mid), "ODE TEST", "--track", "0",
                        "--bars", "0"], capture_output=True, text=True)
    if r.returncode or "ODE TEST: 30 notes" not in r.stderr:
        fails.append("addsong: " + r.stderr.strip())
    return [f"{look}: {f}" for f in fails]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--keep", help="keep the videos, the MIDI files and the calibration pictures here")
    ap.add_argument("--look", choices=list(LOOKS), help="only this one")
    a = ap.parse_args()
    work = Path(a.keep) if a.keep else Path(tempfile.mkdtemp())
    work.mkdir(parents=True, exist_ok=True)
    fails = []
    for look in ([a.look] if a.look else LOOKS):
        fails += check(look, work)
    for f in fails:
        print("FAIL:", f)
    print("video2song_test:", "FAIL" if fails else "ok")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
