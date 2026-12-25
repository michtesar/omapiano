#include <QtTest>
#include <cmath>
#include <vector>

#include "engine.h"

namespace {

class Player {
public:
    explicit Player(Instrument instrument) {
        post(SoundEvent::Select, 0, float(instrument));
        post(SoundEvent::Room, 0, 0); // dry, to measure the instrument and not the hall
        play(.4);
    }
    void post(SoundEvent::Type type, int note = 0, float value = 0) { engine.post(Engine::Window, {type, uint8_t(note), value}); }
    std::vector<float> play(double seconds) {
        std::vector<float> sound(size_t(seconds * dsp::kRate) * 2);
        // An uneven block, as sound servers sometimes ask for.
        for (size_t at = 0; at < sound.size(); at += 2 * 111)
            engine.render(sound.data() + at, int(std::min<size_t>(111, (sound.size() - at) / 2)));
        return sound;
    }
    Engine engine;
};

double loudness(const std::vector<float> &sound) {
    double sum = 0;
    for (float x : sound)
        sum += double(x) * x;
    return std::sqrt(sum / double(sound.size()));
}

float peak(const std::vector<float> &sound) {
    float most = 0;
    for (float x : sound) {
        if (!std::isfinite(x))
            return INFINITY;
        most = std::max(most, std::abs(x));
    }
    return most;
}

// How strongly one frequency is present, with a window to keep others out.
double strength(const std::vector<float> &sound, double frequency) {
    double re = 0, im = 0;
    const size_t frames = sound.size() / 2;
    for (size_t i = 0; i < frames; ++i) {
        const double window = .5 - .5 * std::cos(2 * M_PI * double(i) / double(frames));
        const double angle = 2 * M_PI * frequency * double(i) / dsp::kRate;
        const double x = window * (sound[2 * i] + sound[2 * i + 1]);
        re += x * std::cos(angle);
        im += x * std::sin(angle);
    }
    return std::hypot(re, im);
}

} // namespace

class EngineTests : public QObject {
    Q_OBJECT

private slots:
    void everyInstrument_data() {
        QTest::addColumn<int>("which");
        static const char *names[] = {"piano", "electric piano", "organ", "guitar", "harp", "bass", "strings", "brass", "flute", "vibraphone"};
        for (int i = 0; i < kInstruments; ++i)
            QTest::newRow(names[i]) << i;
    }

    void everyInstrument() {
        QFETCH(int, which);
        const auto instrument = Instrument(which);
        Player player(instrument);
        QVERIFY(player.engine.resting());
        for (int note = kLowestNote; note <= kHighestNote; note += 3) {
            player.post(SoundEvent::NoteOn, note, .8f);
            const auto sound = player.play(.25);
            QVERIFY2(loudness(sound) > .002, qPrintable(QString("note %1 is silent").arg(note)));
            QVERIFY2(peak(sound) <= .85f, qPrintable(QString("note %1 is too loud").arg(note)));
            player.post(SoundEvent::NoteOff, note);
        }
        // Everything dies away by itself once the keys are up. The top strings
        // of a piano and those of a harp take the longest.
        player.play(4);
        QCOMPARE(player.engine.voices(), 0);
        QVERIFY(player.engine.resting());
        QCOMPARE(peak(player.play(.1)), 0.f);
    }

    void everyInstrumentIsInTune_data() { everyInstrument_data(); }
    void everyInstrumentIsInTune() {
        QFETCH(int, which);
        Player player{Instrument(which)};
        for (int note : {45, 57, 69, 81}) {
            player.post(SoundEvent::NoteOn, note, .7f);
            player.play(.3);
            const auto sound = player.play(.9);
            player.post(SoundEvent::NoteOff, note);
            player.play(1.5);
            // Look a third of a semitone to either side for the peak.
            double best = 0, bestCents = 0;
            for (double cents = -36; cents <= 36; cents += 2) {
                const double s = strength(sound, dsp::noteFrequency(note) * std::exp2(cents / 1200));
                if (s > best) {
                    best = s;
                    bestCents = cents;
                }
            }
            // Vibrato and a section's spread smear the sustained ones.
            const double allowed = which == int(Instrument::Strings) || which == int(Instrument::Organ) ? 12 : 8;
            QVERIFY2(std::abs(bestCents) <= allowed, qPrintable(QString("note %1 is %2 cents off").arg(note).arg(bestCents)));
        }
    }

    void playingHarderIsLouder() {
        for (Instrument instrument : {Instrument::Piano, Instrument::ElectricPiano, Instrument::Guitar, Instrument::Harp, Instrument::Bass,
                                      Instrument::Strings, Instrument::Brass, Instrument::Flute, Instrument::Vibraphone}) {
            double before = 0;
            for (float velocity : {.2f, .5f, .9f}) {
                Player player(instrument);
                player.post(SoundEvent::NoteOn, 60, velocity);
                const double now = loudness(player.play(.5));
                QVERIFY(now > before * 1.15);
                before = now;
            }
        }
    }

    void thePedalHoldsNotes() {
        Player player(Instrument::Piano);
        player.post(SoundEvent::Pedal, 0, 1);
        player.post(SoundEvent::NoteOn, 48, .8f);
        player.play(.2);
        player.post(SoundEvent::NoteOff, 48);
        player.play(.8);
        const double held = loudness(player.play(.2));
        player.post(SoundEvent::Pedal, 0, 0);
        player.play(.8);
        QVERIFY(loudness(player.play(.2)) < held / 30);
    }

    void aStormOfNotesStaysWithinBounds() {
        for (int which = 0; which < kInstruments; ++which) {
            Player player{Instrument(which)};
            player.post(SoundEvent::Volume, 0, 1);
            player.post(SoundEvent::Pedal, 0, 1);
            for (int round = 0; round < 6; ++round) {
                for (int note = kLowestNote; note <= kHighestNote; ++note)
                    player.post(SoundEvent::NoteOn, note, 1);
                QVERIFY(peak(player.play(.05)) <= .85f);
                QVERIFY(player.engine.voices() <= 64);
            }
            player.post(SoundEvent::Silence);
            player.play(.02);
            QCOMPARE(player.engine.voices(), 0);
        }
    }

    void changingInstrumentLetsNotesFinish() {
        Player player(Instrument::Strings);
        player.post(SoundEvent::NoteOn, 60, .7f);
        player.play(.5);
        player.post(SoundEvent::Select, 0, float(Instrument::Piano));
        QVERIFY(loudness(player.play(.3)) > .01);
        player.post(SoundEvent::NoteOff, 60);
        player.play(3);
        QVERIFY(player.engine.resting());
    }

    void strangeNotesAreIgnored() {
        Player player(Instrument::Piano);
        for (int note : {0, 20, 109, 127, 255})
            player.post(SoundEvent::NoteOn, note, .8f);
        player.play(.1);
        QCOMPARE(player.engine.voices(), 0);
    }
};

QTEST_APPLESS_MAIN(EngineTests)
#include "engine_tests.moc"
