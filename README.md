# Omapiano

A piano for touchscreens on [Omarchy](https://omarchy.org), with nine other instruments behind the same keys. It takes its colours from the current Omarchy theme and changes with it while you play.

![Omapiano playing an A minor ninth](docs/omapiano.png)

The piano is a Yamaha C5 grand, recorded key by key by Alexander Holm. The electric piano, organ, guitar, harp, bass, strings, brass, flute and vibraphone are recordings too, from the FluidR3 soundfont. [Where the sound comes from](docs/sound.md) has the details.

## Install

On Arch or Omarchy:

```bash
sudo pacman -S --needed base-devel cmake qt6-base qt6-declarative qt6-svg qt6-wayland libpipewire alsa-lib fluidsynth soundfont-fluid
```

```bash
git clone https://github.com/michtesar/omapiano && cd omapiano && bin/build && bin/get-piano && cmake --install build --prefix ~/.local
```

`bin/get-piano` downloads the grand piano, 296 MB, and shrinks it to about 500 MB on disk. While it works it needs about 2 GB of free space. If you skip it, a simpler piano from the soundfont plays instead.

Omapiano then shows up in the app launcher. To remove it, run `xargs rm < build/install_manifest.txt` in the same folder and delete `~/.local/share/omapiano`. If you have [just](https://just.systems), `just install` and `just uninstall` do the same.

## Playing

Each finger plays its own key, and sliding across the keys plays them one after another. Touch a key near its front edge for a loud note and further back for a soft one.

The arrows above the keys move the keyboard by an octave. `+` makes the keys bigger and `−` shows more of them, from two octaves to all 88. The button at the far right fills the screen.

The mouse works like a finger. On the computer's keyboard, `Z` to `/` is one row of white keys and `Q` to `]` is another, an octave higher, with the black keys in the rows above. `Ctrl L` writes the letters on the keys. Keys go by their position, so a Czech or German layout plays the same notes as an American one.

A MIDI keyboard connects by itself, whether you plug it in before or after starting Omapiano. Velocity and the sustain pedal work. Pitch bend and the modulation wheel do nothing yet.

| Key | Action |
|---|---|
| `Shift` with a note | play louder |
| `Space` | hold the pedal |
| `←` `→` | previous or next instrument |
| `Ctrl 1` to `Ctrl 0` | pick an instrument |
| `↑` `↓` | move up or down an octave |
| `Ctrl +` `Ctrl -` | show fewer or more keys, from two octaves to all 88 |
| `Ctrl ↑` `Ctrl ↓` | volume |
| `Ctrl L` | show or hide the letters on the keys |
| `Ctrl R` | start or stop recording |
| `Esc` | stop every sound |
| `F11` | full screen |
| `F1` | show these shortcuts in the app |
| `Ctrl Q` | quit |

The organ has no sustain pedal. On the organ, the pedal button and `Space` spin its rotary speaker up to full speed.

Omapiano names the chord you are holding. In Czech and Danish it calls B natural H, as musicians there do.

Recordings are 24-bit WAV files in `Omapiano` in your music folder. Settings are in `~/.config/omapiano/omapiano.conf`.

## If something is wrong

If there is no sound, Omapiano says why in the middle of the window.

If the sound crackles, your sound card may not keep up with the short buffer. Omapiano asks PipeWire for 128 samples, or 2.7 ms. Start it with `PIPEWIRE_LATENCY=512/48000 omapiano` to ask for more.

If a chord is missing a note when you play it on the computer's keyboard, try other keys. Many keyboards can't report certain combinations at once.

## Working on it

`just run` builds and starts it, `just test` runs the tests, and `just` alone lists the other commands. Without just, use `bin/build` and `bin/test`. [Development](docs/development.md) describes the code and the tool for working on sounds.

## Licence

The code is MIT, see [LICENSE](LICENSE). The theme and language code and the build scripts come from the Omarchy app templates.

The [Salamander Grand Piano](https://freepats.zenvoid.org/Piano/acoustic-grand-piano.html) is by Alexander Holm, made into a soundfont by FreePats, under [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). Omapiano shortens it and keeps 8 of its 16 strengths. FluidR3 is by Frank Wen, under the MIT licence. Neither is in this repository.
