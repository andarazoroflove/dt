CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lm
BINDIR  = $(HOME)/.local/bin

all: cde-wifi-manager

cde-wifi-manager: cde_wifi_manager.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_wifi_manager.c $(LDFLAGS)

install: cde-wifi-manager
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-wifi-manager $(BINDIR)/cde-wifi-manager
	ln -sf $(BINDIR)/cde-wifi-manager $(BINDIR)/dtWifi
	ln -sf $(BINDIR)/cde-wifi-manager $(BINDIR)/dtwifi
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtwifi1.fp $(HOME)/.dt/types/fp_dynamic/dtwifi1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtwifi.dt.in > $(HOME)/.dt/types/dtwifi.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-wifi-manager

.PHONY: all install clean
