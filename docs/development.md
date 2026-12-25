# Development

`bin/build` builds into `build/` and `bin/test` runs everything offscreen, without a sound card or a display.

## Where things are

The sound engine is C++ around FluidSynth and knows nothing about Qt:

| File | What it does |
|---|---|
| `src/engine` | loads and plays the recordings, mixes, and holds the queues that bring notes in |
| `src/effects` | reverb, rotary speaker, limiter |
| `src/sounds.h` | where the recordings are on disk |
| `tools/slim-piano.cpp` | shrinks the downloaded piano; `bin/get-piano` runs it |

The rest is Qt Quick:

| File | What it does |
|---|---|
| `src/audiooutput` | the PipeWire stream |
| `src/midiinput` | MIDI keyboards, through the ALSA sequencer |
| `src/recorder` | writes WAV files on its own thread |
| `src/backend` | which keys are down, the settings, and everything QML can see |
| `src/keysmodel` | the shape of the keyboard, shared by drawing and touch |
| `src/computerkeyboard`, `src/touchsurface` | playing by typing, touch and mouse |
| `src/*.qml` | the window |
| `src/theme`, `src/translator` | follow the Omarchy theme and language; shared with other Omarchy apps |

## Threads

`Engine::render()` runs on PipeWire's realtime thread. It must not allocate memory, take a lock or touch a file, because any of those can make it miss its deadline and crackle. The window and the MIDI thread each post notes through their own lock-free queue. Give a third source of notes a third queue, because each one is safe for a single writer only.

MIDI notes go to the engine straight from the MIDI thread. The window hears about them afterwards and only draws them, so a slow frame can't delay a note.

## Working on a sound

`build/omapiano-render` plays the engine into a WAV file without opening the app. This plays a brass chord for two seconds and then a single note:

```bash
build/omapiano-render brass.wav 7 0.8 60+64+67:2 72:1
```

The first number is the instrument, counted from 0 in the order on screen, and the second is how hard the notes are played, from 0 to 1. Add `--dry` before the notes to leave out the reverb, or `--pedal` to hold the pedal. `--bench` prints how much processor time each instrument takes.

The programs and levels of the ten instruments are in the table at the top of `src/engine.cpp`. Set `OMAPIANO_PIANO` or `OMAPIANO_SOUNDFONT` to the path of another SF2 file to try it.

The engine tests need `soundfont-fluid`. They check that each instrument sounds all the way up the keyboard, is in tune, gets louder when played harder, stays within full scale and falls silent after the keys come up. They can't tell whether it sounds good, so listen to what you change.

## Translations

`src/i18n/en.json` lists every text in the app. To add a language, copy it to the language's Omarchy code, translate the right-hand side, and add the file to `src/resources.qrc`. The note names are in there too, for languages that call B natural H.

## Looking at the window

On Omarchy, this draws the window offscreen with some notes held and prints where it saved the picture:

```bash
OMAPIANO_LOOK_NOTES="60 64 57+60+64" omarchy agent look app --theme catppuccin-latte -- ./build/omapiano
```
