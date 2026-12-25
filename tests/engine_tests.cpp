#include <QtTest>
#include <cmath>
#include <vector>

#include "engine.h"
#include "sounds.h"

namespace {

// Reading the recordings takes half a second, so all tests share one engine
// and each starts by emptying it.
class Player {
public:
    explicit Player(Instrument instrument) : engine(shared()) {
        post(SoundEvent::Silence);
        post(SoundEvent::Pedal, 0, 0);
        post(SoundEvent::Volume, 0, .8f);
        post(SoundEvent::Select, 0, float(instrument));
        post(SoundEvent::Room, 0, 0); // dry, to measure the instrument and not the hall
        for (int i = 0; i < 100 && (i < 4 || !engine.resting()); ++i)
            play(.1);
    }
    static Engine &shared() {
        static Engine engine;
        static const Engine::Loaded once = engine.load(sounds::grand(), sounds::others());
        loaded = once;
        return engine;
    }
    void post(SoundEvent::Type type, int note = 0, float value = 0) { engine.post(Engine::Window, {type, uint8_t(note), value}); }
    std::vector<float> play(double seconds) {
        std::vector<float> sound(size_t(seconds * dsp::kRate) * 2);
        // An uneven block, as sound servers sometimes ask for.
        for (size_t at = 0; at < sound.size(); at += 2 * 111)
            engine.render(sound.data() + at, int(std::min<size_t>(111, (sound.size() - at) / 2)));
        return sound;
    }
    Engine &engine;
    static inline Engine::Loaded loaded;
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
    void initTestCase() {
        QVERIFY2(Player(Instrument::Harp).loaded.others, "these tests play the recordings in soundfont-fluid");
    }

    void withoutRecordingsThereIsSilence() {
        Engine engine;
        const auto loaded = engine.load("/nowhere.sf2", "/dev/null");
        QVERIFY(!loaded.grand && !loaded.others);
        engine.post(Engine::Window, {SoundEvent::NoteOn, 60, .8f});
        engine.post(Engine::Window, {SoundEvent::NoteOff, 60, 0});
        std::vector<float> sound(9600);
        engine.render(sound.data(), 4800);
        QCOMPARE(peak(sound), 0.f);
    }

    void playingBeforeLoadingIsHarmless() {
        Engine engine;
        for (auto type : {SoundEvent::NoteOn, SoundEvent::Pedal, SoundEvent::NoteOff, SoundEvent::Silence})
            engine.post(Engine::Window, {type, 60, 1.f});
        std::vector<float> sound(960);
        engine.render(sound.data(), 480);
        QCOMPARE(peak(sound), 0.f);
    }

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
            QVERIFY2(loudness(sound) > .0004, qPrintable(QString("note %1 is silent").arg(note)));
            QVERIFY2(peak(sound) <= .85f, qPrintable(QString("note %1 is too loud").arg(note)));
            player.post(SoundEvent::NoteOff, note);
        }
        // Everything dies away by itself once the keys are up. The top strings
        // of a piano and those of a harp take the longest.
        player.play(12);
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
                const double s = strength(sound, (440 * std::exp2((note - 69) / 12.)) * std::exp2(cents / 1200));
                if (s > best) {
                    best = s;
                    bestCents = cents;
                }
            }
            // Real instruments aren't tuned to the cent, and vibrato smears them.
            const double allowed = 16;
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
                QVERIFY(player.engine.voices() <= 192);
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
        player.play(8);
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
