CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter -I/usr/dt/include
LDFLAGS = -L/usr/dt/lib -Wl,-rpath,/usr/dt/lib -lXpm -lXm -lXt -lX11 -lm -ldl
BINDIR  = $(HOME)/.local/bin

all: dttask

dttask: dttask.c cde_motif_theme.h
	$(CC) $(CFLAGS) -o $@ dttask.c $(LDFLAGS)

install: dttask
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types/fp_dynamic
	install -m 755 dttask $(BINDIR)/dttask
	ln -sf $(BINDIR)/dttask $(BINDIR)/dtTask
	cp -f icons/*.pm $(HOME)/.dt/icons/
	cp -f cde/dttask1.fp $(HOME)/.dt/types/fp_dynamic/dttask1.fp
	sed "s|__HOME__|$(HOME)|g" cde/dttask.dt.in > $(HOME)/.dt/types/dttask.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f dttask

.PHONY: all install clean
