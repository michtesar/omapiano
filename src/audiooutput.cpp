#include "audiooutput.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <algorithm>

#include "engine.h"
#include "recorder.h"

namespace {
constexpr int kPatient = 60 * dsp::kRate, kImpatient = 5 * dsp::kRate;
}

const pw_stream_events AudioOutput::s_events = [] {
    pw_stream_events events = {};
    events.version = PW_VERSION_STREAM_EVENTS;
    events.process = [](void *self) { static_cast<AudioOutput *>(self)->process(); };
    events.state_changed = [](void *data, pw_stream_state, pw_stream_state state, const char *error) {
        auto *self = static_cast<AudioOutput *>(data);
        if (state == PW_STREAM_STATE_ERROR || state == PW_STREAM_STATE_UNCONNECTED) {
            const QString reason = QString::fromUtf8(error ? error : "");
            QMetaObject::invokeMethod(self, [self, reason] { self->giveUp(reason); }, Qt::QueuedConnection);
        } else if (state == PW_STREAM_STATE_STREAMING) {
            QMetaObject::invokeMethod(self, [self] {
                self->m_retry.setInterval(1000);
                emit self->failed({});
            }, Qt::QueuedConnection);
        }
    };
    return events;
}();

AudioOutput::AudioOutput(Engine &engine, Recorder &recorder, QObject *parent)
    : QObject(parent), m_engine(engine), m_recorder(recorder), m_patience(kPatient) {
    pw_init(nullptr, nullptr);
    // PipeWire restarts now and then, after an update or a hiccup. Try again,
    // less often each time.
    m_retry.setSingleShot(true);
    m_retry.setInterval(1000);
    connect(&m_retry, &QTimer::timeout, this, [this] {
        m_retry.setInterval(std::min(m_retry.interval() * 2, 30000));
        start();
    });
}

AudioOutput::~AudioOutput() {
    stop();
    pw_deinit();
}

void AudioOutput::start() {
    stop();
    m_idle = 0;
    m_paused = false;
    m_loop = pw_thread_loop_new("omapiano", nullptr);
    if (!m_loop) {
        giveUp({});
        return;
    }
    pw_properties *properties = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE, "Music",
        PW_KEY_APP_NAME, "Omapiano", PW_KEY_APP_ICON_NAME, "omapiano", PW_KEY_NODE_NAME, "omapiano",
        PW_KEY_NODE_LATENCY, "128/48000", nullptr);

    pw_thread_loop_lock(m_loop);
    m_pause = pw_loop_add_event(pw_thread_loop_get_loop(m_loop),
                                [](void *self, uint64_t) { static_cast<AudioOutput *>(self)->pause(); }, this);
    m_stream = pw_stream_new_simple(pw_thread_loop_get_loop(m_loop), "Omapiano", properties, &s_events, this);

    uint8_t buffer[1024];
    spa_pod_builder builder = SPA_POD_BUILDER_INIT(buffer, sizeof buffer);
    spa_audio_info_raw info = {};
    info.format = SPA_AUDIO_FORMAT_F32;
    info.rate = dsp::kRate;
    info.channels = 2;
    info.position[0] = SPA_AUDIO_CHANNEL_FL;
    info.position[1] = SPA_AUDIO_CHANNEL_FR;
    const spa_pod *parameters[] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};
    const bool connected = m_stream
        && pw_stream_connect(m_stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                             pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS),
                             parameters, 1) >= 0
        && pw_thread_loop_start(m_loop) >= 0;
    pw_thread_loop_unlock(m_loop);
    if (!connected)
        giveUp({});
}

void AudioOutput::stop() {
    if (!m_loop)
        return;
    pw_thread_loop_stop(m_loop);
    if (m_pause)
        pw_loop_destroy_source(pw_thread_loop_get_loop(m_loop), m_pause);
    if (m_stream)
        pw_stream_destroy(m_stream);
    pw_thread_loop_destroy(m_loop);
    m_loop = nullptr;
    m_stream = nullptr;
    m_pause = nullptr;
}

void AudioOutput::giveUp(const QString &reason) {
    if (m_retry.isActive())
        return;
    stop();
    emit failed(reason.isEmpty() ? tr("PipeWire isn't answering") : reason);
    m_retry.start();
}

// On PipeWire's realtime thread: nothing here may wait.
void AudioOutput::process() {
    pw_buffer *buffer = pw_stream_dequeue_buffer(m_stream);
    if (!buffer)
        return;
    spa_data &data = buffer->buffer->datas[0];
    if (auto *out = static_cast<float *>(data.data)) {
        constexpr int stride = 2 * sizeof(float);
        int frames = int(data.maxsize / stride);
        if (buffer->requested)
            frames = std::min(frames, int(buffer->requested));
        m_engine.render(out, frames);
        m_recorder.hear(out, frames);
        data.chunk->offset = 0;
        data.chunk->stride = stride;
        data.chunk->size = uint32_t(frames * stride);

        m_idle = m_engine.resting() && !m_recorder.recording() ? m_idle + frames : 0;
        if (m_idle > m_patience.load(std::memory_order_relaxed)) {
            m_idle = 0;
            pw_loop_signal_event(pw_thread_loop_get_loop(m_loop), m_pause);
        }
    }
    pw_stream_queue_buffer(m_stream, buffer);
}

// On PipeWire's ordinary thread, which holds the loop's lock.
void AudioOutput::pause() {
    m_paused.store(true);
    // A note may have arrived while this was on its way. Its wake() saw a
    // stream still playing, so it is up to us to keep it so.
    if (!m_engine.resting()) {
        m_paused.store(false);
        return;
    }
    pw_stream_set_active(m_stream, false);
}

void AudioOutput::wake() {
    if (!m_paused.load() || !m_paused.exchange(false) || !m_loop)
        return;
    pw_thread_loop_lock(m_loop);
    pw_stream_set_active(m_stream, true);
    pw_thread_loop_unlock(m_loop);
}

void AudioOutput::setInFront(bool inFront) {
    m_patience.store(inFront ? kPatient : kImpatient);
    if (inFront)
        wake();
}
