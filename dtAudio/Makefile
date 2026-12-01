CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lm
BINDIR  = $(HOME)/.local/bin

all: cde-audio-mixer

cde-audio-mixer: cde_audio_mixer.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_audio_mixer.c $(LDFLAGS)

install: cde-audio-mixer
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-audio-mixer $(BINDIR)/cde-audio-mixer
	ln -sf $(BINDIR)/cde-audio-mixer $(BINDIR)/dtAudio
	ln -sf $(BINDIR)/cde-audio-mixer $(BINDIR)/dtaudio
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtaudio1.fp $(HOME)/.dt/types/fp_dynamic/dtaudio1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtaudio.dt.in > $(HOME)/.dt/types/dtaudio.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-audio-mixer

.PHONY: all install clean
