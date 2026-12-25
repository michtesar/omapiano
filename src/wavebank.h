#pragma once

#include <cstdint>
#include <vector>

#include "instruments.h"

// One cycle of each sustained instrument, for every other note and for several
// loudness layers. Each holds only the overtones that fit under the limit of
// hearing at its pitch, so nothing folds back as a false tone. Built once at
// startup in a few milliseconds.
class WaveBank {
public:
    struct Wave {
        const float *data = nullptr; // three guard samples past the end
        int bits = 0;                // the cycle is 1 << bits samples long
    };
    static constexpr int kLayers = 6;

    WaveBank();
    static int layers(Instrument instrument);
    const Wave &wave(Instrument instrument, int note, int layer) const {
        return m_waves[slot(instrument)][(note - kLowestNote) / 2][layer];
    }

private:
    static constexpr int kPitches = (kHighestNote - kLowestNote) / 2 + 1;
    static int slot(Instrument instrument) { return instrument == Instrument::Organ ? 3 : int(instrument) - int(Instrument::Strings); }

    std::vector<float> m_samples;
    Wave m_waves[4][kPitches][kLayers];
};
