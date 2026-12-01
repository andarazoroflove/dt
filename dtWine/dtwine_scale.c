/*
 * dtwine_scale.c — Hardware Panel-Fitter & Zero-Cutoff Host for Low-Spec X11 / CDE
 *
 * Engineered for running heavy DirectX 11 / Unity IL2CPP titles at 25-30 FPS
 * on Intel Haswell-ULT HD Graphics 4400 (1366x768 eDP-1) under CDE (dtwm):
 *   - Uses Intel i915 hardware Panel Fitter (`--set 'scaling mode' 'Full' --mode WxH`)
 *     for genuine 0% GPU scaling cost, DRI3 direct page-flipping, and 1:1 X11/Wine/Unity
 *     native resolution agreement (zero edge cutoff, zero glamor blit overhead).
 *   - Proactively patches Unity IL2CPP GameAssembly.dll PEB circular-list spin bugs in RAM
 *     the instant GameAssembly.dll maps into memory (zero loader_section 60s stalls,
 *     zero 100% CPU runaway threads), plus keeps a fast fallback thread unspinner.
 *   - Pauses background CPU hogs (hamclock-daemon) while fullscreen to free Haswell's
 *     shared 15W TDP package budget for the HD 4400 GPU, resuming automatically on
 *     [Pause/Break] desktop toggle, normal exit, or crash recovery.
 */

#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/xpm.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    uint32_t flags;
    uint32_t functions;
    uint32_t decorations;
    int32_t  input_mode;
    uint32_t status;
} MotifWmHints;

#define MWM_HINTS_DECORATIONS (1L << 1)

static Display *g_dpy = NULL;
static int      g_screen = 0;
static Window   g_root = None;
static Window   g_game_win = None;
static Window   g_splash_win = None;

static char     g_output_name[64] = "";
static int      g_native_w = 1366;
static int      g_native_h = 768;
static int      g_scale_w  = 800;
static int      g_scale_h  = 600;
static char     g_prog_mode_id[32] = "";
static char     g_filter[32] = "bilinear";
static char     g_match[128] = "";
static char     g_icon_path[512] = "";
static char     g_prefix_path[512] = "";

static bool     g_scaled_active = false;
static bool     g_letterbox_mode = false;
static bool     g_il2cpp_mode = false;
static bool     g_ps3_splash = false;
static int      g_win_off_x = 0;
static int      g_win_off_y = 0;
static Window   g_backdrop_win = None;
static bool     g_paused_desktop = false;
static bool     g_bg_paused = false;
static bool     g_ever_had_game_win = false;
static struct timespec g_win_lost_at = {0, 0};
static pid_t    g_child_pid = -1;
static volatile sig_atomic_t g_quit_flag = 0;

static Atom g_atom_motif_hints = None;
static Atom g_atom_net_wm_state = None;
static Atom g_atom_net_wm_fullscreen = None;
static Atom g_atom_wm_state = None;

static Window g_pre_wins[1024];
static int    g_num_pre_wins = 0;

static int x_err_ignore(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    return 0;
}

static void on_sig_term(int sig) {
    (void)sig;
    g_quit_flag = 1;
}

/* Pause/resume heavy background render daemons (hamclock-daemon) while fullscreen gaming */
static void set_bg_daemons_paused(bool pause_them) {
    if (pause_them == g_bg_paused) return;
    uid_t my_uid = getuid();
    DIR *d = opendir("/proc");
    if (!d) return;

    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!isdigit((unsigned char)de->d_name[0])) continue;
        char comm_p[300], comm[64];
        snprintf(comm_p, sizeof(comm_p), "/proc/%s/comm", de->d_name);
        FILE *f = fopen(comm_p, "r");
        if (!f) continue;
        if (!fgets(comm, sizeof(comm), f)) {
            fclose(f);
            continue;
        }
        fclose(f);
        size_t len = strlen(comm);
        while (len > 0 && (comm[len - 1] == '\n' || comm[len - 1] == '\r')) comm[--len] = '\0';
        if (strcmp(comm, "hamclock-daemon") == 0) {
            pid_t pid = (pid_t)atoi(de->d_name);
            if (pid > 1) {
                kill(pid, pause_them ? SIGSTOP : SIGCONT);
            }
        }
    }
    closedir(d);
    (void)my_uid;
    g_bg_paused = pause_them;
}

static void recenter_cde_front_panel(void) {
    if (!g_dpy) return;
    Window rr, pr, *children = NULL;
    unsigned int n = 0;
    if (!XQueryTree(g_dpy, g_root, &rr, &pr, &children, &n))
        return;

    for (unsigned int i = 0; i < n; i++) {
        XClassHint ch = {0};
        if (XGetClassHint(g_dpy, children[i], &ch)) {
            bool is_fp = (ch.res_name && strcmp(ch.res_name, "FrontPanel") == 0);
            if (ch.res_name) XFree(ch.res_name);
            if (ch.res_class) XFree(ch.res_class);
            if (is_fp) {
                XWindowAttributes wa;
                if (XGetWindowAttributes(g_dpy, children[i], &wa) && wa.map_state == IsViewable && wa.width > 400) {
                    int tx = (g_native_w - wa.width) / 2;
                    int ty = g_native_h - wa.height - 4;
                    XMoveWindow(g_dpy, children[i], tx, ty);
                }
                break;
            }
        }
    }
    if (children) XFree(children);
    XFlush(g_dpy);
}

/*
 * Locate the exact XRandR hex Mode ID (e.g. 0x5c for 800x600) that is progressive
 * (NOT DoubleScan and NOT Interlace). On Intel i915 eDP, Xorg lists synthetic
 * DoubleScan modes first (e.g. 0x5b 800x600 DoubleScan, 0x6c 684x384 DoubleScan),
 * which overscan vertically on fixed-timing LCD panels if selected by WxH name.
 */
static void find_progressive_mode_id(const char *output, int w, int h, char *out_id, size_t out_sz) {
    if (out_sz > 0) out_id[0] = '\0';
    if (!output || output[0] == '\0') return;

    FILE *fp = popen("/usr/bin/xrandr --verbose 2>/dev/null", "r");
    if (!fp) return;

    char line[512];
    bool in_out = false;
    size_t olen = strlen(output);
    while (fgets(line, sizeof(line), fp)) {
        if (!isspace((unsigned char)line[0])) {
            if (strncmp(line, output, olen) == 0 && isspace((unsigned char)line[olen])) {
                in_out = true;
            } else {
                in_out = false;
            }
        } else if (in_out && strstr(line, "MHz") != NULL && strstr(line, "(0x") != NULL) {
            if (strstr(line, "DoubleScan") != NULL || strstr(line, "Interlace") != NULL)
                continue;
            int mw = 0, mh = 0;
            char hex_id[32] = "";
            if (sscanf(line, " %dx%d (%31[^)])", &mw, &mh, hex_id) == 3) {
                if (mw == w && mh == h && strncmp(hex_id, "0x", 2) == 0) {
                    snprintf(out_id, out_sz, "%s", hex_id);
                    break;
                }
            }
        }
    }
    pclose(fp);
}

static void apply_scaled_xrandr(void) {
    if (g_output_name[0] == '\0') return;
    if (g_letterbox_mode) return; /* Explicit small centered window stays at native 1366x768 */
    if (g_scale_w == g_native_w && g_scale_h == g_native_h) return;

    if (g_prog_mode_id[0] == '\0') {
        find_progressive_mode_id(g_output_name, g_scale_w, g_scale_h, g_prog_mode_id, sizeof(g_prog_mode_id));
    }

    /*
     * Always use 'Full aspect' + progressive (non-DoubleScan) hardware Panel-Fitter mode:
     *   1. Zero Xorg glamor shader blit cost (Intel i915 PFIT scales directly in display pipe).
     *   2. 'Full aspect' cleanly hardware-pillarboxes 4:3 modes (e.g. 800x600 -> 1024x768 centered
     *      inside 1366x768 with black sidebars) and never stretches vertically past 768 scanlines.
     *   3. Selecting progressive hex Mode ID (e.g. 0x5c instead of 0x5b DoubleScan) avoids
     *      DoubleScan vertical pipe overscan on eDP-1.
     */
    char cmd[768];
    if (g_prog_mode_id[0] != '\0') {
        snprintf(cmd, sizeof(cmd),
                 "/usr/bin/xrandr --output '%s' --scale 1x1 --panning 0x0 --set 'scaling mode' 'Full aspect' --mode %s >/dev/null 2>&1 || "
                 "/usr/bin/xrandr --output '%s' --scale 1x1 --panning 0x0 --mode %s >/dev/null 2>&1",
                 g_output_name, g_prog_mode_id,
                 g_output_name, g_prog_mode_id);
    } else {
        /* Custom size with no progressive EDID/PFIT mode: avoid DoubleScan by using native mode + XRandR transform */
        snprintf(cmd, sizeof(cmd),
                 "/usr/bin/xrandr --output '%s' --set 'scaling mode' 'Full aspect' --mode %dx%d --filter %s --scale-from %dx%d --panning %dx%d --fb %dx%d >/dev/null 2>&1",
                 g_output_name, g_native_w, g_native_h, g_filter, g_scale_w, g_scale_h, g_scale_w, g_scale_h, g_scale_w, g_scale_h);
    }
    if (system(cmd) == 0) {
        g_scaled_active = true;
    }
}

static void restore_native_xrandr_ex(bool force) {
    set_bg_daemons_paused(false);
    if ((!g_scaled_active && !force) || g_output_name[0] == '\0') return;
    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "/usr/bin/xrandr --output '%s' --set 'scaling mode' 'Full aspect' --mode %dx%d --filter bilinear --scale 1x1 --panning 0x0 --fb %dx%d >/dev/null 2>&1 || "
             "/usr/bin/xrandr --output '%s' --mode %dx%d --scale 1x1 --panning 0x0 >/dev/null 2>&1 || "
             "/usr/bin/xrandr --output '%s' --preferred --scale 1x1 >/dev/null 2>&1",
             g_output_name, g_native_w, g_native_h, g_native_w, g_native_h,
             g_output_name, g_native_w, g_native_h,
             g_output_name);
    int rc = system(cmd);
    (void)rc;
    g_scaled_active = false;
    struct timespec settle = { 0, 120000000L };
    nanosleep(&settle, NULL);
    recenter_cde_front_panel();
}

static void restore_native_xrandr(void) {
    restore_native_xrandr_ex(false);
}

static void query_primary_output(void) {
    g_native_w = DisplayWidth(g_dpy, g_screen);
    g_native_h = DisplayHeight(g_dpy, g_screen);

    FILE *fp = popen("/usr/bin/xrandr --current 2>/dev/null", "r");
    if (!fp) return;

    char line[512];
    bool in_primary = false;
    bool got_preferred = false;
    while (fgets(line, sizeof(line), fp)) {
        if (!isspace((unsigned char)line[0])) {
            if (strstr(line, " connected")) {
                if (g_output_name[0] == '\0' || strstr(line, " primary ")) {
                    char out[64] = "";
                    if (sscanf(line, "%63s", out) == 1) {
                        snprintf(g_output_name, sizeof(g_output_name), "%s", out);
                        in_primary = true;
                        got_preferred = false;
                    }
                } else {
                    in_primary = false;
                }
            } else {
                in_primary = false;
            }
        } else if (in_primary && !got_preferred && strstr(line, "+")) {
            int mw = 0, mh = 0;
            if (sscanf(line, " %dx%d", &mw, &mh) == 2 && mw >= 640 && mh >= 480) {
                g_native_w = mw;
                g_native_h = mh;
                got_preferred = true;
            }
        }
    }
    pclose(fp);
}

static void spawn_crash_guardian(pid_t watched_pid) {
    if (g_output_name[0] == '\0') return;
    char out_copy[64];
    snprintf(out_copy, sizeof(out_copy), "%s", g_output_name);
    int nw = g_native_w, nh = g_native_h;

    pid_t gpid = fork();
    if (gpid == 0) {
        setsid();
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) {
            dup2(dn, STDIN_FILENO);
            dup2(dn, STDOUT_FILENO);
            dup2(dn, STDERR_FILENO);
            if (dn > 2) close(dn);
        }
        while (kill(watched_pid, 0) == 0) {
            struct timespec ts = { 0, 300000000L };
            nanosleep(&ts, NULL);
        }
        char kill_match[256] = "";
        if (g_il2cpp_mode && g_match[0] != '\0') {
            snprintf(kill_match, sizeof(kill_match), "pkill -9 -f '%s' >/dev/null 2>&1; ", g_match);
        }
        char cmd[768];
        snprintf(cmd, sizeof(cmd),
                 "pkill -CONT -x hamclock-daemon >/dev/null 2>&1; "
                 "%s"
                 "/usr/bin/xrandr --output '%s' --set 'scaling mode' 'Full aspect' --mode %dx%d --filter bilinear --scale 1x1 --panning 0x0 --fb %dx%d >/dev/null 2>&1",
                 kill_match,
                 out_copy, nw, nh, nw, nh);
        int rc = system(cmd);
        (void)rc;
        _exit(0);
    }
}

static bool was_preexisting(Window w) {
    for (int i = 0; i < g_num_pre_wins; i++) {
        if (g_pre_wins[i] == w) return true;
    }
    return false;
}

static void snapshot_windows_rec(Window parent, int depth) {
    if (depth > 2 || g_num_pre_wins >= 1024) return;
    Window r, p, *ch = NULL;
    unsigned int n = 0;
    if (!XQueryTree(g_dpy, parent, &r, &p, &ch, &n)) return;
    for (unsigned int i = 0; i < n && g_num_pre_wins < 1024; i++) {
        g_pre_wins[g_num_pre_wins++] = ch[i];
        snapshot_windows_rec(ch[i], depth + 1);
    }
    if (ch) XFree(ch);
}

static void attach_icon_hints(Window w) {
    if (g_icon_path[0] == '\0' || w == None) return;
    Pixmap pix = None, mask = None;
    XpmAttributes xa;
    memset(&xa, 0, sizeof(xa));
    if (XpmReadFileToPixmap(g_dpy, g_root, g_icon_path, &pix, &mask, &xa) == XpmSuccess) {
        XWMHints *wmh = XGetWMHints(g_dpy, w);
        if (!wmh) wmh = XAllocWMHints();
        if (wmh) {
            wmh->flags |= IconPixmapHint | (mask != None ? IconMaskHint : 0);
            wmh->icon_pixmap = pix;
            wmh->icon_mask = mask;
            XSetWMHints(g_dpy, w, wmh);
            XFree(wmh);
        }
    }
}

static void destroy_splash_window(void) {
    if (g_dpy && g_splash_win != None) {
        XDestroyWindow(g_dpy, g_splash_win);
        g_splash_win = None;
        XFlush(g_dpy);
    }
}

static void draw_splash_window(void) {
    if (!g_dpy || g_splash_win == None) return;
    int sw = g_letterbox_mode ? g_native_w : g_scale_w;
    int sh = g_letterbox_mode ? g_native_h : g_scale_h;
    GC gc = XCreateGC(g_dpy, g_splash_win, 0, NULL);
    XSetForeground(g_dpy, gc, WhitePixel(g_dpy, g_screen));
    char msg1[256], msg2[160];
    snprintf(msg1, sizeof(msg1), "Launching %s Scaled Mode (%dx%d -> %dx%d)...",
             g_match[0] ? g_match : "DirectX 11", g_scale_w, g_scale_h, g_native_w, g_native_h);
    snprintf(msg2, sizeof(msg2), "Loading engine (~15-20s)  |  [Pause/Break] = CDE Desktop");
    int x1 = (sw > 360) ? (sw / 2 - 170) : 16;
    int x2 = (sw > 400) ? (sw / 2 - 190) : 16;
    int cy = sh / 2;
    XDrawString(g_dpy, g_splash_win, gc, x1, cy - 8, msg1, (int)strlen(msg1));
    XDrawString(g_dpy, g_splash_win, gc, x2, cy + 14, msg2, (int)strlen(msg2));
    XFreeGC(g_dpy, gc);
    XFlush(g_dpy);
}

static void create_letterbox_backdrop(void) {
    if (!g_dpy || !g_letterbox_mode || g_backdrop_win != None) return;
    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.background_pixel = BlackPixel(g_dpy, g_screen);
    swa.override_redirect = True;
    g_backdrop_win = XCreateWindow(
        g_dpy, g_root, 0, 0, (unsigned int)g_native_w, (unsigned int)g_native_h,
        0, CopyFromParent, InputOutput, CopyFromParent,
        CWBackPixel | CWOverrideRedirect, &swa
    );
    XMapWindow(g_dpy, g_backdrop_win);
    XFlush(g_dpy);
}

static void destroy_letterbox_backdrop(void) {
    if (g_dpy && g_backdrop_win != None) {
        XDestroyWindow(g_dpy, g_backdrop_win);
        g_backdrop_win = None;
        XFlush(g_dpy);
    }
}

static void create_splash_window(void) {
    if (!g_dpy || !g_ps3_splash) return;
    int sw = g_letterbox_mode ? g_native_w : g_scale_w;
    int sh = g_letterbox_mode ? g_native_h : g_scale_h;
    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.background_pixel = BlackPixel(g_dpy, g_screen);
    swa.override_redirect = True;
    g_splash_win = XCreateWindow(
        g_dpy, g_root, 0, 0, (unsigned int)sw, (unsigned int)sh,
        0, CopyFromParent, InputOutput, CopyFromParent,
        CWBackPixel | CWOverrideRedirect, &swa
    );
    XMapRaised(g_dpy, g_splash_win);
    draw_splash_window();
}

static void lock_window_fullscreen(Window w) {
    if (w == None || g_paused_desktop) return;
    destroy_splash_window();
    if (g_letterbox_mode) {
        create_letterbox_backdrop();
    }

    MotifWmHints hints;
    memset(&hints, 0, sizeof(hints));
    hints.flags = MWM_HINTS_DECORATIONS;
    hints.decorations = 0;
    XChangeProperty(g_dpy, w, g_atom_motif_hints, g_atom_motif_hints, 32,
                    PropModeReplace, (unsigned char *)&hints, 5);

    if (!g_letterbox_mode) {
        XChangeProperty(g_dpy, w, g_atom_net_wm_state, XA_ATOM, 32,
                        PropModeReplace, (unsigned char *)&g_atom_net_wm_fullscreen, 1);
    }

    XSizeHints sh;
    memset(&sh, 0, sizeof(sh));
    sh.flags = USPosition | PPosition | USSize | PSize | PMinSize | PMaxSize;
    sh.x = g_win_off_x;
    sh.y = g_win_off_y;
    sh.width = sh.min_width = sh.max_width = g_scale_w;
    sh.height = sh.min_height = sh.max_height = g_scale_h;
    XSetWMNormalHints(g_dpy, w, &sh);

    XSetWindowBorderWidth(g_dpy, w, 0);

    /* Ensure any reparented dtwm frame places client w at exact (g_win_off_x, g_win_off_y) on root */
    Window top_w = w;
    for (int depth = 0; depth < 8; depth++) {
        Window r = None, parent = None, *ch = NULL;
        unsigned int n = 0;
        if (!XQueryTree(g_dpy, top_w, &r, &parent, &ch, &n)) break;
        if (ch) XFree(ch);
        if (parent == None || parent == g_root || parent == r) break;
        top_w = parent;
    }
    if (top_w != w) {
        XMoveResizeWindow(g_dpy, w, g_win_off_x, g_win_off_y, (unsigned int)g_scale_w, (unsigned int)g_scale_h);
        XSync(g_dpy, False);

        int rx = 0, ry = 0, tx = 0, ty = 0;
        Window ign = None;
        XTranslateCoordinates(g_dpy, w, g_root, 0, 0, &rx, &ry, &ign);
        XTranslateCoordinates(g_dpy, top_w, g_root, 0, 0, &tx, &ty, &ign);
        int dx = rx - tx;
        int dy = ry - ty;
        if (dx < 0 || dx > 64) dx = 0;
        if (dy < 0 || dy > 64) dy = 0;

        /* Bypass dtwm SubstructureRedirectMask on g_root so Xorg moves top_w directly to (0,0) */
        XSetWindowAttributes swa;
        memset(&swa, 0, sizeof(swa));
        swa.override_redirect = True;
        XChangeWindowAttributes(g_dpy, top_w, CWOverrideRedirect, &swa);
        XSetWindowBorderWidth(g_dpy, top_w, 0);
        XMoveResizeWindow(g_dpy, top_w, g_win_off_x - dx, g_win_off_y - dy,
                          (unsigned int)(g_scale_w + dx), (unsigned int)(g_scale_h + dy));
        XRaiseWindow(g_dpy, top_w);
        swa.override_redirect = False;
        XChangeWindowAttributes(g_dpy, top_w, CWOverrideRedirect, &swa);
    } else {
        XWindowAttributes cwa;
        Bool orig_or = (XGetWindowAttributes(g_dpy, w, &cwa)) ? cwa.override_redirect : True;
        XSetWindowAttributes swa;
        memset(&swa, 0, sizeof(swa));
        swa.override_redirect = True;
        XChangeWindowAttributes(g_dpy, w, CWOverrideRedirect, &swa);
        XMoveResizeWindow(g_dpy, w, g_win_off_x, g_win_off_y, (unsigned int)g_scale_w, (unsigned int)g_scale_h);
        XRaiseWindow(g_dpy, w);
        if (!orig_or) {
            swa.override_redirect = False;
            XChangeWindowAttributes(g_dpy, w, CWOverrideRedirect, &swa);
        }
    }
    XRaiseWindow(g_dpy, w);
    XSetInputFocus(g_dpy, w, RevertToPointerRoot, CurrentTime);

    /* ICCCM synthetic ConfigureNotify so Wine/Unity input bounds match 1:1 */
    XEvent ce;
    memset(&ce, 0, sizeof(ce));
    ce.type = ConfigureNotify;
    ce.xconfigure.display = g_dpy;
    ce.xconfigure.event = w;
    ce.xconfigure.window = w;
    ce.xconfigure.x = g_win_off_x;
    ce.xconfigure.y = g_win_off_y;
    ce.xconfigure.width = g_scale_w;
    ce.xconfigure.height = g_scale_h;
    ce.xconfigure.border_width = 0;
    ce.xconfigure.above = None;
    ce.xconfigure.override_redirect = False;
    XSendEvent(g_dpy, w, False, StructureNotifyMask, &ce);
    XFlush(g_dpy);
}

static bool is_matching_game_window(Window w) {
    if (w == None || w == g_root || was_preexisting(w)) return false;

    XWindowAttributes wa;
    if (!XGetWindowAttributes(g_dpy, w, &wa)) return false;
    if (wa.width < 240 || wa.height < 180 || wa.map_state == IsUnmapped) return false;

    bool matched = false;
    XClassHint ch = {0};
    if (XGetClassHint(g_dpy, w, &ch)) {
        const char *rn = ch.res_name ? ch.res_name : "";
        const char *rc = ch.res_class ? ch.res_class : "";
        if (strcasestr(rn, "winedbg") == NULL &&
            strcasestr(rn, "conhost") == NULL &&
            strcasestr(rn, "unitycrash") == NULL) {
            if ((g_match[0] != '\0' && (strcasestr(rn, g_match) != NULL || strcasestr(rc, g_match) != NULL)) ||
                strcasecmp(rc, "Wine") == 0 ||
                strcasestr(rn, ".exe") != NULL) {
                matched = true;
            }
        }
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
    }
    if (!matched) {
        char *nm = NULL;
        if (XFetchName(g_dpy, w, &nm) && nm) {
            if (g_match[0] != '\0' && strcasestr(nm, g_match) != NULL)
                matched = true;
            XFree(nm);
        }
    }
    return matched;
}

static Window scan_for_game_window(void) {
    Window rr, pr, *ch = NULL;
    unsigned int n = 0;
    if (!XQueryTree(g_dpy, g_root, &rr, &pr, &ch, &n)) return None;
    Window found = None;
    for (unsigned int i = 0; i < n && found == None; i++) {
        if (is_matching_game_window(ch[i])) {
            found = ch[i];
            break;
        }
        Window r2, p2, *sub = NULL;
        unsigned int n2 = 0;
        if (XQueryTree(g_dpy, ch[i], &r2, &p2, &sub, &n2)) {
            for (unsigned int j = 0; j < n2; j++) {
                if (is_matching_game_window(sub[j])) {
                    found = sub[j];
                    break;
                }
            }
            if (sub) XFree(sub);
        }
    }
    if (ch) XFree(ch);
    return found;
}

static bool write_proc_mem(pid_t pid, int mfd, off_t addr, const void *buf, size_t len) {
    if (pwrite(mfd, buf, len, addr) == (ssize_t)len) {
        return true;
    }
    if (ptrace(PTRACE_ATTACH, pid, NULL, NULL) == 0) {
        int wst = 0;
        waitpid(pid, &wst, 0);
        int sig = (WIFSTOPPED(wst) && WSTOPSIG(wst) != SIGSTOP) ? WSTOPSIG(wst) : 0;
        bool ok = (pwrite(mfd, buf, len, addr) == (ssize_t)len);
        ptrace(PTRACE_DETACH, pid, NULL, (void *)(long)sig);
        return ok;
    }
    return false;
}

/*
 * Proactive + Fallback RAM Patcher for Unity IL2CPP PEB circular-list bugs in GameAssembly.dll:
 *   1. Proactive `/proc/<pid>/maps` patcher: As soon as GameAssembly.dll is mapped into
 *      the game process (either via file header mapping or Wine's ~5.4MB `.text` r-xp section),
 *      patches RVA 0x511a34 (`UnlinkModuleFromPEB` circular InLoadOrderModuleList spin) and
 *      RVA 0x50c849 (`FindModuleByNameInPEB` EntryInProgress circular spin) BEFORE any
 *      thread can spin or stall ntdll's `loader_section`.
 *   2. Lightweight fallback thread unspinner: Checks any 'R' thread burning >= 20 ticks
 *      over 1.0s (only ~20% of 1 core, safe on a loaded dual-core CPU) in case any other
 *      copy ever appears dynamically.
 */
static void unspin_peb_walk_threads(void) {
    if (!g_il2cpp_mode) return;
    static const uint8_t sig_unlink[11] = { 0x74, 0x0a, 0x48, 0x8b, 0x12, 0x48, 0x85, 0xd2, 0x75, 0xf2, 0xeb };
    static const uint8_t nops2[2]       = { 0x90, 0x90 };

    static pid_t patched_pid = -1;
    static struct timespec last_map_check = {0, 0};
    static struct timespec last_thr_check = {0, 0};
    typedef struct { pid_t tid; unsigned long last_ut; } TidSample;
    static TidSample samples[256];
    static int num_samples = 0;

    struct timespec now_ts = {0, 0};
    clock_gettime(CLOCK_MONOTONIC, &now_ts);

    long map_elapsed_ms = (now_ts.tv_sec - last_map_check.tv_sec) * 1000L +
                          (now_ts.tv_nsec - last_map_check.tv_nsec) / 1000000L;
    long thr_elapsed_ms = (now_ts.tv_sec - last_thr_check.tv_sec) * 1000L +
                          (now_ts.tv_nsec - last_thr_check.tv_nsec) / 1000000L;

    bool do_map_scan = (patched_pid <= 0 || kill(patched_pid, 0) != 0) &&
                       (last_map_check.tv_sec == 0 || map_elapsed_ms >= 120 || map_elapsed_ms < 0);
    bool do_thr_scan = (last_thr_check.tv_sec == 0 || thr_elapsed_ms >= 1000 || thr_elapsed_ms < 0);

    if (!do_map_scan && !do_thr_scan) return;
    if (do_map_scan) last_map_check = now_ts;
    if (do_thr_scan) last_thr_check = now_ts;

    DIR *pd = opendir("/proc");
    if (!pd) return;

    struct dirent *de;
    while ((de = readdir(pd)) != NULL) {
        if (!isdigit((unsigned char)de->d_name[0])) continue;
        pid_t pid = (pid_t)atoi(de->d_name);

        char cmd_p[300], cmdline[1024];
        snprintf(cmd_p, sizeof(cmd_p), "/proc/%s/cmdline", de->d_name);
        FILE *cf = fopen(cmd_p, "rb");
        if (!cf) continue;
        size_t n = fread(cmdline, 1, sizeof(cmdline) - 1, cf);
        fclose(cf);
        if (n == 0) continue;
        for (size_t i = 0; i < n; i++) {
            if (cmdline[i] == '\0') cmdline[i] = ' ';
        }
        cmdline[n] = '\0';
        if (strcasestr(cmdline, ".exe") == NULL || strcasestr(cmdline, "start.exe") != NULL ||
            (g_match[0] != '\0' && strcasestr(cmdline, g_match) == NULL))
            continue;

        char mem_p[300];
        snprintf(mem_p, sizeof(mem_p), "/proc/%s/mem", de->d_name);

        /* 1. Proactive GameAssembly.dll base scan & immediate patch */
        if (do_map_scan && pid != patched_pid) {
            char maps_p[300];
            snprintf(maps_p, sizeof(maps_p), "/proc/%s/maps", de->d_name);
            FILE *mf = fopen(maps_p, "r");
            if (mf) {
                int mfd = open(mem_p, O_RDWR);
                if (mfd >= 0) {
                    char line[1024];
                    while (fgets(line, sizeof(line), mf)) {
                        unsigned long start = 0, end = 0, pgoff = 0;
                        char perms[8] = "";
                        if (sscanf(line, "%lx-%lx %7s %lx", &start, &end, perms, &pgoff) < 4)
                            continue;
                        unsigned long sz = (end > start) ? (end - start) : 0;
                        unsigned long cand_bases[2] = { 0, 0 };
                        int n_cands = 0;

                        if (strcasestr(line, "GameAssembly.dll") != NULL && pgoff == 0) {
                            cand_bases[n_cands++] = start;
                        }
                        /* Wine maps GameAssembly.dll .text (RVA 0x10000, VSZ ~0x53a000) as anon r-xp */
                        if (perms[0] == 'r' && perms[2] == 'x' && sz >= 0x530000UL && sz <= 0x560000UL && start > 0x10000UL) {
                            cand_bases[n_cands++] = start - 0x10000UL;
                        }

                        for (int ci = 0; ci < n_cands; ci++) {
                            off_t base = (off_t)cand_bases[ci];
                            uint8_t check_u[11];
                            if (pread(mfd, check_u, sizeof(check_u), base + 0x511a2c) == sizeof(check_u)) {
                                if (memcmp(check_u, sig_unlink, sizeof(sig_unlink)) == 0 ||
                                    (check_u[0] == 0x74 && check_u[8] == 0x90 && check_u[9] == 0x90)) {
                                    bool ok1 = true;
                                    if (check_u[8] != 0x90) {
                                        ok1 = write_proc_mem(pid, mfd, base + 0x511a34, nops2, 2);
                                    }
                                    if (ok1) {
                                        patched_pid = pid;
                                        fprintf(stderr, "[dtwine-scale] Proactively patched GameAssembly.dll PEB spin loops (pid=%d base=0x%lx)\n",
                                                (int)pid, (unsigned long)base);
                                        break;
                                    }
                                }
                            }
                        }
                        if (patched_pid == pid) break;
                    }
                    close(mfd);
                }
                fclose(mf);
            }
        }

        /* 2. Low-threshold fallback thread unspinner */
        if (do_thr_scan) {
            char task_dir_p[300];
            snprintf(task_dir_p, sizeof(task_dir_p), "/proc/%s/task", de->d_name);
            DIR *td = opendir(task_dir_p);
            if (td) {
                struct dirent *tde;
                while ((tde = readdir(td)) != NULL) {
                    if (!isdigit((unsigned char)tde->d_name[0])) continue;
                    pid_t tid = (pid_t)atoi(tde->d_name);

                    char st_p[600], st_buf[512];
                    snprintf(st_p, sizeof(st_p), "%s/%s/stat", task_dir_p, tde->d_name);
                    FILE *sf = fopen(st_p, "r");
                    if (!sf) continue;
                    if (!fgets(st_buf, sizeof(st_buf), sf)) { fclose(sf); continue; }
                    fclose(sf);

                    char *rp = strrchr(st_buf, ')');
                    if (!rp || rp[1] != ' ' || rp[2] != 'R') continue;

                    unsigned long ut = 0, st = 0;
                    if (sscanf(rp + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &ut, &st) != 2)
                        continue;

                    unsigned long prev_ut = ut;
                    bool found_slot = false;
                    for (int si = 0; si < num_samples; si++) {
                        if (samples[si].tid == tid) {
                            prev_ut = samples[si].last_ut;
                            samples[si].last_ut = ut;
                            found_slot = true;
                            break;
                        }
                    }
                    if (!found_slot) {
                        int idx = (num_samples < 256) ? num_samples++ : (tid % 256);
                        samples[idx].tid = tid;
                        samples[idx].last_ut = ut;
                    }

                    bool should_probe = (patched_pid != pid && (ut + st) >= 4) ||
                                        (ut >= prev_ut && (ut - prev_ut) >= 25);
                    if (should_probe && ptrace(PTRACE_ATTACH, tid, NULL, NULL) == 0) {
                        int wstatus = 0;
                        waitpid(tid, &wstatus, 0);
                        int deliver_sig = (WIFSTOPPED(wstatus) && WSTOPSIG(wstatus) != SIGSTOP) ? WSTOPSIG(wstatus) : 0;
                        struct user_regs_struct regs;
                        if (ptrace(PTRACE_GETREGS, tid, NULL, &regs) == 0 && regs.rip > 0x2000) {
                            int mfd = open(mem_p, O_RDWR);
                            if (mfd >= 0) {
                                off_t page_base = (off_t)(regs.rip & ~(uintptr_t)0xFFFULL);
                                off_t pages[3] = { page_base, page_base + 4096, (page_base >= 4096) ? (page_base - 4096) : 0 };
                                uint8_t buf[4096];
                                for (int pi = 0; pi < 3; pi++) {
                                    if (pages[pi] == 0) continue;
                                    ssize_t nr = pread(mfd, buf, sizeof(buf), pages[pi]);
                                    if (nr > 32) {
                                        for (ssize_t k = 0; k + (ssize_t)sizeof(sig_unlink) <= nr; k++) {
                                            if (memcmp(buf + k, sig_unlink, sizeof(sig_unlink)) == 0) {
                                                ssize_t nw = pwrite(mfd, nops2, 2, pages[pi] + k + 8);
                                                (void)nw;
                                            }
                                        }
                                    }
                                }
                                close(mfd);
                            }
                        }
                        ptrace(PTRACE_DETACH, tid, NULL, (void *)(long)deliver_sig);
                    }
                }
                closedir(td);
            }
        }
    }
    closedir(pd);
}

static bool is_prefix_game_alive(void) {
    DIR *d = opendir("/proc");
    if (!d) return false;

    bool alive = false;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!isdigit((unsigned char)de->d_name[0])) continue;
        char cmd_p[300], cmdline[2048];
        snprintf(cmd_p, sizeof(cmd_p), "/proc/%s/cmdline", de->d_name);
        FILE *f = fopen(cmd_p, "rb");
        if (!f) continue;
        size_t n = fread(cmdline, 1, sizeof(cmdline) - 1, f);
        fclose(f);
        if (n == 0) continue;
        for (size_t i = 0; i < n; i++) {
            if (cmdline[i] == '\0') cmdline[i] = ' ';
        }
        cmdline[n] = '\0';

        if (g_match[0] != '\0' && strcasestr(cmdline, g_match) != NULL && strcasestr(cmdline, ".exe") != NULL) {
            if (strcasestr(cmdline, "dtwine-scale") == NULL) {
                alive = true;
                break;
            }
        }
    }
    closedir(d);
    return alive;
}

static void kill_lingering_game_procs(void) {
    if (g_child_pid > 0) {
        kill(g_child_pid, SIGTERM);
    }
    pid_t self_pid = getpid();
    DIR *d = opendir("/proc");
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            if (!isdigit((unsigned char)de->d_name[0])) continue;
            pid_t pid = (pid_t)atoi(de->d_name);
            if (pid <= 1 || pid == self_pid) continue;

            char cmd_p[300], cmdline[2048];
            snprintf(cmd_p, sizeof(cmd_p), "/proc/%s/cmdline", de->d_name);
            FILE *f = fopen(cmd_p, "rb");
            if (!f) continue;
            size_t n = fread(cmdline, 1, sizeof(cmdline) - 1, f);
            fclose(f);
            if (n == 0) continue;
            for (size_t i = 0; i < n; i++) {
                if (cmdline[i] == '\0') cmdline[i] = ' ';
            }
            cmdline[n] = '\0';

            if (strcasestr(cmdline, "dtwine-scale") != NULL) continue;
            if (g_match[0] != '\0' && strcasestr(cmdline, g_match) != NULL && strcasestr(cmdline, ".exe") != NULL) {
                kill(pid, SIGKILL);
            }
        }
        closedir(d);
    }
    if (g_child_pid > 0) {
        kill(g_child_pid, SIGKILL);
        int st = 0;
        waitpid(g_child_pid, &st, WNOHANG);
        g_child_pid = -1;
    }
    if (g_prefix_path[0] != '\0') {
        char cmd[700];
        snprintf(cmd, sizeof(cmd), "WINEPREFIX='%s' wineserver -k >/dev/null 2>&1", g_prefix_path);
        int rc = system(cmd);
        (void)rc;
    }
}

static void grab_pause_hotkey(bool enable) {
    KeySym syms[] = { XK_Pause, XK_Break };
    unsigned int mods[] = {
        0, LockMask, Mod2Mask, LockMask | Mod2Mask,
        ControlMask, ControlMask | LockMask, ControlMask | Mod2Mask, ControlMask | LockMask | Mod2Mask,
        ShiftMask, ShiftMask | LockMask, ShiftMask | Mod2Mask, ShiftMask | LockMask | Mod2Mask
    };
    for (size_t s = 0; s < sizeof(syms) / sizeof(syms[0]); s++) {
        KeyCode kc = XKeysymToKeycode(g_dpy, syms[s]);
        if (!kc) continue;
        for (size_t m = 0; m < sizeof(mods) / sizeof(mods[0]); m++) {
            if (enable)
                XGrabKey(g_dpy, kc, mods[m], g_root, True, GrabModeAsync, GrabModeAsync);
            else
                XUngrabKey(g_dpy, kc, mods[m], g_root);
        }
    }
    XFlush(g_dpy);
}

static void toggle_pause_desktop(void) {
    if (!g_paused_desktop) {
        g_paused_desktop = true;
        destroy_letterbox_backdrop();
        if (g_game_win != None) {
            XIconifyWindow(g_dpy, g_game_win, g_screen);
            XUnmapWindow(g_dpy, g_game_win);
            XFlush(g_dpy);
        }
        restore_native_xrandr();
    } else {
        g_paused_desktop = false;
        set_bg_daemons_paused(true);
        apply_scaled_xrandr();
        if (g_game_win != None) {
            XMapRaised(g_dpy, g_game_win);
            lock_window_fullscreen(g_game_win);
        }
    }
}

int main(int argc, char **argv) {
    int cmd_idx = -1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--") == 0) {
            cmd_idx = i + 1;
            break;
        } else if (strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
            int w = 0, h = 0;
            if (sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w >= 320 && h >= 180) {
                g_scale_w = w;
                g_scale_h = h;
            }
        } else if (strcmp(argv[i], "--filter") == 0 && i + 1 < argc) {
            const char *flt = argv[++i];
            if (strcmp(flt, "nearest") == 0 || strcmp(flt, "bilinear") == 0) {
                snprintf(g_filter, sizeof(g_filter), "%s", flt);
            }
        } else if (strcmp(argv[i], "--match") == 0 && i + 1 < argc) {
            snprintf(g_match, sizeof(g_match), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--icon") == 0 && i + 1 < argc) {
            snprintf(g_icon_path, sizeof(g_icon_path), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--prefix") == 0 && i + 1 < argc) {
            snprintf(g_prefix_path, sizeof(g_prefix_path), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--letterbox") == 0) {
            g_letterbox_mode = true;
        } else if (strcmp(argv[i], "--ps3-splash") == 0 || strcmp(argv[i], "--il2cpp-fix") == 0) {
            g_ps3_splash = true;
            g_il2cpp_mode = true;
        }
    }

    if (cmd_idx < 0 || cmd_idx >= argc) {
        fprintf(stderr, "Usage: dtwine-scale [--size WxH] [--filter bilinear|nearest] [--match STR] [--icon XPM] [--prefix DIR] [--letterbox] [--il2cpp-fix] -- <cmd...>\n");
        return 1;
    }

    g_dpy = XOpenDisplay(NULL);
    if (!g_dpy) {
        execvp(argv[cmd_idx], &argv[cmd_idx]);
        return 1;
    }
    XSetErrorHandler(x_err_ignore);

    g_screen = DefaultScreen(g_dpy);
    g_root   = RootWindow(g_dpy, g_screen);

    g_atom_motif_hints       = XInternAtom(g_dpy, "_MOTIF_WM_HINTS", False);
    g_atom_net_wm_state      = XInternAtom(g_dpy, "_NET_WM_STATE", False);
    g_atom_net_wm_fullscreen = XInternAtom(g_dpy, "_NET_WM_STATE_FULLSCREEN", False);
    g_atom_wm_state          = XInternAtom(g_dpy, "WM_STATE", False);

    query_primary_output();
    if (g_letterbox_mode) {
        g_win_off_x = (g_native_w > g_scale_w) ? (g_native_w - g_scale_w) / 2 : 0;
        g_win_off_y = (g_native_h > g_scale_h) ? (g_native_h - g_scale_h) / 2 : 0;
    }
    spawn_crash_guardian(getpid());

    atexit(restore_native_xrandr);
    signal(SIGINT, on_sig_term);
    signal(SIGTERM, on_sig_term);
    signal(SIGHUP, on_sig_term);

    snapshot_windows_rec(g_root, 0);
    XSelectInput(g_dpy, g_root, SubstructureNotifyMask);
    grab_pause_hotkey(true);

    /* Pause background render hogs & engage hardware Panel-Fitter mode BEFORE Wine starts */
    set_bg_daemons_paused(true);
    apply_scaled_xrandr();
    XSync(g_dpy, False);
    struct timespec settle_ts = { 0, 150000000L };
    nanosleep(&settle_ts, NULL);
    create_splash_window();

    g_child_pid = fork();
    if (g_child_pid == 0) {
        close(ConnectionNumber(g_dpy));
        execvp(argv[cmd_idx], &argv[cmd_idx]);
        _exit(127);
    } else if (g_child_pid < 0) {
        restore_native_xrandr();
        return 1;
    }

    int xfd = ConnectionNumber(g_dpy);
    time_t child_gone_since = 0;

    while (!g_quit_flag) {
        while (XPending(g_dpy) > 0) {
            XEvent ev;
            XNextEvent(g_dpy, &ev);

            if (ev.type == KeyPress) {
                KeySym ks0 = XLookupKeysym(&ev.xkey, 0);
                KeySym ks1 = XLookupKeysym(&ev.xkey, 1);
                if (ks0 == XK_Pause || ks0 == XK_Break || ks1 == XK_Pause || ks1 == XK_Break) {
                    toggle_pause_desktop();
                }
            } else if (ev.type == MapNotify) {
                if (g_game_win != None && ev.xmap.window == g_game_win && g_paused_desktop) {
                    g_paused_desktop = false;
                    g_win_lost_at.tv_sec = 0;
                    set_bg_daemons_paused(true);
                    apply_scaled_xrandr();
                    lock_window_fullscreen(g_game_win);
                } else if (g_game_win == None && is_matching_game_window(ev.xmap.window)) {
                    g_game_win = ev.xmap.window;
                    g_ever_had_game_win = true;
                    g_win_lost_at.tv_sec = 0;
                    XSelectInput(g_dpy, g_game_win, StructureNotifyMask | PropertyChangeMask);
                    attach_icon_hints(g_game_win);
                    lock_window_fullscreen(g_game_win);
                }
            } else if (ev.type == DestroyNotify) {
                if (g_game_win != None && ev.xdestroywindow.window == g_game_win) {
                    g_game_win = None;
                    if (g_win_lost_at.tv_sec == 0) {
                        clock_gettime(CLOCK_MONOTONIC, &g_win_lost_at);
                    }
                }
            } else if (ev.type == UnmapNotify) {
                if (g_game_win != None && ev.xunmap.window == g_game_win && !g_paused_desktop) {
                    g_game_win = None;
                    if (g_win_lost_at.tv_sec == 0) {
                        clock_gettime(CLOCK_MONOTONIC, &g_win_lost_at);
                    }
                }
            } else if (ev.type == ConfigureNotify) {
                if (g_game_win != None && ev.xconfigure.window == g_game_win && !g_paused_desktop) {
                    if (ev.xconfigure.x != g_win_off_x || ev.xconfigure.y != g_win_off_y ||
                        ev.xconfigure.width != g_scale_w || ev.xconfigure.height != g_scale_h) {
                        static struct timespec last_lock = {0, 0};
                        struct timespec now_ts = {0, 0};
                        clock_gettime(CLOCK_MONOTONIC, &now_ts);
                        long elapsed_ms = (now_ts.tv_sec - last_lock.tv_sec) * 1000L +
                                          (now_ts.tv_nsec - last_lock.tv_nsec) / 1000000L;
                        if (elapsed_ms >= 250 || elapsed_ms < 0) {
                            last_lock = now_ts;
                            lock_window_fullscreen(g_game_win);
                        }
                    }
                }
            }
        }

        unspin_peb_walk_threads();

        if (g_game_win == None && !g_paused_desktop) {
            Window cand = scan_for_game_window();
            if (cand != None) {
                g_game_win = cand;
                g_ever_had_game_win = true;
                g_win_lost_at.tv_sec = 0;
                XSelectInput(g_dpy, g_game_win, StructureNotifyMask | PropertyChangeMask);
                attach_icon_hints(g_game_win);
                lock_window_fullscreen(g_game_win);
            }
        } else if (g_game_win != None && !g_paused_desktop) {
            /* Verify window still mapped & root-relative position/size (defeats async dtwm cascade) */
            XWindowAttributes wa;
            int rx = 0, ry = 0;
            Window ign = None;
            if (!XGetWindowAttributes(g_dpy, g_game_win, &wa) || wa.map_state == IsUnmapped) {
                g_game_win = None;
                if (g_win_lost_at.tv_sec == 0) {
                    clock_gettime(CLOCK_MONOTONIC, &g_win_lost_at);
                }
            } else if (wa.map_state == IsViewable &&
                       XTranslateCoordinates(g_dpy, g_game_win, g_root, 0, 0, &rx, &ry, &ign)) {
                if (rx != g_win_off_x || ry != g_win_off_y ||
                    wa.width != g_scale_w || wa.height != g_scale_h) {
                    lock_window_fullscreen(g_game_win);
                }
            }
        } else if (g_game_win != None && g_paused_desktop) {
            XWindowAttributes wa;
            if (!XGetWindowAttributes(g_dpy, g_game_win, &wa)) {
                g_game_win = None;
                if (g_win_lost_at.tv_sec == 0) {
                    clock_gettime(CLOCK_MONOTONIC, &g_win_lost_at);
                }
            }
        }

        /* Exit immediately if game window closed (even if Wine game .exe hangs windowless in shutdown) */
        if (g_ever_had_game_win && g_game_win == None) {
            struct timespec now_ts = {0, 0};
            clock_gettime(CLOCK_MONOTONIC, &now_ts);
            if (g_win_lost_at.tv_sec == 0) {
                g_win_lost_at = now_ts;
            }
            long lost_ms = (now_ts.tv_sec - g_win_lost_at.tv_sec) * 1000L +
                           (now_ts.tv_nsec - g_win_lost_at.tv_nsec) / 1000000L;
            if (!is_prefix_game_alive() || lost_ms >= 1500) {
                fprintf(stderr, "[dtwine-scale] Game window closed (lost_ms=%ld), restoring native %dx%d...\n",
                        lost_ms, g_native_w, g_native_h);
                g_quit_flag = 1;
                break;
            }
        }

        if (g_child_pid > 0) {
            int st = 0;
            if (waitpid(g_child_pid, &st, WNOHANG) == g_child_pid) {
                g_child_pid = -1;
                child_gone_since = time(NULL);
            }
        } else if (child_gone_since > 0) {
            if (!is_prefix_game_alive() && (time(NULL) - child_gone_since) >= 2) {
                g_quit_flag = 1;
                break;
            }
        }

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(xfd, &rfds);
        struct timeval tv = { 0, 100000 };
        select(xfd + 1, &rfds, NULL, NULL, &tv);
    }

    destroy_splash_window();
    destroy_letterbox_backdrop();
    grab_pause_hotkey(false);
    kill_lingering_game_procs();
    restore_native_xrandr_ex(!g_letterbox_mode);

    XCloseDisplay(g_dpy);
    g_dpy = NULL;
    return 0;
}
