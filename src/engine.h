#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

#include "effects.h"
#include "instruments.h"
#include "modalvoice.h"
#include "wavebank.h"
#include "wavevoice.h"

// A queue between exactly one writing and one reading thread. Neither ever
// waits for the other.
template <typename T, uint32_t Size>
class Pipe {
    static_assert((Size & (Size - 1)) == 0, "a power of two");

public:
    bool push(const T &item) {
        const uint32_t end = m_end.load(std::memory_order_relaxed);
        if (end - m_begin.load(std::memory_order_acquire) == Size)
            return false;
        m_items[end & (Size - 1)] = item;
        m_end.store(end + 1, std::memory_order_release);
        return true;
    }
    bool pop(T *item) {
        const uint32_t begin = m_begin.load(std::memory_order_relaxed);
        if (begin == m_end.load(std::memory_order_acquire))
            return false;
        *item = m_items[begin & (Size - 1)];
        m_begin.store(begin + 1, std::memory_order_release);
        return true;
    }
    bool empty() const { return m_begin.load(std::memory_order_acquire) == m_end.load(std::memory_order_acquire); }

private:
    alignas(64) std::atomic<uint32_t> m_begin{0};
    alignas(64) std::atomic<uint32_t> m_end{0};
    T m_items[Size];
};

struct SoundEvent {
    enum Type : uint8_t { NoteOn, NoteOff, Pedal, Select, Volume, Room, Silence } type;
    uint8_t note = 0;
    float value = 0;
};

// Turns notes into sound. The window and the MIDI thread post events, the
// audio thread calls render(), which takes no locks and allocates nothing.
class Engine {
public:
    enum Source { Window, Midi };

    Engine();
    void post(Source source, const SoundEvent &event);

    // Fills interleaved stereo at dsp::kRate.
    void render(float *out, int frames);

    // For any thread to look at.
    bool resting() const { return m_resting.load(std::memory_order_relaxed) && m_pipes[0].empty() && m_pipes[1].empty(); }
    int voices() const { return m_sounding.load(std::memory_order_relaxed); }

    static bool sustained(Instrument i) {
        return i == Instrument::Organ || i == Instrument::Strings || i == Instrument::Brass || i == Instrument::Flute;
    }

private:
    static constexpr int kVoices = 64;
    // Past this many, the faintest are faded out to make room.
    static constexpr int kComfortable = 48;

    struct Voice {
        enum State : uint8_t { Free, Held, Pedalled, Released, Leaving } state = Free;
        Instrument instrument = Instrument::Piano;
        uint8_t note = 0;
        uint32_t born = 0;
        float fade = 1;
        ModalVoice modal;
        WaveVoice wave;

        void release(float haste = 1.f) { sustained(instrument) ? wave.release(haste) : modal.release(haste); }
        float level() const { return sustained(instrument) ? wave.level() : modal.level(); }
    };

    void handle(const SoundEvent &event);
    void noteOn(int note, float velocity);
    void noteOff(int note);
    void renderBlock();

    WaveBank m_bank;
    std::unique_ptr<Voice[]> m_voices;
    Pipe<SoundEvent, 1024> m_pipes[2];

    Reverb m_reverb;
    SympatheticStrings m_strings;
    Tremolo m_stage{4.4f, .30f, .5f}, m_discs{5.4f, .42f, .12f};
    RotaryCabinet m_cabinet;
    Limiter m_limiter;

    Instrument m_instrument = Instrument::Piano;
    bool m_pedal = false;
    float m_volume = .8f, m_volumeNow = .8f, m_room = .5f, m_roomNow = .5f;
    uint32_t m_clock = 0;
    dsp::Random m_random;
    // How many blocks each instrument's own effect still has something to say.
    int m_tail[kInstruments] = {};

    alignas(32) float m_left[dsp::kBlock], m_right[dsp::kBlock];
    int m_ready = 0; // samples of the last block not handed out yet
    std::atomic<bool> m_resting{true};
    std::atomic<int> m_sounding{0};
};
