CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lpng -lm
BINDIR  = $(HOME)/.local/bin

all: cde-pen-pad

cde-pen-pad: cde_pen_pad.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_pen_pad.c $(LDFLAGS)

install: cde-pen-pad
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-pen-pad $(BINDIR)/cde-pen-pad
	ln -sf $(BINDIR)/cde-pen-pad $(BINDIR)/dtPen
	ln -sf $(BINDIR)/cde-pen-pad $(BINDIR)/dtpen
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtpen1.fp $(HOME)/.dt/types/fp_dynamic/dtpen1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtpen.dt.in > $(HOME)/.dt/types/dtpen.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-pen-pad

.PHONY: all install clean
