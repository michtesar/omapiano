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
    bool silent() const { return m_quiet > 3000; } // two seconds of nothing

private:
    std::vector<DelayLine> m_scatter, m_lines;
    DelayLine m_before;
    float m_low[8] = {}, m_feedback[8] = {};
    float m_sway = 0, m_rumbleLeft = 0, m_rumbleRight = 0;
    int m_quiet = 1 << 20;
};

// The other strings of a piano, which answer while the pedal holds the
// dampers off them.
class SympatheticStrings {
public:
    SympatheticStrings();
    void render(float *left, float *right, bool pedal);

private:
    static constexpr int kStrings = 96;
    alignas(32) float m_re[kStrings] = {}, m_im[kStrings] = {};
    alignas(32) float m_openCos[kStrings], m_openSin[kStrings], m_shutCos[kStrings], m_shutSin[kStrings];
    alignas(32) float m_left[kStrings], m_right[kStrings];
    bool m_awake = false;
};

// A tremolo that leans from one side to the other, as in a stage piano or the
// turning discs of a vibraphone.
class Tremolo {
public:
    Tremolo(float rate, float depth, float spread) : m_step(rate / dsp::kRate), m_depth(depth), m_spread(spread) {}
    void render(float *left, float *right);

private:
    float m_phase = 0, m_step, m_depth, m_spread;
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
