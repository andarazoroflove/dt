CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -ldl -lm
BINDIR  = $(HOME)/.local/bin

all: cde-notifyd

cde-notifyd: cde_notifyd.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_notifyd.c $(LDFLAGS)

install: cde-notifyd
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-notifyd $(BINDIR)/cde-notifyd
	ln -sf $(BINDIR)/cde-notifyd $(BINDIR)/dtNotify
	ln -sf $(BINDIR)/cde-notifyd $(BINDIR)/dtnotify
	cp -f icons/*.pm $(HOME)/.dt/icons/
	sed "s|__HOME__|$(HOME)|g" cde/dtnotify.dt.in > $(HOME)/.dt/types/dtnotify.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-notifyd

.PHONY: all install clean
