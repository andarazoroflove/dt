CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -Wno-unused-parameter
DT_INC  = -I/usr/dt/include
DT_LIBS = -L/usr/dt/lib -Wl,-rpath,/usr/dt/lib -lDtSvc -lDtXinerama -ltt -lXm -lXt -lX11
BINDIR  = $(HOME)/.local/bin
LIBDIR  = $(HOME)/.local/lib

TARGETS = libdtterm_smartclip.so libdtsession_lockwake.so cde-restart-wm cde-apply-layout vscode-cde-wm

all: $(TARGETS)

libdtterm_smartclip.so: dtterm_smartclip.c
	$(CC) $(CFLAGS) -fPIC -shared -o $@ dtterm_smartclip.c -lXt -lX11 -ldl

libdtsession_lockwake.so: dtsession_lockwake.c
	$(CC) $(CFLAGS) -fPIC -shared -o $@ dtsession_lockwake.c -lXt -lX11 -ldl

cde-restart-wm: cde_restart_wm.c
	$(CC) $(CFLAGS) $(DT_INC) -o $@ cde_restart_wm.c $(DT_LIBS)

cde-apply-layout: cde_apply_layout.c
	$(CC) $(CFLAGS) $(DT_INC) -o $@ cde_apply_layout.c $(DT_LIBS)

vscode-cde-wm: vscode_cde_wm.c
	$(CC) $(CFLAGS) -o $@ vscode_cde_wm.c -lX11

install: $(TARGETS)
	mkdir -p $(BINDIR) $(LIBDIR)
	install -m 755 libdtterm_smartclip.so $(LIBDIR)/libdtterm_smartclip.so
	install -m 755 libdtsession_lockwake.so $(LIBDIR)/libdtsession_lockwake.so
	install -m 755 cde-restart-wm $(BINDIR)/cde-restart-wm
	install -m 755 cde-apply-layout $(BINDIR)/cde-apply-layout
	install -m 755 vscode-cde-wm $(BINDIR)/vscode-cde-wm
	install -m 755 vscode-cde $(BINDIR)/vscode-cde

clean:
	rm -f $(TARGETS)

.PHONY: all install clean
