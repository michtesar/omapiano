#pragma once

#include "dsp.h"
#include "instruments.h"

// A struck or plucked note as a bank of ringing modes. Each mode is one
// partial of a string or bar: a complex number turned and shrunk a little on
// every sample, which draws a decaying sine for four multiplications.
class ModalVoice {
public:
    void start(Instrument instrument, int note, float velocity, dsp::Random &random);
    // The damper (or the player's hand) comes down.
    void release(float haste = 1.f);
    // Adds one block; false once there is nothing left to hear.
    bool render(float *left, float *right);
    // Roughly how loud it still is, for choosing which voice to give up.
    float level() const { return m_level; }

private:
    static constexpr int kLane = 32;
    static constexpr int kModes = 192;

    void piano(int note, float velocity, dsp::Random &random);
    void electricPiano(int note, float velocity);
    void guitar(int note, float velocity, dsp::Random &random);
    void harp(int note, float velocity, dsp::Random &random);
    void bass(int note, float velocity);
    void vibraphone(int note, float velocity);

    void add(float frequency, float amplitude, float t60, float releaseT60, float pan = 0.f, float spread = 0.f);
    // Scales what was added so far to a level the ear finds even over the keyboard.
    void balance(float level);
    void burst(float amplitude, float seconds, float cutoff);
    void cull();

    alignas(32) float m_re[kModes], m_im[kModes], m_cos[kModes], m_sin[kModes];
    alignas(32) float m_left[kModes], m_right[kModes], m_quadrature[kModes];
    alignas(32) float m_release[kModes];
    float m_weight[kModes];
    int m_count = 0;
    int m_age = 0;
    float m_level = 0;
    float m_attack = 0, m_attackStep = 1;
    // The hammer's or finger's noise.
    float m_noise = 0, m_noiseDecay = 0, m_noiseLow = 0, m_noiseCut = 0;
    dsp::Random m_random;
    // The electric piano's pickup bends the tine's sine; see render().
    bool m_pickup = false;
    float m_pickupLast = 0, m_pickupGain = 0, m_pickupLeft = 0, m_pickupRight = 0;
};
