# How the sound is made

Omapiano has two ways of making a note. Things you hit or pluck ring by themselves and die away, so they are built from decaying partials. Things you bow or blow need energy for as long as they sound, so they are read from a waveform by one or more simulated players.

None of it copies a particular instrument, and nobody will mistake the piano for a recording of a concert grand.

## Struck and plucked

This covers the piano, electric piano, guitar, harp, bass and vibraphone. A vibrating string or bar is a sum of sine waves that fade at different speeds. Each one is stored as a complex number that is rotated and shrunk slightly on every sample. A low piano note uses up to 184 of them.

The recipes are in `src/modalvoice.cpp`. Some of what goes into them:

- Piano strings are stiff, so their overtones are sharp, and more so towards both ends of the keyboard. The amount follows measurements published by Rigaud, David and Daudet in 2013. The octaves are stretched a little to match, as a tuner would do it.
- A piano note fades fast at first and then slowly, because most notes have two or three strings that start together and drift apart. Each partial is therefore drawn twice, once loud and short and once quiet and long, tuned less than a hundredth of a semitone apart. You hear the difference as a slow beating.
- A harder hit makes the hammer leave the string sooner and wakes more high partials, so loud notes are brighter as well as louder.
- The top strings of a piano have no dampers. From F♯6 up, notes ring on after you let go.
- With the pedal down, 96 other strings are free to answer what you play.
- The electric piano's tine is nearly a pure sine. The bark comes from the pickup, whose magnetic field is uneven, so a wide swing gets bent.
- Letting go of a harp string doesn't damp it, so harp notes run into each other even without the pedal.

## Bowed and blown

Strings, brass, flute and organ read a single cycle of a waveform over and over. The cycles are computed at startup for every other note, and each contains only overtones a person could hear at that pitch. Without that limit the high notes would alias, and you would hear faint wrong notes behind them.

Brass gets brighter as it gets louder, so it has six cycles for each pitch, from dull to brassy, and moves between them with the breath. Strings and flute have three. The organ has one, because an organ key is a switch.

A string note is six players and a brass note is three. Each has their own tuning, seat, vibrato speed and small wandering errors. The flute is one player with some breath noise. The organ goes through a model of a rotary speaker, with a light horn that speeds up in under a second and a heavy drum that takes a few.

## The room

All ten instruments share one reverb, eight delay lines feeding each other through a Hadamard matrix. The Room slider sets how much of it you hear. After that comes the volume and a limiter that only acts on very loud chords.

## What it costs

Measured with `build/omapiano-render --bench` on an Intel Core Ultra 5 325, as a share of one core:

| Instrument | 10 notes | 48 notes |
|---|---|---|
| Piano | 0.8 % | 3.3 % |
| Electric piano | 0.4 % | 1.7 % |
| Organ | 0.4 % | 1.2 % |
| Guitar | 0.6 % | 3.0 % |
| Harp | 0.6 % | 2.6 % |
| Bass | 0.4 % | 1.7 % |
| Strings | 1.8 % | 8.0 % |
| Brass | 1.1 % | 4.8 % |
| Flute | 0.7 % | 2.7 % |
| Vibraphone | 0.4 % | 1.4 % |

PipeWire asks for a new block every 2.7 ms. The slowest block in that run took 0.6 ms, when 48 piano notes started at the same moment.

The partials are processed 32 at a time, which fills four AVX registers and keeps the processor from waiting on the previous sample. Partials too quiet to hear are dropped in groups, so a held note gets cheaper as it fades. The inner loops are compiled for plain x86-64 and for AVX2, and the right version is picked when the program starts.

After a minute of silence the audio stream pauses, or after five seconds when the window is in the background. The next note wakes it.
