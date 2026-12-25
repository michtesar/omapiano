# Where the sound comes from

Omapiano plays recordings of real instruments through [FluidSynth](https://www.fluidsynth.org). The first version calculated every note instead, and it didn't sound like a piano.

## The grand piano

The Salamander Grand Piano is a Yamaha C5 recorded by Alexander Holm with two microphones above the strings. Every third key was recorded at 16 strengths, and the keys between are the nearest recording played slightly faster or slower.

Unpacked it takes 1.3 GB, so `tools/slim-piano.cpp` makes a smaller copy:

- It keeps every other strength, which leaves eight.
- It cuts each recording after 14 seconds, or sooner if the note has faded out.
- It removes up to 25 ms of silence before the hammer lands, so a key answers at once.
- It weakens FluidSynth's own volume curve, because the recordings already get quieter by themselves.

The result is about 500 MB, and all of it is kept in memory while Omapiano runs.

## The other nine

These come from FluidR3, a General MIDI soundfont that Arch packages as `soundfont-fluid`. Only the instruments Omapiano uses are read. They are simpler than the grand, and playing harder mostly makes them louder.

The soundfont has nothing above C6 for the bass or above C7 for the strings and brass. The keys beyond play an octave lower.

## After the recordings

The organ goes through a model of a rotary speaker, with a light horn that speeds up in under a second and a heavy drum that takes a few. All ten instruments share one reverb, and the Room slider sets how much of it you hear. A limiter at the end acts only on very loud chords.

## What it costs

Measured with `just bench` on an Intel Core Ultra 5 325, as a share of one core:

| Instrument | 10 notes | 48 notes |
|---|---|---|
| Piano | 0.6 % | 2.2 % |
| Electric piano | 0.6 % | 2.2 % |
| Organ | 0.6 % | 2.0 % |
| Guitar | 0.4 % | 1.2 % |
| Harp | 0.6 % | 2.0 % |
| Bass | 0.4 % | 1.2 % |
| Strings | 0.6 % | 2.0 % |
| Brass | 0.6 % | 2.2 % |
| Flute | 0.6 % | 2.2 % |
| Vibraphone | 0.6 % | 2.2 % |

PipeWire asks for a new block every 2.7 ms. Reading the recordings takes about half a second at startup, and the window is already open by then.

After a minute of silence the audio stream pauses, or after five seconds when the window is in the background. The next note wakes it.
