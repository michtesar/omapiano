#include "wavevoice.h"

#include <algorithm>

using namespace dsp;

namespace {

// Reads two layers of a cycle, blends them, and adds the result to a stereo
// pair. Cubic interpolation keeps the high overtones clean.
OMAPIANO_HOT
void read(const float *quiet, const float *loud, int bits, uint32_t &phase, uint32_t step, float blend, float blendStep,
          float left, float right, float gain, float gainStep, float *outLeft, float *outRight) {
    const int shift = 32 - bits;
    const uint32_t mask = (1u << shift) - 1;
    const float unit = 1.f / float(1u << shift);
    for (int t = 0; t < kBlock; ++t) {
        const uint32_t p = phase + step * uint32_t(t);
        const int i = int(p >> shift);
        const float x = float(int(p & mask)) * unit;
        // Catmull-Rom weights, shared by both layers.
        const float w0 = x * (-.5f + x * (1.f - .5f * x)), w1 = 1.f + x * x * (1.5f * x - 2.5f);
        const float w2 = x * (.5f + x * (2.f - 1.5f * x)), w3 = x * x * (.5f * x - .5f);
        const float a = quiet[i - 1] * w0 + quiet[i] * w1 + quiet[i + 1] * w2 + quiet[i + 2] * w3;
        const float b = loud[i - 1] * w0 + loud[i] * w1 + loud[i + 1] * w2 + loud[i + 2] * w3;
        const float mix = blend + blendStep * float(t), level = gain + gainStep * float(t);
        const float y = (a + (b - a) * mix) * level;
        outLeft[t] += y * left;
        outRight[t] += y * right;
    }
    phase += step * uint32_t(kBlock);
}

} // namespace

void WaveVoice::start(const WaveBank &bank, Instrument instrument, int note, float velocity, Random &random) {
    m_bank = &bank;
    m_instrument = instrument;
    m_note = note;
    m_age = 0;
    m_released = false;
    m_velocity = velocity;
    m_frequency = noteFrequency(note);
    m_push = m_level = 0;
    m_random.state = random.bits() | 1;
    m_hissFilter.clear();
    m_hiss = m_chiff = m_scoop = 0;
    m_chiffFade = 1;
    m_vibratoDelay = 0;

    float detune = 0, vibratoRate = 5, width = 0, stagger = 0;
    switch (instrument) {
    case Instrument::Strings:
        m_count = 6;
        detune = 7; width = .85f; stagger = .018f;
        m_loudness = .072f * (.30f + .70f * velocity);
        m_goal = 1; m_bright = .25f + .75f * velocity;
        m_rise = .085f - .055f * velocity; m_fall = .11f;
        vibratoRate = 5.5f; m_vibrato = 11; m_vibratoDelay = .22f;
        m_hiss = .035f;
        m_hissFilter.set(3200, .6f);
        break;
    case Instrument::Brass:
        m_count = 3;
        detune = 4; width = .45f; stagger = .010f;
        m_loudness = .098f * (.28f + .72f * velocity);
        m_goal = 1; m_bright = .18f + .72f * velocity;
        m_rise = .017f - .009f * velocity; m_fall = .040f;
        vibratoRate = 4.9f; m_vibrato = 4; m_vibratoDelay = .5f;
        m_scoop = -45; m_scoopGlide = glidePerBlock(.022f);
        m_hiss = .010f;
        m_chiff = 2.f; m_chiffFade = 1.f - glidePerBlock(.03f);
        m_hissFilter.set(1800, .6f);
        break;
    case Instrument::Flute:
        m_count = 1;
        m_loudness = .125f * (.40f + .60f * velocity);
        m_goal = 1; m_bright = .15f + .7f * velocity;
        m_rise = .026f - .012f * velocity; m_fall = .045f;
        vibratoRate = 5.1f; m_vibrato = 7; m_vibratoDelay = .30f;
        m_scoop = -18; m_scoopGlide = glidePerBlock(.03f);
        m_hiss = .045f;
        m_chiff = 3.5f; m_chiffFade = 1.f - glidePerBlock(.035f);
        m_hissFilter.set(clamp(m_frequency * 2.f, 900, 5200), 1.1f);
        break;
    default: // the organ, whose keys are switches: no soft and loud
        m_count = 1;
        m_loudness = .080f;
        m_goal = 1; m_bright = 0;
        m_rise = .0014f; m_fall = .0045f;
        m_vibrato = 0;
        m_hiss = .0f; m_chiff = 0;
        m_frequency *= .5f;
        break;
    }
    m_hissGain = 0;
    for (int i = 0; i < m_count; ++i) {
        Player &p = m_players[i];
        p = {};
        const float seat = m_count > 1 ? 2.f * i / (m_count - 1) - 1.f : 0.f;
        p.phase = m_count > 1 ? random.bits() : 0;
        p.detune = cents(detune * (.8f * seat * (i % 2 ? 1.f : -1.f) + .35f * random.bipolar()));
        p.wait = m_count > 1 ? stagger * random.unit() * (1.2f - velocity) : 0.f;
        p.vibratoPhase = random.unit();
        p.vibratoStep = vibratoRate * (1.f + .09f * random.bipolar()) * kBlock / kRate;
        const float turn = (seat * width + 1.f) * .125f * kTau, share = 1.4142f / std::sqrt(float(m_count));
        p.left = std::cos(turn) * share;
        p.right = std::sin(turn) * share;
    }
}

void WaveVoice::release(float haste) {
    m_released = true;
    m_goal = 0;
    m_fall /= haste;
}

bool WaveVoice::render(float *left, float *right) {
    const float seconds = float(m_age) * kBlock / kRate;
    ++m_age;
    // Brass bursts a little past its level before it settles.
    const float blat = m_instrument == Instrument::Brass && !m_released ? 1.f + .28f * m_velocity * std::exp(-seconds / .07f) : 1.f;
    const float glide = glidePerBlock((m_released ? m_fall : m_rise) * .5f);
    const float before = m_level;
    m_push += (m_goal * blat - m_push) * glide;
    m_level += (m_push - m_level) * glide;
    m_scoop -= m_scoop * m_scoopGlide;

    const float settle = m_vibrato > 0 ? clamp((seconds - m_vibratoDelay) / .45f, 0.f, 1.f) : 0.f;
    const int layers = WaveBank::layers(m_instrument);
    const float brightBefore = clamp(m_bright * before, 0.f, 1.f) * (layers - 1);
    const float brightAfter = clamp(m_bright * m_level, 0.f, 1.f) * (layers - 1);
    const int layer = std::clamp(int(std::min(brightBefore, brightAfter)), 0, std::max(0, layers - 2));
    const auto &quiet = m_bank->wave(m_instrument, m_note, layer);
    const auto &loud = m_bank->wave(m_instrument, m_note, std::min(layer + 1, layers - 1));

    const bool alive = m_instrument != Instrument::Organ;
    for (int i = 0; i < m_count; ++i) {
        Player &p = m_players[i];
        if (seconds < p.wait)
            continue;
        float bend = 0, sway = 1;
        if (alive) {
            // Nobody holds a note perfectly still. The goals wander a few
            // times a second and the player follows them lazily.
            if (m_random.unit() < .006f)
                p.driftGoal = m_random.bipolar() * 3.2f;
            if (m_random.unit() < .006f)
                p.breathGoal = m_random.bipolar() * .10f;
            p.drift += (p.driftGoal - p.drift) * .006f;
            p.breath += (p.breathGoal - p.breath) * .006f;
            p.vibratoPhase += p.vibratoStep;
            p.vibratoPhase -= std::floor(p.vibratoPhase);
            const float wave = std::sin(kTau * p.vibratoPhase);
            bend = wave * m_vibrato * settle + p.drift + m_scoop;
            sway = 1.f + p.breath + wave * settle * (m_instrument == Instrument::Flute ? .11f : .05f);
        }
        const float f = m_frequency * p.detune * (bend == 0 ? 1.f : cents(bend));
        const uint32_t step = uint32_t(f / kRate * 4294967296.0);
        const float gain = m_level * m_loudness * sway;
        read(quiet.data, loud.data, quiet.bits, p.phase, step, brightBefore - layer, (brightAfter - brightBefore) / kBlock,
             p.left, p.right, p.gain, (gain - p.gain) / kBlock, left, right);
        p.gain = gain;
    }

    if (m_hiss > 0) {
        const float gain = m_hiss * m_loudness * (m_level + m_chiff * std::min(1.f, m_push * 2.f));
        m_chiff *= m_chiffFade;
        const float gainStep = (gain - m_hissGain) / kBlock;
        for (int t = 0; t < kBlock; ++t) {
            m_hissGain += gainStep;
            const float hiss = m_hissFilter.run(m_random.bipolar()).band * m_hissGain * 2.2f;
            left[t] += hiss;
            right[t] += hiss;
        }
    } else if (m_instrument == Instrument::Organ && m_age < 8) {
        // The click of the key's contacts.
        const float gain = m_loudness * .16f * std::exp(-float(m_age) * .7f);
        for (int t = 0; t < kBlock; ++t) {
            const float click = m_random.bipolar() * gain;
            left[t] += click;
            right[t] += click;
        }
    }
    return !m_released || m_level > 6e-5f;
}
