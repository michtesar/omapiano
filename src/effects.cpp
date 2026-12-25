#include "effects.h"

#include <algorithm>

using namespace dsp;

Reverb::Reverb() : m_before(1024) {
    for (int samples : {142, 379, 107, 277})
        m_scatter.emplace_back(samples);
    // Lengths with no common factor, 27 to 71 ms.
    static constexpr int lengths[8] = {1297, 1543, 1801, 2053, 2389, 2689, 3049, 3407};
    for (int i = 0; i < 8; ++i) {
        m_lines.emplace_back(lengths[i] + 32);
        m_feedback[i] = std::pow(10.f, -3.f * lengths[i] / (2.1f * kRate)); // 2.1 s to -60 dB
    }
}

void Reverb::render(const float *sendLeft, const float *sendRight, float *left, float *right) {
    static constexpr int lengths[8] = {1297, 1543, 1801, 2053, 2389, 2689, 3049, 3407};
    static constexpr int scatter[4] = {142, 107, 379, 277};
    static constexpr float gains[4] = {.72f, .72f, .6f, .6f};
    float energy = 0;
    for (int t = 0; t < kBlock; ++t)
        energy = std::max(energy, std::max(std::abs(sendLeft[t]), std::abs(sendRight[t])));
    if (energy < 1e-7f && silent())
        return;

    m_sway += .31f * kBlock / kRate;
    m_sway -= std::floor(m_sway);
    const float swayA = 9.f + 7.f * std::sin(kTau * m_sway), swayB = 9.f + 7.f * std::cos(kTau * m_sway);
    float loudest = 0;
    for (int t = 0; t < kBlock; ++t) {
        // Low notes would turn the hall to mud, so it hears them thinner.
        m_rumbleLeft += .022f * (sendLeft[t] - m_rumbleLeft);
        m_rumbleRight += .022f * (sendRight[t] - m_rumbleRight);
        const float inLeft = sendLeft[t] - m_rumbleLeft, inRight = sendRight[t] - m_rumbleRight;
        m_before.write(.5f * (inLeft + inRight));
        float x = m_before.read(560);
        for (int i = 0; i < 4; ++i) {
            DelayLine &line = m_scatter[i == 1 ? 2 : i == 2 ? 1 : i];
            const float held = line.read(scatter[i] - 1), y = held - gains[i] * x;
            line.write(x + gains[i] * y);
            x = y;
        }
        float d[8];
        for (int i = 0; i < 8; ++i) {
            const float y = i == 2 ? m_lines[i].read(lengths[i] - swayA) : i == 5 ? m_lines[i].read(lengths[i] - swayB)
                                                                                  : m_lines[i].read(lengths[i] - 1);
            m_low[i] += .42f * (y - m_low[i]); // walls soak up treble
            d[i] = m_low[i] * m_feedback[i];
        }
        const float outLeft = d[0] - d[2] + d[4] - d[6], outRight = d[1] - d[3] + d[5] - d[7];
        // A Hadamard matrix: every line feeds every other, and none gains.
        for (int step = 1; step < 8; step *= 2)
            for (int i = 0; i < 8; ++i)
                if (!(i & step)) {
                    const float a = d[i], b = d[i + step];
                    d[i] = a + b;
                    d[i + step] = a - b;
                }
        const float side = .25f * (inLeft - inRight);
        for (int i = 0; i < 8; ++i)
            m_lines[i].write(d[i] * .35355339f + x * .5f + (i % 2 ? -side : side));
        left[t] += outLeft;
        right[t] += outRight;
        loudest = std::max(loudest, std::abs(outLeft) + std::abs(outRight));
    }
    m_quiet = loudest < 1e-5f && energy < 1e-7f ? m_quiet + 1 : 0;
}

namespace {

OMAPIANO_HOT
void resonate(float *re, float *im, const float *cosine, const float *sine, const float *left, const float *right,
              int count, const float *in, float *outLeft, float *outRight) {
    v8 sumLeft[kBlock] = {}, sumRight[kBlock] = {};
    for (int lane = 0; lane < count; lane += 32) {
        v8 r[4], i[4];
        const v8 *c = reinterpret_cast<const v8 *>(cosine + lane), *s = reinterpret_cast<const v8 *>(sine + lane);
        const v8 *l = reinterpret_cast<const v8 *>(left + lane), *g = reinterpret_cast<const v8 *>(right + lane);
        for (int k = 0; k < 4; ++k) {
            r[k] = reinterpret_cast<v8 *>(re + lane)[k];
            i[k] = reinterpret_cast<v8 *>(im + lane)[k];
        }
        for (int t = 0; t < kBlock; ++t)
            for (int k = 0; k < 4; ++k) {
                const v8 turned = r[k] * c[k] - i[k] * s[k] + in[t];
                i[k] = r[k] * s[k] + i[k] * c[k];
                r[k] = turned;
                sumLeft[t] += i[k] * l[k];
                sumRight[t] += i[k] * g[k];
            }
        for (int k = 0; k < 4; ++k) {
            reinterpret_cast<v8 *>(re + lane)[k] = r[k];
            reinterpret_cast<v8 *>(im + lane)[k] = i[k];
        }
    }
    for (int t = 0; t < kBlock; ++t)
        for (int k = 0; k < 8; ++k) {
            outLeft[t] += sumLeft[t][k];
            outRight[t] += sumRight[t][k];
        }
}

} // namespace

SympatheticStrings::SympatheticStrings() {
    Random random;
    for (int i = 0; i < kStrings; ++i) {
        // Fundamentals from E1 up, then the octaves of the middle strings.
        const float note = i < 62 ? 28.f + i : 62.f + (i - 62) + .04f;
        const float angle = kTau * noteFrequency(note) * cents(2.f * random.bipolar()) / kRate;
        const float open = decayPerSample(5.5f * std::exp2(-(note - 28) / 24.f)), shut = decayPerSample(.16f);
        m_openCos[i] = open * std::cos(angle);
        m_openSin[i] = open * std::sin(angle);
        m_shutCos[i] = shut * std::cos(angle);
        m_shutSin[i] = shut * std::sin(angle);
        // A resonator builds up by its ring time; even that out.
        const float gain = 2.4f * (1.f - open), turn = (1.f + .8f * random.bipolar()) * .125f * kTau;
        m_left[i] = gain * std::cos(turn);
        m_right[i] = gain * std::sin(turn);
    }
}

void SympatheticStrings::render(float *left, float *right, bool pedal) {
    alignas(32) float in[kBlock];
    float energy = 0;
    for (int t = 0; t < kBlock; ++t) {
        in[t] = pedal ? .5f * (left[t] + right[t]) : 0.f;
        energy += std::abs(in[t]);
    }
    if (!m_awake && energy < 1e-7f)
        return;
    resonate(m_re, m_im, pedal ? m_openCos : m_shutCos, pedal ? m_openSin : m_shutSin, m_left, m_right, kStrings, in, left, right);
    float loudest = 0;
    for (int i = 0; i < kStrings; ++i)
        loudest = std::max(loudest, std::abs(m_re[i]) * m_left[i]);
    m_awake = loudest > 1e-7f || energy > 1e-7f;
}

void Tremolo::render(float *left, float *right) {
    const float from = std::sin(kTau * m_phase), fromRight = std::sin(kTau * (m_phase + m_spread));
    m_phase += m_step * kBlock;
    m_phase -= std::floor(m_phase);
    const float to = std::sin(kTau * m_phase), toRight = std::sin(kTau * (m_phase + m_spread));
    for (int t = 0; t < kBlock; ++t) {
        const float x = float(t) / kBlock;
        left[t] *= 1.f - m_depth * (.5f + .5f * (from + (to - from) * x));
        right[t] *= 1.f - m_depth * (.5f + .5f * (fromRight + (toRight - fromRight) * x));
    }
}

RotaryCabinet::RotaryCabinet() : m_air(256) { m_split.set(800.f, .707f); }

void RotaryCabinet::render(float *left, float *right, bool fast) {
    // The light horn is up to speed in under a second, the drum takes a few.
    m_hornSpeed += ((fast ? 6.7f : .8f) - m_hornSpeed) * glidePerBlock(fast ? .45f : .8f);
    m_drumSpeed += ((fast ? 5.9f : .7f) - m_drumSpeed) * glidePerBlock(fast ? 1.6f : 2.f);
    const float hornStep = m_hornSpeed / kRate, drumStep = m_drumSpeed / kRate;
    const float hornSin = std::sin(kTau * m_horn), hornCos = std::cos(kTau * m_horn);
    const float drumSin = std::sin(kTau * m_drum), drumCos = std::cos(kTau * m_drum);
    m_horn += hornStep * kBlock;
    m_drum += drumStep * kBlock;
    m_horn -= std::floor(m_horn);
    m_drum -= std::floor(m_drum);
    const float hornSinTo = std::sin(kTau * m_horn), hornCosTo = std::cos(kTau * m_horn);
    const float drumSinTo = std::sin(kTau * m_drum), drumCosTo = std::cos(kTau * m_drum);
    for (int t = 0; t < kBlock; ++t) {
        const float x = float(t) / kBlock;
        // The amplifier's valves round off the peaks.
        const float in = 1.15f * (left[t] + right[t]) * .5f, driven = in / std::sqrt(1.f + in * in * 1.6f);
        const auto split = m_split.run(driven);
        m_air.write(split.high);
        const float hs = hornSin + (hornSinTo - hornSin) * x, hc = hornCos + (hornCosTo - hornCos) * x;
        const float ds = drumSin + (drumSinTo - drumSin) * x, dc = drumCos + (drumCosTo - drumCos) * x;
        // Two microphones a quarter turn apart. The mouth of the horn swings
        // about 15 cm, which bends the pitch as it comes and goes.
        const float hornLeft = m_air.read(30.f + 21.f * hs) * (.72f + .28f * hc);
        const float hornRight = m_air.read(30.f + 21.f * hc) * (.72f - .28f * hs);
        const float low = split.low;
        left[t] = hornLeft + low * (.86f + .14f * ds);
        right[t] = hornRight + low * (.86f + .14f * dc);
    }
}

void Limiter::render(float *left, float *right) {
    constexpr float ceiling = .84f;
    for (int t = 0; t < kBlock; ++t) {
        const float peak = std::max(std::abs(left[t]), std::abs(right[t]));
        const float wanted = peak > ceiling ? ceiling / peak : 1.f;
        m_gain = wanted < m_gain ? wanted : m_gain + (wanted - m_gain) * .00014f; // back up over ~150 ms
        left[t] *= m_gain;
        right[t] *= m_gain;
    }
}
