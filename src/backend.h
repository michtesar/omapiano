#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QSettings>
#include <QStringList>
#include <QTimer>
#include <array>

#include "computerkeyboard.h"
#include "engine.h"
#include "keysmodel.h"
#include "midiinput.h"
#include "recorder.h"

// The piano as the window sees it: which keys are down, whoever pressed them,
// and every setting, which it also remembers for next time.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(KeysModel *keys READ keys CONSTANT)
    Q_PROPERTY(ComputerKeyboard *typing READ typing CONSTANT)
    Q_PROPERTY(int instrument READ instrument WRITE setInstrument NOTIFY instrumentChanged)
    Q_PROPERTY(bool rotary READ rotary NOTIFY instrumentChanged)
    Q_PROPERTY(int octave READ octave WRITE setOctave NOTIFY viewChanged)
    Q_PROPERTY(int span READ span WRITE setSpan NOTIFY viewChanged)
    Q_PROPERTY(bool pedal READ pedal WRITE setPedal NOTIFY pedalChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(double room READ room WRITE setRoom NOTIFY roomChanged)
    Q_PROPERTY(bool letters READ letters WRITE setLetters NOTIFY lettersChanged)
    Q_PROPERTY(QString chordRoot READ chordRoot NOTIFY chordChanged)
    Q_PROPERTY(QString chordQuality READ chordQuality NOTIFY chordChanged)
    Q_PROPERTY(QString chordBass READ chordBass NOTIFY chordChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(int recordedSeconds READ recordedSeconds NOTIFY recordedSecondsChanged)
    Q_PROPERTY(QString keyboards READ keyboards NOTIFY keyboardsChanged)
    Q_PROPERTY(QString soundError READ soundError NOTIFY soundErrorChanged)
    Q_PROPERTY(Sounds sounds READ sounds NOTIFY soundsChanged)

public:
    // What has been read from the disk so far.
    enum Sounds { Loading, All, NoGrand, OnlyGrand, None };
    Q_ENUM(Sounds)

    static constexpr int kLowestOctave = 1, kHighestOctave = 5;
    // In octaves. The widest shows all 88 keys.
    static constexpr int kNarrowest = 2, kWidest = 7;

    Backend(Engine &engine, Recorder &recorder, const QString &settingsFile, const QString &musicFolder,
            QObject *parent = nullptr);
    ~Backend() override;

    KeysModel *keys() { return &m_keys; }
    ComputerKeyboard *typing() { return &m_typing; }
    int instrument() const { return m_instrument; }
    void setInstrument(int instrument);
    bool rotary() const { return m_instrument == int(Instrument::Organ); }
    int octave() const { return m_octave; }
    void setOctave(int octave);
    int span() const { return m_span; }
    void setSpan(int span);
    bool pedal() const { return m_pedal; }
    void setPedal(bool down);
    double volume() const { return m_volume; }
    void setVolume(double volume);
    double room() const { return m_room; }
    void setRoom(double room);
    bool letters() const { return m_showLetters; }
    void setLetters(bool show);
    QString chordRoot() const { return m_chordRoot; }
    QString chordQuality() const { return m_chordQuality; }
    QString chordBass() const { return m_chordBass; }
    bool recording() const { return m_recorder.recording(); }
    int recordedSeconds() const { return recording() ? int(m_recordingSince.elapsed() / 1000) : 0; }
    QString keyboards() const { return m_keyboards.join(QStringLiteral(", ")); }
    QString soundError() const { return m_soundError; }

    Q_INVOKABLE void press(int note, double velocity);
    Q_INVOKABLE void release(int note);
    // Lets every key go and stops every sound.
    Q_INVOKABLE void silence();
    Q_INVOKABLE void toggleRecording();
    // In a language whose B is H, that is what this says.
    Q_INVOKABLE QString noteName(int note) const;

    // What a MIDI keyboard did. The engine has heard it already.
    void show(const MidiInput::Message &message);
    void setKeyboards(const QStringList &names);
    void setSoundError(const QString &error);
    Sounds sounds() const { return m_sounds; }
    void setSounds(const Engine::Loaded &loaded);
    void retranslate();

signals:
    void pressed(int note);
    void released(int note);
    // Something is about to sound.
    void waking();
    void notice(const QString &text);

    void instrumentChanged();
    void viewChanged();
    void pedalChanged();
    void volumeChanged();
    void roomChanged();
    void lettersChanged();
    void chordChanged();
    void recordingChanged();
    void recordedSecondsChanged();
    void keyboardsChanged();
    void soundErrorChanged();
    void soundsChanged();

private:
    int base() const { return 12 * (m_octave + 1); }
    void post(SoundEvent::Type type, int note = 0, double value = 0);
    void keyDown(int note);
    void keyUp(int note);
    void updateView();
    void updateLetters();
    void updateChord();
    void save();

    Engine &m_engine;
    Recorder &m_recorder;
    QSettings m_settings;
    QString m_musicFolder, m_recordingPath;
    QTimer m_saveSoon, m_second;
    QElapsedTimer m_recordingSince;

    KeysModel m_keys;
    ComputerKeyboard m_typing;
    QHash<int, int> m_typed; // step to the note it started, which outlives an octave change
    std::array<int, 128> m_held{};
    int m_instrument = 0, m_octave = 4, m_span = 2;
    Sounds m_sounds = Loading;
    bool m_pedal = false, m_showLetters = false;
    double m_volume = .8, m_room = .5;
    QString m_chordRoot, m_chordQuality, m_chordBass, m_soundError;
    QStringList m_keyboards;
};
