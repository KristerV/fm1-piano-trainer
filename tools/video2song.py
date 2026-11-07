#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read the keys pressed in a "falling notes" piano video (Synthesia style) and make a MIDI file of them,
then, if asked, a trainer song (through tools/addsong.py).

  tools/video2song.py VIDEO_OR_URL [-o song.mid] [--song "MY SONG" [--insert]] [options]

VIDEO_OR_URL is a video file, or a YouTube link (downloaded with yt-dlp, which must be installed:
`pip install yt-dlp`). Needs ffmpeg and numpy.

How it works, so you know what to tweak:
  1. calibrate: ~60 frames spread over the video. Their per-pixel median is the keyboard with nothing pressed.
     The keyboard is the widest band of mostly-white rows; the white keys are found along a row near its bottom
     (the thin dark lines between them), the black keys along a row near its top (the dark runs). Which white
     key is C comes from where the black keys sit (groups of 2 and 3). The octave: 52 white keys is a full
     88-key piano (A0 up); otherwise --lowest, or a guess that puts middle C near the middle.
  2. read: every frame, a small patch of each key. A key is down while its colour is far from its idle colour
     (--thresh). A note starts when the key lights. Two notes in a row on one key often leave it lit, so the
     falling bars are read too, in a strip above each key: the gap between two bars, tracked down to the keys at
     the speed the bars fall, splits the note there. Frames with most keys "lit" (a title card) are skipped.
  3. hands: these videos colour the two hands differently. The lit colours are split in two by hue; the hand
     with the higher notes is track 0 (right hand, the melody), the other track 1. One colour: all in track 0.
  4. time: the tempo is the one whose eighth-note grid the onsets fit best (or --bpm), the first note on beat 1
     (or --pickup N eighths before it).
  5. --song: runs addsong.py --midi on track 0 (the melody, one note at a time, onto the FM-1's keys).

Options: --start/--end SECONDS (skip an intro or an outro), --debug FILE.png (the calibration, keys marked).
"""
import argparse
import json
import shutil
import struct
import subprocess
import sys
import tempfile
import warnings
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
WHITE_PC = [0, 2, 4, 5, 7, 9, 11]          # C D E F G A B
BLACK_AFTER = [1, 1, 0, 1, 1, 1, 0]
STRIP, MARGIN = 160, 10                   # rows of falling bars read above the keys, and the rows left out just above        # a black key between this white key and the next: C-D yes, E-F no ...


def die(msg):
    sys.exit("video2song: " + msg)


# ------------------------------------------------------------------ video in
def fetch(src, workdir):
    if Path(src).exists():
        return Path(src)
    if not src.startswith(("http://", "https://")):
        die(f"no such file: {src}")
    if not shutil.which("yt-dlp"):
        die("a link needs yt-dlp (pip install yt-dlp), or download the video yourself and pass the file")
    out = Path(workdir) / "video.%(ext)s"
    # 720p is plenty and keeps it quick; no audio needed. --no-playlist: links from a mix carry &list=
    subprocess.run(["yt-dlp", "--no-playlist", "-f", "bv*[height<=720][ext=mp4]/bv*[height<=720]/b[height<=720]/b",
                    "-o", str(out), src], check=True)
    got = sorted(Path(workdir).glob("video.*"))
    if not got:
        die("yt-dlp gave no file")
    return got[0]


def probe(path):
    r = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                        "stream=width,height,r_frame_rate:format=duration", "-of", "json", str(path)],
                       capture_output=True, text=True, check=True)
    j = json.loads(r.stdout)
    s = j["streams"][0]
    num, den = s["r_frame_rate"].split("/")
    return int(s["width"]), int(s["height"]), float(num) / float(den), float(j["format"]["duration"])


def frames(path, w, h, fps=None, crop=None, start=0.0, end=None):
    """yields (time, HxWx3 uint8) frames, optionally cropped (x, y, cw, ch) and resampled to fps"""
    vf = []
    if fps:
        vf.append(f"fps={fps}")
    if crop:
        x, y, cw, ch = crop
        vf.append(f"format=rgb24,crop={cw}:{ch}:{x}:{y}")   # crop after RGB: YUV rounds odd sizes
        w, h = cw, ch
    cmd = ["ffmpeg", "-v", "error", "-ss", f"{start:.3f}", "-i", str(path)]
    if end:
        cmd += ["-t", f"{end - start:.3f}"]
    if vf:
        cmd += ["-vf", ",".join(vf)]
    cmd += ["-f", "rawvideo", "-pix_fmt", "rgb24", "-vsync", "0", "-"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE)
    n, size = 0, w * h * 3
    rate = fps
    while True:
        buf = p.stdout.read(size)
        if len(buf) < size:
            break
        yield n, np.frombuffer(buf, np.uint8).reshape(h, w, 3)
        n += 1
    p.wait()


# ----------------------------------------------------------- calibration
def runs(mask):
    """[(start, end)) of the True runs in a 1-D bool array"""
    m = np.concatenate([[False], mask, [False]]).astype(np.int8)
    d = np.diff(m)
    return list(zip(np.flatnonzero(d == 1), np.flatnonzero(d == -1)))


def idle_image(st):
    """the keyboard at rest: per pixel, the median of the samples that are not coloured (a lit key, a falling bar
    is coloured; keys at rest are white or black), so a note held through half the video does not stay in it"""
    n, h, w, _ = st.shape
    out = np.empty((h, w, 3), np.uint8)
    for y in range(0, h, 32):
        c = st[:, y:y + 32].astype(np.float32)
        grey = (c.max(3) - c.min(3)) < 40
        ok = grey.sum(0) >= max(3, n // 8)             # enough grey samples: their median, else all of them
        m = np.where(grey[..., None], c, np.nan)
        with np.errstate(all="ignore"), warnings.catch_warnings():
            warnings.simplefilter("ignore")
            g = np.nanmedian(m, axis=0)
        out[y:y + 32] = np.where(ok[..., None], g, np.median(c, axis=0)).astype(np.uint8)
    return out


def calibrate(path, w, h, dur, start, end, lowest=None):
    end = end or dur
    n = 60
    fps = n / max(1.0, end - start)
    shots = [f for _, f in frames(path, w, h, fps=fps, start=start, end=end)]
    if len(shots) < 5:
        die("could not read frames from the video")
    idle = idle_image(np.stack(shots))
    lum = idle.astype(np.float32).mean(axis=2)
    sat = idle.max(axis=2).astype(np.float32) - idle.min(axis=2)
    white = (lum > 150) & (sat < 60)
    frac = white.mean(axis=1)
    bands = [(a, b) for a, b in runs(frac > 0.45) if b - a >= 0.03 * h]
    if not bands:
        die("found no keyboard (a band of mostly white rows); try --start past the intro")
    y0, y1 = max(bands, key=lambda r: (r[1] - r[0]) * frac[r[0]:r[1]].mean())   # the biggest, whitest band
    # the band starts where black keys are already in it; look a little up for their tops (rows still mostly dark
    # where black keys are, white elsewhere: these rows are in the band already). Its height:
    kh = y1 - y0
    yw = int(y0 + 0.85 * kh)                 # below the black keys
    # the black keys: dark runs on rows in the band's top part; take the row with the most of them
    best = None
    for fy in np.linspace(0.15, 0.5, 8):
        yb = int(y0 + fy * kh)
        dark = lum[yb] < 90
        rs = [r for r in runs(dark) if 3 <= r[1] - r[0] <= w / 40]
        if best is None or len(rs) > len(best[1]):
            best = (yb, rs)
    yb, blacks = best
    row = lum[yw]
    xs = np.flatnonzero(row > 140)
    if len(xs) < w * 0.3:
        die("the keyboard's white keys are not where expected")
    x0, x1 = xs[0], xs[-1] + 1
    # the lines between white keys: local dips in brightness along yw
    seg = row[x0:x1].astype(np.float32)
    base = np.convolve(seg, np.ones(9) / 9, mode="same")
    dips = np.array([(a + b) / 2 for a, b in runs(seg < base - 18)])
    bc = np.array([(a + b) / 2 for a, b in blacks]) - x0
    # how many white keys: the count whose boundaries the dips and the black keys line up with best
    guesses = []
    if len(dips) >= 5:
        sp = np.diff(dips)
        guesses.append((x1 - x0) / np.median(sp[sp > np.median(sp) * 0.5]))
    if len(bc) >= 3:
        guesses.append((x1 - x0) / (np.median(np.diff(bc)) / 1.2))
    if not guesses:
        die("cannot tell the white keys apart")
    lo_n = max(7, int(min(guesses) * 0.8))
    hi_n = int(max(guesses) * 1.2) + 2
    def fitn(n):
        wk = (x1 - x0) / n
        sc = 0.0
        for pts, tol in ((dips, 0.12), (bc, 0.2)):
            if len(pts):
                r = pts / wk
                sc += np.mean(np.abs(r - np.round(r)) < tol)
        return sc
    nwhite = max(range(lo_n, hi_n + 1), key=lambda n: (round(fitn(n), 3), -abs(n - 52)))
    wk = (x1 - x0) / nwhite
    # each black key sits on a boundary between two white keys
    has_black = np.zeros(nwhite, bool)       # has_black[i]: a black key between white i and i+1
    bpos = {}
    for a, b in blacks:
        c = (a + b) / 2
        i = int(round((c - x0) / wk)) - 1
        if 0 <= i < nwhite - 1 and abs((c - x0) / wk - (i + 1)) < 0.35:
            has_black[i] = True
            bpos[i] = (a, b)
    # which white key is C: the offset whose 2-3 pattern matches the black keys found
    def score(off):
        return sum(has_black[i] == BLACK_AFTER[(i + off) % 7] for i in range(nwhite - 1))
    off = max(range(7), key=score)                     # white key 0 is WHITE_PC[off]
    if score(off) < 0.85 * (nwhite - 1):
        print(f"video2song: the black keys only partly match a piano ({score(off)}/{nwhite - 1})", file=sys.stderr)
    # the octave
    if lowest is not None:
        first = lowest
        if first % 12 != WHITE_PC[off]:
            print(f"video2song: --lowest {first} is not the {NAMES[WHITE_PC[off]]} the keyboard starts on",
                  file=sys.stderr)
    elif nwhite == 52 and WHITE_PC[off] == 9:
        first = 21                                     # 88 keys: A0
    else:
        # middle C near the middle
        mid = nwhite // 2
        cands = [12 * o + WHITE_PC[off] for o in range(0, 8)]
        def midnote(f):
            k = (WHITE_PC.index(f % 12) + mid)
            return 12 * (f // 12 + k // 7) + WHITE_PC[k % 7]
        first = min(cands, key=lambda f: abs(midnote(f) - 62))
    keys = []                                          # (midi note, x, y, half width of the patch)
    o, wi = first // 12, WHITE_PC.index(first % 12)
    for i in range(nwhite):
        note = 12 * o + WHITE_PC[wi]
        keys.append((note, int(x0 + (i + 0.5) * wk), yw, max(1, int(wk * 0.25))))
        if has_black[i]:
            a, b = bpos[i]
            keys.append((note + 1, int((a + b) / 2), yb, max(1, int((b - a) * 0.25))))
        wi += 1
        if wi == 7:
            wi, o = 0, o + 1
    keys.sort()
    return dict(idle=idle, y0=int(y0), y1=int(y1), yw=yw, yb=yb, x0=int(x0), x1=int(x1), nwhite=nwhite, keys=keys)


def debug_png(cal, out):
    from PIL import Image, ImageDraw
    im = Image.fromarray(cal["idle"])
    d = ImageDraw.Draw(im)
    d.rectangle([cal["x0"], cal["y0"], cal["x1"], cal["y1"]], outline=(255, 0, 0))
    for note, x, y, r in cal["keys"]:
        d.rectangle([x - r, y - 2, x + r, y + 2], outline=(255, 0, 0) if note % 12 else (0, 200, 0))
        if note % 12 == 0:
            d.text((x - 6, cal["y0"] - 14), f"C{note // 12 - 1}", fill=(255, 255, 0))
    im.save(out)


# ------------------------------------------------------------------ read
def read_keys(path, w, h, fps, cal, start, end, thresh):
    """returns times[], lit[frames, keys] (bool), col[frames, keys, 3] and bars[frames, rows, keys] (bool): where
    a falling bar is, in a strip of rows above each key (row 0 the top, the last row MARGIN rows above the keys)"""
    y0, y1 = cal["y0"], cal["y1"]
    rows = min(STRIP, y0 - MARGIN)
    top = y0 - MARGIN - rows
    crop = (0, top, w, y1 - top)
    keys = cal["keys"]
    idle = cal["idle"].astype(np.float32)
    # each key's patch: 3 rows around its row, x - r .. x + r; done as column sums, all keys at once
    ka = np.array([x - r for _, x, _, r in keys])
    kb = np.array([x + r + 1 for _, x, _, r in keys])
    ys = sorted({y for _, _, y, _ in keys})
    yi = np.array([ys.index(y) for _, _, y, _ in keys])
    def patches(img, off):                             # img: from row `off` -> keys x 3
        band = np.stack([img[y - off - 1:y - off + 2].mean(0) for y in ys])     # len(ys) x w x 3
        cs = np.concatenate([np.zeros_like(band[:, :1]), np.cumsum(band, axis=1)], axis=1)
        return (cs[yi, kb] - cs[yi, ka]) / (kb - ka)[:, None]
    ref = patches(idle, 0)
    # the strip: per key, the mean of a narrow column (a white key's middle misses the black keys' bars)
    xa = np.array([x - max(1, r * 4 // 5) for _, x, _, r in keys])
    xb = np.array([x + max(1, r * 4 // 5) + 1 for _, x, _, r in keys])
    def colmeans(img):                                 # img rows x w x 3 -> rows x keys x 3
        cs = np.concatenate([np.zeros_like(img[:, :1]), np.cumsum(img, axis=1)], axis=1)
        return (cs[:, xb] - cs[:, xa]) / (xb - xa)[None, :, None]
    bg = colmeans(idle[top:top + rows]) if rows > 0 else None
    lit, col, bars = [], [], []
    for _, f in frames(path, w, h, crop=crop, start=start, end=end):
        f = f.astype(np.float32)
        c = patches(f, top)
        lit.append(np.linalg.norm(c - ref, axis=1) > thresh)
        col.append(c)
        if rows > 0:
            bars.append(np.linalg.norm(colmeans(f[:rows]) - bg, axis=2) > thresh)
    if not lit:
        die("read no frames")
    t = start + np.arange(len(lit)) / fps
    return t, np.array(lit), np.array(col), (np.array(bars) if bars else None)


def fall_speed(bars):
    """rows a frame the bars fall: the shift that best matches each frame's strip to the next one's"""
    n, rows, _ = bars.shape
    idx = [i for i in range(0, n - 1, max(1, n // 400)) if bars[i].any()]
    if not idx:
        return None
    best = None
    for sft in range(1, rows // 2):
        a = bars[idx, :rows - sft]
        b = bars[[i + 1 for i in idx], sft:]
        busy = a | b
        score = (a & b).sum() / max(1, busy.sum())     # bars in both, of bars in either
        if best is None or score > best[0]:
            best = (score, sft)
    return best[1] if best and best[0] > 0.5 else None


def restrikes(bars, k, speed):
    """the frames when a gap between two bars above key k reaches the key: two notes in a row on it"""
    n, rows, _ = bars.shape
    got = []
    for f in range(n):
        colm = bars[f, :, k]
        if not colm.any():
            continue
        for ga, gb in runs(~colm):
            if ga > 0 and gb < rows and gb - ga < rows // 3:  # bar above and below it: a gap between two notes
                got.append(f + (rows - (ga + gb) / 2 + MARGIN) / speed)
    got.sort()
    out, grp = [], []
    for p in got:                                      # one gap, seen in several frames: their median
        if grp and p - grp[-1] > 1.5:
            out.append(float(np.median(grp)))
            grp = []
        grp.append(p)
    if grp:
        out.append(float(np.median(grp)))
    return out


def notes_from(t, lit, col, bars, keys, minlen):
    """[(start s, end s, midi note, rgb)]: a note per lit run, split where a gap in the bars above reaches the key"""
    out = []
    n = len(t)
    dt = t[1] - t[0] if n > 1 else 1 / 30
    speed = fall_speed(bars) if bars is not None else None
    for k, (note, *_) in enumerate(keys):
        cutsat = restrikes(bars, k, speed) if speed else []
        for a, b in runs(lit[:, k]):
            cuts = [a] + sorted({int(round(p)) for p in cutsat if a + 1 < p < b - 1}) + [b]
            for s, e in zip(cuts, cuts[1:]):
                if (e - s) * dt >= minlen:
                    out.append((t[s], t[e - 1] + dt, note, col[s:e, k].mean(0)))
    out.sort(key=lambda x: (x[0], x[2]))
    return out


def hue(rgb):
    r, g, b = (np.asarray(rgb, float) / 255.0).T
    mx, mn = np.maximum(np.maximum(r, g), b), np.minimum(np.minimum(r, g), b)
    d = np.where(mx - mn == 0, 1e-9, mx - mn)
    h = np.where(mx == r, ((g - b) / d) % 6, np.where(mx == g, (b - r) / d + 2, (r - g) / d + 4))
    return h * 60.0


def split_hands(notes):
    """track per note: 0 right hand (the higher one), 1 left. Two colours by hue, else everything 0"""
    if len(notes) < 4:
        return [0] * len(notes)
    hs = hue([n[3] for n in notes])
    ang = np.deg2rad(hs)
    pts = np.stack([np.cos(ang), np.sin(ang)], 1)
    # 2-means on the hue circle, from the two most different hues
    c = np.stack([pts[0], pts[np.argmin(pts @ pts[0])]])
    for _ in range(20):
        lab = np.argmin(((pts[:, None] - c[None]) ** 2).sum(2), 1)
        for j in range(2):
            if (lab == j).any():
                c[j] = pts[lab == j].mean(0)
    sep = np.degrees(np.arccos(np.clip(c[0] @ c[1] / (np.linalg.norm(c[0]) * np.linalg.norm(c[1]) + 1e-9), -1, 1)))
    if sep < 25 or min((lab == 0).sum(), (lab == 1).sum()) < 0.05 * len(notes):
        return [0] * len(notes)
    p = np.array([n[2] for n in notes])
    hi = 0 if p[lab == 0].mean() >= p[lab == 1].mean() else 1
    return [0 if l == hi else 1 for l in lab]


# ------------------------------------------------------------------ time
def fit_tempo(onsets, lo=60, hi=160):
    """(bpm, t0): the tempo whose eighth grid the onsets fit best, t0 = the first onset (beat 1)"""
    on = np.unique(np.round(np.asarray(onsets), 3))
    if len(on) < 3:
        return 100.0, float(on[0]) if len(on) else 0.0
    best = None
    for bpm in np.arange(lo, hi + 0.01, 0.25):
        e8 = 30.0 / bpm
        # the phase: from the first onset, then refined by the mean residual
        ph = on[0]
        for _ in range(2):
            r = (on - ph) / e8
            ph += np.mean(r - np.round(r)) * e8
        r = (on - ph) / e8
        err = np.mean(np.abs(r - np.round(r)))         # in eighths: 0 a perfect fit, 0.25 random
        cost = err + 0.002 * abs(bpm - 100) / 10       # a tie: nearer 100
        if best is None or cost < best[0]:
            best = (cost, bpm, ph)
    return best[1], best[2]


# ------------------------------------------------------------------ MIDI out
def vlq(v):
    b = [v & 0x7F]
    v >>= 7
    while v:
        b.append(0x80 | (v & 0x7F))
        v >>= 7
    return bytes(reversed(b))


def write_midi(path, tracks, bpm, div=480):
    """tracks: [[(start tick, end tick, note)], ...]"""
    chunks = []
    for ti, notes in enumerate(tracks):
        ev = []
        if ti == 0:
            ev.append((0, 0, b"\xff\x51\x03" + int(round(60e6 / bpm)).to_bytes(3, "big")))
        name = [b"right hand", b"left hand"][ti] if ti < 2 else b"track"
        ev.append((0, 0, b"\xff\x03" + vlq(len(name)) + name))
        for s, e, n in notes:
            ev.append((s, 1, bytes([0x90 | ti, n, 90])))
            ev.append((e, 0, bytes([0x80 | ti, n, 0])))
        ev.sort(key=lambda x: (x[0], x[1]))
        out, t = b"", 0
        for tick, _, data in ev:
            out += vlq(tick - t) + data
            t = tick
        out += vlq(0) + b"\xff\x2f\x00"
        chunks.append(b"MTrk" + struct.pack(">I", len(out)) + out)
    Path(path).write_bytes(b"MThd" + struct.pack(">IHHH", 6, 1, len(chunks), div) + b"".join(chunks))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("video", help="a video file or a YouTube link")
    ap.add_argument("-o", "--out", help="the MIDI file to write (default: next to the video, or song.mid)")
    ap.add_argument("--start", type=float, default=0.0, help="seconds to skip at the start")
    ap.add_argument("--end", type=float, help="stop at this second")
    ap.add_argument("--thresh", type=float, default=60.0, help="how far from its idle colour a lit key is (0-441)")
    ap.add_argument("--min-len", type=float, default=0.05, help="shortest note, seconds")
    ap.add_argument("--lowest", type=int, help="the MIDI note of the leftmost key, if the guess is wrong")
    ap.add_argument("--bpm", type=float, help="the tempo, if the guess is wrong")
    ap.add_argument("--pickup", type=int, default=0, help="eighths before the first downbeat")
    ap.add_argument("--one-hand", action="store_true", help="do not split the hands by colour")
    ap.add_argument("--debug", help="write the calibration picture here (.png)")
    ap.add_argument("--keep", help="keep the downloaded video here")
    ap.add_argument("--song", help="also make a trainer song with this name (addsong.py --midi on the melody)")
    ap.add_argument("--insert", action="store_true", help="with --song: add it to trainer.c")
    ap.add_argument("--addsong", nargs=argparse.REMAINDER, default=[],
                    help="the rest goes to addsong.py, e.g. --addsong --bars 16 --key G")
    a = ap.parse_args()
    for tool in ("ffmpeg", "ffprobe"):
        if not shutil.which(tool):
            die(f"needs {tool}")
    with tempfile.TemporaryDirectory() as tmp:
        path = fetch(a.video, tmp)
        if a.keep and path.parent == Path(tmp):
            shutil.copy(path, a.keep)
        w, h, fps, dur = probe(path)
        print(f"video: {w}x{h}, {fps:.2f} fps, {dur:.0f} s", file=sys.stderr)
        cal = calibrate(path, w, h, dur, a.start, a.end, a.lowest)
        k = cal["keys"]
        print(f"keyboard: rows {cal['y0']}-{cal['y1']}, {cal['nwhite']} white keys, {len(k)} keys, "
              f"{NAMES[k[0][0] % 12]}{k[0][0] // 12 - 1} to {NAMES[k[-1][0] % 12]}{k[-1][0] // 12 - 1}",
              file=sys.stderr)
        if a.debug:
            debug_png(cal, a.debug)
        t, lit, col, bars = read_keys(path, w, h, fps, cal, a.start, a.end, a.thresh)
    # a key lit nearly all the time is no key press (a logo, a cursor, a mis-found key): drop it
    always = lit.mean(0) > 0.6
    lit[:, always] = False
    # a frame with most keys "lit" shows no keyboard (a title card, a fade, an ad): nothing is played in it
    gone = lit.mean(1) > 0.4
    lit[gone] = False
    if bars is not None:
        bars[gone] = False
    notes = notes_from(t, lit, col, bars, k, a.min_len)
    if not notes:
        die("no key presses found (try a lower --thresh, or --debug to see the keys found)")
    hands = [0] * len(notes) if a.one_hand else split_hands(notes)
    mel = [n for n, hd in zip(notes, hands) if hd == 0]
    bpm, t0 = (a.bpm, mel[0][0]) if a.bpm else fit_tempo([n[0] for n in mel])
    if a.bpm:                                        # still align the grid to the onsets
        _, t0 = fit_tempo([n[0] for n in mel], a.bpm, a.bpm)
    t0 -= a.pickup * 30.0 / bpm
    div = 480
    tick = lambda s: max(0, int(round((s - t0) * bpm / 60.0 * div)))
    tracks = [[], []]
    for (s, e, n, _), hd in zip(notes, hands):
        ts = tick(s)
        tracks[hd].append((ts, max(ts + 1, tick(e)), n))
    if not tracks[1]:
        tracks.pop()
    out = a.out or (str(Path(a.video).with_suffix(".mid")) if Path(a.video).exists() else "song.mid")
    write_midi(out, tracks, bpm, div)
    print(f"{len(notes)} notes ({len(tracks[0])} right hand"
          + (f", {len(tracks[1])} left hand" if len(tracks) > 1 else "") + f"), {bpm:g} BPM -> {out}",
          file=sys.stderr)
    if a.song:
        cmd = [sys.executable, str(HERE / "addsong.py"), "--midi", out, a.song, "--track", "0",
               "--bpm", str(int(round(bpm)))] + (["--insert"] if a.insert else []) + a.addsong
        sys.exit(subprocess.run(cmd).returncode)


if __name__ == "__main__":
    main()
