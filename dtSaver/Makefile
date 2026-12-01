CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter -I/usr/dt/include
DT_LIBS = -L/usr/dt/lib -Wl,-rpath,/usr/dt/lib -lDtSvc -ltt -lDtXinerama -lXm -lXt -lX11 -lm -ldl
BINDIR  = $(HOME)/.local/bin

all: cde-saver-hud cde-hamclock-saver cde-hamclock-mgr

cde-saver-hud: cde_saver_hud.c cde_iio_sensors.h
	$(CC) $(CFLAGS) -o $@ cde_saver_hud.c $(DT_LIBS)

cde-hamclock-saver: cde_hamclock_saver.c cde_hamclock_ipc.h
	$(CC) $(CFLAGS) -o $@ cde_hamclock_saver.c -lXrender $(DT_LIBS)

cde-hamclock-mgr: cde_hamclock_mgr.c cde_hamclock_ipc.h
	$(CC) $(CFLAGS) -o $@ cde_hamclock_mgr.c -lXss $(DT_LIBS)

install: all
	mkdir -p $(BINDIR) $(HOME)/.dt/icons $(HOME)/.dt/types
	install -m 755 cde-saver-hud $(BINDIR)/cde-saver-hud
	install -m 755 cde-hamclock-saver $(BINDIR)/cde-hamclock-saver
	install -m 755 cde-hamclock-mgr $(BINDIR)/cde-hamclock-mgr
	ln -sf $(BINDIR)/cde-saver-hud $(BINDIR)/dtSaver
	ln -sf $(BINDIR)/cde-saver-hud $(BINDIR)/dtsaver
	cp -f icons/*.pm $(HOME)/.dt/icons/
	sed "s|__HOME__|$(HOME)|g" cde/dtsaver.dt.in > $(HOME)/.dt/types/dtsaver.dt
	if [ -x /usr/dt/bin/dtaction ]; then /usr/dt/bin/dtaction ReloadActions 2>/dev/null || true; fi

clean:
	rm -f cde-saver-hud cde-hamclock-saver cde-hamclock-mgr

.PHONY: all install clean
