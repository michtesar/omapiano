#include "backend.h"

#include <QDateTime>
#include <QDir>
#include <algorithm>

#include "chord.h"

Backend::Backend(Engine &engine, Recorder &recorder, const QString &settingsFile, const QString &musicFolder, QObject *parent)
    : QObject(parent), m_engine(engine), m_recorder(recorder), m_settings(settingsFile, QSettings::IniFormat),
      m_musicFolder(musicFolder) {
    m_instrument = std::clamp(m_settings.value("instrument", 0).toInt(), 0, kInstruments - 1);
    m_octave = std::clamp(m_settings.value("octave", 4).toInt(), kLowestOctave, kHighestOctave);
    m_span = std::clamp(m_settings.value("keys/octaves", 2).toInt(), kNarrowest, kWidest);
    m_volume = std::clamp(m_settings.value("volume", .8).toDouble(), 0., 1.);
    m_room = std::clamp(m_settings.value("room", .5).toDouble(), 0., 1.);
    m_showLetters = m_settings.value("keys/letters", false).toBool();
    m_typing.setLearned(m_settings.value("layout").toStringList());
    post(SoundEvent::Select, 0, m_instrument);
    post(SoundEvent::Volume, 0, m_volume);
    post(SoundEvent::Room, 0, m_room);
    updateView();

    // Dragging a slider changes it a hundred times; write it down once.
    m_saveSoon.setSingleShot(true);
    m_saveSoon.setInterval(1000);
    connect(&m_saveSoon, &QTimer::timeout, this, &Backend::save);
    m_second.setInterval(1000);
    connect(&m_second, &QTimer::timeout, this, &Backend::recordedSecondsChanged);

    connect(&m_typing, &ComputerKeyboard::pressed, this, [this](int step, bool hard) {
        const int note = base() + step;
        m_typed.insert(step, note);
        press(note, hard ? .97 : .68);
    });
    connect(&m_typing, &ComputerKeyboard::released, this, [this](int step) {
        if (m_typed.contains(step))
            release(m_typed.take(step));
    });
    connect(&m_typing, &ComputerKeyboard::pedal, this, &Backend::setPedal);
    connect(&m_typing, &ComputerKeyboard::digit, this, [this](int digit) { setInstrument((digit + 9) % 10); });
    connect(&m_typing, &ComputerKeyboard::lettersChanged, this, [this] {
        updateLetters();
        m_saveSoon.start();
    });
}

Backend::~Backend() {
    if (m_saveSoon.isActive())
        save();
}

void Backend::save() {
    m_settings.setValue("instrument", m_instrument);
    m_settings.setValue("octave", m_octave);
    m_settings.setValue("keys/octaves", m_span);
    m_settings.setValue("volume", m_volume);
    m_settings.setValue("room", m_room);
    m_settings.setValue("keys/letters", m_showLetters);
    m_settings.setValue("layout", m_typing.learned());
}

void Backend::post(SoundEvent::Type type, int note, double value) {
    m_engine.post(Engine::Window, {type, uint8_t(note), float(value)});
}

void Backend::setInstrument(int instrument) {
    instrument = std::clamp(instrument, 0, kInstruments - 1);
    if (instrument == m_instrument)
        return;
    m_instrument = instrument;
    post(SoundEvent::Select, 0, instrument);
    m_saveSoon.start();
    emit instrumentChanged();
}

void Backend::setOctave(int octave) {
    octave = std::clamp(octave, kLowestOctave, kHighestOctave);
    if (octave == m_octave)
        return;
    m_octave = octave;
    updateView();
    m_saveSoon.start();
}

void Backend::setSpan(int span) {
    span = std::clamp(span, kNarrowest, kWidest);
    if (span == m_span)
        return;
    m_span = span;
    updateView();
    m_saveSoon.start();
}

// Keeps the notes under the computer's keys near the middle of the view.
void Backend::updateView() {
    if (m_span == kWidest) {
        m_keys.setView(kLowestNote, kHighestNote);
    } else {
        const int octaves = m_span <= 3 ? 0 : m_span == 6 ? 2 : 1;
        const int lowest = std::clamp(base() - 12 * octaves, 24, kHighestNote - 12 * m_span);
        m_keys.setView(lowest, lowest + 12 * m_span);
    }
    updateLetters();
    emit viewChanged();
}

void Backend::updateLetters() {
    std::array<QString, 128> letters;
    if (m_showLetters) {
        const auto byStep = m_typing.letters();
        for (auto it = byStep.begin(); it != byStep.end(); ++it)
            if (const int note = base() + it.key(); note < 128)
                letters[size_t(note)] = it.value();
    }
    m_keys.setLetters(letters);
}

void Backend::setLetters(bool show) {
    if (show == m_showLetters)
        return;
    m_showLetters = show;
    updateLetters();
    m_saveSoon.start();
    emit lettersChanged();
}

void Backend::setPedal(bool down) {
    if (down == m_pedal)
        return;
    m_pedal = down;
    post(SoundEvent::Pedal, 0, down);
    emit pedalChanged();
}

void Backend::setVolume(double volume) {
    volume = std::clamp(volume, 0., 1.);
    if (qFuzzyCompare(volume + 1, m_volume + 1))
        return;
    m_volume = volume;
    post(SoundEvent::Volume, 0, volume);
    m_saveSoon.start();
    emit volumeChanged();
}

void Backend::setRoom(double room) {
    room = std::clamp(room, 0., 1.);
    if (qFuzzyCompare(room + 1, m_room + 1))
        return;
    m_room = room;
    post(SoundEvent::Room, 0, room);
    m_saveSoon.start();
    emit roomChanged();
}

void Backend::press(int note, double velocity) {
    if (note < kLowestNote || note > kHighestNote)
        return;
    post(SoundEvent::NoteOn, note, velocity);
    emit waking();
    keyDown(note);
}

void Backend::release(int note) {
    if (note < kLowestNote || note > kHighestNote || m_held[size_t(note)] == 0)
        return;
    // Two fingers on one key: it comes up with the second.
    if (m_held[size_t(note)] == 1)
        post(SoundEvent::NoteOff, note);
    keyUp(note);
}

void Backend::keyDown(int note) {
    if (m_held[size_t(note)]++)
        emit released(note);
    m_keys.setDown(note, true);
    emit pressed(note);
    updateChord();
}

void Backend::keyUp(int note) {
    if (--m_held[size_t(note)])
        return;
    m_keys.setDown(note, false);
    emit released(note);
    updateChord();
}

void Backend::silence() {
    post(SoundEvent::Silence);
    m_typed.clear();
    for (int note = kLowestNote; note <= kHighestNote; ++note)
        if (m_held[size_t(note)]) {
            m_held[size_t(note)] = 1;
            keyUp(note);
        }
    setPedal(false);
}

void Backend::show(const MidiInput::Message &message) {
    using Message = MidiInput::Message;
    switch (message.type) {
    case Message::NoteOn:
        if (message.note >= kLowestNote && message.note <= kHighestNote)
            keyDown(message.note);
        break;
    case Message::NoteOff:
        if (message.note >= kLowestNote && message.note <= kHighestNote && m_held[size_t(message.note)])
            keyUp(message.note);
        break;
    case Message::Pedal:
        if (const bool down = message.value >= .5f; down != m_pedal) {
            m_pedal = down;
            emit pedalChanged();
        }
        break;
    case Message::AllOff: silence(); break;
    }
}

QString Backend::noteName(int note) const {
    switch (((note % 12) + 12) % 12) {
    case 0: return tr("C");
    case 1: return tr("C♯");
    case 2: return tr("D");
    case 3: return tr("E♭");
    case 4: return tr("E");
    case 5: return tr("F");
    case 6: return tr("F♯");
    case 7: return tr("G");
    case 8: return tr("A♭");
    case 9: return tr("A");
    case 10: return tr("B♭");
    default: return tr("B");
    }
}

void Backend::updateChord() {
    const QList<int> held = m_keys.held();
    const Chord chord = Chord::name(held);
    QString root, quality, bass;
    if (chord.valid()) {
        root = noteName(chord.root);
        quality = chord.quality;
        bass = chord.bass >= 0 ? noteName(chord.bass) : QString();
    } else if (held.size() == 1) {
        root = noteName(held.first());
    }
    if (root == m_chordRoot && quality == m_chordQuality && bass == m_chordBass)
        return;
    m_chordRoot = root;
    m_chordQuality = quality;
    m_chordBass = bass;
    emit chordChanged();
}

void Backend::toggleRecording() {
    if (recording()) {
        const bool whole = m_recorder.stop();
        m_second.stop();
        const QString file = QDir(m_musicFolder).dirName() + '/' + QFileInfo(m_recordingPath).fileName();
        emit notice(whole ? tr("Saved %1").arg(file) : tr("Part of %1 couldn't be written").arg(file));
    } else {
        QString error;
        const QString name = QDateTime::currentDateTime().toString("yyyy-MM-dd HH.mm.ss") + ".wav";
        if (!QDir().mkpath(m_musicFolder)) {
            emit notice(tr("Can't write to %1").arg(m_musicFolder));
            return;
        }
        m_recordingPath = QDir(m_musicFolder).filePath(name);
        if (!m_recorder.start(m_recordingPath, &error)) {
            emit notice(tr("Can't record: %1").arg(error));
            return;
        }
        m_recordingSince.start();
        m_second.start();
        emit waking();
    }
    emit recordingChanged();
    emit recordedSecondsChanged();
}

void Backend::setKeyboards(const QStringList &names) {
    if (names == m_keyboards)
        return;
    m_keyboards = names;
    emit keyboardsChanged();
}

void Backend::setSoundError(const QString &error) {
    if (error == m_soundError)
        return;
    m_soundError = error;
    emit soundErrorChanged();
}

void Backend::setSounds(const Engine::Loaded &loaded) {
    m_sounds = loaded.grand ? (loaded.others ? All : OnlyGrand) : loaded.others ? NoGrand : None;
    emit soundsChanged();
}

void Backend::retranslate() {
    m_chordRoot.clear();
    updateChord();
}
