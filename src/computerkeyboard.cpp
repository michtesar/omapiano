#include "computerkeyboard.h"

#include <QKeyEvent>

namespace {

struct PianoKey {
    int code; // from linux/input-event-codes.h
    int step;
    char letter;
};

// Two manuals an octave apart: Z to / with its black keys above, and Q to ].
constexpr PianoKey kKeys[] = {
    {44, 0, 'Z'},  {31, 1, 'S'},  {45, 2, 'X'},  {32, 3, 'D'},  {46, 4, 'C'},  {47, 5, 'V'},  {34, 6, 'G'},  {48, 7, 'B'},
    {35, 8, 'H'},  {49, 9, 'N'},  {36, 10, 'J'}, {50, 11, 'M'}, {51, 12, ','}, {38, 13, 'L'}, {52, 14, '.'}, {39, 15, ';'},
    {53, 16, '/'},
    {16, 12, 'Q'}, {3, 13, '2'},  {17, 14, 'W'}, {4, 15, '3'},  {18, 16, 'E'}, {19, 17, 'R'}, {6, 18, '5'},  {20, 19, 'T'},
    {7, 20, '6'},  {21, 21, 'Y'}, {8, 22, '7'},  {22, 23, 'U'}, {23, 24, 'I'}, {10, 25, '9'}, {24, 26, 'O'}, {11, 27, '0'},
    {25, 28, 'P'}, {26, 29, '['}, {13, 30, '='}, {27, 31, ']'},
};
constexpr int kSpace = 57;

const PianoKey *find(int code) {
    for (const PianoKey &key : kKeys)
        if (key.code == code)
            return &key;
    return nullptr;
}

} // namespace

ComputerKeyboard::ComputerKeyboard(QObject *parent) : QObject(parent) {
    for (const PianoKey &key : kKeys)
        m_letters.insert(key.code, QString(QLatin1Char(key.letter)));
}

// Wayland and X11 both number keys eight above the kernel. Where there is no
// such number, as in a test, go by the American letter.
int ComputerKeyboard::codeOf(const QKeyEvent *event) {
    if (event->nativeScanCode() > 8)
        return int(event->nativeScanCode()) - 8;
    if (event->key() == Qt::Key_Space)
        return kSpace;
    for (const PianoKey &key : kKeys)
        if (event->key() == key.letter)
            return key.code;
    return -1;
}

void ComputerKeyboard::setListening(bool listening) {
    if (listening == m_listening)
        return;
    m_listening = listening;
    if (!listening)
        letGo();
    emit listeningChanged();
}

void ComputerKeyboard::letGo() {
    const auto down = std::exchange(m_down, {});
    for (auto it = down.begin(); it != down.end(); ++it)
        it.key() == kSpace ? emit pedal(false) : emit released(it.value());
}

bool ComputerKeyboard::eventFilter(QObject *watched, QEvent *event) {
    // Another window took the keyboard, and with it the news of keys coming up.
    if (event->type() == QEvent::FocusOut)
        letGo();
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease)
        return QObject::eventFilter(watched, event);

    auto *key = static_cast<QKeyEvent *>(event);
    const int code = codeOf(key);
    if (event->type() == QEvent::KeyRelease) {
        if (!m_down.contains(code))
            return false;
        if (key->isAutoRepeat())
            return true;
        const int step = m_down.take(code);
        code == kSpace ? emit pedal(false) : emit released(step);
        return true;
    }

    if (!m_listening)
        return false;
    if (key->modifiers() == Qt::ControlModifier) {
        if (code >= 2 && code <= 11 && !key->isAutoRepeat()) {
            emit digit(code == 11 ? 0 : code - 1);
            return true;
        }
        return false;
    }
    if (key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
        return false;
    const PianoKey *piano = find(code);
    if (!piano && code != kSpace)
        return false;
    if (key->isAutoRepeat() || m_down.contains(code))
        return true;
    m_down.insert(code, piano ? piano->step : -1);
    if (!piano) {
        emit pedal(true);
        return true;
    }
    if (key->modifiers() == Qt::NoModifier) {
        const QString typed = key->text().toUpper();
        if (typed.size() == 1 && typed[0].isPrint() && !typed[0].isSpace() && typed != m_letters.value(code)) {
            m_letters.insert(code, typed);
            emit lettersChanged();
        }
    }
    emit pressed(piano->step, key->modifiers() & Qt::ShiftModifier);
    return true;
}

QHash<int, QString> ComputerKeyboard::letters() const {
    QHash<int, QString> byStep;
    for (const PianoKey &key : kKeys) // the upper row comes last and wins where they meet
        byStep.insert(key.step, m_letters.value(key.code));
    return byStep;
}

QStringList ComputerKeyboard::learned() const {
    QStringList letters;
    for (const PianoKey &key : kKeys)
        letters << m_letters.value(key.code);
    return letters;
}

void ComputerKeyboard::setLearned(const QStringList &letters) {
    if (letters.size() != int(std::size(kKeys)))
        return;
    for (int i = 0; i < letters.size(); ++i)
        if (letters[i].size() == 1)
            m_letters.insert(kKeys[i].code, letters[i]);
    emit lettersChanged();
}
