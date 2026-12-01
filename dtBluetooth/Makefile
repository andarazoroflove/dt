CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lm
BINDIR  = $(HOME)/.local/bin

all: cde-bt-manager

cde-bt-manager: cde_bt_manager.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_bt_manager.c $(LDFLAGS)

install: cde-bt-manager
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-bt-manager $(BINDIR)/cde-bt-manager
	ln -sf $(BINDIR)/cde-bt-manager $(BINDIR)/dtBluetooth
	ln -sf $(BINDIR)/cde-bt-manager $(BINDIR)/dtbluetooth
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtbluetooth1.fp $(HOME)/.dt/types/fp_dynamic/dtbluetooth1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtbluetooth.dt.in > $(HOME)/.dt/types/dtbluetooth.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-bt-manager

.PHONY: all install clean
