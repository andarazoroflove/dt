/*
 * cde-hamclock-mgr: CDE Idle Screensaver / Dim / DPMS-Off+Lock Controller
 *
 * 1. Verifies that the persistent user systemd service (`hamclock-daemon.service`,
 *    exporting /dev/shm/cde_hamclock_<uid>) is alive; triggers `systemctl --user start`
 *    if ever stopped, while NEVER tying hamclock-daemon to the X11 session lifecycle.
 * 2. Registers StartDtscreenHamClock with live dtsession via _DtSetSmSaver() so the
 *    manual CDE Front Panel Lock button displays live HamClock while locked.
 * 3. Monitors X11 user inactivity via MIT-SCREEN-SAVER (libXss):
 *    - 15 minutes ( 900s): Launches unlocked full-screen `cde-hamclock-saver --screensaver`.
 *                          Moving the mouse, clicking any button, or pressing a key
 *                          immediately dismisses the screensaver with NO password.
 *    - 20 minutes (1200s): Dims display backlight (saving pre-idle brightness) and sets
 *                          /tmp/cde-idle-dimmed-<uid>.flag so ALS auto-brightness pauses.
 *                          Waking before 30m restores brightness with NO password.
 *    - 30 minutes (1800s): Locks CDE via `dtaction LockDisplay` AND powers off display
 *                          via DPMS (`xset dpms force off`). Waking after 30m (or after
 *                          clicking the Front Panel Lock button) requires password!
 */

#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/extensions/scrnsaver.h>

#include "cde_hamclock_ipc.h"

#define SAVER_TIMEOUT_SEC  900UL   /* 15 minutes: unlocked screensaver */
#define DIM_TIMEOUT_SEC    1200UL  /* 20 minutes: dim screen (still unlocked) */
#define OFF_LOCK_SEC       1800UL  /* 30 minutes: screen off + lock (password required) */

typedef struct {
    char *saverList;
} DtSmSaverStruct;

typedef struct {
    int flags;          /* 0x00 */
    int smStartState;   /* 0x04 */
    int smConfirmMode;  /* 0x08 */
    char compatMode;    /* 0x0c */
    char sendSettings;  /* 0x0d */
    char coverScreen;   /* 0x0e (flag 0x010) */
    char lockOnTimeout; /* 0x0f (flag 0x020) */
    char lockOnTimeoutStatus; /* 0x10 (flag 0x040) */
    int cycleTimeout;   /* 0x14 (flag 0x080, seconds) */
    int lockTimeout;    /* 0x18 (flag 0x100, seconds) */
    int saverTimeout;   /* 0x1c (flag 0x200, seconds) */
    char random;        /* 0x20 (flag 0x400) */
    char dispRes;       /* 0x21 (flag 0x800) */
} DtSmStateInfo;

_Static_assert(offsetof(DtSmStateInfo, cycleTimeout) == 0x14, "cycleTimeout offset");
_Static_assert(offsetof(DtSmStateInfo, lockTimeout)  == 0x18, "lockTimeout offset");
_Static_assert(offsetof(DtSmStateInfo, saverTimeout) == 0x1c, "saverTimeout offset");
_Static_assert(offsetof(DtSmStateInfo, random)       == 0x20, "random offset");

extern int _DtGetSmWindow(Display *, Window, Window *);
extern int _DtSetSmSaver(Display *, Window, DtSmSaverStruct *);
extern int _DtGetSmSaver(Display *, Window, DtSmSaverStruct *);
extern int _DtSetSmState(Display *, Window, DtSmStateInfo *);
extern int _DtGetSmState(Display *, Window, DtSmStateInfo *);

static volatile sig_atomic_t g_running = 1;

static void on_sig(int sig) {
    (void)sig;
    g_running = 0;
}

static void get_dim_flag_path(char *buf, size_t sz) {
    snprintf(buf, sz, "/tmp/cde-idle-dimmed-%u.flag", (unsigned)getuid());
}

static void set_dim_flag(int active) {
    char p[128];
    get_dim_flag_path(p, sizeof(p));
    if (active) {
        int fd = open(p, O_CREAT | O_WRONLY | O_TRUNC, 0600);
        if (fd >= 0) close(fd);
    } else {
        unlink(p);
    }
}

static long read_sysfs_long(const char *path, long fallback) {
    FILE *fp = fopen(path, "r");
    if (!fp) return fallback;
    char buf[64];
    if (!fgets(buf, sizeof(buf), fp)) { fclose(fp); return fallback; }
    fclose(fp);
    return atol(buf);
}

static int get_backlight_pct(void) {
    long max_b = read_sysfs_long("/sys/class/backlight/intel_backlight/max_brightness", 892);
    long cur_b = read_sysfs_long("/sys/class/backlight/intel_backlight/brightness", max_b);
    if (max_b <= 0) max_b = 100;
    int pct = (int)lround(((double)cur_b * 100.0) / (double)max_b);
    if (pct < 5) pct = 5;
    if (pct > 100) pct = 100;
    return pct;
}

static void run_cmd_sync(char *const argv[]) {
    pid_t p = fork();
    if (p == 0) {
        execvp(argv[0], argv);
        _exit(127);
    } else if (p > 0) {
        int st = 0;
        waitpid(p, &st, 0);
    }
}

static void run_cmd_async(char *const argv[]) {
    pid_t p = fork();
    if (p == 0) {
        if (fork() == 0) {
            setsid();
            execvp(argv[0], argv);
            _exit(127);
        }
        _exit(0);
    } else if (p > 0) {
        int st = 0;
        waitpid(p, &st, 0);
    }
}

static pid_t spawn_unlocked_saver(const char *home) {
    char bin[512];
    snprintf(bin, sizeof(bin), "%.440s/.local/bin/cde-hamclock-saver", home);
    pid_t p = fork();
    if (p == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) close(devnull);
        }
        execl(bin, "cde-hamclock-saver", "--screensaver", (char *)NULL);
        _exit(127);
    }
    return p;
}

static void stop_unlocked_saver(pid_t *io_pid) {
    if (!io_pid || *io_pid <= 0) return;
    kill(*io_pid, SIGTERM);
    int st = 0;
    for (int i = 0; i < 20; i++) {
        pid_t r = waitpid(*io_pid, &st, WNOHANG);
        if (r == *io_pid || r < 0) {
            *io_pid = -1;
            return;
        }
        struct timespec ts = {0, 25000000L};
        nanosleep(&ts, NULL);
    }
    kill(*io_pid, SIGKILL);
    waitpid(*io_pid, &st, 0);
    *io_pid = -1;
}

static void set_brightness_pct(const char *home, int pct) {
    char bin[512], pstr[16];
    snprintf(bin, sizeof(bin), "%.440s/.local/bin/cde-power-manager", home);
    snprintf(pstr, sizeof(pstr), "%d", pct);
    char *argv[] = {bin, "--set-brightness", pstr, NULL};
    run_cmd_sync(argv);
}

static int run_check_sync(char *const argv[]) {
    pid_t p = fork();
    if (p == 0) {
        execvp(argv[0], argv);
        _exit(127);
    } else if (p > 0) {
        int st = 0;
        if (waitpid(p, &st, 0) > 0 && WIFEXITED(st)) {
            return WEXITSTATUS(st) == 0;
        }
    }
    return 0;
}

/* Matches dtsession's 0-argument saver invocation (active when Display is Locked) */
static int is_dtsession_lock_saver_active(void) {
    char uids[32];
    snprintf(uids, sizeof(uids), "%u", (unsigned)getuid());
    char *argv[] = {"/usr/bin/pgrep", "-u", uids, "-f", "^/home/.*/cde-hamclock-saver$", NULL};
    return run_check_sync(argv);
}

static int is_hamclock_daemon_healthy(void) {
    char shm_path[128];
    snprintf(shm_path, sizeof(shm_path), "/dev/shm/cde_hamclock_%u", (unsigned)getuid());
    int fd = open(shm_path, O_RDONLY);
    if (fd < 0) return 0;

    void *mp = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (mp == MAP_FAILED) return 0;

    const CdeHamClockShm *hdr = (const CdeHamClockShm *)mp;
    uint32_t magic = __atomic_load_n(&hdr->magic, __ATOMIC_ACQUIRE);
    int64_t hb     = __atomic_load_n(&hdr->heartbeat, __ATOMIC_ACQUIRE);
    int32_t pid    = hdr->pid;
    munmap(mp, 4096);

    if (magic != CDE_HC_SHM_MAGIC) return 0;
    int64_t now = (int64_t)time(NULL);
    int64_t age = (now >= hb) ? (now - hb) : (hb - now);
    if (age <= 12) return 1;
    if (pid > 1 && kill((pid_t)pid, 0) == 0) return 1;
    return 0;
}

static void start_hamclock_user_service(const char *home) {
    char *sc_argv[] = {"/usr/bin/systemctl", "--user", "start", "hamclock-daemon.service", NULL};
    if (run_check_sync(sc_argv)) return;

    char starter[512];
    snprintf(starter, sizeof(starter), "%.440s/.local/bin/hamclock-daemon-start", home);
    if (access(starter, X_OK) == 0) {
        char *sargv[] = {starter, NULL};
        run_cmd_async(sargv);
    }
}

static void register_cde_sm_saver(Display *dpy, int verbose) {
    Window sm_win = None;
    if (_DtGetSmWindow(dpy, DefaultRootWindow(dpy), &sm_win) == 0 && sm_win != None) {
        DtSmSaverStruct sv;
        sv.saverList = (char *)"StartDtscreenHamClock";
        _DtSetSmSaver(dpy, sm_win, &sv);

        DtSmStateInfo st;
        memset(&st, 0, sizeof(st));
        st.flags         = 0x010 | 0x020 | 0x080 | 0x100 | 0x200 | 0x400;
        st.coverScreen   = 1;
        st.lockOnTimeout = 0;
        st.cycleTimeout  = 0;
        st.saverTimeout  = (int)SAVER_TIMEOUT_SEC;
        st.lockTimeout   = (int)OFF_LOCK_SEC;
        st.random        = 0;
        _DtSetSmState(dpy, sm_win, &st);

        /* Disable Xorg auto-ScreenSaverNotify so cde-hamclock-mgr drives
         * 15m unlocked saver -> 20m dim -> 30m LockDisplay + DPMS off cleanly! */
        XSetScreenSaver(dpy, 0, 0, DontPreferBlanking, AllowExposures);
        XFlush(dpy);

        if (verbose) {
            struct timespec wts = {0, 150000000L};
            nanosleep(&wts, NULL);
            DtSmStateInfo rst;
            DtSmSaverStruct rsv = {NULL};
            memset(&rst, 0, sizeof(rst));
            int rc1 = _DtGetSmState(dpy, sm_win, &rst);
            int rc2 = _DtGetSmSaver(dpy, sm_win, &rsv);
            printf("  dtsession sm_win=0x%lx state(rc=%d): saverTimeout=%ds lockTimeout=%ds lockOnTimeout=%d | saver(rc=%d): %s\n",
                   (unsigned long)sm_win, rc1, rst.saverTimeout, rst.lockTimeout, (int)rst.lockOnTimeout,
                   rc2, rsv.saverList ? rsv.saverList : "(null)");
        }
    }
}

int main(int argc, char **argv) {
    int test_saver_only = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--daemon") == 0) {
            pid_t p = fork();
            if (p < 0) return 1;
            if (p > 0) return 0;
            setsid();
        } else if (strcmp(argv[i], "--sync-sm") == 0) {
            test_saver_only = 1;
        }
    }

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) return 1;

    if (test_saver_only) {
        register_cde_sm_saver(dpy, 1);
        XCloseDisplay(dpy);
        return 0;
    }

    char pidpath[128];
    snprintf(pidpath, sizeof(pidpath), "/tmp/cde-hamclock-mgr-%u.pid", (unsigned)getuid());
    FILE *pf = fopen(pidpath, "r");
    if (pf) {
        int opid = 0;
        if (fscanf(pf, "%d", &opid) == 1 && opid > 1 && opid != (int)getpid() && kill(opid, 0) == 0) {
            fclose(pf);
            XCloseDisplay(dpy);
            return 0;
        }
        fclose(pf);
    }
    pf = fopen(pidpath, "w");
    if (pf) { fprintf(pf, "%d\n", (int)getpid()); fclose(pf); }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    const char *home = getenv("HOME");
    if (!home) home = "/tmp";

    set_dim_flag(0);
    register_cde_sm_saver(dpy, 0);
    {
        char *dpms_argv[] = {"/usr/bin/xset", "dpms", "0", "0", "0", NULL};
        run_cmd_sync(dpms_argv);
    }

    Window root = DefaultRootWindow(dpy);
    XScreenSaverInfo *ssi = XScreenSaverAllocInfo();

    int stage = 0;
    int saved_bl_pct = -1;
    pid_t unlocked_saver_pid = -1;
    time_t dpms_off_ts = 0;
    time_t last_health_ts = 0;

    while (g_running) {
        time_t now = time(NULL);

        /* Reap unlocked screensaver child if user dismissed it */
        if (unlocked_saver_pid > 0) {
            int st = 0;
            pid_t r = waitpid(unlocked_saver_pid, &st, WNOHANG);
            if (r == unlocked_saver_pid || r < 0) {
                unlocked_saver_pid = -1;
            }
        }

        /* 1. Verify persistent systemd hamclock-daemon.service health every 5s */
        if (now - last_health_ts >= 5) {
            last_health_ts = now;
            if (!is_hamclock_daemon_healthy()) {
                start_hamclock_user_service(home);
            }
        }

        /* 2. Query X11 input idle milliseconds */
        if (ssi && XScreenSaverQueryInfo(dpy, root, ssi)) {
            unsigned long idle_sec = ssi->idle / 1000UL;

            if (idle_sec < 4 && stage > 0 && (now - dpms_off_ts) >= 3) {
                /* User moved mouse, clicked, or pressed key -> wake!
                 * If stage < 3 (15m-30m), session was NOT locked so desktop resumes immediately!
                 * If stage == 3 (>= 30m screen off), dtsession IS locked so password is required! */
                stop_unlocked_saver(&unlocked_saver_pid);
                set_dim_flag(0);
                if (stage >= 3) {
                    char *on_argv[] = {"/usr/bin/xset", "dpms", "force", "on", NULL};
                    run_cmd_sync(on_argv);
                }
                if (saved_bl_pct > 0) {
                    set_brightness_pct(home, saved_bl_pct);
                    saved_bl_pct = -1;
                }
                stage = 0;
            } else {
                /* 15 minutes (900s): Start UNLOCKED screensaver (no password on wake) */
                if (idle_sec >= SAVER_TIMEOUT_SEC && stage < 1) {
                    if (!is_dtsession_lock_saver_active() && unlocked_saver_pid <= 0) {
                        unlocked_saver_pid = spawn_unlocked_saver(home);
                    }
                    stage = 1;
                }

                /* 20 minutes (1200s): Dim screen (still unlocked — no password on wake) */
                if (idle_sec >= DIM_TIMEOUT_SEC && stage < 2) {
                    int cur = get_backlight_pct();
                    if (saved_bl_pct < 0) saved_bl_pct = cur;
                    set_dim_flag(1);
                    int dim_target = (cur > 50) ? 30 : ((cur > 20) ? (cur / 2) : 10);
                    if (cur > dim_target) {
                        set_brightness_pct(home, dim_target);
                    }
                    stage = 2;
                }

                /* 30 minutes (1800s): Lock session (password required!) + turn screen OFF */
                if (idle_sec >= OFF_LOCK_SEC && stage < 3) {
                    if (saved_bl_pct < 0) saved_bl_pct = get_backlight_pct();
                    set_dim_flag(1);
                    /* Release unlocked saver's input grab first so dtsession LockDisplay grabs cleanly */
                    stop_unlocked_saver(&unlocked_saver_pid);

                    if (!is_dtsession_lock_saver_active()) {
                        register_cde_sm_saver(dpy, 0);
                        char *largv[] = {"/usr/dt/bin/dtaction", "LockDisplay", NULL};
                        run_cmd_async(largv);
                        struct timespec lwait = {0, 600000000L};
                        nanosleep(&lwait, NULL);
                    }

                    dpms_off_ts = time(NULL);
                    char *off_argv[] = {"/usr/bin/xset", "dpms", "force", "off", NULL};
                    run_cmd_sync(off_argv);
                    stage = 3;
                }
            }
        }

        /* Poll every 250ms once saver/dim/off is active so mouse-move wake is instant */
        struct timespec ts = (stage >= 1) ? (struct timespec){0, 250000000L}
                                          : (struct timespec){1, 0};
        nanosleep(&ts, NULL);
    }

    stop_unlocked_saver(&unlocked_saver_pid);
    set_dim_flag(0);
    if (ssi) XFree(ssi);
    unlink(pidpath);
    XCloseDisplay(dpy);
    return 0;
}
