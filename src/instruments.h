#pragma once

// The order here is the order on screen and in the settings file.
enum class Instrument {
    Piano, ElectricPiano, Organ, Guitar, Harp, Bass, Strings, Brass, Flute, Vibraphone,
    Count
};
constexpr int kInstruments = int(Instrument::Count);

constexpr int kLowestNote = 21;   // A0
constexpr int kHighestNote = 108; // C8
