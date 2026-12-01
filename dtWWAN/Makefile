CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lm
BINDIR  = $(HOME)/.local/bin

all: cde-wwan-gps

cde-wwan-gps: cde_wwan_gps.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_wwan_gps.c $(LDFLAGS)

install: cde-wwan-gps
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-wwan-gps $(BINDIR)/cde-wwan-gps
	ln -sf $(BINDIR)/cde-wwan-gps $(BINDIR)/dtWWAN
	ln -sf $(BINDIR)/cde-wwan-gps $(BINDIR)/dtwwan
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtwwan1.fp $(HOME)/.dt/types/fp_dynamic/dtwwan1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtwwan.dt.in > $(HOME)/.dt/types/dtwwan.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-wwan-gps

.PHONY: all install clean
