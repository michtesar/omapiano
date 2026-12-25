#pragma once

#include <QMap>
#include <QObject>
#include <QStringList>
#include <functional>
#include <thread>

typedef struct _snd_seq snd_seq_t;

// Listens to every MIDI keyboard on the machine through ALSA's sequencer, and
// to those plugged in later. Notes go straight to `heard` on this class's own
// thread, so the window can be busy without holding up the sound.
class MidiInput : public QObject {
    Q_OBJECT

public:
    struct Message {
        enum Type { NoteOn, NoteOff, Pedal, AllOff } type;
        int note;
        float value; // 0 to 1
    };

    explicit MidiInput(std::function<void(const Message &)> heard, QObject *parent = nullptr);
    ~MidiInput() override;

    bool start();
    // Where to send notes, as aconnect and aseqsend name it.
    QString address() const;

signals:
    // The names of the connected keyboards.
    void keyboardsChanged(const QStringList &names);

private:
    void listen();
    void connectAll();
    void connectPort(int client, int port);
    void announce();

    std::function<void(const Message &)> m_heard;
    snd_seq_t *m_sequencer = nullptr;
    int m_port = -1;
    int m_stop = -1; // an eventfd that ends listen()
    QMap<QPair<int, int>, QString> m_keyboards;
    std::thread m_thread;
};
