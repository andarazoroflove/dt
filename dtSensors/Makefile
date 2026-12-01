CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lm
BINDIR  = $(HOME)/.local/bin

all: cde-sensor-deck

cde-sensor-deck: cde_sensor_deck.c cde_motif_theme.h cde_iio_sensors.h
	$(CC) $(CFLAGS)  -o $@ cde_sensor_deck.c $(LDFLAGS)

install: cde-sensor-deck
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-sensor-deck $(BINDIR)/cde-sensor-deck
	ln -sf $(BINDIR)/cde-sensor-deck $(BINDIR)/dtSensors
	ln -sf $(BINDIR)/cde-sensor-deck $(BINDIR)/dtsensors
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtsensors1.fp $(HOME)/.dt/types/fp_dynamic/dtsensors1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtsensors.dt.in > $(HOME)/.dt/types/dtsensors.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-sensor-deck

.PHONY: all install clean
