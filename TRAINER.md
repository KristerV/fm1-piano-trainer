# FM-1 Piano Trainer

A kids' piano-learning firmware for the M-VAVE FM-1, built as a fork of Felucca.
Felucca still makes the sound. The trainer takes over the screen, the buttons, the knobs, the keys and their LEDs.

## Controls

The screen shows the knobs as they sit on the panel: the 2×2 at the top left, the 4 squares along the bottom.

**Left knobs (the same in every game):**
| Knob | What it does |
|---|---|
| MASTER | volume |
| SELECT | the game (the FX, SCL and ENV buttons do nothing) |
| PRESETS | speed (BPM) |
| ALGORITHM | sound. In Band: the sound of the part chosen on KNOB 2 |

**Buttons (Songs and Band):** SEQ = **Wait** (the default; it starts on its own), PLAY = **Watch** (the song or band plays itself), REC = **Rec** (your playing is recorded and played back; Songs: like Wait, Band: in time with the band). Press the lit button again to go back to Wait.

### Game 1: Explore
| Knob | What it does |
|---|---|
| 1 ROOT | C, C#, D … B |
| 2 SCALE | MAJOR (happy) or MINOR (sad) |
| 3 NOTES | FULL (all 7 notes) or PENTA (the 5 pentatonic notes: nothing sounds wrong) |
| 4 STYLE | ONE (one note), CHORD (the chord that belongs to that key in the scale), ARP (that chord one note at a time) |

The whole scale lights up, the root brightest.

OCT- and OCT+ shift the sound an octave (both: reset). PRESETS sets the arpeggio speed.

### Game 2: Songs (SCL)
| Knob | What it does |
|---|---|
| 1 SONG | 11 songs: Row Row Row Your Boat, Twinkle, Mary's Lamb, Frère Jacques, Jingle Bells, Ode to Joy, Für Elise, Korobeiniki, Mountain King, Mario, Mario 3 |
| 2 PART | ALL, or the song in 4-bar parts to practise |
| 3 LIGHTS | 0, 1 or 2 keys ahead. The key to play is always lit; the keys ahead strobe (quick flashes) |
| 4 | (empty) |

Wait: the next key lights and the song waits; a wrong key makes the right one pulse. Watch: count-in, then the song plays itself. Rec: just like Wait (no count-in, it waits for each key), but it records when you pressed each right key, starting from your first one; at the end it plays back your version ("YOU"). Stars at the end, then Wait starts again on its own.
Notes past the keys light an octave in, with OCT+ or OCT- lit, and play their real pitch.

### Game 3: Band (ENV)
| Knob | What it does |
|---|---|
| 1 SONG | FIRST BAND, the grooves ROCK, FUNK, HIP HOP, REGGAETON, BOSSA NOVA, DISCO, REGGAE (each: drums, bass, keys), BILLIE JEAN (your SLOOP section A), SLOOP B |
| 2 PART | which part to start from (the parts before it count as learned) |
| 3 REPEAT | how many times to play each part before moving on (1–4) |
| 4 | (empty) |

Wait: the part's next step lights (two keys when two sounds play together), the next step strobes. After each part the band plays what's learned ("LISTEN"), after the last the whole band loops ("YAY").
Rec: the band plays the parts learned so far, a click keeps time, you play the part on the beat, and from then on the band plays **your** recording of it.
Watch: the whole band plays the song.
Drums use SLOOP's layout: one white key per sound from F3 (F3 kick, A3 snare, C4 hat…).

To add a loop from SLOOP: in SLOOP's web editor, save it into a section and use **Export this song** (or **Save a backup**). Then:
```
wsl -e bash -lc "cd ~/fm1/Felucca && python3 tools/addband.py '/mnt/c/Users/User/Downloads/song.sloopsong' --list"
wsl -e bash -lc "cd ~/fm1/Felucca && python3 tools/addband.py '/mnt/c/Users/User/Downloads/song.sloopsong' --section A 'BILLIE JEAN' --insert && ~/fm1/rebuild.sh fw"
```
To add a song from a MIDI file (drums from the drum channel, the lowest track as bass, the highest as melody; 4 bars by default):
```
wsl -e bash -lc "cd ~/fm1/Felucca && python3 tools/addband.py '/mnt/c/Users/User/Downloads/song.mid' --list"
wsl -e bash -lc "cd ~/fm1/Felucca && python3 tools/addband.py '/mnt/c/Users/User/Downloads/song.mid' 'MY SONG' --from-bar 5 --bars 4 --insert && ~/fm1/rebuild.sh fw"
```
Use `--drums T`, `--bass T`, `--melody T` to pick tracks yourself (track numbers from `--list`).

The built-in bands are written as readable text (drum grids, note letters) in `tools/makebands.py`. Edit that file, then run `python3 tools/makebands.py && ~/fm1/rebuild.sh fw`.

Drums are simplified to kick, snare and hat unless you add `--all-drums`. Synth parts are one note at a time, and basses stay at A1 or above.

## Run the demo (no device needed)
The demo is the real firmware code compiled for the browser. Serve it over http (opening the file directly won't work):

```
wsl -e python3 -m http.server 8765 --directory /home/user/fm1/Felucca/build/emu
```
Then open http://localhost:8765 and click "Switch on". PC keys: `1` = FX, `2` = SCL, `3` = ENV, `0` = SEQ, `-` = PLAY, `=` = REC, ↑↓ = SELECT, ←→ = ALGORITHM, `Z X C V B N M , . /` = white keys from F3.
Drag knobs up or down with the mouse.

To play the demo with a real FM-1's keys without installing anything, plug the FM-1 (stock firmware) in over USB, open the demo in **Chrome or Edge**, and allow MIDI access. Its keys then act as the demo's keys. The sound, screen and lights stay in the browser, so turn the FM-1's own volume down.

## Install on the FM-1
**Back up first.** Flashing can fail. Felucca builds drop into update mode after two failed boots, so you can reflash.

```
wsl -e python3 -m http.server 8766 --directory /home/user/fm1/site
```
Open http://localhost:8766/webapp/installer/ in **Chrome or Edge** with the FM-1 connected over USB, and press Install.
To go back to stock firmware, use that page's "Return to official V15" option with M-VAVE's FM-1.fwsc.

## Rebuild after changing code
Source is the `piano-trainer` branch in `/home/user/fm1/Felucca` (Ubuntu/WSL). The app is `firmware/src/trainer.c`.
```
wsl -e bash -lc "~/fm1/rebuild.sh fw"
```
This rebuilds the browser demo and `build/felucca.fwsc`. Refresh the demo page to see the change.

### Adding a song
Use `tools/addsong.py` in the Felucca folder. It keeps songs beginner-simple: one note at a time, every note moved onto the FM-1's keys.

From the note letters on a beginner sheet (default length a quarter; `:N` = length in eighths, `-` = rest, octave 4 = middle):
```
wsl -e bash -lc "cd ~/fm1/Felucca && python3 tools/addsong.py --letters 'E E E - C E G' 'MY SONG' --insert && ~/fm1/rebuild.sh fw"
```
From a MIDI file (melody only, snapped to eighths, first 8 bars; `--grid 4` = quarters for easier, `--bars N`, `--list` / `--track N` to pick a track):
```
wsl -e bash -lc "cd ~/fm1/Felucca && python3 tools/addsong.py --midi /mnt/c/Users/User/Downloads/song.mid 'MY SONG' --insert && ~/fm1/rebuild.sh fw"
```
For swung songs (triplets) add `--triplets`. To keep notes at their real pitch even when they're past the FM-1's keys, add `--octaves`: such a note lights an octave in, the OCT+ or OCT- button lights, and the key plays the real note.
Leave off `--insert` to only preview the result. Then refresh the demo, or rebuild the installer page and install again.

### Adding a song from a piano video
`tools/video2song.py` reads a "falling notes" piano video (the Synthesia kind: a keyboard at the bottom, the keys light up
in the hand's colour) and writes the keys pressed as a MIDI file, the right hand as track 0, the left as track 1. With
`--song` it then makes a trainer song from the right hand, through `addsong.py`. It finds the keyboard by itself, so any
channel with that layout works. Pick an *easy* or *beginner* version of the song: the trainer plays one note at a time.

It needs ffmpeg, numpy and, for a link, yt-dlp (`sudo apt install ffmpeg`, `pip install numpy yt-dlp`):
```
wsl -e bash -lc "cd ~/fm1/Felucca && python3 tools/video2song.py 'https://www.youtube.com/watch?v=VIDEO' --debug /tmp/keys.png -o /tmp/song.mid"
wsl -e bash -lc "cd ~/fm1/Felucca && python3 tools/video2song.py 'https://www.youtube.com/watch?v=VIDEO' --song 'MY SONG' --insert --addsong --bars 16 --key G && ~/fm1/rebuild.sh fw"
```
Leave off `--insert` to only preview. If it goes wrong:
- `--debug FILE.png` draws the keyboard it found, a box on each key and C1, C2… marked: check the Cs are right.
- notes an octave off: `--lowest N`, the MIDI note of the leftmost key on screen (an 88-key piano: 21).
- an intro or an ending without the keyboard, or a slow part to drop: `--start S` / `--end S` in seconds.
- the rhythm comes out odd: `--bpm N` (the tempo is a guess from the note starts), `--pickup N` if the song starts
  N eighths before beat 1.
- keys missed or ghost notes: `--thresh` (default 60; lower finds faint colours, higher ignores glows).
- both hands in one colour: `--one-hand`; the melody is still the top note.

`tests/video2song_test.py` renders two made-up videos (an 88-key 720p one, a 61-key 1080p60 one with a title card) and
checks that every note comes back.

## Where things are
- `docs/piano-trainer.md`: what was built and why
- `firmware/src/trainer.c`: the trainer (Explore, Songs, the screen, the knobs); `firmware/src/trainer_band.c`: Band; `firmware/src/trainer_bands.h`: the bands
- `tools/addsong.py`, `tools/addband.py`, `tools/makebands.py`: adding songs and bands; `tools/video2song.py`: songs from piano videos
- `web/emu/`: the browser demo; `web/index_pkg.html`: the installer page
- This branch is a fork of [Felucca](https://github.com/hugelton/Felucca) 1.6.1.

License: GPL-3.0 (Felucca's).
