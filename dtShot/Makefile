CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lpng -lm
BINDIR  = $(HOME)/.local/bin

all: cde-shot

cde-shot: cde_shot.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_shot.c $(LDFLAGS)

install: cde-shot
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-shot $(BINDIR)/cde-shot
	ln -sf $(BINDIR)/cde-shot $(BINDIR)/dtShot
	ln -sf $(BINDIR)/cde-shot $(BINDIR)/dtshot
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtshot1.fp $(HOME)/.dt/types/fp_dynamic/dtshot1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtshot.dt.in > $(HOME)/.dt/types/dtshot.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-shot

.PHONY: all install clean
