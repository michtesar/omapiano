#include "engine.h"

#include <fluidsynth.h>

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace dsp;

namespace {

struct Part {
    int program; // General MIDI, counted from 0
    float gain;  // evens out the instruments against each other
    float room;  // how much of each goes to the hall
};
constexpr Part kParts[kInstruments] = {
    {0, 1.f, .16f},  // Piano
    {4, 1.15f, .16f}, // ElectricPiano
    {16, 1.1f, .14f}, // Organ
    {24, 1.2f, .18f}, // Guitar
    {46, 1.1f, .28f}, // Harp
    {33, 1.1f, .04f}, // Bass
    {48, .9f, .32f}, // Strings
    {61, .85f, .24f}, // Brass
    {73, .8f, .30f}, // Flute
    {11, 1.5f, .22f}, // Vibraphone
};
constexpr int kOrgan = int(Instrument::Organ);

// The concert piano was recorded at eight strengths and answers by itself. The
// others only turn the volume, and steeply, so they get a gentler touch. An
// organ's keys are switches.
int velocityOf(int instrument, float strength) {
    if (instrument == kOrgan)
        return 100;
    if (instrument != int(Instrument::Piano))
        strength = .34f + .66f * strength;
    return std::clamp(int(std::lround(strength * 127.f)), 1, 127);
}

// The soundfont has nothing above C6 for the bass or C7 for the strings and
// brass, so the keys beyond play an octave lower.
int recordedNote(int instrument, int note) {
    const int highest = instrument == int(Instrument::Bass) ? 84
                      : instrument == int(Instrument::Strings) || instrument == int(Instrument::Brass) ? 96 : 127;
    while (note > highest)
        note -= 12;
    return note;
}

} // namespace

Engine::~Engine() {
    delete_fluid_synth(m_owned);
    delete_fluid_settings(m_settings);
}

Engine::Loaded Engine::load(const std::string &grand, const std::string &others) {
    Loaded loaded;
    if (m_owned)
        return loaded;
    // What goes wrong is told in the window instead.
    for (int level : {FLUID_ERR, FLUID_WARN, FLUID_INFO})
        fluid_set_log_function(level, [](int, const char *, void *) {}, nullptr);

    // PipeWire plays the sound here, so FluidSynth needn't look for sound cards.
    static const char *const none[] = {nullptr};
    fluid_audio_driver_register(const_cast<const char **>(none));
    m_settings = new_fluid_settings();
    fluid_settings_setnum(m_settings, "synth.sample-rate", kRate);
    fluid_settings_setnum(m_settings, "synth.gain", .5);
    fluid_settings_setint(m_settings, "synth.polyphony", 192);
    fluid_settings_setint(m_settings, "synth.reverb.active", 0);
    fluid_settings_setint(m_settings, "synth.chorus.active", 0);
    // Each instrument comes out on its own pair, for its own share of the room.
    fluid_settings_setint(m_settings, "synth.audio-channels", kInstruments);
    fluid_settings_setint(m_settings, "synth.audio-groups", kInstruments);
    // Only the audio thread touches the synth once it is ready, so it needs no
    // lock; and only the ten instruments in use are read from the disk.
    fluid_settings_setint(m_settings, "synth.threadsafe-api", 0);
    fluid_settings_setint(m_settings, "synth.dynamic-sample-loading", 1);
    fluid_settings_setint(m_settings, "synth.lock-memory", 0);
    m_owned = new_fluid_synth(m_settings);
    if (!m_owned)
        return loaded;

    auto open = [this](const std::string &path) {
        return !path.empty() && fluid_is_soundfont(path.c_str()) ? fluid_synth_sfload(m_owned, path.c_str(), 0) : FLUID_FAILED;
    };
    const int general = open(others), concert = open(grand);
    loaded.others = general != FLUID_FAILED;
    loaded.grand = concert != FLUID_FAILED;
    for (int i = 0; i < kInstruments; ++i) {
        const bool own = i == int(Instrument::Piano) && loaded.grand;
        if (own || loaded.others)
            fluid_synth_program_select(m_owned, i, own ? concert : general, 0, own ? 0 : kParts[i].program);
        fluid_synth_cc(m_owned, i, 7, 127);
    }
    m_ready.store(m_owned, std::memory_order_release);
    return loaded;
}

void Engine::post(Source source, const SoundEvent &event) { m_pipes[source].push(event); }

void Engine::render(float *out, int frames) {
    const NoDenormals guard;
    while (frames > 0) {
        if (m_waiting == 0) {
            renderBlock();
            m_waiting = kBlock;
        }
        const int count = std::min(frames, m_waiting), from = kBlock - m_waiting;
        for (int t = 0; t < count; ++t) {
            *out++ = m_left[from + t];
            *out++ = m_right[from + t];
        }
        m_waiting -= count;
        frames -= count;
    }
}

void Engine::handle(const SoundEvent &event) {
    const bool playable = event.note >= kLowestNote && event.note <= kHighestNote;
    switch (event.type) {
    case SoundEvent::NoteOn:
        if (!m_synth || !playable)
            break;
        m_held[m_instrument][event.note] = true;
        fluid_synth_noteon(m_synth, m_instrument, recordedNote(m_instrument, event.note), velocityOf(m_instrument, event.value));
        break;
    case SoundEvent::NoteOff:
        // The key may have been pressed before the instrument was changed.
        for (int i = 0; i < kInstruments; ++i)
            if (playable && m_held[i][event.note]) {
                m_held[i][event.note] = false;
                fluid_synth_noteoff(m_synth, i, recordedNote(i, event.note));
            }
        break;
    case SoundEvent::Pedal:
        m_pedal = event.value >= .5f;
        // An organ's pedal works the cabinet instead.
        for (int i = 0; m_synth && i < kInstruments; ++i)
            if (i != kOrgan)
                fluid_synth_cc(m_synth, i, 64, m_pedal ? 127 : 0);
        break;
    case SoundEvent::Select: m_instrument = std::clamp(int(event.value), 0, kInstruments - 1); break;
    case SoundEvent::Volume: m_volume = clamp(event.value, 0.f, 1.f); break;
    case SoundEvent::Room: m_room = clamp(event.value, 0.f, 1.f); break;
    case SoundEvent::Silence: m_cut = true; break;
    }
}

void Engine::renderBlock() {
    if (!m_synth)
        m_synth = m_ready.load(std::memory_order_acquire);
    SoundEvent event;
    for (auto &pipe : m_pipes)
        while (pipe.pop(&event))
            handle(event);

    std::memset(m_left, 0, sizeof m_left);
    std::memset(m_right, 0, sizeof m_right);
    const int sounding = m_synth ? fluid_synth_get_active_voice_count(m_synth) : 0;
    m_sounding.store(sounding, std::memory_order_relaxed);
    m_roomNow += (m_room - m_roomNow) * glidePerBlock(.03f);

    alignas(32) float roomLeft[kBlock] = {}, roomRight[kBlock] = {};
    if (sounding || m_organTail) {
        std::memset(m_buffers, 0, sizeof m_buffers);
        float *outputs[kInstruments * 2];
        for (int i = 0; i < kInstruments * 2; ++i)
            outputs[i] = m_buffers[i];
        fluid_synth_process(m_synth, kBlock, 0, nullptr, kInstruments * 2, outputs);

        for (int i = 0; i < kInstruments; ++i) {
            float *left = m_buffers[2 * i], *right = m_buffers[2 * i + 1];
            if (m_cut) // out within this block, so stopping makes no click
                for (int t = 0; t < kBlock; ++t) {
                    const float gain = 1.f - float(t + 1) / kBlock;
                    left[t] *= gain;
                    right[t] *= gain;
                }
            if (i == kOrgan) {
                bool playing = false;
                for (int t = 0; t < kBlock; ++t)
                    playing |= left[t] != 0.f || right[t] != 0.f;
                m_organTail = playing ? kRate / kBlock / 4 : std::max(0, m_organTail - 1);
                if (!m_organTail)
                    continue;
                m_cabinet.render(left, right, m_pedal);
            }
            const float gain = kParts[i].gain, room = gain * kParts[i].room * m_roomNow * 2.f;
            for (int t = 0; t < kBlock; ++t) {
                m_left[t] += left[t] * gain;
                m_right[t] += right[t] * gain;
                roomLeft[t] += left[t] * room;
                roomRight[t] += right[t] * room;
            }
        }
    }
    if (m_cut) {
        m_cut = false;
        std::memset(m_held, 0, sizeof m_held);
        for (int i = 0; m_synth && i < kInstruments; ++i) {
            fluid_synth_cc(m_synth, i, 64, 0);
            fluid_synth_all_sounds_off(m_synth, i);
        }
        m_pedal = false;
    }
    m_reverb.render(roomLeft, roomRight, m_left, m_right);

    // Loudness follows the square of the slider, closer to how it is heard.
    const float from = m_volumeNow * m_volumeNow * 1.25f;
    m_volumeNow += (m_volume - m_volumeNow) * glidePerBlock(.02f);
    const float to = m_volumeNow * m_volumeNow * 1.25f;
    for (int t = 0; t < kBlock; ++t) {
        const float gain = from + (to - from) * t / kBlock;
        m_left[t] *= gain;
        m_right[t] *= gain;
    }
    m_limiter.render(m_left, m_right);
    m_resting.store(sounding == 0 && !m_organTail && m_reverb.silent(), std::memory_order_relaxed);
}
