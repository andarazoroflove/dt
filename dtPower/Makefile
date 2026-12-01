CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lm
BINDIR  = $(HOME)/.local/bin

all: cde-power-manager

cde-power-manager: cde_power_manager.c cde_motif_theme.h cde_iio_sensors.h
	$(CC) $(CFLAGS)  -o $@ cde_power_manager.c $(LDFLAGS)

install: cde-power-manager
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-power-manager $(BINDIR)/cde-power-manager
	ln -sf $(BINDIR)/cde-power-manager $(BINDIR)/dtPower
	ln -sf $(BINDIR)/cde-power-manager $(BINDIR)/dtpower
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtpower1.fp $(HOME)/.dt/types/fp_dynamic/dtpower1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtpower.dt.in > $(HOME)/.dt/types/dtpower.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-power-manager

.PHONY: all install clean
