#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "effects.h"
#include "instruments.h"

typedef struct _fluid_synth_t fluid_synth_t;
typedef struct _fluid_hashtable_t fluid_settings_t;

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

// Turns notes into sound by playing recordings of real instruments through
// FluidSynth, then adds the room. The window and the MIDI thread post events;
// the audio thread calls render().
class Engine {
public:
    enum Source { Window, Midi };
    struct Loaded {
        bool grand = false;  // the recorded concert piano
        bool others = false; // the General MIDI set the rest come from
    };

    Engine() = default;
    ~Engine();
    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;

    // Reads the recordings, which takes a moment. Call once, from any thread;
    // render() gives silence until it is done.
    Loaded load(const std::string &grand, const std::string &others);

    void post(Source source, const SoundEvent &event);

    // Fills interleaved stereo at dsp::kRate.
    void render(float *out, int frames);

    // For any thread to look at.
    bool resting() const { return m_resting.load(std::memory_order_relaxed) && m_pipes[0].empty() && m_pipes[1].empty(); }
    int voices() const { return m_sounding.load(std::memory_order_relaxed); }

private:
    void handle(const SoundEvent &event);
    void renderBlock();

    fluid_settings_t *m_settings = nullptr;
    fluid_synth_t *m_owned = nullptr;
    std::atomic<fluid_synth_t *> m_ready{nullptr}; // m_owned, once it can be played
    fluid_synth_t *m_synth = nullptr;              // the audio thread's copy
    Pipe<SoundEvent, 1024> m_pipes[2];

    Reverb m_reverb;
    RotaryCabinet m_cabinet;
    Limiter m_limiter;

    int m_instrument = 0;
    bool m_held[kInstruments][128] = {};
    bool m_pedal = false, m_cut = false;
    float m_volume = .8f, m_volumeNow = .8f, m_room = .5f, m_roomNow = .5f;
    int m_organTail = 0;

    // One stereo pair for each instrument.
    alignas(32) float m_buffers[kInstruments * 2][dsp::kBlock];
    alignas(32) float m_left[dsp::kBlock], m_right[dsp::kBlock];
    int m_waiting = 0; // samples of the last block not handed out yet
    std::atomic<bool> m_resting{true};
    std::atomic<int> m_sounding{0};
};
