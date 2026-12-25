#include "engine.h"

#include <algorithm>
#include <cstring>

using namespace dsp;

namespace {

struct Mix {
    float gain; // evens out the instruments against each other
    float room; // how much of each goes to the hall
};
constexpr Mix kMix[kInstruments] = {
    {1.f, .17f}, // Piano
    {1.3f, .15f}, // ElectricPiano
    {.58f, .14f}, // Organ
    {1.f, .17f}, // Guitar
    {1.f, .28f}, // Harp
    {1.f, .04f}, // Bass
    {.72f, .34f}, // Strings
    {.62f, .26f}, // Brass
    {.60f, .32f}, // Flute
    {1.f, .22f}, // Vibraphone
};

} // namespace

Engine::Engine() : m_voices(new Voice[kVoices]) {}

void Engine::post(Source source, const SoundEvent &event) { m_pipes[source].push(event); }

void Engine::render(float *out, int frames) {
    const NoDenormals guard;
    while (frames > 0) {
        if (m_ready == 0) {
            renderBlock();
            m_ready = kBlock;
        }
        const int count = std::min(frames, m_ready), from = kBlock - m_ready;
        for (int t = 0; t < count; ++t) {
            *out++ = m_left[from + t];
            *out++ = m_right[from + t];
        }
        m_ready -= count;
        frames -= count;
    }
}

void Engine::handle(const SoundEvent &event) {
    switch (event.type) {
    case SoundEvent::NoteOn: noteOn(event.note, event.value); break;
    case SoundEvent::NoteOff: noteOff(event.note); break;
    case SoundEvent::Pedal:
        m_pedal = event.value >= .5f;
        if (!m_pedal)
            for (int i = 0; i < kVoices; ++i)
                if (Voice &voice = m_voices[i]; voice.state == Voice::Pedalled) {
                    voice.release();
                    voice.state = Voice::Released;
                }
        break;
    case SoundEvent::Select: m_instrument = Instrument(std::clamp(int(event.value), 0, kInstruments - 1)); break;
    case SoundEvent::Volume: m_volume = clamp(event.value, 0.f, 1.f); break;
    case SoundEvent::Room: m_room = clamp(event.value, 0.f, 1.f); break;
    case SoundEvent::Silence:
        m_pedal = false;
        for (int i = 0; i < kVoices; ++i)
            if (m_voices[i].state != Voice::Free)
                m_voices[i].state = Voice::Leaving;
        break;
    }
}

void Engine::noteOn(int note, float velocity) {
    if (note < kLowestNote || note > kHighestNote)
        return;
    velocity = clamp(velocity, .02f, 1.f);
    Voice *chosen = nullptr, *faintest = nullptr;
    int busy = 0;
    float least = 1e9f;
    for (int i = 0; i < kVoices; ++i) {
        Voice &voice = m_voices[i];
        if (voice.state == Voice::Free) {
            if (!chosen)
                chosen = &voice;
            continue;
        }
        // The hammer meets the string it struck before and stops most of it.
        if (voice.note == note && voice.instrument == m_instrument && voice.state != Voice::Leaving) {
            if (voice.state != Voice::Released)
                voice.release();
            voice.state = Voice::Released;
        }
        if (voice.state == Voice::Leaving)
            continue;
        ++busy;
        // A held key counts for more than one that was let go.
        const float worth = voice.level() * (voice.state == Voice::Held ? 8.f : 1.f);
        if (worth < least) {
            least = worth;
            faintest = &voice;
        }
    }
    if (busy >= kComfortable && faintest)
        faintest->state = Voice::Leaving;
    if (!chosen)
        chosen = faintest ? faintest : &m_voices[m_clock % kVoices];

    chosen->state = Voice::Held;
    chosen->instrument = m_instrument;
    chosen->note = uint8_t(note);
    chosen->born = m_clock;
    chosen->fade = 1;
    if (sustained(m_instrument))
        chosen->wave.start(m_bank, m_instrument, note, velocity, m_random);
    else
        chosen->modal.start(m_instrument, note, velocity, m_random);
}

void Engine::noteOff(int note) {
    for (int i = 0; i < kVoices; ++i) {
        Voice &voice = m_voices[i];
        if (voice.state != Voice::Held || voice.note != note)
            continue;
        // An organ's pedal works the cabinet instead, so its keys always let go.
        if (m_pedal && voice.instrument != Instrument::Organ) {
            voice.state = Voice::Pedalled;
        } else {
            voice.release();
            voice.state = Voice::Released;
        }
    }
}

void Engine::renderBlock() {
    ++m_clock;
    SoundEvent event;
    for (auto &pipe : m_pipes)
        while (pipe.pop(&event))
            handle(event);

    std::memset(m_left, 0, sizeof m_left);
    std::memset(m_right, 0, sizeof m_right);
    alignas(32) float roomLeft[kBlock] = {}, roomRight[kBlock] = {};

    uint32_t playing = 0;
    int sounding = 0;
    for (int i = 0; i < kVoices; ++i)
        if (m_voices[i].state != Voice::Free) {
            playing |= 1u << int(m_voices[i].instrument);
            ++sounding;
        }
    m_sounding.store(sounding, std::memory_order_relaxed);

    m_roomNow += (m_room - m_roomNow) * .02f;
    for (int which = 0; which < kInstruments; ++which) {
        if (playing & (1u << which))
            m_tail[which] = kRate / kBlock; // a second, for the effects to run out
        else if (m_tail[which] == 0 || --m_tail[which] == 0)
            continue;
        const auto instrument = Instrument(which);
        alignas(32) float left[kBlock] = {}, right[kBlock] = {};
        for (int i = 0; i < kVoices; ++i) {
            Voice &voice = m_voices[i];
            if (voice.state == Voice::Free || voice.instrument != instrument)
                continue;
            bool ringing;
            if (voice.state == Voice::Leaving) {
                // Out within 5 ms: too quick to notice, too slow to click.
                alignas(32) float l[kBlock] = {}, r[kBlock] = {};
                sustained(instrument) ? voice.wave.render(l, r) : voice.modal.render(l, r);
                const float to = std::max(0.f, voice.fade - .134f);
                for (int t = 0; t < kBlock; ++t) {
                    const float gain = voice.fade + (to - voice.fade) * t / kBlock;
                    left[t] += l[t] * gain;
                    right[t] += r[t] * gain;
                }
                voice.fade = to;
                ringing = to > 0;
            } else {
                ringing = sustained(instrument) ? voice.wave.render(left, right) : voice.modal.render(left, right);
            }
            if (!ringing)
                voice.state = Voice::Free;
        }
        switch (instrument) {
        case Instrument::Piano: m_strings.render(left, right, m_pedal); break;
        case Instrument::ElectricPiano: m_stage.render(left, right); break;
        case Instrument::Vibraphone: m_discs.render(left, right); break;
        case Instrument::Organ: m_cabinet.render(left, right, m_pedal); break;
        default: break;
        }
        const float gain = kMix[which].gain, room = gain * kMix[which].room * m_roomNow * 2.f;
        for (int t = 0; t < kBlock; ++t) {
            m_left[t] += left[t] * gain;
            m_right[t] += right[t] * gain;
            roomLeft[t] += left[t] * room;
            roomRight[t] += right[t] * room;
        }
    }
    m_reverb.render(roomLeft, roomRight, m_left, m_right);

    // Loudness follows the square of the slider, closer to how it is heard.
    const float from = m_volumeNow * m_volumeNow * 1.25f;
    m_volumeNow += (m_volume - m_volumeNow) * .03f;
    const float to = m_volumeNow * m_volumeNow * 1.25f;
    for (int t = 0; t < kBlock; ++t) {
        const float gain = from + (to - from) * t / kBlock;
        m_left[t] *= gain;
        m_right[t] *= gain;
    }
    m_limiter.render(m_left, m_right);

    bool tails = false;
    for (int tail : m_tail)
        tails |= tail > 0;
    m_resting.store(sounding == 0 && !tails && m_reverb.silent(), std::memory_order_relaxed);
}
