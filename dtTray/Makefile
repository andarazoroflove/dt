CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lX11 -ldl -lm
BINDIR  = $(HOME)/.local/bin

all: cde-panel-tray

cde-panel-tray: cde_panel_tray.c
	$(CC) $(CFLAGS)  -o $@ cde_panel_tray.c $(LDFLAGS)

install: cde-panel-tray
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-panel-tray $(BINDIR)/cde-panel-tray
	ln -sf $(BINDIR)/cde-panel-tray $(BINDIR)/dtTray
	ln -sf $(BINDIR)/cde-panel-tray $(BINDIR)/dttray
	cp -f icons/*.pm $(HOME)/.dt/icons/
	sed "s|__HOME__|$(HOME)|g" cde/dttray.dt.in > $(HOME)/.dt/types/dttray.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-panel-tray

.PHONY: all install clean
