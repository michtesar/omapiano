#pragma once

#include "dsp.h"
#include "wavebank.h"

// A bowed or blown note: a few players in slightly different places and moods,
// each reading a cycle from the wave bank with its own vibrato and drift.
class WaveVoice {
public:
    void start(const WaveBank &bank, Instrument instrument, int note, float velocity, dsp::Random &random);
    void release(float haste = 1.f);
    bool render(float *left, float *right);
    float level() const { return m_level * m_loudness; }

private:
    static constexpr int kPlayers = 6;
    struct Player {
        uint32_t phase = 0;
        float detune = 1, wait = 0;
        float vibratoPhase = 0, vibratoStep = 0;
        float drift = 0, driftGoal = 0, breath = 0, breathGoal = 0;
        float left = 0, right = 0, gain = 0;
    };

    const WaveBank *m_bank = nullptr;
    Instrument m_instrument = Instrument::Strings;
    int m_note = 60;
    int m_count = 0;
    int m_age = 0;
    bool m_released = false;
    float m_frequency = 0, m_velocity = 0, m_loudness = 0;
    // The envelope runs through two smoothers, for a start without a corner.
    float m_goal = 0, m_rise = 0, m_fall = 0, m_push = 0, m_level = 0;
    float m_bright = 0;
    float m_vibrato = 0, m_vibratoDelay = 0;
    float m_scoop = 0, m_scoopGlide = 0;
    float m_hiss = 0, m_hissGain = 0, m_chiff = 0, m_chiffFade = 0;
    dsp::Filter m_hissFilter;
    dsp::Random m_random;
    Player m_players[kPlayers];
};
