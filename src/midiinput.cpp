#include "midiinput.h"

#include <alsa/asoundlib.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <vector>

MidiInput::MidiInput(std::function<void(const Message &)> heard, QObject *parent)
    : QObject(parent), m_heard(std::move(heard)) {}

MidiInput::~MidiInput() {
    if (m_thread.joinable()) {
        const uint64_t one = 1;
        [[maybe_unused]] const auto written = ::write(m_stop, &one, sizeof one);
        m_thread.join();
    }
    if (m_stop >= 0)
        ::close(m_stop);
    if (m_sequencer)
        snd_seq_close(m_sequencer);
}

bool MidiInput::start() {
    if (snd_seq_open(&m_sequencer, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK) < 0) {
        m_sequencer = nullptr;
        return false;
    }
    snd_seq_set_client_name(m_sequencer, "Omapiano");
    m_port = snd_seq_create_simple_port(m_sequencer, "Piano", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_SYNTHESIZER);
    m_stop = eventfd(0, EFD_CLOEXEC);
    if (m_port < 0 || m_stop < 0)
        return false;
    // The system tells this port about every keyboard that comes or goes.
    snd_seq_connect_from(m_sequencer, m_port, SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE);
    connectAll();
    m_thread = std::thread([this] { listen(); });
    return true;
}

QString MidiInput::address() const {
    return m_sequencer ? QStringLiteral("%1:%2").arg(snd_seq_client_id(m_sequencer)).arg(m_port) : QString();
}

void MidiInput::connectAll() {
    snd_seq_client_info_t *client;
    snd_seq_port_info_t *port;
    snd_seq_client_info_alloca(&client);
    snd_seq_port_info_alloca(&port);
    snd_seq_client_info_set_client(client, -1);
    while (snd_seq_query_next_client(m_sequencer, client) >= 0) {
        snd_seq_port_info_set_client(port, snd_seq_client_info_get_client(client));
        snd_seq_port_info_set_port(port, -1);
        while (snd_seq_query_next_port(m_sequencer, port) >= 0)
            connectPort(snd_seq_port_info_get_client(port), snd_seq_port_info_get_port(port));
    }
}

void MidiInput::connectPort(int client, int number) {
    if (client == SND_SEQ_CLIENT_SYSTEM || client == snd_seq_client_id(m_sequencer) || m_keyboards.contains({client, number}))
        return;
    snd_seq_port_info_t *port;
    snd_seq_port_info_alloca(&port);
    if (snd_seq_get_any_port_info(m_sequencer, client, number, port) < 0)
        return;
    constexpr unsigned readable = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
    // Hardware only: another program's port may well be playing back what
    // it hears from us, and anyone can still connect one by hand.
    if ((snd_seq_port_info_get_capability(port) & readable) != readable
        || !(snd_seq_port_info_get_type(port) & SND_SEQ_PORT_TYPE_HARDWARE))
        return;
    if (snd_seq_connect_from(m_sequencer, m_port, client, number) < 0)
        return;
    snd_seq_client_info_t *info;
    snd_seq_client_info_alloca(&info);
    const bool named = snd_seq_get_any_client_info(m_sequencer, client, info) >= 0;
    m_keyboards.insert({client, number}, QString::fromUtf8(named ? snd_seq_client_info_get_name(info)
                                                                 : snd_seq_port_info_get_name(port)));
    announce();
}

void MidiInput::announce() {
    QStringList names = m_keyboards.values();
    names.removeDuplicates();
    emit keyboardsChanged(names);
}

void MidiInput::listen() {
    std::vector<pollfd> waiting(size_t(snd_seq_poll_descriptors_count(m_sequencer, POLLIN)) + 1);
    snd_seq_poll_descriptors(m_sequencer, waiting.data(), unsigned(waiting.size() - 1), POLLIN);
    waiting.back() = {m_stop, POLLIN, 0};
    while (true) {
        if (::poll(waiting.data(), waiting.size(), -1) < 0 && errno != EINTR)
            return;
        if (waiting.back().revents)
            return;
        snd_seq_event_t *event = nullptr;
        while (snd_seq_event_input(m_sequencer, &event) >= 0 && event) {
            switch (event->type) {
            case SND_SEQ_EVENT_NOTEON:
                // Many keyboards say "note on, velocity zero" for a release.
                if (event->data.note.velocity > 0) {
                    m_heard({Message::NoteOn, event->data.note.note, event->data.note.velocity / 127.f});
                    break;
                }
                [[fallthrough]];
            case SND_SEQ_EVENT_NOTEOFF: m_heard({Message::NoteOff, event->data.note.note, 0}); break;
            case SND_SEQ_EVENT_CONTROLLER:
                if (event->data.control.param == MIDI_CTL_SUSTAIN)
                    m_heard({Message::Pedal, 0, event->data.control.value / 127.f});
                else if (event->data.control.param == MIDI_CTL_ALL_NOTES_OFF || event->data.control.param == MIDI_CTL_ALL_SOUNDS_OFF)
                    m_heard({Message::AllOff, 0, 0});
                break;
            case SND_SEQ_EVENT_PORT_START: connectPort(event->data.addr.client, event->data.addr.port); break;
            case SND_SEQ_EVENT_PORT_EXIT:
                if (m_keyboards.remove({event->data.addr.client, event->data.addr.port})) {
                    // Its keys can't come up any more.
                    m_heard({Message::AllOff, 0, 0});
                    announce();
                }
                break;
            default: break;
            }
        }
    }
}
