// omapiano: a piano, and nine other instruments, for touchscreens on Omarchy.

#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <cstdio>
#include <cstring>
#include <thread>

#include "audiooutput.h"
#include "backend.h"
#include "sounds.h"
#include "theme.h"
#include "touchsurface.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    // Answered before Qt looks for a display.
    if (argc > 1 && !std::strcmp(argv[1], "--version")) {
        std::puts("omapiano " OMAPIANO_VERSION);
        return 0;
    }
    if (argc > 1) {
        const bool asked = !std::strcmp(argv[1], "--help") || !std::strcmp(argv[1], "-h");
        std::fputs("usage: omapiano [--version] [--help]\n\nA piano for the desktop. Press F1 in the window for its keys.\n",
                   asked ? stdout : stderr);
        return asked ? 0 : 1;
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("omapiano");
    app.setApplicationVersion(OMAPIANO_VERSION);

    // Matches the window to omapiano.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("omapiano");
    app.setWindowIcon(QIcon::fromTheme("omapiano", QIcon(":/omapiano.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    qmlRegisterType<TouchSurface>("Omapiano", 1, 0, "TouchSurface");
    qmlRegisterUncreatableType<KeysModel>("Omapiano", 1, 0, "KeysModel", {});

    // Looking at the window offscreen is no reason to make a sound, or to
    // touch the user's settings.
    const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT");
    const bool looking = !shot.isEmpty();

    Theme theme;
    Engine sound;
    Recorder recorder;
    Backend backend(sound, recorder,
                    looking ? QString("/dev/null") : QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/omapiano/omapiano.conf",
                    QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + "/Omapiano");
    QObject::connect(&translator, &Translator::changed, &backend, &Backend::retranslate);

    AudioOutput output(sound, recorder);
    QObject::connect(&output, &AudioOutput::failed, &backend, &Backend::setSoundError);
    QObject::connect(&backend, &Backend::waking, &output, &AudioOutput::wake);

    // Notes from a MIDI keyboard reach the engine from the MIDI thread at once,
    // and the window whenever it next has time to draw them.
    MidiInput midi([&](const MidiInput::Message &message) {
        using Message = MidiInput::Message;
        static constexpr SoundEvent::Type types[] = {SoundEvent::NoteOn, SoundEvent::NoteOff, SoundEvent::Pedal, SoundEvent::Silence};
        sound.post(Engine::Midi, {types[message.type], uint8_t(message.note), message.value});
        QMetaObject::invokeMethod(&backend, [&backend, &output, message] {
            if (message.type == Message::NoteOn)
                output.wake();
            backend.show(message);
        }, Qt::QueuedConnection);
    });
    QObject::connect(&midi, &MidiInput::keyboardsChanged, &backend, &Backend::setKeyboards);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    engine.rootObjects().constFirst()->installEventFilter(backend.typing());

    // Half a second of reading, during which the window is already up.
    std::thread reading;
    if (looking) {
        backend.setSounds({true, true});
    } else {
        reading = std::thread([&sound, &backend] {
            const Engine::Loaded loaded = sound.load(sounds::grand(), sounds::others());
            QMetaObject::invokeMethod(&backend, [&backend, loaded] { backend.setSounds(loaded); }, Qt::QueuedConnection);
        });
        output.start();
        midi.start();
        QObject::connect(&app, &QGuiApplication::applicationStateChanged, &output, [&output](Qt::ApplicationState state) {
            output.setInFront(state == Qt::ApplicationActive);
        });
    }

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (looking) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        // OMAPIANO_LOOK_NOTES="48+64 50+65" plays those one after another, half a
        // second each, and keeps the last ones down for the picture.
        const QStringList chords = qEnvironmentVariable("OMAPIANO_LOOK_NOTES").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < chords.size(); ++i)
            QTimer::singleShot(1000 + keys.size() * 300 + i * 450, &app, [&backend, chords, i] {
                for (const QString &note : i ? chords[i - 1].split('+') : QStringList())
                    backend.release(note.toInt());
                for (const QString &note : chords[i].split('+'))
                    backend.press(note.toInt(), .7);
            });
        const int delay = int(chords.size()) * 450 + (qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : chords.isEmpty() ? 1500 : 200);
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    const int code = app.exec();
    if (reading.joinable())
        reading.join();
    return code;
}
