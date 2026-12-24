# Quartet for the TrimUI Brick Pro

Plays, edits and programs one to four Teenage Engineering SP-1s running the
[Quartet firmware](https://github.com/sydilaxe/SP-1-Quartet-dev), over USB. It is a performance host (two sticks across all
the units, macros, a MIDI keyboard shared among sixteen voices), a sound editor, and a librarian that writes sounds
into the SP-1s so they keep them on their own.

The SP-1s need none of it: they make all the sound, each out of its own jack, and their faders and buttons go on working.

> **Not yet run on a real Brick Pro.** (The SP-1 firmware has been played on one SP-1, on its own.) It builds for the Brick Pro and is tested against the SP-1 firmware's own
> code on a desktop (`make test`). Keep the volume low the first time.

![The front page](docs/front.png)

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
| F2 | records a stick movement; again, loops it (up to a minute); again, stops |
| SELECT | what the sticks play: all four / two each / left where, right tone / left which voice, right tone |
| LEFT RIGHT | every SP-1, or one |
| UP DOWN | which control |
| X / B | up / down. On every SP-1 at once each moves from where it was, so they stay different |
| A | the edit page |
| START | the chosen SP-1s off, or back on |
| MENU | sounds, macros, setup, quit |

The red mark on a fader is where the sticks have it; the white cap is where it is set.

## Editing

![The edit page](docs/edit.png)

Every setting of the SP-1, and of each of its four voices, the filter's kind too: LOW, SOFT LOW, BAND, WIDE BAND, SOFT
HIGH, HIGH, NOTCH or PHASE (it needs SP-1 firmware that has them). A voice's timbre is its distance from the unit's (`=`: the
same). SELECT puts a setting back to plain. These have no fader on the SP-1: FINE, FOLD MOVE and GATE, and a voice's own
MORPH, SYMMETRY, FEEDBACK, CROSS, DRIVE, filter and note.

## Sounds

![The sounds page](docs/sounds.png)

- **The library** is on the Brick's card, as many as 400: one SP-1's sound, or a set of all that are connected. A plays
  one, X names it, Y saves over it, SELECT deletes it. They are text files in `data/sounds`, so they can be copied and
  backed up.
- **Each SP-1 has four slots of its own**, kept through power off. To program one for use without the Brick: play the
  sound on it, go to a slot, press Y. **Slot 1 is what it starts with.** The others are reached on the SP-1 with
  FUNCTION and >>.
- **Reset** empties an SP-1's four slots and puts it back to the first patch. (On the SP-1: FUNCTION and PLAY, held 4 s.)

Whatever would lose a sound asks for the same button twice.

## Macros

![The macros](docs/macros.png)

Four, each moving up to four settings by amounts of your choosing, on every SP-1 or one, for the unit or one voice. Turn
them here with X and B, from a keyboard's knobs, or with the sticks (L3 / R3).

## A MIDI keyboard

Any USB MIDI keyboard plays notes. They are shared among the SP-1s' voices: **spread** (each new note to the SP-1 with
the most voices free), **stack** (one on each), **zones** (low to high across them) or **one unit**. A key stays on till it
is pressed again, or sounds while held (SETUP, `A KEY`); a sustain pedal holds what is let go.

**Playing it like a keyboard**: A for the edit page, down to ATTACK, DECAY, SUSTAIN, RELEASE and VELOCITY (how much softer and
duller a soft key is). With every SP-1 chosen they move together. They start as a slow drone swell. For something struck:
ATTACK and SUSTAIN down, DECAY about 300 ms. They are saved with a sound. OWN KEYS is for a keyboard and an SP-1 with no
Brick between them; here SETUP's `A KEY` counts. All of this needs SP-1 firmware that has it.

Its knobs and pads are learned, not assumed. For the Korg nanoKEY Studio: MENU, SETUP, down to `KNOB: MACRO 1`, press A,
then turn the eight knobs, slide across and then up the X/Y pad, and press the eight pads, in that order. It goes from
one to the next by itself. (If the pad sends both of its directions at once, learn those two one at a time, sliding
straight.) By USB only: Bluetooth is not used.

## Building

`make` (needs zig: `pip install ziglang==0.14.1`), `make package`, `make test`.
GPL-3.0-or-later. `lib/brickio` is from [Brickio](https://github.com/sydilaxe/Brickio-dev); `third_party/quartet` is the
firmware's code (MIT), used by the tests.
