# Omapiano

A piano for [Omarchy](https://omarchy.org), with nine other instruments behind the same keys. You can play it with your fingers on a touchscreen, on the computer's keyboard, or from a MIDI keyboard. It takes its colours from the current Omarchy theme and changes with it while you play.

![Omapiano playing an A minor ninth](docs/omapiano.png)

Every note is calculated as you play it. There are no recordings to download, and the program is about half a megabyte. The instruments are piano, electric piano, organ, guitar, harp, bass, strings, brass, flute and vibraphone. [How the sound is made](docs/sound.md) explains what each of them does.

## Install

On Arch or Omarchy:

```bash
sudo pacman -S --needed base-devel cmake qt6-base qt6-declarative qt6-svg qt6-wayland libpipewire alsa-lib
```

```bash
git clone https://github.com/michtesar/omapiano && cd omapiano && bin/build && cmake --install build --prefix ~/.local
```

Omapiano then shows up in the app launcher. To remove it, run `xargs rm < build/install_manifest.txt` in the same folder. If you have [just](https://just.systems), `just install` and `just uninstall` do the same.

## Playing

On a touchscreen each finger plays its own key, and sliding across the keys plays them one after another. Touch a key near its front edge for a loud note and further back for a soft one. The mouse works the same way.

On the computer's keyboard, the letters from `Z` to `/` are one row of white keys and `Q` to `]` are another, an octave higher. The black keys are in the rows above them. Keys go by their position, so a Czech or German layout plays the same notes as an American one. The letters printed on the piano start out American and correct themselves as you press them.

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

The organ has no sustain pedal, so on the organ `Space` spins its rotary speaker up to full speed.

Omapiano names the chord you are holding. In Czech and Danish it calls B natural H, as musicians there do.

Recordings are 24-bit WAV files in `Omapiano` in your music folder. Settings are in `~/.config/omapiano/omapiano.conf`.

## If something is wrong

If there is no sound, Omapiano says why in the middle of the window and keeps trying to reach PipeWire.

If the sound crackles, your sound card may not keep up with the short buffer. Omapiano asks PipeWire for 128 samples, or 2.7 ms. Start it with `PIPEWIRE_LATENCY=512/48000 omapiano` to ask for more.

If a chord is missing a note when you play it on the computer's keyboard, try other keys. Many keyboards can't report certain combinations at once.

## Working on it

`just run` builds and starts it, `just test` runs the tests, and `just` alone lists the other commands. Without just, use `bin/build` and `bin/test`. [Development](docs/development.md) describes the code and the tool for working on sounds.

## Licence

MIT, see [LICENSE](LICENSE). The theme and language code and the build scripts come from the Omarchy app templates.
