#include "wavebank.h"

#include <algorithm>
#include <complex>
#include <cstring>

#include "dsp.h"

using namespace dsp;

namespace {

constexpr float kCeiling = 17500.f;

float bump(float f, float centre, float octaves) {
    const float x = std::log2(f / centre) / octaves;
    return std::exp(-x * x);
}

float rolloff(float f, float knee, float order) { return std::pow(1.f + (f / knee) * (f / knee), -.5f * order); }

// The strength of overtone k of a note at f0, played at loudness b (0 to 1).
float overtone(Instrument instrument, int k, float f0, float b) {
    const float f = k * f0;
    switch (instrument) {
    case Instrument::Strings: {
        // A bow makes a sawtooth; the body's resonances give it a voice.
        const float body = .55f + .75f * bump(f, 290, .35f) + .8f * bump(f, 520, .4f) + .45f * bump(f, 1150, .5f)
                           + .75f * bump(f, 2700, .55f);
        return body / k * rolloff(f, 1900.f + 3300.f * b, 1.7f) * f / std::sqrt(f * f + 110.f * 110.f);
    }
    case Instrument::Brass: {
        // Louder brass is brighter brass: the wave steepens inside the tube.
        const float knee = (430.f + .75f * f0) * (.55f + 3.9f * b * b + .8f * b);
        const float bell = .75f + .5f * bump(f, 620, .7f) + .75f * bump(f, 1350, .6f);
        return bell * rolloff(f, knee, 3.1f - .9f * b) * f / std::sqrt(f * f + 160.f * 160.f);
    }
    case Instrument::Flute: {
        static constexpr float soft[] = {0, -17, -27, -40, -50, -60}, loud[] = {0, -3.5f, -10, -21, -27, -36, -44, -50};
        const float quiet = k <= 6 ? decibels(soft[k - 1]) : 0.f, full = k <= 8 ? decibels(loud[k - 1]) : 0.f;
        return (quiet + (full - quiet) * b) * rolloff(f, 2600.f, 1.6f);
    }
    default: {
        // Drawbars, counted from the sub-octave: 16', 8', 5 1/3', 4', 2 2/3', 2' and 1'.
        static constexpr int bars[] = {1, 2, 3, 4, 6, 8, 16};
        static constexpr float pulled[] = {.75f, 1.f, .62f, .42f, .20f, .22f, .07f};
        for (int i = 0; i < 7; ++i)
            if (bars[i] == k)
                return pulled[i] * rolloff(f, 7000.f, 2.f);
        return 0.f;
    }
    }
}

// An inverse FFT, in place; n is a power of two.
void transform(std::vector<std::complex<float>> &x) {
    const int n = int(x.size());
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j |= bit;
        if (i < j)
            std::swap(x[i], x[j]);
    }
    for (int size = 2; size <= n; size *= 2) {
        const std::complex<double> step = std::polar(1.0, 2.0 * 3.14159265358979 / size);
        std::complex<double> turn = 1.0;
        for (int k = 0; k < size / 2; ++k, turn *= step) {
            const std::complex<float> w(turn);
            for (int i = k; i < n; i += size) {
                const std::complex<float> a = x[i], b = x[i + size / 2];
                const std::complex<float> c(b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real());
                x[i] = a + c;
                x[i + size / 2] = a - c;
            }
        }
    }
}

} // namespace

int WaveBank::layers(Instrument instrument) {
    switch (instrument) {
    case Instrument::Strings: return 3;
    case Instrument::Brass: return kLayers;
    case Instrument::Flute: return 3;
    default: return 1;
    }
}

WaveBank::WaveBank() {
    struct Place { Wave *wave; size_t offset; };
    std::vector<Place> places;
    std::vector<std::complex<float>> cycle;
    for (Instrument instrument : {Instrument::Strings, Instrument::Brass, Instrument::Flute, Instrument::Organ}) {
        const int count = layers(instrument);
        for (int pitch = 0; pitch < kPitches; ++pitch) {
            // The organ's cycle starts an octave down, for its 16' pipe.
            const float f0 = noteFrequency(kLowestNote + pitch * 2) * (instrument == Instrument::Organ ? .5f : 1.f);
            // A semitone of room, since each cycle also serves the note above.
            const int overtones = std::max(1, int(kCeiling / (f0 * 1.06f)));
            int bits = 10;
            while ((1 << bits) < overtones * 8 && bits < 11)
                ++bits;
            const int size = 1 << bits;
            for (int layer = 0; layer < count; ++layer) {
                const float b = count > 1 ? float(layer) / (count - 1) : 1.f;
                cycle.assign(size, {});
                float power = 0;
                for (int k = 1; k <= std::min(overtones, size / 2 - 1); ++k) {
                    const float a = overtone(instrument, k, f0, b);
                    cycle[k] = {0.f, -a}; // sine phase
                    const float heard = a * hearing(k * f0);
                    power += .5f * heard * heard;
                }
                transform(cycle);
                const float scale = 1.f / std::sqrt(power + 1e-9f);
                places.push_back({&m_waves[slot(instrument)][pitch][layer], m_samples.size()});
                places.back().wave->bits = bits;
                for (int i = 0; i < size + 3; ++i)
                    m_samples.push_back(cycle[(i + size - 1) % size].real() * scale);
            }
        }
    }
    // The pointers wait until the samples have stopped moving. Each points one
    // in, so the interpolation may look one sample back.
    for (const Place &place : places)
        place.wave->data = m_samples.data() + place.offset + 1;
}
