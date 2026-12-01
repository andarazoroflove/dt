CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS = -lXm -lXt -lX11 -ldl -lm -Wl,-rpath,/usr/dt/lib
BINDIR  = $(HOME)/.local/bin

all: cde-osk

cde-osk: cde_osk.c cde_motif_theme.h
	$(CC) $(CFLAGS)  -o $@ cde_osk.c $(LDFLAGS)

install: cde-osk
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 cde-osk $(BINDIR)/cde-osk
	ln -sf $(BINDIR)/cde-osk $(BINDIR)/dtOSK
	ln -sf $(BINDIR)/cde-osk $(BINDIR)/dtosk
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dtosk1.fp $(HOME)/.dt/types/fp_dynamic/dtosk1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dtosk.dt.in > $(HOME)/.dt/types/dtosk.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-osk

.PHONY: all install clean
