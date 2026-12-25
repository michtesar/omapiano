#pragma once

#include <QObject>
#include <QTimer>
#include <atomic>

class Engine;
class Recorder;
struct pw_thread_loop;
struct pw_stream;
struct pw_stream_events;
struct spa_source;

// Plays the engine through PipeWire. PipeWire's own realtime thread asks for
// sound 128 samples at a time; when nothing has sounded for a while the stream
// pauses, so an idle piano leaves the processor and the sound card asleep.
class AudioOutput : public QObject {
    Q_OBJECT

public:
    AudioOutput(Engine &engine, Recorder &recorder, QObject *parent = nullptr);
    ~AudioOutput() override;

    void start();
    // Called with every note. Costs one atomic read when awake.
    void wake();
    // For the MIDI thread, which has to leave the waking to this one's.
    bool paused() const { return m_paused.load(); }
    // In front the stream stays ready for a minute; behind other windows it
    // pauses soon after the last note has died away.
    void setInFront(bool inFront);

signals:
    // Empty once sound works again.
    void failed(const QString &reason);

private:
    static const pw_stream_events s_events;
    void process();
    void pause();
    void stop();
    void giveUp(const QString &reason);

    Engine &m_engine;
    Recorder &m_recorder;
    pw_thread_loop *m_loop = nullptr;
    pw_stream *m_stream = nullptr;
    spa_source *m_pause = nullptr;
    QTimer m_retry;
    std::atomic<bool> m_paused{false};
    std::atomic<int> m_patience;
    int m_idle = 0; // samples of silence, counted on the audio thread
};
