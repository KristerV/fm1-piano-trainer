# The FM-1 Piano Trainer: what we built, and why

A record of how this fork came to be and the reasoning behind its decisions, so they can be revisited later
without re-deriving them. How to use and build it is in [TRAINER.md](../TRAINER.md).

## The goal

Turn the M-VAVE FM-1 into a piano teacher for a kid. The keys to play light up, the screen shows one clear thing,
and the device is simple enough for a child to drive alone. A sound variety beyond the stock FM synth was wanted, but
effects and deep synthesis were not.

## Choosing the base

Three options were compared:

| Option | Source | Verdict |
|---|---|---|
| M-VAVE's official FM-1 Open | app source GPLv3, **sound engine a closed binary** | least control: the engine can't be changed or fixed |
| SLOOP | full GPL source, built on Felucca | a groovebox: most of its UI would have to be stripped out |
| **Felucca** | full source: GPL app, MIT engines, separate hardware layer | **chosen**: modular, clean, every layer reachable |

The deciding factor was the key LEDs. Felucca's hardware layer (`firmware/hal/fm1_input.h`) has a documented driver
for all 41 LEDs (27 keys, 14 buttons) with several brightness levels: off, a faint glow (~1/30), a mid level (~12 %),
a slow breath and fully lit. The official SDK only switches them on or off. Every LED feature here depends on those
levels.

Felucca also ships a browser emulator (`web/emu`) that compiles the same C as the firmware. That made a demo possible
that needs no device, and every change was tried there before it went near the hardware.

## How the trainer sits on Felucca

The trainer is an app on top. Felucca still renders the sound, runs the audio interrupt, scans the keys and drives
the LEDs; the trainer owns the screen, the knobs, the buttons, the keys and the LED picture.

- `firmware/src/trainer.c`: Explore, Songs, the screen, the knobs, the LEDs. `trainer_band.c`: Band.
  `trainer_bands.h`: the bands' data.
- Two hooks in `seq.c` hand the trainer the keys (`trn_keys_hook`, from `keyboard_block`) and every audio block
  (`trn_block_hook`, from `events_block`). They are function pointers, so Felucca's host tests, which build `seq.c`
  without the trainer, still link.
- `main.c` and the emulator call `app_frame()` / `app_input()` instead of Felucca's UI.

**Why the keys and the clocks run in the audio interrupt.** A key is judged on the same block it sounds in, and
song, arpeggio and band timing comes from the audio sample count rather than the UI loop's ~15 ms frames. Timing
judgements and recordings stay accurate as a result.

**Why the screen is described, then drawn.** Each frame builds a plain description of what the screen shows (a
"view"); each of the three screen strips is redrawn only when its part of the view changes. That keeps the SPI
traffic to the LCD low and makes layout changes cheap.

## The controls, and why they ended up this way

The panel has four knobs on the left (MASTER, SELECT, PRESETS, ALGORITHM) and four on the right (KNOB 1–4).

- **Left knobs are the same in every game**: volume, game, speed, sound. Things a kid changes in any game should be in
  the same place every time.
- **Right knobs are the game's own** and always edit the four coloured squares along the bottom of the screen (the
  first rule of the design). An unused knob shows an empty square instead of doubling another control.
- **The screen mirrors the panel**: a 2×2 for the left knobs at the top left, four squares at the bottom.
- **Things that belong together sit together, in the same colour.** The song name is red and sits just above the red
  SONG square; the part is yellow next to the yellow PART square. The mode, the big "what are we on" text and the
  feedback sit together at the top right.
- **Game buttons do nothing.** FX/SCL/ENV first selected games; once SELECT did that, the buttons were switched off to
  leave one way to do one thing.
- **No instructions on screen.** "Play the green key" lines were removed: the lit key says it. Only feedback stays
  (YES!, TRY AGAIN…).

## The three ways to play (Songs and Band)

The transport buttons became the modes, because their names already say what they do:

| Button | Mode | Songs | Band |
|---|---|---|---|
| SEQ | **Wait** (the default, starts by itself) | the next key lights and the song waits | the next step lights and the loop waits |
| PLAY | **Watch** | the song plays itself, its keys light | the whole band plays |
| REC | **Rec** | like Wait, but your timing is recorded and played back | in time with the band, and the band then plays your recording |

**Why Wait is the default with no button.** A kid sits down and plays; pressing PLAY first was a hurdle, so a Beat
mode and a mode knob were dropped too.

**Why Songs' Rec has no count-in.** It's "Wait, but remember when I pressed": the first right key starts the clock,
the song still waits for each key, and at the end you hear yourself. In Band, Rec stays in time with the band because
playing along with others is the point there.

## The lights

- **The key to play is fully lit.** After a wrong key it breathes, as a hint.
- **Keys ahead (0, 1 or 2)** were the hardest to get right. Half-lit next keys confused the child (too close to "play
  this"); removing them lost useful information; a faint glow was too easy to miss next to a bright key; a patterned
  strobe was too busy. The final answer: **dim and an even, fast flicker** (~8 a second), the next key at the mid
  level and the one after at the glow, all in step. They read as "coming", not "now".
- **Explore** lights the whole scale with the root brightest. The power-on sweep and a song's end use Felucca's light
  animation.

## Explore

It started as "a key's scale lights up", turned into chords by a misreading of "main chord / subchord", and came back
to scales once the difference was spelled out:

- **Scale**: a set of notes that belong together (C major: the white keys).
- **Chord**: a few of them at once (C–E–G).
- **Pentatonic**: the scale minus its two "clashing" notes: five notes where nothing sounds wrong, ideal for a kid to
  improvise.

So: ROOT, SCALE (major/minor), NOTES (full/penta), STYLE (one note, the key's own chord on any key, or that chord as an
arpeggio).

**The arpeggiator** keeps its place and its time when keys change: letting go of an older key changes nothing, and a
new key switches chord on the next step. An earlier version restarted on every key-up, which doubled notes.

## Songs: how they're stored, and the fixes along the way

A song is (MIDI note, length) pairs plus its key, tempo and meter.

- **Notes past the keys** (F3–G5) keep their real pitch. The key an octave in lights, OCT+ or OCT− lights with it, and
  pressing it plays the real note. Folding melodies into range had made Mario sound wrong.
- **Triplets.** Songs can count in twelfths of a quarter as well as sixteenths. Swung music (Mario 3) was being forced
  onto straight sixteenths, which is why its timing felt off.
- **Each song's own meter.** The metronome assumed 4/4 starting on beat one; Für Elise (3/8 with a pickup), Row Your
  Boat (6/8) and The Entertainer (2/4 with a pickup) now click where their music does.
- **Parts.** Every song splits into four-bar parts for practice (or ALL).
- **Full length.** Songs were completed where a beginner can play them: Jingle Bells got its verse, Korobeiniki its
  middle part, Mario and Mario 3 their whole melodies. Für Elise stays at its main section: the rest needs two hands
  and leaves the keyboard.

## Band

A loop of up to four parts (drums, bass, keys or melody) learned one part at a time. After each part the band plays
what's learned; after the last, the whole band. Drums use SLOOP's layout (one white key per sound: F3 kick, A3 snare,
C4 hat…), simplified to kick, snare and hat.

**The first attempt at "beats of the world" failed** and is worth remembering: each genre got a generic pattern plus an
unrelated public-domain tune (a "waltz" of Happy Birthday, a "hip hop" Hall of the Mountain King). It taught neither
the genre nor a song. It was replaced by honest **grooves**: each style's real drum pattern, a bass line in that style
and simple chords, with no fake melody: rock, funk, hip hop, reggaeton, bossa nova, disco and reggae. The screen shows
the song's key.

## Where the songs come from, and the copyright line

Melodies of famous songs are under copyright, so none were written in from memory. What's in the firmware:

- **Public domain**: folk songs, Beethoven, Grieg, Mozart, Joplin, Tchaikovsky-era material.
- **Original**: the band grooves and FIRST BAND.
- **From the owner's own files, for personal use**: Mario and Mario 3 (from MIDI files they downloaded), Billie Jean
  and SLOOP B (their own SLOOP sections). This is why the repository is **private**: a public copy would redistribute
  them.

Some public-domain tunes were also written from memory (the Jingle Bells verse, Swan Lake, Morning Mood…), and a few
missed. Swan Lake was dropped for that reason, and Nutcracker was left out rather than guessed.

**Getting real songs** realistically means importing ready-made *beginner* arrangements: raw song MIDIs are full
arrangements of ten instruments, too dense to strip down. Easy-piano arrangements (MuseScore) are already two simple
parts (melody and bass), and Hooktheory breaks pop songs into melody, chords and bass. The importers are built for
that:

- `tools/addsong.py`: a melody from note letters or a MIDI file (one note at a time, true octaves, triplets).
- `tools/addband.py`: a band from a SLOOP song or backup file, or from a MIDI file (drums, bass, melody).
- `tools/makebands.py`: the built-in grooves, written as readable drum grids and note letters.

## Building and installing

The JieLi toolchain is Linux-only; on this Windows PC it runs in WSL Ubuntu (`~/.jieli/toolchain`, the three AC79 SDK
files checked against Felucca's hashes), and the emulator builds with Emscripten. `~/fm1/rebuild.sh fw` builds both.
The web installer page shows each stage and its elapsed time rather than a percentage: the last stage's length isn't
known in advance, and a bar stuck at 100 % read as frozen.

Felucca builds drop into update mode after two failed boots, so a bad build can always be reflashed. A SLOOP backup
made with SLOOP's own editor keeps the owner's SLOOP songs for going back.

## Open ideas

- A Band importer tuned for two-hand easy-piano MIDI (right hand melody, left hand bass, drums from a groove).
- More public-domain songs from easy-piano files rather than from memory (Nutcracker).
- A blues scale in Explore.
- Other games on the free buttons.
