#include "modalvoice.h"

#include <algorithm>
#include <cstring>

using namespace dsp;

namespace {

// Turns every mode by one block. A lane is 32 modes, four AVX registers: enough
// independent work that the processor never waits for the previous sample.
OMAPIANO_HOT
void ring(float *re, float *im, const float *cosine, const float *sine, const float *left, const float *right,
          const float *quadrature, int count, float *outLeft, float *outRight) {
    v8 sumLeft[kBlock] = {}, sumRight[kBlock] = {};
    for (int lane = 0; lane < count; lane += 32) {
        v8 r[4], i[4];
        const v8 *c = reinterpret_cast<const v8 *>(cosine + lane), *s = reinterpret_cast<const v8 *>(sine + lane);
        const v8 *l = reinterpret_cast<const v8 *>(left + lane), *g = reinterpret_cast<const v8 *>(right + lane);
        const v8 *q = reinterpret_cast<const v8 *>(quadrature + lane);
        for (int k = 0; k < 4; ++k) {
            r[k] = reinterpret_cast<v8 *>(re + lane)[k];
            i[k] = reinterpret_cast<v8 *>(im + lane)[k];
        }
        for (int t = 0; t < kBlock; ++t) {
            for (int k = 0; k < 4; ++k) {
                sumLeft[t] += i[k] * l[k];
                sumRight[t] += i[k] * g[k] + r[k] * q[k];
                const v8 turned = r[k] * c[k] - i[k] * s[k];
                i[k] = r[k] * s[k] + i[k] * c[k];
                r[k] = turned;
            }
        }
        for (int k = 0; k < 4; ++k) {
            reinterpret_cast<v8 *>(re + lane)[k] = r[k];
            reinterpret_cast<v8 *>(im + lane)[k] = i[k];
        }
    }
    for (int t = 0; t < kBlock; ++t) {
        float a = 0, b = 0;
        for (int k = 0; k < 8; ++k) {
            a += sumLeft[t][k];
            b += sumRight[t][k];
        }
        outLeft[t] = a;
        outRight[t] = b;
    }
}

// How a wooden box answers a frequency: a few broad resonances on a floor.
float body(float f, const float (*peaks)[3], int count, float floor) {
    float sum = floor;
    for (int i = 0; i < count; ++i) {
        const float x = (f / peaks[i][0] - peaks[i][0] / f) * peaks[i][1];
        sum += peaks[i][2] / std::sqrt(1.f + x * x);
    }
    return sum;
}

// The uneven response of a soundboard. It depends on frequency alone, so the
// same overtone is favoured whichever key it comes from, as on a real one.
float soundboard(float f) {
    const float x = std::log2(f);
    return decibels(1.7f * std::sin(x * 9.1f + .4f) + 1.3f * std::sin(x * 17.3f + 2.1f) + 1.f * std::sin(x * 31.7f + 4.f));
}

// How strongly partial n answers at a point this far along the string. Neighbours
// move in opposite directions there, which keeps the attack from piling up into
// one spike. No point is ever quite dead.
float along(int n, float place, float least) {
    const float x = std::sin(.5f * kTau * n * place);
    return x < 0 ? x - least : x + least;
}

} // namespace

void ModalVoice::start(Instrument instrument, int note, float velocity, Random &random) {
    m_count = 0;
    m_age = 0;
    m_level = 1.f;
    m_attack = 0;
    m_attackStep = 1.f;
    m_noise = m_noiseLow = 0;
    m_pickup = false;
    m_random.state = random.bits() | 1;
    switch (instrument) {
    case Instrument::ElectricPiano: electricPiano(note, velocity); break;
    case Instrument::Guitar: guitar(note, velocity, random); break;
    case Instrument::Harp: harp(note, velocity, random); break;
    case Instrument::Bass: bass(note, velocity); break;
    case Instrument::Vibraphone: vibraphone(note, velocity); break;
    default: piano(note, velocity, random); break;
    }
    // Fill the last lane with silence.
    while (m_count % kLane) {
        const int i = m_count++;
        m_re[i] = m_im[i] = m_cos[i] = m_sin[i] = m_left[i] = m_right[i] = m_quadrature[i] = m_weight[i] = 0;
        m_release[i] = 1.f;
    }
}

void ModalVoice::add(float frequency, float amplitude, float t60, float releaseT60, float pan, float spread) {
    if (m_count >= kModes || frequency > kRate * .4f)
        return;
    const int i = m_count++;
    const float shrink = decayPerSample(t60), angle = kTau * frequency / kRate;
    m_re[i] = 1.f;
    m_im[i] = 0.f;
    m_cos[i] = shrink * std::cos(angle);
    m_sin[i] = shrink * std::sin(angle);
    const float turn = (pan + 1.f) * .125f * kTau;
    m_left[i] = amplitude * std::cos(turn) * 1.4142f;
    // The right ear hears each partial at a slightly different phase, which
    // is most of what makes a stereo recording sound wide.
    m_right[i] = amplitude * std::sin(turn) * 1.4142f * std::cos(spread);
    m_quadrature[i] = amplitude * std::sin(turn) * 1.4142f * std::sin(spread);
    m_release[i] = decayPerSample(releaseT60);
    m_weight[i] = amplitude * hearing(frequency);
}

void ModalVoice::balance(float level) {
    float sum = 1e-9f;
    for (int i = 0; i < m_count; ++i)
        sum += m_weight[i] * m_weight[i];
    const float scale = level / std::sqrt(sum);
    for (int i = 0; i < m_count; ++i) {
        m_left[i] *= scale;
        m_right[i] *= scale;
        m_quadrature[i] *= scale;
        m_weight[i] *= scale;
    }
}

void ModalVoice::burst(float amplitude, float seconds, float cutoff) {
    m_noise = amplitude;
    m_noiseDecay = decayPerSample(seconds);
    m_noiseCut = 1.f - std::exp(-kTau * cutoff / kRate);
}

void ModalVoice::piano(int note, float velocity, Random &random) {
    // Tuners stretch the octaves, because stiff strings have sharp overtones.
    const float x = (note - 60) / 48.f;
    const float f0 = noteFrequency(note) * cents(24.f * x * x * x + 2.f * x);
    // Stiffness over the keyboard, after Rigaud, David and Daudet (2013).
    const float stiffness = std::exp(.0926f * note - 13.64f) + std::exp(-.0847f * note - 5.82f);
    const float pan = x * .45f;

    // A faster hammer is a harder hammer: it leaves the string sooner and
    // wakes the higher partials.
    const float force = .28f + 1.05f * velocity * velocity + .25f * velocity;
    const float knee = (330.f + 1.9f * f0) * (.55f + force);
    const float reach = 1500.f + 4200.f * force + 1.5f * f0;
    const float strike = note < 90 ? .118f : .118f - .002f * (note - 90);

    const float t60 = 15.f * std::exp2(-(note - 21) / 17.5f);
    const float damped = note > 89 ? 0.f : .11f + .33f * std::max(0.f, (60 - note) / 39.f);
    const int partials = 88;
    // The strings of a note agree at first and drain quickly into the
    // soundboard, then drift apart and sing on. That is the piano's double
    // decay, drawn here as a loud short mode and a quiet long one.
    for (int pass = 0; pass < 2; ++pass) {
        const bool lasting = pass == 1;
        for (int n = 1; n <= partials; ++n) {
            const float f = n * f0 * std::sqrt((1.f + stiffness * n * n) / (1.f + stiffness));
            if (f > 15000.f)
                break;
            const float hammer = std::exp(-f / reach) / (1.f + (f / knee) * (f / knee));
            const float position = along(n, strike, .04f);
            const float board = f * f / (f * f + 85.f * 85.f) * soundboard(f);
            const float a = hammer * position * board;
            if (n > 6 && std::abs(a) < 2e-5f)
                break;
            const float loss = 6.9077f / t60 + 5.2e-7f * f * f;
            const float ring = 6.9077f / loss;
            const float release = damped > 0 ? std::min(ring, damped / (1.f + f / 2600.f) + .035f) : ring;
            const float apart = note < 34 ? .25f : .75f;
            const float detune = lasting ? cents(apart * (.6f + .5f * random.unit()) * (n % 2 ? 1.f : -1.f)) : 1.f;
            add(f * detune, a * (lasting ? .24f : 1.f), lasting ? ring * 3.1f : ring, release,
                pan + random.bipolar() * .22f, random.bipolar() * 1.1f);
        }
    }
    const float level = (.135f * std::pow(velocity, 1.35f) + .004f) * (1.f + .45f * clamp((note - 72) / 30.f, 0.f, 1.f));
    balance(level);

    // The knock of the key bed and hammer, felt more than heard.
    static constexpr float knocks[][2] = {{71, .16f}, {104, .15f}, {152, .13f}, {211, .11f}, {293, .09f},
                                          {402, .07f}, {561, .055f}, {790, .045f}};
    const float knock = level * (.10f + .13f * velocity) * (.7f + .3f * clamp((note - 40) / 40.f, 0.f, 1.6f));
    for (const auto &k : knocks)
        add(k[0] * (1.f + .02f * random.bipolar()), knock, k[1], k[1], random.bipolar() * .4f, random.bipolar());
    burst(level * (.10f + .22f * velocity), .035f, 1400.f + 3800.f * velocity);
    m_attackStep = 1.f / (kRate * (.0022f - .0013f * velocity) * (note < 48 ? 1.35f : 1.f));
}

void ModalVoice::electricPiano(int note, float velocity) {
    const float f0 = noteFrequency(note);
    const float t60 = 9.f * std::exp2(-(note - 36) / 22.f);
    // The tine swings in front of a pickup. A hard strike swings it further
    // and the tone starts to bark.
    const float swing = (.16f + 1.05f * std::pow(velocity, 1.5f)) * clamp(1.15f - (note - 40) / 95.f, .35f, 1.2f);
    add(f0, swing, t60, .13f);
    add(f0 * cents(1.1f), swing * .22f, t60 * 1.5f, .13f);
    // The tine's own second and third modes are the bell in the attack.
    add(f0 * 6.27f, swing * .055f * (.4f + velocity), .55f * std::exp2(-(note - 60) / 24.f), .06f);
    add(f0 * 17.55f, swing * .012f * velocity, .14f, .05f);
    m_pickup = true;
    m_pickupLast = 0;
    m_pickupGain = .215f * std::pow(velocity, .55f) / (kTau * f0 / kRate) / (swing + .28f);
    const float turn = (1.f + (note - 60) / 48.f * .3f) * .125f * kTau;
    m_pickupLeft = std::cos(turn) * 1.4142f;
    m_pickupRight = std::sin(turn) * 1.4142f;
    burst(.014f * velocity, .012f, 2600.f);
    m_attackStep = 1.f / (kRate * .0012f);
}

void ModalVoice::guitar(int note, float velocity, Random &random) {
    static constexpr float wood[][3] = {{103, 6, 1.3f}, {196, 8, 1.6f}, {287, 9, .6f}, {410, 7, .8f},
                                        {585, 7, .55f}, {880, 4, .5f}, {2400, 1.6f, .45f}};
    const float f0 = noteFrequency(note), stiffness = 4.5e-5f;
    const float reach = 1500.f + 3600.f * velocity + f0;
    const float t60 = 5.2f * std::exp2(-(note - 40) / 19.f);
    // A string swings both along and across the top. One way loses its
    // energy to the wood sooner than the other.
    for (int pass = 0; pass < 2; ++pass) {
        const bool lasting = pass == 1;
        for (int n = 1; n <= 80; ++n) {
            const float f = n * f0 * std::sqrt(1.f + stiffness * n * n);
            if (f > 13000.f)
                break;
            const float pluck = along(n, .171f, .008f) / n;
            const float a = pluck * std::exp(-f / reach) * body(f, wood, 7, .22f);
            if (n > 6 && std::abs(a) < 2e-5f)
                break;
            const float ring = 6.9077f / (6.9077f / t60 + .045f * n + 6e-7f * f * f);
            add(f * (lasting ? cents(1.3f) : 1.f), a * (lasting ? .42f : 1.f), ring * (lasting ? 2.1f : .85f),
                .10f, random.bipolar() * .3f, random.bipolar() * .9f);
        }
    }
    const float level = .125f * std::pow(velocity, 1.2f) + .003f;
    balance(level);
    add(103.f, level * .30f, .16f, .16f, -.1f, .4f);
    add(196.f, level * .26f, .11f, .11f, .15f, -.5f);
    add(410.f, level * .12f, .06f, .06f, -.2f, .8f);
    burst(level * (.10f + .28f * velocity), .016f, 3600.f);
    m_attackStep = 1.f / (kRate * .0009f);
}

void ModalVoice::harp(int note, float velocity, Random &random) {
    static constexpr float wood[][3] = {{150, 3, .7f}, {330, 3, .9f}, {640, 3, .5f}};
    const float f0 = noteFrequency(note);
    const float reach = 900.f + 2100.f * velocity + 1.6f * f0;
    const float t60 = 7.5f * std::exp2(-(note - 36) / 20.f);
    for (int pass = 0; pass < 2; ++pass) {
        const bool lasting = pass == 1;
        for (int n = 1; n <= 48; ++n) {
            const float f = n * f0 * std::sqrt(1.f + 6e-5f * n * n);
            if (f > 11000.f)
                break;
            const float pluck = along(n, .36f, .02f) / n;
            const float a = pluck * std::exp(-f / reach) * body(f, wood, 3, .55f);
            if (n > 5 && std::abs(a) < 2e-5f)
                break;
            const float ring = 6.9077f / (6.9077f / t60 + .03f * n + 5e-7f * f * f);
            // Nobody damps a harp string by letting go of it, so it rings on.
            add(f * (lasting ? cents(-.9f) : 1.f), a * (lasting ? .35f : 1.f), ring * (lasting ? 1.9f : .8f),
                std::min(ring, 1.7f), (note - 64) / 60.f + random.bipolar() * .3f, random.bipolar() * 1.2f);
        }
    }
    const float level = .125f * std::pow(velocity, 1.15f) + .003f;
    balance(level);
    add(150.f, level * .14f, .10f, .10f);
    add(330.f, level * .10f, .07f, .07f, .2f, .5f);
    burst(level * .10f, .012f, 2000.f);
    m_attackStep = 1.f / (kRate * .0016f);
}

void ModalVoice::bass(int note, float velocity) {
    const float f0 = noteFrequency(note);
    const float reach = 520.f + 1900.f * velocity + .6f * f0;
    const float t60 = 9.f * std::exp2(-(note - 28) / 20.f);
    for (int n = 1; n <= 56; ++n) {
        const float f = n * f0 * std::sqrt(1.f + 9e-5f * n * n);
        if (f > 7000.f)
            break;
        // The finger's place on the string and the pickup's both cut notches.
        const float a = along(n, .21f, .02f) * along(n, .135f, .03f)
                        * std::exp(-f / reach) / std::sqrt(float(n));
        const float ring = 6.9077f / (6.9077f / t60 + .10f * n + 9e-7f * f * f);
        add(f, a, ring, .09f, 0.f, 0.f);
        if (n <= 8)
            add(f * cents(1.8f), a * .3f, ring * 1.6f, .09f, 0.f, .3f);
    }
    const float level = .17f * std::pow(velocity, 1.1f) + .004f;
    balance(level);
    burst(level * (.05f + .16f * velocity), .010f, 1900.f);
    m_attackStep = 1.f / (kRate * .0026f);
}

void ModalVoice::vibraphone(int note, float velocity) {
    const float f0 = noteFrequency(note), pan = (note - 65) / 50.f;
    const float t60 = 9.f * std::exp2(-(note - 53) / 19.f);
    // The bars are carved so their overtones land two octaves, and three
    // octaves and a third, above the note.
    add(f0, 1.f, t60, .22f, pan, .3f);
    add(f0 * cents(.8f), .25f, t60 * 1.3f, .22f, pan, -.6f);
    add(f0 * 3.984f, .10f + .24f * velocity, t60 * .22f, .12f, pan * .6f, .9f);
    add(f0 * 10.07f, .015f + .11f * velocity * velocity, t60 * .055f + .02f, .05f, pan * .4f, -.9f);
    add(f0 * 17.9f, .03f * velocity * velocity, .05f, .04f, pan, .5f);
    const float level = .115f * std::pow(velocity, 1.2f) + .003f;
    balance(level);
    add(240.f, level * .10f, .045f, .045f);
    burst(level * .10f * velocity, .008f, 1800.f);
    m_attackStep = 1.f / (kRate * (.0024f - .0012f * velocity));
}

void ModalVoice::release(float haste) {
    for (int i = 0; i < m_count; ++i) {
        const float damp = haste == 1.f ? m_release[i] : std::pow(m_release[i], haste);
        m_cos[i] *= damp;
        m_sin[i] *= damp;
    }
}

// Drops the lanes nobody can hear any more, so a held bass note gets cheaper
// as its overtones die.
void ModalVoice::cull() {
    float loudest = 0;
    for (int lane = 0; lane < m_count;) {
        float sum = 0;
        for (int i = lane; i < lane + kLane; ++i)
            sum += (std::abs(m_re[i]) + std::abs(m_im[i]))
                   * (std::abs(m_left[i]) + std::abs(m_right[i]) + std::abs(m_quadrature[i]));
        if (sum > (m_pickup ? 2e-4f : 1.2e-5f)) {
            loudest += sum;
            lane += kLane;
            continue;
        }
        m_count -= kLane;
        if (lane < m_count)
            for (float *a : {m_re, m_im, m_cos, m_sin, m_left, m_right, m_quadrature, m_release})
                std::memcpy(a + lane, a + m_count, kLane * sizeof(float));
    }
    m_level = loudest;
}

bool ModalVoice::render(float *left, float *right) {
    alignas(32) float l[kBlock], r[kBlock];
    ring(m_re, m_im, m_cos, m_sin, m_left, m_right, m_quadrature, m_count, l, r);

    if (m_pickup) {
        // The magnet's field falls off to both sides of the pickup, and the
        // coil answers to how fast it changes. The tine rests a little off
        // centre, which is where the even harmonics come from.
        for (int t = 0; t < kBlock; ++t) {
            const float off = l[t] + .42f, field = 1.f / (1.f + off * off * 1.4f);
            const float change = (m_age == 0 && t == 0) ? 0.f : (m_pickupLast - field) * m_pickupGain;
            m_pickupLast = field;
            l[t] = change * m_pickupLeft;
            r[t] = change * m_pickupRight;
        }
    }
    if (m_noise > 1e-6f) {
        for (int t = 0; t < kBlock; ++t) {
            m_noiseLow += m_noiseCut * (m_random.bipolar() * m_noise - m_noiseLow);
            m_noise *= m_noiseDecay;
            l[t] += m_noiseLow;
            r[t] += m_noiseLow;
        }
    }
    if (m_attack < 1.f) {
        for (int t = 0; t < kBlock; ++t) {
            m_attack = std::min(1.f, m_attack + m_attackStep);
            const float gain = m_attack * m_attack * (3.f - 2.f * m_attack);
            l[t] *= gain;
            r[t] *= gain;
        }
    }
    for (int t = 0; t < kBlock; ++t) {
        left[t] += l[t];
        right[t] += r[t];
    }
    if (++m_age % 16 == 0)
        cull();
    return m_count > 0;
}
