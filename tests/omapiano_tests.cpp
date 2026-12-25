#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "chord.h"
#include "theme.h"
#include "touchsurface.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class OmapianoTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        qmlRegisterType<TouchSurface>("Omapiano", 1, 0, "TouchSurface");
        qmlRegisterUncreatableType<KeysModel>("Omapiano", 1, 0, "KeysModel", {});
    }

    void chordsAreNamed_data() {
        QTest::addColumn<QList<int>>("notes");
        QTest::addColumn<int>("root");
        QTest::addColumn<QString>("quality");
        QTest::addColumn<int>("bass");
        QTest::newRow("C") << QList<int>{60, 64, 67} << 0 << "" << -1;
        QTest::newRow("C/E") << QList<int>{52, 60, 67} << 0 << "" << 4;
        QTest::newRow("Am") << QList<int>{57, 60, 64, 69} << 9 << "m" << -1;
        QTest::newRow("Am7, not C6/A") << QList<int>{45, 60, 64, 67} << 9 << "m7" << -1;
        QTest::newRow("C6, not Am7/C") << QList<int>{48, 64, 67, 69} << 0 << "6" << -1;
        QTest::newRow("G7 without its fifth") << QList<int>{43, 59, 65} << 7 << "7" << -1;
        QTest::newRow("Dsus4") << QList<int>{50, 55, 57} << 2 << "sus4" << -1;
        QTest::newRow("Fmaj7") << QList<int>{53, 57, 60, 64} << 5 << "maj7" << -1;
        QTest::newRow("Bdim7") << QList<int>{59, 62, 65, 68} << 11 << "dim7" << -1;
        QTest::newRow("a fifth") << QList<int>{48, 55} << 0 << "5" << -1;
        QTest::newRow("a second") << QList<int>{60, 62} << -1 << "" << -1;
        QTest::newRow("a cluster") << QList<int>{60, 61, 62, 63} << -1 << "" << -1;
        QTest::newRow("nothing") << QList<int>{} << -1 << "" << -1;
    }
    void chordsAreNamed() {
        QFETCH(QList<int>, notes);
        const Chord chord = Chord::name(notes);
        QTEST(chord.root, "root");
        QTEST(chord.quality, "quality");
        QTEST(chord.bass, "bass");
    }

    void everyKeyCanBeTouched() {
        // The middle of the free part of each key is that key, at every width.
        KeysModel keys;
        const QList<QPair<int, int>> views{{21, 108}, {36, 84}, {48, 72}};
        for (const auto &[low, high] : views) {
            keys.setView(low, high);
            for (int note = low; note <= high; ++note)
                QCOMPARE(keys.noteAt(keys.left(note) + keys.breadth(note) / 2, KeysModel::isBlack(note) ? .3 : .9), note);
            QCOMPARE(keys.left(low), 0.);
            QVERIFY(qAbs(keys.left(high) + keys.breadth(high) - 1) < 1e-9);
        }
        QCOMPARE(keys.noteAt(-.01, .5), -1);
        QCOMPARE(keys.noteAt(1.01, .5), -1);
    }

    void settingsAreRemembered() {
        QTemporaryDir dir;
        Engine engine;
        Recorder recorder;
        {
            Backend backend(engine, recorder, dir.filePath("s.conf"), dir.path());
            backend.setInstrument(7);
            backend.setOctave(99);
            backend.setSpan(7);
            backend.setVolume(.25);
            backend.setLetters(true);
        }
        Backend backend(engine, recorder, dir.filePath("s.conf"), dir.path());
        QCOMPARE(backend.instrument(), 7);
        QCOMPARE(backend.octave(), Backend::kHighestOctave);
        QCOMPARE(backend.span(), 7);
        QCOMPARE(backend.keys()->lowest(), 21);
        QCOMPARE(backend.keys()->highest(), 108);
        QCOMPARE(backend.volume(), .25);
        QVERIFY(backend.letters());
    }

    void brokenSettingsAreIgnored() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("s.conf"), "[General]\ninstrument=-3\noctave=x\nvolume=9\nlayout=a, b\n[keys]\noctaves=400\n"));
        Engine engine;
        Recorder recorder;
        Backend backend(engine, recorder, dir.filePath("s.conf"), dir.path());
        QCOMPARE(backend.instrument(), 0);
        QCOMPARE(backend.octave(), Backend::kLowestOctave);
        QCOMPARE(backend.span(), Backend::kWidest);
        QCOMPARE(backend.volume(), 1.);
        QCOMPARE(backend.typing()->letters().value(0), QString("Z"));
    }

    void theViewKeepsTheTypedNotes() {
        QTemporaryDir dir;
        Engine engine;
        Recorder recorder;
        Backend backend(engine, recorder, dir.filePath("s.conf"), dir.path());
        for (int span = 3; span <= 7; ++span)
            for (int octave = Backend::kLowestOctave; octave <= Backend::kHighestOctave; ++octave) {
                backend.setSpan(span);
                backend.setOctave(octave);
                const int base = 12 * (octave + 1);
                QVERIFY(backend.keys()->lowest() <= base);
                QVERIFY(backend.keys()->highest() >= base + 24);
                QVERIFY(!KeysModel::isBlack(backend.keys()->lowest()) && !KeysModel::isBlack(backend.keys()->highest()));
            }
    }

    void twoFingersHoldOneKey() {
        QTemporaryDir dir;
        Engine engine;
        Recorder recorder;
        Backend backend(engine, recorder, dir.filePath("s.conf"), dir.path());
        backend.press(60, .7);
        backend.press(60, .7);
        backend.release(60);
        QVERIFY(backend.keys()->isDown(60));
        backend.release(60);
        QVERIFY(!backend.keys()->isDown(60));
        backend.release(60); // one too many does no harm
        backend.press(60, .7);
        QVERIFY(backend.keys()->isDown(60));
        backend.silence();
        QVERIFY(!backend.keys()->isDown(60));
    }

    void recordingMakesAWavFile() {
        QTemporaryDir dir;
        Recorder recorder;
        QString error;
        const QString path = dir.filePath("take.wav");
        QVERIFY2(recorder.start(path, &error), qPrintable(error));
        std::vector<float> sound(2 * 480);
        for (size_t i = 0; i < sound.size(); ++i)
            sound[i] = i % 2 ? -.5f : 2.f; // the left is too loud, so it is held at full scale
        for (int i = 0; i < 300; ++i) { // more than the ring holds at once
            recorder.hear(sound.data(), 480);
            if (i % 100 == 99)
                QTest::qWait(250);
        }
        QVERIFY(recorder.stop());
        recorder.hear(sound.data(), 480); // after the end

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray wav = file.readAll();
        QCOMPARE(wav.size(), 44 + 300 * 480 * 6);
        QVERIFY(wav.startsWith("RIFF") && wav.mid(8, 8) == "WAVEfmt ");
        QCOMPARE(qFromLittleEndian<quint32>(wav.constData() + 40), quint32(300 * 480 * 6));
        QCOMPARE(qFromLittleEndian<quint32>(wav.constData() + 24), 48000u);
        QCOMPARE(wav.mid(44, 6), QByteArray::fromHex("ffff7f0000c0"));
        QVERIFY(!recorder.start(path, &error)); // never over another take
        QVERIFY(!error.isEmpty());
    }

    void notesFollowTheLanguage() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "cs\n"));
        Translator translator(dir.path() + "/language", QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath());
        QCoreApplication::installTranslator(&translator);
        Engine engine;
        Recorder recorder;
        Backend backend(engine, recorder, dir.filePath("s.conf"), dir.path());
        QCOMPARE(backend.noteName(59), QString("H"));
        QCOMPARE(backend.noteName(58), QString("B"));
        QCoreApplication::removeTranslator(&translator);
        QCOMPARE(backend.noteName(59), QString("B"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowPlays() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Engine sound;
        Recorder recorder;
        Backend backend(sound, recorder, dir.filePath("s.conf"), dir.filePath("music"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->installEventFilter(backend.typing());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        KeysModel &keys = *backend.keys();

        // The lower row starts at C4 and the upper one an octave above it.
        QTest::keyPress(window, Qt::Key_Z);
        QTest::keyPress(window, Qt::Key_E);
        QTest::keyPress(window, Qt::Key_T);
        QCOMPARE(keys.held(), (QList<int>{60, 76, 79}));
        auto *chord = item(window->contentItem(), "chord");
        QVERIFY(chord);
        QCOMPARE(chord->property("text").toString(), QString("C"));
        // Moving an octave lets go of the note that was started, not another.
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(backend.octave(), 5);
        QTest::keyRelease(window, Qt::Key_Z);
        QTest::keyRelease(window, Qt::Key_E);
        QTest::keyRelease(window, Qt::Key_T);
        QVERIFY(keys.held().isEmpty());
        QTest::keyClick(window, Qt::Key_Down);

        QTest::keyPress(window, Qt::Key_Space);
        QVERIFY(backend.pedal());
        QTest::keyRelease(window, Qt::Key_Space);
        QVERIFY(!backend.pedal());

        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(backend.instrument(), 1);
        QTest::keyClick(window, Qt::Key_Left);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(backend.instrument(), 9);

        // The mouse plays, and slides from one key to the next.
        auto *surface = item(window->contentItem(), "surface");
        QVERIFY(surface);
        auto over = [&](int note) {
            return surface->mapToScene({(keys.left(note) + keys.breadth(note) / 2) * surface->width(), surface->height() * .9}).toPoint();
        };
        QTest::mousePress(window, Qt::LeftButton, {}, over(60));
        QCOMPARE(keys.held(), QList<int>{60});
        QTest::mouseMove(window, over(62));
        QTRY_COMPARE(keys.held(), QList<int>{62});
        QTest::mouseRelease(window, Qt::LeftButton, {}, over(62));
        QVERIFY(keys.held().isEmpty());

        // Three fingers play three notes, and each lifts only its own.
        std::unique_ptr<QPointingDevice> screen(QTest::createTouchDevice());
        QTest::touchEvent(window, screen.get()).press(1, over(60)).press(2, over(64)).press(3, over(67));
        QTRY_COMPARE(keys.held(), (QList<int>{60, 64, 67}));
        QTest::touchEvent(window, screen.get()).stationary(1).release(2, over(64)).move(3, over(69));
        QTRY_COMPARE(keys.held(), (QList<int>{60, 69}));
        QTest::touchEvent(window, screen.get()).release(1, over(60)).release(3, over(69));
        QTRY_VERIFY(keys.held().isEmpty());

        // Buttons answer a finger too.
        auto *pedal = item(window->contentItem(), "pedal");
        QVERIFY(pedal);
        const QPoint middle = pedal->mapToScene({pedal->width() / 2, pedal->height() / 2}).toPoint();
        QTest::touchEvent(window, screen.get()).press(4, middle);
        QTest::touchEvent(window, screen.get()).release(4, middle);
        QTRY_VERIFY(backend.pedal());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!backend.pedal());
        auto *more = item(window->contentItem(), "moreKeys");
        QVERIFY(more);
        const QPoint there = more->mapToScene({more->width() / 2, more->height() / 2}).toPoint();
        QTest::touchEvent(window, screen.get()).press(5, there);
        QTest::touchEvent(window, screen.get()).release(5, there);
        QTRY_COMPARE(backend.span(), 3);

        // With the shortcuts open the letters don't play.
        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyPress(window, Qt::Key_Z);
        QVERIFY(keys.held().isEmpty());
        QTest::keyRelease(window, Qt::Key_Z);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_R, Qt::ControlModifier);
        QVERIFY(backend.recording());
        QTest::keyClick(window, Qt::Key_R, Qt::ControlModifier);
        QVERIFY(!backend.recording());
        QCOMPARE(QDir(dir.filePath("music")).entryList({"*.wav"}).size(), 1);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(OmapianoTests)
#include "omapiano_tests.moc"
