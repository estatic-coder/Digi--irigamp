#ifndef MIDI_INPUT_H
#define MIDI_INPUT_H

#include <stdbool.h>

typedef void (*MidiEventCallback)(int type, int ch, int param1, int param2, void *user_data);
// type: 0 = Program Change (param1 = program), 1 = Control Change (param1 = CC, param2 = value 0..127)

typedef struct MidiInput MidiInput;

MidiInput *midi_input_start(MidiEventCallback cb, void *user_data);
void midi_input_stop(MidiInput *m);

#endif // MIDI_INPUT_H
