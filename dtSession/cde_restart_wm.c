/*
 * cde_restart_wm.c — Silent No-Confirm CDE Workspace Manager (dtwm) Restart Helper
 *
 * Invokes _DtWmRestartNoConfirm() via libDtSvc (equivalent to `f.restart -noconfirm`
 * with zero confirmation dialog), debounced against key auto-repeat, and ensures
 * cde-panel-tray re-centers the Front Panel afterward.
 */

#define _POSIX_C_SOURCE 200809L
#include <X11/Xlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

extern int _DtWmRestartNoConfirm(Display *dpy, Window root);

int main(void) {
    char stamp[128];
    snprintf(stamp, sizeof(stamp), "/tmp/cde-restart-wm-%u.stamp", (unsigned)getuid());

    struct stat st;
    time_t now = time(NULL);
    if (stat(stamp, &st) == 0 && now >= st.st_mtime && (now - st.st_mtime) < 2) {
        return 0; /* Ignore key auto-repeat within 2s window */
    }
    FILE *sf = fopen(stamp, "w");
    if (sf) {
        fprintf(sf, "%ld\n", (long)now);
        fclose(sf);
    }

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) return 1;
    _DtWmRestartNoConfirm(dpy, DefaultRootWindow(dpy));
    XSync(dpy, False);
    XCloseDisplay(dpy);

    /* Ensure Front Panel re-centers and tray daemon stays active after dtwm restarts */
    if (fork() == 0) {
        setsid();
        struct timespec ts = {1, 300000000L};
        nanosleep(&ts, NULL);
        const char *home = getenv("HOME");
        if (!home) home = "/tmp";
        char cmd[512];
        snprintf(cmd, sizeof(cmd),
                 "'%s/.local/bin/cde-panel-tray' --center-only >/dev/null 2>&1; "
                 "'%s/.local/bin/cde-panel-tray' --daemon >/dev/null 2>&1",
                 home, home);
        int rc = system(cmd);
        (void)rc;
        _exit(0);
    }
    return 0;
}
