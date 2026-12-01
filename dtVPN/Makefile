CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -lm
BINDIR  = $(HOME)/.local/bin

all: cde-vpn-manager

cde-vpn-manager: cde_vpn_manager.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_vpn_manager.c $(LDFLAGS)

install: cde-vpn-manager
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-vpn-manager $(BINDIR)/cde-vpn-manager
	ln -sf $(BINDIR)/cde-vpn-manager $(BINDIR)/dtVPN
	ln -sf $(BINDIR)/cde-vpn-manager $(BINDIR)/dtvpn
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtvpn1.fp $(HOME)/.dt/types/fp_dynamic/dtvpn1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtvpn.dt.in > $(HOME)/.dt/types/dtvpn.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-vpn-manager

.PHONY: all install clean
