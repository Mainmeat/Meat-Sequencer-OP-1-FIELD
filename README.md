# Meat: a drum and synth sequencer for the OP-1 Field

> **Unofficial community project.** Meat is made by Mainmeat for fun. It is not affiliated with, endorsed by or supported by Teenage Engineering. Use it at your own risk.

Meat records what you play on the drum or the synth and shows it on a simple grid. Every hit lands on the nearest
16th. Each part (a drum key, or a note on the synth) then gets its own swing, feel, note length, level or pitch,
echoes, mute and loop length, so parts can run against each other (polymeter).

It is an open-field pack for OP-1 Field firmware 1.7.3.

## Install

You need an OP-1 Field on OS 1.7.3 with open-field installed.

1. Switch the OP-1 Field on as normal and plug it into your computer with a USB-C cable that carries data.
2. In Chrome, open the open-field install page (https://lap0573.github.io/open-field/) and press **connect**.
3. In the packs section, find **meat** and add it, or press **+** and pick `meat.pack` from this repository.
4. Press **send to your OP-1**, then **T1** on the OP-1 Field to confirm. It restarts by itself.
5. Pick **meat** in the drum's or the synth's sequencer list.

On Windows or Linux you can also copy `meat.pack` into the `packs` folder in disk mode and restart.

Each instrument keeps its own takes, and they are saved on the unit, so they come back after a restart.

## Controls (on Meat's sequencer screen)

To erase a single note: choose its row with blue, hold shift and turn red to put the box on it, then press the white knob.

| Control | What it does |
|---|---|
| rec | A bar's count-in (4 3 2 1 and a click), then records what you play round the loop. Rec while playing adds on top; rec again stops adding. |
| play | Plays the loop, or stops it |
| stop | Stops. Shift + stop clears the take |
| keys 1-4 under the screen | Four separate sequences; switching comes in on the next 16th and keeps the beat |
| blue | Chooses a part: all, or one row |
| yellow | Swing of the part, the same in all four sequences (a new part starts in the groove of the busiest one). The word "swing" leans further right the more it swings |
| white | Feel of the part: uptight, on beat, lazy |
| red | On "all": the loop length (1-64 steps). With a part chosen: that part's own loop length |
| blue press | Mutes the part |
| yellow press | Latch: a key that starts the loop away from Meat's screen (into the tape, say) leaves it playing when you let go |
| red press | Resets every part's loop back to the whole loop, all in line |
| shift + blue | Note length of the part |
| shift + yellow | Synth: the part's pitch. Drum: its level |
| shift + white | drrr: 1-4 echoes in time |
| shift + red | Eraser. On "all": sweeps along, erasing every hit it rolls over. With a part chosen: moves a box along that part's row a 16th a click, erasing nothing |
| white press | Erases the one note in the eraser's box |

Away from its screen, holding a key plays the loop from the top, transposed by the key (let go and it stops, unless
latch is on). Parts shorter than a bar start again on each bar's one, so odd lengths always line up again.

## Cost

Meat itself runs in the sequencer, not the audio. It adds two small sound stages: a click on the master (8,000
cycles) and a gate on the drum and synth for shortened one-shot hits (14,000 cycles). Both do almost nothing between
uses.

## Notes

- A take holds up to 8 parts (drum keys, or synth notes). Once it has 8, a new key or note still plays but isn't
  recorded.
- Shortening a drum part works by briefly silencing the whole drum (the OP-1 mixes the drum keys into one sound, and
  most drum samples play to the end once started). Meat waits a 16th after a normal-length hit before cutting, so
  hits are never chopped at the start, but a long tail (a boomy 808, say) can be cut where a shortened part stops.
- On the drum, transposing from a held key shifts the drum's sound rather than its notes.

## Source

`source/` holds Meat's code (`meat.cpp`), the drawing helpers it uses (`fieldlook.h`, `fieldfont.h`) and its build
recipe (`recipe.json`). It builds with the open-field toolchain (`tools/pack_build.py build3`).

## Disclaimer

Meat is an unofficial community project. It is not affiliated with, endorsed by, sponsored by or supported by Teenage
Engineering. OP-1 and OP-1 Field are trademarks of Teenage Engineering AB, used here only to say which instrument Meat
runs on.

Meat runs as firmware code on your OP-1 Field. Use it at your own risk. It is provided "as is", without warranty of
any kind, express or implied, including fitness for a particular purpose. The author is not liable for any loss of
data, damage to your OP-1 Field, or any other harm arising from its use. Back up your OP-1 Field before installing any
pack.

## Licence and credits

Meat for OP-1 Field is © 2026 Mainmeat, released under the MIT License (see [LICENSE](LICENSE)).

- Built for and with [open-field](https://github.com/LaP0573/open-field) (MIT), which loads it on the OP-1 Field.
  open-field's own headers and tools are used to build it and are not included here.
- The words on screen use **Inter** by Rasmus Andersson, pre-rendered into `fieldfont.h`, under the SIL Open Font
  License 1.1 (https://github.com/rsms/inter).

Meat needs open-field on an OP-1 Field running firmware 1.7.3. No open-field or Teenage Engineering firmware is
included here.

## Version

1.0.0 (pack version 2), built and used on an OP-1 Field running 1.7.3 with open-field.
