#include "midi_input.h"
#include <alsa/asoundlib.h>
#include <pthread.h>
#include <stdlib.h>
#include <poll.h>
#include <unistd.h>

struct MidiInput {
    snd_seq_t *seq;
    int port;
    pthread_t thread;
    volatile bool running;
    MidiEventCallback cb;
    void *user_data;
};

static void *midi_thread_func(void *arg) {
    MidiInput *m = (MidiInput *)arg;
    int npfd = snd_seq_poll_descriptors_count(m->seq, POLLIN);
    struct pollfd *pfd = calloc((size_t)npfd, sizeof(struct pollfd));
    snd_seq_poll_descriptors(m->seq, pfd, (unsigned int)npfd, POLLIN);

    while (m->running) {
        if (poll(pfd, (nfds_t)npfd, 100) > 0) {
            snd_seq_event_t *ev = NULL;
            while (snd_seq_event_input(m->seq, &ev) >= 0 && ev) {
                if (ev->type == SND_SEQ_EVENT_PGMCHANGE && m->cb) {
                    m->cb(0, ev->data.control.channel, ev->data.control.value, 0, m->user_data);
                } else if (ev->type == SND_SEQ_EVENT_CONTROLLER && m->cb) {
                    m->cb(1, ev->data.control.channel, (int)ev->data.control.param, ev->data.control.value, m->user_data);
                }
                snd_seq_free_event(ev);
            }
        }
    }
    free(pfd);
    return NULL;
}

MidiInput *midi_input_start(MidiEventCallback cb, void *user_data) {
    snd_seq_t *seq = NULL;
    if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK) < 0) {
        return NULL;
    }
    snd_seq_set_client_name(seq, "Antigravity AmpliTube MIDI");
    int port = snd_seq_create_simple_port(seq, "MIDI In",
        SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (port < 0) {
        snd_seq_close(seq);
        return NULL;
    }

    MidiInput *m = calloc(1, sizeof(MidiInput));
    m->seq = seq;
    m->port = port;
    m->cb = cb;
    m->user_data = user_data;
    m->running = true;
    pthread_create(&m->thread, NULL, midi_thread_func, m);
    return m;
}

void midi_input_stop(MidiInput *m) {
    if (!m) return;
    m->running = false;
    pthread_join(m->thread, NULL);
    snd_seq_delete_simple_port(m->seq, m->port);
    snd_seq_close(m->seq);
    free(m);
}
