#pragma once

#include <QFile>
#include <QObject>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

// Keeps what is being played as a 24-bit WAV file. The audio thread only
// copies samples into a ring; a thread of its own takes them to the disk.
class Recorder : public QObject {
    Q_OBJECT

public:
    explicit Recorder(QObject *parent = nullptr);
    ~Recorder() override;

    bool recording() const { return m_recording.load(std::memory_order_relaxed); }
    bool start(const QString &path, QString *error);
    // Finishes the file. False if some of it could not be written.
    bool stop();

    // On the audio thread.
    void hear(const float *samples, int frames);

private:
    void drain();
    void header();

    static constexpr uint32_t kSize = 1u << 18; // 2.7 s
    std::vector<float> m_ring;
    std::atomic<uint32_t> m_begin{0}, m_end{0};
    std::atomic<bool> m_recording{false}, m_lost{false};
    std::thread m_writer;
    QFile m_file;
    qint64 m_bytes = 0;
};
