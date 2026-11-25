# BEAT GAME for the FM-1 (on SLOOP)

SLOOP 2.8.5 with a game on the **SEQ** button. One player plays something, the other plays it back.
Everything else in SLOOP works as before, except that SEQ no longer opens the step sequencer.

## Install

Your SLOOP projects, presets and samples stay. Back up first anyway: in SLOOP's web editor, use **Save a backup**.

1. Plug the FM-1 into the computer over USB.
2. Double-click **`INSTALL-GAME.bat`** in this folder. It needs only Python (`py` or `python`).
3. Chrome or Edge opens the SLOOP installer with the game firmware in it. Press **Install**.

Without Windows: run `python3 -m http.server 8766 --bind 127.0.0.1 --directory release/site`, then open
http://localhost:8766/webapp/installer/ in Chrome or Edge.

If something goes wrong, the FM-1 goes into update mode after two failed boots, so you can reinstall.
To go back to plain SLOOP, use the installer on [SLOOP's page](https://isod89.github.io/sloop-fm1/).

## Playing

Press **SEQ** to cycle through the modes:

| Press SEQ | Mode |
|---|---|
| once | **SOLO**: a built-in beat plays, and its keys light |
| twice | **2 PLAYERS**: P1 and P2 build a band together |
| three times | back to SLOOP (**HOME** does this too) |

### Solo (also the screensaver)

A beat plays on the drums. Lit keys are hitting now, and dim keys are coming up next.
Play along on the same keys. When your hits match the beat for a whole loop (at least 4 of them, and nothing wrong), you get **YES!**.
Two loops later, the next beat comes. There are 16 beats, from EASY (just kick and snare) to TRAP and SAMBA.
If nobody plays for 8 loops, the beat changes by itself.

If SLOOP is left stopped and untouched for 3 minutes, Solo starts on its own as a screensaver.

### 2 Players

A click plays on every beat, and the four squares at the bottom show which beat of the bar it is.
The band has four instruments, made one at a time: **DRUMS, BASS, GUITAR, VOICE**.

1. **P1 PLAYS**: P1 plays something on the instrument shown. As soon as P1 has played the same thing **twice in a row**, it becomes a loop (**GOT IT!**). The loop can be 1, 2 or 4 bars long.
2. **P2 COPIES**: the loop plays and its keys light up. Let it go round once to listen, then join in. When P2 plays a whole loop right, the part is saved (**YES!**). A wrong loop shows **AGAIN**, and P2 keeps trying.
3. The next instrument comes, and the players swap: now **P2 plays** and **P1 copies**. The saved parts keep playing underneath.
4. When all four parts are saved: **WE WIN!**, and the whole band plays.

There are no points: you win together. Each new game, the other player leads first.
If 2 Players is left alone for 90 seconds, it turns into Solo.

### Controls in the game

| Control | What it does |
|---|---|
| MASTER | volume |
| SELECT | tempo (each Solo beat sets its own) |
| PRESETS | the sound of the instrument being played (on the drums and in Solo: the drum kit) |
| ALGORITHM | Solo: pick the beat |
| KNOB 1 | how strict the timing is: EASY, OK or HARD |
| PLAY | Solo: next beat · 2 Players: the leader plays it again |
| REC | play it again (lit while copying) · after a win: a new game |
| OCT− / OCT+ | octave of the bass, guitar and voice (both together: back to normal) |

The sounds are SLOOP's: the kit you had on the drum track, **FUNK BASS**, **MUTED GTR** and **SOUL OOH**.
When you leave the game, SLOOP gets your own sounds, tempo and settings back, and your patterns are never touched.

## How it judges

- **Same thing twice:** the last 1, 2 or 4 bars match the ones before them. That means the same keys, as many hits, and each hit within the timing window of the one before (EASY: a quarter of a beat either side, OK: a sixth, HARD: a tenth).
- **Copying:** a whole loop, from its first beat, matches the part the same way. How long a note is held doesn't count.
- **Solo:** only the sounds you play are checked, so playing just kick and snare along with the beat counts.

## For developers

- `firmware/src/game.c`: the game itself (its clock, the loops, the matching), in the audio interrupt, hooked from `seq.c` (`keyboard_block`, `events_block`).
- `firmware/src/game_ui.c`: SEQ, taking over and giving back SLOOP, the knobs, the lights. `game_draw.c`: the screen.
- `tests/game_test.c`: scripted players through a whole game. `tests/game_screen.c`: the screens as images. Both run in `tests/run_tests.sh`.
- Build: `sh build.sh --release 2.8-game` (see [BUILDING.md](BUILDING.md)), then `python3 web/make_site.py build/felucca-2.8-game.fwsc 2.8-game release/site`.
- The earlier piano trainer (Felucca-based) is in [`piano-trainer/`](piano-trainer/TRAINER.md).

Based on [SLOOP](https://github.com/isod89/sloop-fm1) 2.8.5 by isod89 (GPL-3.0), itself based on [Felucca](https://github.com/hugelton/Felucca) by Leo Kuroshita. GPL-3.0.
