CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lm
BINDIR  = $(HOME)/.local/bin

all: cde-drives cde-automount

cde-drives: cde_drives.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_drives.c $(LDFLAGS)

cde-automount: cde_automount.c cde_motif_theme.h
	$(CC) $(CFLAGS) -o $@ cde_automount.c 

install: cde-drives cde-automount
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-drives $(BINDIR)/cde-drives
	install -m 755 cde-automount $(BINDIR)/cde-automount
	ln -sf $(BINDIR)/cde-drives $(BINDIR)/dtDrives
	ln -sf $(BINDIR)/cde-drives $(BINDIR)/dtdrives
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtdrives1.fp $(HOME)/.dt/types/fp_dynamic/dtdrives1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtdrives.dt.in > $(HOME)/.dt/types/dtdrives.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-drives cde-automount

.PHONY: all install clean
