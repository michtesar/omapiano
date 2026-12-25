#include "recorder.h"

#include <QtEndian>
#include <algorithm>
#include <chrono>
#include <cmath>

#include "dsp.h"

namespace {
constexpr int kFrameBytes = 6;
// A WAV file counts its bytes in 32 bits. That is four hours.
constexpr qint64 kLongest = 0xffffffffll - 4096;
}

Recorder::Recorder(QObject *parent) : QObject(parent), m_ring(kSize) {}

Recorder::~Recorder() { stop(); }

bool Recorder::start(const QString &path, QString *error) {
    stop();
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        *error = m_file.errorString();
        return false;
    }
    m_bytes = 0;
    m_lost = false;
    m_begin.store(m_end.load());
    header();
    m_recording = true;
    m_writer = std::thread([this] {
        while (m_recording.load()) {
            drain();
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        drain();
    });
    return true;
}

bool Recorder::stop() {
    if (!m_writer.joinable())
        return true;
    m_recording = false;
    m_writer.join();
    m_file.seek(0);
    header();
    const bool whole = m_file.flush() && m_file.error() == QFileDevice::NoError && !m_lost;
    m_file.close();
    return whole;
}

void Recorder::hear(const float *samples, int frames) {
    if (!m_recording.load(std::memory_order_relaxed))
        return;
    const uint32_t count = uint32_t(frames) * 2, end = m_end.load(std::memory_order_relaxed);
    if (kSize - (end - m_begin.load(std::memory_order_acquire)) < count) {
        m_lost = true;
        return;
    }
    for (uint32_t i = 0; i < count; ++i)
        m_ring[(end + i) & (kSize - 1)] = samples[i];
    m_end.store(end + count, std::memory_order_release);
}

void Recorder::drain() {
    const uint32_t begin = m_begin.load(std::memory_order_relaxed), end = m_end.load(std::memory_order_acquire);
    QByteArray bytes(qsizetype(end - begin) * 3, Qt::Uninitialized);
    char *out = bytes.data();
    for (uint32_t i = begin; i != end; ++i) {
        const int value = int(std::lrint(std::clamp(m_ring[i & (kSize - 1)], -1.f, 1.f) * 8388607.f));
        *out++ = char(value);
        *out++ = char(value >> 8);
        *out++ = char(value >> 16);
    }
    m_begin.store(end, std::memory_order_release);
    if (m_bytes + bytes.size() > kLongest || m_file.write(bytes) != bytes.size())
        m_lost = m_lost || !bytes.isEmpty();
    else
        m_bytes += bytes.size();
}

void Recorder::header() {
    QByteArray bytes;
    auto number = [&](auto value) {
        const auto little = qToLittleEndian(value);
        bytes.append(reinterpret_cast<const char *>(&little), sizeof little);
    };
    bytes += "RIFF";
    number(quint32(36 + m_bytes));
    bytes += "WAVEfmt ";
    number(quint32(16));
    number(quint16(1));
    number(quint16(2));
    number(quint32(dsp::kRate));
    number(quint32(dsp::kRate * kFrameBytes));
    number(quint16(kFrameBytes));
    number(quint16(24));
    bytes += "data";
    number(quint32(m_bytes));
    m_file.write(bytes);
}
