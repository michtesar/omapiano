#pragma once

#include <QHash>
#include <QObject>
#include <QString>

class QKeyEvent;

// Plays from the computer's keyboard. Keys count by where they are and not by
// what they type, so the two rows form a piano on any layout.
class ComputerKeyboard : public QObject {
    Q_OBJECT
    // Off while a dialog is open.
    Q_PROPERTY(bool listening READ listening WRITE setListening NOTIFY listeningChanged)

public:
    explicit ComputerKeyboard(QObject *parent = nullptr);

    bool listening() const { return m_listening; }
    void setListening(bool listening);

    bool eventFilter(QObject *watched, QEvent *event) override;

    // What each key types, by its number of semitones above the lowest one.
    // Starts as an American keyboard and learns from what is pressed.
    QHash<int, QString> letters() const;
    QStringList learned() const;
    void setLearned(const QStringList &letters);

signals:
    void pressed(int step, bool hard);
    void released(int step);
    void pedal(bool down);
    void digit(int number); // Ctrl and a key of the number row, 0 to 9
    void lettersChanged();
    void listeningChanged();

private:
    static int codeOf(const QKeyEvent *event);
    void letGo();

    bool m_listening = true;
    QHash<int, int> m_down; // key code to step
    QHash<int, QString> m_letters;
};
