CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lm
BINDIR  = $(HOME)/.local/bin

all: cde-sysmon

cde-sysmon: cde_sysmon.c cde_motif_theme.h cde_iio_sensors.h
	$(CC) $(CFLAGS)  -o $@ cde_sysmon.c $(LDFLAGS)

install: cde-sysmon
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-sysmon $(BINDIR)/cde-sysmon
	ln -sf $(BINDIR)/cde-sysmon $(BINDIR)/dtPerf
	ln -sf $(BINDIR)/cde-sysmon $(BINDIR)/dtperf
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtperf1.fp $(HOME)/.dt/types/fp_dynamic/dtperf1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtperf.dt.in > $(HOME)/.dt/types/dtperf.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-sysmon

.PHONY: all install clean
