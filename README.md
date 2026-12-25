# Quartet for the TrimUI Brick Pro

Plays, edits and programs one to four Teenage Engineering SP-1s running the
[Quartet firmware](https://github.com/sydilaxe/SP-1-Quartet-dev), over USB. It is a performance host (two sticks across all
the units, macros, a MIDI keyboard shared among sixteen voices), a sound editor, and a librarian that writes sounds
into the SP-1s so they keep them on their own.

The SP-1s need none of it: they make all the sound, each out of its own jack, and their faders and buttons go on working.

> It has been run on a Brick Pro with two SP-1s and a nanoKEY Studio. Keep the volume low the first time.

![The front page](docs/front.png)

This guide is also a PDF, `Quartet-Manual.pdf`, beside each [release](https://github.com/sydilaxe/Trimui-SP-1Quartet-dev/releases/latest).

## Getting it going

1. Put the Quartet firmware on each SP-1.
2. Copy `Quartet-mustardos.muxapp` into the card's `ARCHIVE` folder and install it from MustardOS's Archive Manager.
3. A USB hub in the Brick Pro's **top** USB-C port; the SP-1s, and a MIDI keyboard if you like, in the hub.

An SP-1 does not charge from the Brick while it is connected. A fifth SP-1 is left alone.

## Which SP-1 is which

Each has a number of its own from its chip, and keeps its place on the screen whichever port it is in. Choose one and
**its lights flash** for a second and a half. F1 held with LEFT or RIGHT moves it to another place.

## The controls

Only the front panel is used. The bottom line of each page says what its buttons do.

| | On the front page |
|---|---|
| Left stick | FOLD (across) and CUTOFF (up), subtly. The faders on the SP-1s stay where they are: the sticks shift the sound from there |
| Right stick | FM and RESONANCE |
| L3 / R3 | what that stick moves: also symmetry, slopes, drift, pace, morph, drive, feedback, cross, fine, fold move, low and high cut, the macros |
| F1 held | the sticks' full range |
| Y | holds the sound where the sticks have it; the sticks go on from there. Again: lets go |
| F2 | records a stick movement; again, loops it (up to a minute); again, adds a layer. Held down: stops. F1+F2: the last layer off |
| SELECT | what the sticks play: all four / two each / left where, right tone / left which voice, right tone |
| LEFT RIGHT | every SP-1, or one |
| UP DOWN | which control |
| X / B | up / down. On every SP-1 at once each moves from where it was, so they stay different |
| A | the edit page |
| START | the chosen SP-1s off, or back on. F1+START: drone or synth |
| MENU | sounds, scenes, macros, setup, drone or synth, play by itself, keys off, update, quit |

The red mark on a fader is where the sticks have it; the white cap is where it is set.

## Editing

![The edit page](docs/edit.png)

Every setting of the SP-1, and of each of its four voices, the filter's kind too: LOW, SOFT LOW, BAND, WIDE BAND, SOFT
HIGH, HIGH, NOTCH or PHASE (it needs SP-1 firmware that has them). A voice's timbre is its distance from the unit's (`=`: the
same). SELECT puts a setting back to plain. These have no fader on the SP-1: FINE, FOLD MOVE and GATE, and a voice's own
MORPH, SYMMETRY, FEEDBACK, CROSS, DRIVE, filter and note.

## Sounds

![The sounds page](docs/sounds.png)

- **It comes with sixteen sounds for playing**: basses, leads, plucks, keys and pads, from ACID WIRE to WARM PAD. Change or delete
  them; they don't come back by themselves. Played on a drone, one makes it a synth.
- **The library** is on the Brick's card, as many as 400: one SP-1's sound, or a set of all that are connected. A plays
  one, X names it, Y saves over it, SELECT deletes it. They are text files in `data/sounds`, so they can be copied and
  backed up.
- **Each SP-1 has four slots of its own**, kept through power off. To program one for use without the Brick: play the
  sound on it, go to a slot, press Y. **Slot 1 is what it starts with.** The others are reached on the SP-1 with
  FUNCTION and >>.
- **Reset** empties an SP-1's four slots and puts it back to the first patch. (On the SP-1: FUNCTION and PLAY, held 4 s.)

Whatever would lose a sound asks for the same button twice.

## Scenes, and gliding between them

![The scenes](docs/scenes.png)

A scene is every connected SP-1 as it is now: its sound, its notes, which voices are on, whether it plays by itself. There
are eight (MENU, SCENES). **Y** keeps what plays now in one, **A** goes to one from wherever you are, and **X and B** choose how long that
takes: at once, 5 seconds to 10 minutes, or BY HAND.

- **The right stick**, while that page is open, moves you along the way or back again, faster the further it is pushed. BY HAND, only
  the stick does. With the page closed the glide goes on and the stick is itself again.
- Everything with a fader glides, in steps too fine to hear one by one. What can't glide (the chord, the root, the waveform, the
  notes) changes over once on the way, on each SP-1 at another moment.
- **What you touch on the way is yours**: a setting moved on an SP-1 or here stays where you put it, and the rest goes on.
- The volumes are left as they are, and so is an SP-1 the scene has nothing for. The sticks, macros and loops go on on top.

## By itself

MENU, `PLAY BY ITSELF`, for every SP-1 or the one chosen: each picks notes of its own, never in step with the others. Their front
page then says SELF, and START stops them and starts them again. On the edit page, SELF is how often, RANGE how high above the root, LENGTH how
long each note stays, SCALE what they choose from (the chord, or a scale). PLAY gives those notes their envelope. You can play the keyboard over it:
the keys take the voices they need. A sound that doesn't itself play by itself leaves an SP-1 that does at it. It goes on without the
Brick, and can be kept in a slot. It needs SP-1 firmware 0.3.0.

## A movement, looped, and more on top

F2 records what the sticks do; F2 again loops it. While it loops, **F2 adds a layer**: play the sticks along, for as many
turns as you like, then F2. L3 and R3 pick what the sticks move, and each layer goes on moving what they moved when it was
made, so one can sweep CUTOFF while the next bends FM. Eight layers at most. F1 and F2 takes the last one off; F2 held
down stops it all.

## Macros

![The macros](docs/macros.png)

Four, each moving up to four settings by amounts of your choosing, on every SP-1 or one, for the unit or one voice. Turn
them here with X and B, from a keyboard's knobs, or with the sticks (L3 / R3).

## A MIDI keyboard

Any USB MIDI keyboard plays notes. They are shared among the SP-1s' voices: **spread** (each new note to the SP-1 with
the most voices free), **stack** (one on each), **zones** (low to high across them) or **one unit**. A sustain pedal holds
what is let go.

**Drone or synth.** F1 and START (or MENU, `PLAY AS A SYNTH`) switches between the two, for every SP-1 or the one chosen:

- **Drone**: START brings its chord in slowly, and a key stays on till it is pressed again.
- **Synth**: silent till it is played, and a note sounds while its key is held. PLAY, on the front page under the sound's
  name, picks an envelope: **PLUCK** (at once, 0.4 s and gone), **KEYS** (falls to a third, short end), **BRASS** (a soft
  start, stays up), **PAD** (0.6 s in, 2 s out), **ORGAN** (on and off, every key alike), **LEAD** (one
  voice that slides from key to key) or **UNISON** (the same with all four voices on each note, a little apart).

**VOICES**, on the edit page, is what a key plays on an SP-1: POLY, a voice for each; MONO, one voice; UNISON, all four. In the
last two, a key played while another is held slides there and back again: GLIDE is how slowly, DETUNE how far apart UNISON's
voices are. Spread over several SP-1s, each is one such voice. The **pitch wheel** bends two semitones, on the SP-1s the keys
play; the **mod wheel** turns macro 1, unless you have it learned as something else.

ATTACK, DECAY, SUSTAIN, RELEASE and VELOCITY, on the edit page, change it from there (PLAY then says MY SYNTH). With some SP-1s
as synths and others as drones, the keys go to the synths and the others drone on. A sound saved from a synth brings its
envelope back; a drone's sound on a synth gives it the timbre alone. Kept in an SP-1's slot, it plays the same way from a
keyboard with no Brick. All of this needs SP-1 firmware that has envelopes, and
MONO, UNISON, GLIDE and the pitch wheel need 0.2.0.

Its knobs and pads are learned, not assumed. For the Korg nanoKEY Studio: MENU, SETUP, down to `KNOB: MACRO 1`, press A,
then turn the eight knobs, slide across and then up the X/Y pad, and press the eight pads, in that order. It goes from
one to the next by itself. (If the pad sends both of its directions at once, learn those two one at a time, sliding
straight.) By USB only: Bluetooth is not used.

## Updates

A few seconds after it starts, with Wi-Fi on, Quartet asks GitHub for this repository's latest release (five times at
most, a minute apart). If it is newer it says so, once nothing is held or being recorded: **A** gets it and starts it, **B**
leaves it for later (MENU, UPDATE). Your sounds and settings are never touched, and a download that breaks off changes
nothing. `QUARTET_UPDATE=0` in `launch.sh` turns the looking off.

To release: set `QUARTET_VERSION` in `src/update.h`, then push a tag of the same number, `v0.1.0`, or run the workflow with
it. The package's name and its `Quartet/` folder must stay as they are.

## Building

`make` (needs zig: `pip install ziglang==0.14.1`), `make package`, `make test`, `make update-test`, `make manual` (the PDF; needs
`pip install markdown-it-py pillow` and Chrome or Chromium).
GPL-3.0-or-later. `lib/brickio` is from [Brickio](https://github.com/sydilaxe/Brickio-dev); `third_party/quartet` is the
firmware's code (MIT), used by the tests.
