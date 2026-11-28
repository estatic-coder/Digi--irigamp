CC = gcc
PW_CFLAGS := $(shell pkg-config --cflags libpipewire-0.3)
PW_LIBS   := $(shell pkg-config --libs libpipewire-0.3)
GTK_FLAGS := $(shell pkg-config --cflags --libs gtk+-3.0 webkit2gtk-4.1)

PROJECT_DIR_VAL = /home/zeraphynx/Projects/guitar_amp_project
CFLAGS  = -Wall -Wextra -Wno-unused-parameter -O3 -march=native -pthread -I. -Idsp -Iengine -Iaudio_backend $(PW_CFLAGS) -DPROJECT_DIR=\"$(PROJECT_DIR_VAL)\"
LDFLAGS = -lasound -lm -lpthread $(PW_LIBS)

SRCS = dsp/biquad.c \
       dsp/noise_gate.c \
       dsp/compressor.c \
       dsp/tonestack.c \
       dsp/amp_sim.c \
       dsp/pedals.c \
       dsp/ir_convolver.c \
       dsp/tuner.c \
       dsp/metronome.c \
       dsp/recorder.c \
       dsp/looper.c \
       dsp/backing_player.c \
       engine/guitar_engine.c \
       engine/preset_manager.c \
       audio_backend/device_probe.c \
       audio_backend/unified_backend.c \
       audio_backend/midi_input.c

all: guitar_amp_cli desktop_amp tools/irig_diagnostics tools/test_dsp_suite tools/hda_verb_helper

guitar_amp_cli: guitar_amp_cli.c $(SRCS)
	$(CC) $(CFLAGS) guitar_amp_cli.c $(SRCS) $(LDFLAGS) -o guitar_amp_cli

desktop_amp: ui/main_desktop.c $(SRCS)
	$(CC) $(CFLAGS) ui/main_desktop.c $(SRCS) $(LDFLAGS) $(GTK_FLAGS) -o desktop_amp

tools/irig_diagnostics: tools/irig_diagnostics.c
	$(CC) -Wall -O3 tools/irig_diagnostics.c -lasound -lm -o tools/irig_diagnostics

tools/test_dsp_suite: tools/test_dsp_suite.c $(SRCS)
	$(CC) $(CFLAGS) tools/test_dsp_suite.c $(SRCS) $(LDFLAGS) -o tools/test_dsp_suite

tools/hda_verb_helper: tools/hda_verb_helper.c
	$(CC) -O2 -o tools/hda_verb_helper tools/hda_verb_helper.c

clean:
	rm -f guitar_amp_cli desktop_amp tools/test_dsp_suite tools/hda_verb_helper
