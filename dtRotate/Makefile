CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -ldl -lm
BINDIR  = $(HOME)/.local/bin

all: cde-rotate-screen cde-autohw-daemon

cde-rotate-screen: cde_rotate_screen.c cde_motif_theme.h cde_iio_sensors.h
	$(CC) $(CFLAGS)  -o $@ cde_rotate_screen.c $(LDFLAGS)

cde-autohw-daemon: cde_autohw_daemon.c cde_motif_theme.h cde_iio_sensors.h
	$(CC) $(CFLAGS) -o $@ cde_autohw_daemon.c -lpthread -lm

install: cde-rotate-screen cde-autohw-daemon
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-rotate-screen $(BINDIR)/cde-rotate-screen
	install -m 755 cde-autohw-daemon $(BINDIR)/cde-autohw-daemon
	ln -sf $(BINDIR)/cde-rotate-screen $(BINDIR)/dtRotate
	ln -sf $(BINDIR)/cde-rotate-screen $(BINDIR)/dtrotate
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtrotate1.fp $(HOME)/.dt/types/fp_dynamic/dtrotate1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtrotate.dt.in > $(HOME)/.dt/types/dtrotate.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-rotate-screen cde-autohw-daemon

.PHONY: all install clean
