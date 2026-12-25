#pragma once

#include <vector>

#include "dsp.h"

// A row of samples that forgets the oldest. The length is a power of two.
class DelayLine {
public:
    explicit DelayLine(int samples) {
        int size = 1;
        while (size < samples + 4)
            size *= 2;
        m_data.assign(size, 0.f);
        m_mask = size - 1;
    }
    void write(float x) { m_data[m_at = (m_at + 1) & m_mask] = x; }
    float read(int back) const { return m_data[(m_at - back) & m_mask]; }
    float read(float back) const {
        const int whole = int(back);
        const float part = back - whole, a = read(whole);
        return a + (read(whole + 1) - a) * part;
    }

private:
    std::vector<float> m_data;
    int m_at = 0, m_mask = 0;
};

// A small hall: scattered early echoes into eight delay lines that feed each
// other, two of them slowly stretching so no single tone is left ringing.
class Reverb {
public:
    Reverb();
    // Adds the hall's answer to `send` to the outputs.
    void render(const float *sendLeft, const float *sendRight, float *left, float *right);
    bool silent() const { return m_quiet > 2 * dsp::kRate / dsp::kBlock; } // two seconds of nothing

private:
    std::vector<DelayLine> m_scatter, m_lines;
    DelayLine m_before;
    float m_low[8] = {}, m_feedback[8] = {};
    float m_sway = 0, m_rumbleLeft = 0, m_rumbleRight = 0;
    int m_quiet = 1 << 20;
};

// The cabinet of an organ: a horn turning for the treble and a drum for the
// bass, each with its own weight to get moving.
class RotaryCabinet {
public:
    RotaryCabinet();
    void render(float *left, float *right, bool fast);

private:
    DelayLine m_air;
    dsp::Filter m_split;
    float m_horn = 0, m_drum = 0, m_hornSpeed = .8f, m_drumSpeed = .7f;
};

// Keeps loud chords under full scale without squashing quiet playing.
class Limiter {
public:
    void render(float *left, float *right);

private:
    float m_gain = 1;
};
