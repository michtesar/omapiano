# Where to install; for somewhere else, `just prefix=/tmp/try install`.
prefix := home_directory() / ".local"

# List these commands
default:
    @just --list --unsorted

# Build into build/
build:
    bin/build

# Build and start Omapiano without installing it
run: build
    build/omapiano

# Run the tests; arguments go to ctest, as in `just test -V`
test *args:
    bin/test {{ args }}

# Check the QML (warnings about layoutDirection and TouchSurface are expected)
lint:
    /usr/lib/qt6/bin/qmllint --unqualified disable src/*.qml

# Time the sound engine, instrument by instrument
bench: build
    build/omapiano-render --bench

# Play notes into a WAV file, as in `just render brass.wav 7 0.8 60+64+67:2`
render file instrument velocity +notes: build
    build/omapiano-render {{ quote(file) }} {{ instrument }} {{ velocity }} {{ notes }}

# Draw the window into build/look.png, as in `just look catppuccin-latte cs`
look theme="" language="en": build
    omarchy agent look app {{ if theme == "" { "" } else { "--theme " + quote(theme) } }} --language {{ quote(language) }} --out build/look.png -- build/omapiano

# Download the grand piano (296 MB) unless it is there already
piano: build
    bin/get-piano

# Install Omapiano into the app launcher, or update it
install: piano
    cmake --install build --prefix {{ quote(prefix) }}

# Uninstall Omapiano and its piano; your recordings and settings stay
uninstall:
    rm -f {{ quote(prefix / "bin/omapiano") }}
    rm -f {{ quote(prefix / "share/applications/omapiano.desktop") }}
    rm -f {{ quote(prefix / "share/icons/hicolor/scalable/apps/omapiano.svg") }}
    rm -f {{ quote(prefix / "share/licenses/omapiano/LICENSE") }}
    rm -f "${XDG_DATA_HOME:-$HOME/.local/share}/omapiano/piano.sf2"

# Delete build/
clean:
    rm -rf build
