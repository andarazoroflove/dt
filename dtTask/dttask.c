/*
 * dttask.c — dtTask: Native OSF/Motif Always-On-Top Task & Hung Program Manager for CDE
 *
 * Window title: "dtTask"
 * Workspace menu entry: "Task Manager"  |  Global shortcut: Ctrl+Alt+Delete
 *
 * Features:
 *   - Instant native X11/Motif launch (<30ms), dark CDE workstation palette.
 *   - Single-instance raise: pressing Ctrl+Alt+Delete when dtTask is already open
 *     immediately raises & focuses the existing dtTask window above everything.
 *   - Genuine X11 root-stack Always-On-Top enforcement (works under CDE dtwm AND
 *     above borderless/override-redirect fullscreen Wine games & scaled modes).
 *   - Auto-clamps geometry to fit even 640x480 / 800x600 XRandR game modes.
 *   - Correlates live X11 windows (_NET_WM_PID / WM_NAME / WM_CLASS) with /proc
 *     CPU% and RSS memory, with sticky PID selection across live refreshes.
 *   - Actions:
 *       * End Task (WM_DELETE_WINDOW + SIGTERM)
 *       * Force Kill (-9 SIGKILL + process group / Wine .exe cleanup)
 *       * Click Window to Kill (crosshair picker -> XKillClient + SIGKILL)
 *       * Reset Wine & Screen (kills hung Wine games + restores native eDP-1 XRandR)
 */

#define _GNU_SOURCE
#include "cde_motif_theme.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <X11/xpm.h>

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define MAX_PROCS     512
#define MAX_WIN_MAP   256
#define REFRESH_MS    1500

typedef struct {
    pid_t          pid;
    unsigned long  utime_ticks;
    unsigned long  stime_ticks;
} PrevProcTicks;

typedef struct {
    Window win;
    pid_t  pid;
    char   title[128];
    char   res_class[64];
} WinEntry;

typedef struct {
    pid_t         pid;
    pid_t         ppid;
    char          state;
    double        cpu_pct;
    double        mem_mb;
    Window        win;
    bool          has_window;
    bool          is_wine;
    bool          is_gui_app;
    char          comm[64];
    char          display_name[192];
    char          cmdline[256];
} TaskRow;

static const char *g_dttask_icon_xpm[] = {
    "32 32 7 1",
    " 	c None",
    ".	c #141820",
    "+	c #2A303C",
    "@	c #687285",
    "#	c #CBD5E0",
    "$	c #4FD1C5",
    "%	c #E53E3E",
    "  ............................  ",
    " .############################. ",
    " .#++++++++++++++++++++++++++@. ",
    " .#+........................+@. ",
    " .#+.$$$$$$$$$$$$$$$$$$$$$$.+@. ",
    " .#+........................+@. ",
    " .#+...$........$........$..+@. ",
    " .#+..$$$......$$.......$$$.+@. ",
    " .#+..$.$.....$.$......$..$.+@. ",
    " .#+.$$..$...$..$$....$$..$$+@. ",
    " .#+.$...$$.$$...$...$$....$+@. ",
    " .#+......$$$....$$$$$......+@. ",
    " .#+........................+@. ",
    " .#+@@@@@@@@@@@@@@@@@@@@@@@@+@. ",
    " .#++++++++++++++++++++++++++@. ",
    " .#+........................+@. ",
    " .#+.$$$$$$..####..########.+@. ",
    " .#+........................+@. ",
    " .#+.%%%%%%..####..########.+@. ",
    " .#+........................+@. ",
    " .#+.$$$$$$..####..########.+@. ",
    " .#+........................+@. ",
    " .#+@@@@@@@@@@@@@@@@@@@@@@@@+@. ",
    " .#++++++++++++++++++++++++++@. ",
    " .#+..######..%%%%%%..####..+@. ",
    " .#+..######..%%%%%%..####..+@. ",
    " .#++++++++++++++++++++++++++@. ",
    " .@@@@@@@@@@@@@@@@@@@@@@@@@@@@. ",
    "  ............................  ",
    "                                ",
    "                                ",
    "                                "
};

static XtAppContext   g_app;
static CdeDarkPalette g_pal;
static Display       *g_dpy = NULL;
static int            g_scr = 0;
static Window         g_root = None;
static Widget         g_toplevel = NULL;
static Widget         g_hdr_lbl = NULL;
static Widget         g_status_lbl = NULL;
static Widget         g_list = NULL;
static Widget         g_filter_tf = NULL;
static Widget         g_rb_apps = NULL;
static Widget         g_rb_all = NULL;
static Widget         g_rb_sort_cpu = NULL;
static Widget         g_rb_sort_mem = NULL;
static Widget         g_rb_sort_name = NULL;
static Widget         g_chk_ontop = NULL;

static Atom g_xa_net_wm_pid = None;
static Atom g_xa_net_wm_name = None;
static Atom g_xa_utf8_string = None;
static Atom g_xa_wm_protocols = None;
static Atom g_xa_wm_delete_window = None;
static Atom g_xa_net_wm_state = None;
static Atom g_xa_net_wm_state_above = None;

static bool g_show_all_procs = false;
static bool g_demo_mode = false;
static int  g_sort_mode = 0; /* 0 = CPU, 1 = MEM, 2 = NAME */
static bool g_always_on_top = true;

static TaskRow       g_rows[MAX_PROCS];
static int           g_num_rows = 0;
static pid_t         g_selected_pid = -1;
static Window        g_selected_win = None;

static PrevProcTicks g_prev_procs[2048];
static int           g_num_prev_procs = 0;
static unsigned long long g_prev_total_jiffies = 0;
static unsigned long long g_prev_idle_jiffies = 0;
static int           g_num_cpu_cores = 1;

static int x_err_ignore(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    return 0;
}

static void set_status_msg(const char *msg) {
    if (g_status_lbl) {
        cde_set_label_text(g_status_lbl, msg);
    }
}

/* Walk up to the direct child of root (dtwm frame if reparented) */
static Window get_root_frame_window(Display *dpy, Window root, Window w) {
    Window cur = w;
    for (int depth = 0; depth < 8 && cur != None; depth++) {
        Window r = None, parent = None, *ch = NULL;
        unsigned int n = 0;
        if (!XQueryTree(dpy, cur, &r, &parent, &ch, &n)) break;
        if (ch) XFree(ch);
        if (parent == None || parent == root || parent == r) return cur;
        cur = parent;
    }
    return cur;
}

/* Raise a window's top-level frame above ALL windows on root (including fullscreen/override-redirect) */
static void force_raise_above_everything(Display *dpy, Window root, Window client_w, bool focus_it) {
    if (!dpy || client_w == None) return;

    XMapRaised(dpy, client_w);
    Window top_w = get_root_frame_window(dpy, root, client_w);
    if (top_w != None && top_w != client_w) {
        XMapRaised(dpy, top_w);
    }

    if (g_xa_net_wm_state != None && g_xa_net_wm_state_above != None) {
        XChangeProperty(dpy, client_w, g_xa_net_wm_state, XA_ATOM, 32,
                        PropModeReplace, (unsigned char *)&g_xa_net_wm_state_above, 1);
    }

    if (top_w != None) {
        XWindowAttributes wa;
        Bool orig_or = (XGetWindowAttributes(dpy, top_w, &wa)) ? wa.override_redirect : False;
        XSetWindowAttributes swa;
        memset(&swa, 0, sizeof(swa));
        swa.override_redirect = True;
        XChangeWindowAttributes(dpy, top_w, CWOverrideRedirect, &swa);
        XRaiseWindow(dpy, top_w);
        if (!orig_or) {
            swa.override_redirect = False;
            XChangeWindowAttributes(dpy, top_w, CWOverrideRedirect, &swa);
        }
    }

    if (focus_it) {
        XSetInputFocus(dpy, client_w, RevertToPointerRoot, CurrentTime);
    }
    XFlush(dpy);
}

/* If an instance of dtTask is already open, raise & focus it instead of opening duplicates */
static Window find_existing_dttask_rec(Display *dpy, Window w, int depth) {
    if (depth > 4) return None;
    XClassHint ch = {NULL, NULL};
    if (XGetClassHint(dpy, w, &ch)) {
        bool match = (ch.res_class && strcmp(ch.res_class, "DtTask") == 0);
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
        if (match) return w;
    }
    Window r, p, *kids = NULL;
    unsigned int nk = 0;
    if (!XQueryTree(dpy, w, &r, &p, &kids, &nk) || !kids) return None;
    Window found = None;
    for (unsigned int i = 0; i < nk && found == None; i++) {
        found = find_existing_dttask_rec(dpy, kids[i], depth + 1);
    }
    XFree(kids);
    return found;
}

static bool raise_existing_instance_if_any(void) {
    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) return false;
    XSetErrorHandler(x_err_ignore);
    int scr = DefaultScreen(dpy);
    Window root = RootWindow(dpy, scr);

    g_xa_net_wm_state       = XInternAtom(dpy, "_NET_WM_STATE", False);
    g_xa_net_wm_state_above = XInternAtom(dpy, "_NET_WM_STATE_ABOVE", False);

    Window existing = find_existing_dttask_rec(dpy, root, 0);
    if (existing != None) {
        Window top_w = get_root_frame_window(dpy, root, existing);
        XWindowAttributes rwa, twa;
        if (XGetWindowAttributes(dpy, root, &rwa) && XGetWindowAttributes(dpy, top_w, &twa)) {
            if (twa.x + 40 > rwa.width || twa.y + 40 > rwa.height || twa.x + twa.width < 40 || twa.y < 0) {
                int nx = (rwa.width > twa.width) ? (rwa.width - twa.width) / 2 : 8;
                int ny = (rwa.height > twa.height) ? (rwa.height - twa.height) / 2 : 8;
                XMoveWindow(dpy, top_w, nx, ny);
            }
        }
        force_raise_above_everything(dpy, root, existing, true);
        XSync(dpy, False);
        XCloseDisplay(dpy);
        return true;
    }
    XCloseDisplay(dpy);
    return false;
}

static bool is_front_panel_tree(Display *dpy, Window w) {
    XClassHint ch = {NULL, NULL};
    if (XGetClassHint(dpy, w, &ch)) {
        bool fp = (ch.res_name && strcmp(ch.res_name, "FrontPanel") == 0) ||
                  (ch.res_class && strcmp(ch.res_class, "Dtwm") == 0);
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
        if (fp) return true;
    }
    Window r, p, *kids = NULL;
    unsigned int nk = 0;
    if (!XQueryTree(dpy, w, &r, &p, &kids, &nk) || !kids) return false;
    bool found = false;
    for (unsigned int i = 0; i < nk && !found; i++) {
        XClassHint kch = {NULL, NULL};
        if (XGetClassHint(dpy, kids[i], &kch)) {
            if (kch.res_name && strcmp(kch.res_name, "FrontPanel") == 0) found = true;
            if (kch.res_name) XFree(kch.res_name);
            if (kch.res_class) XFree(kch.res_class);
        }
        if (!found) {
            Window r2, p2, *kids2 = NULL;
            unsigned int nk2 = 0;
            if (XQueryTree(dpy, kids[i], &r2, &p2, &kids2, &nk2) && kids2) {
                for (unsigned int m = 0; m < nk2 && !found; m++) {
                    XClassHint mch = {NULL, NULL};
                    if (XGetClassHint(dpy, kids2[m], &mch)) {
                        if (mch.res_name && strcmp(mch.res_name, "FrontPanel") == 0) found = true;
                        if (mch.res_name) XFree(mch.res_name);
                        if (mch.res_class) XFree(mch.res_class);
                    }
                }
                XFree(kids2);
            }
        }
    }
    XFree(kids);
    return found;
}

/* Keep dtTask above all normal & fullscreen windows, while letting Windows-key FrontPanel raise work */
static void maintain_always_on_top(bool force_focus) {
    if (!g_always_on_top || !g_dpy || !g_toplevel || !XtIsRealized(g_toplevel)) return;
    Window my_client = XtWindow(g_toplevel);
    if (my_client == None) return;

    if (force_focus) {
        force_raise_above_everything(g_dpy, g_root, my_client, true);
        return;
    }

    Window my_top = get_root_frame_window(g_dpy, g_root, my_client);
    Window rr, pr, *tops = NULL;
    unsigned int ntops = 0;
    if (!XQueryTree(g_dpy, g_root, &rr, &pr, &tops, &ntops) || !tops) return;

    int my_idx = -1;
    bool obscured_by_app = false;
    for (unsigned int i = 0; i < ntops; i++) {
        if (tops[i] == my_top) {
            my_idx = (int)i;
        } else if (my_idx >= 0) {
            XWindowAttributes wa;
            if (!XGetWindowAttributes(g_dpy, tops[i], &wa) || wa.map_state != IsViewable)
                continue;
            /* Ignore small override-redirect popup menus / tooltips and CDE FrontPanel */
            if (wa.override_redirect && wa.width < 520 && wa.height < 520)
                continue;
            if (is_front_panel_tree(g_dpy, tops[i]))
                continue;
            obscured_by_app = true;
            break;
        }
    }
    XFree(tops);

    if (obscured_by_app) {
        force_raise_above_everything(g_dpy, g_root, my_client, false);
    }
}

static pid_t get_window_pid(Display *dpy, Window w) {
    if (g_xa_net_wm_pid == None) return -1;
    Atom actual_type = None;
    int actual_fmt = 0;
    unsigned long nitems = 0, bytes_after = 0;
    unsigned char *prop = NULL;
    pid_t pid = -1;
    if (XGetWindowProperty(dpy, w, g_xa_net_wm_pid, 0, 1, False, XA_CARDINAL,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) == Success && prop) {
        if (actual_fmt == 32 && nitems >= 1) {
            pid = (pid_t)(*(unsigned long *)prop);
        }
        XFree(prop);
    }
    return pid;
}

static void get_window_title(Display *dpy, Window w, char *out, size_t out_sz) {
    out[0] = '\0';
    Atom actual_type = None;
    int actual_fmt = 0;
    unsigned long nitems = 0, bytes_after = 0;
    unsigned char *prop = NULL;

    if (g_xa_net_wm_name != None &&
        XGetWindowProperty(dpy, w, g_xa_net_wm_name, 0, 128, False, AnyPropertyType,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) == Success && prop) {
        if (actual_fmt == 8 && nitems > 0) {
            snprintf(out, out_sz, "%.*s", (int)nitems, (char *)prop);
        }
        XFree(prop);
    }
    if (out[0] == '\0') {
        char *wm_name = NULL;
        if (XFetchName(dpy, w, &wm_name) && wm_name) {
            snprintf(out, out_sz, "%s", wm_name);
            XFree(wm_name);
        }
    }
    for (size_t i = 0; out[i]; i++) {
        if ((unsigned char)out[i] < 32) out[i] = ' ';
    }
}

static bool is_ignored_desktop_window(const char *res_name, const char *res_class, const char *title) {
    if (!res_name) res_name = "";
    if (!res_class) res_class = "";
    if (!title) title = "";
    if (strcmp(res_class, "DtTask") == 0 || strcmp(res_name, "FrontPanel") == 0 ||
        strcmp(res_name, "cdePanelTray") == 0 || strcmp(res_class, "CdePanelTray") == 0 ||
        strcmp(res_class, "CdeOsk") == 0 || strcmp(res_class, "CdeNotifyd") == 0 ||
        strcmp(res_class, "Dtsession") == 0) {
        return true;
    }
    if (strcmp(title, "dtwm") == 0) return true;
    return false;
}

static void collect_x11_windows_rec(Window w, int depth, WinEntry *list, int *count) {
    if (depth > 3 || *count >= MAX_WIN_MAP) return;
    XWindowAttributes wa;
    if (!XGetWindowAttributes(g_dpy, w, &wa) || wa.map_state != IsViewable) return;

    XClassHint ch = {NULL, NULL};
    if (XGetClassHint(g_dpy, w, &ch)) {
        const char *rn = ch.res_name ? ch.res_name : "";
        const char *rc = ch.res_class ? ch.res_class : "";
        char title[128] = "";
        get_window_title(g_dpy, w, title, sizeof(title));

        if (!is_ignored_desktop_window(rn, rc, title) && wa.width >= 100 && wa.height >= 60 &&
            strcmp(rc, "Dtwm") != 0) {
            bool dup = false;
            for (int i = 0; i < *count; i++) {
                if (list[i].win == w) { dup = true; break; }
            }
            if (!dup) {
                WinEntry *e = &list[(*count)++];
                e->win = w;
                e->pid = get_window_pid(g_dpy, w);
                snprintf(e->res_class, sizeof(e->res_class), "%s", rc[0] ? rc : rn);
                snprintf(e->title, sizeof(e->title), "%s", title[0] ? title : (rc[0] ? rc : rn));
            }
        }
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
    }

    Window r, p, *kids = NULL;
    unsigned int nk = 0;
    if (!XQueryTree(g_dpy, w, &r, &p, &kids, &nk) || !kids) return;
    for (unsigned int i = 0; i < nk && *count < MAX_WIN_MAP; i++) {
        collect_x11_windows_rec(kids[i], depth + 1, list, count);
    }
    XFree(kids);
}

static bool is_core_cde_infra_proc(const char *comm, const char *cmdline) {
    const char *infra[] = {
        "dtwm", "dtsession", "dtfile", "Xorg", "Xvnc", "dbus-daemon", "pipewire",
        "wireplumber", "pulseaudio", "systemd", "(sd-pam)", "cde-panel-tray",
        "cde-autohw-daem", "cde-automount", "cde-notifyd", "cde-hamclock-mg",
        "hamclock-daemon", "dttask", "dtTask", "gamemoded", "ssh-agent",
        "gpg-agent", "at-spi-bus-laun", "at-spi2-registr", "gvfsd", "xdg-desktop-por",
        "xdg-document-po", "xdg-permission-", "dconf-service", NULL
    };
    for (int i = 0; infra[i]; i++) {
        if (strcmp(comm, infra[i]) == 0) return true;
    }
    if (strstr(cmdline, "dtwm-wrapper") != NULL || strstr(cmdline, "dtsession-wrapper") != NULL)
        return true;
    /* Hide Chromium/Electron internal sandbox/utility helper subprocesses in Apps & Games mode */
    if (strstr(cmdline, "--type=utility") != NULL ||
        strstr(cmdline, "--type=zygote") != NULL ||
        strstr(cmdline, "--type=crashpad") != NULL ||
        strstr(cmdline, "--crash-reporter-id") != NULL) {
        return true;
    }
    return false;
}

static bool is_wine_infra_helper(const char *cmdline) {
    if (strcasestr(cmdline, "services.exe") != NULL ||
        strcasestr(cmdline, "plugplay.exe") != NULL ||
        strcasestr(cmdline, "svchost.exe") != NULL ||
        strcasestr(cmdline, "rpcss.exe") != NULL ||
        strcasestr(cmdline, "conhost.exe") != NULL ||
        strcasestr(cmdline, "winedevice.exe") != NULL ||
        strcasestr(cmdline, "tabtip.exe") != NULL) {
        return true;
    }
    return false;
}

static void extract_exe_basename(const char *cmdline, char *out, size_t out_sz) {
    out[0] = '\0';
    const char *exe = strcasestr(cmdline, ".exe");
    if (!exe) return;
    const char *end = exe + 4;
    const char *start = exe;
    while (start > cmdline && start[-1] != '/' && start[-1] != '\\' && start[-1] != '"' && start[-1] != '\'') {
        if (start[-1] == ' ') {
            /* Keep spaces inside e.g. "Beyond Shadowgate.exe" only after last slash */
            const char *slash = start - 1;
            bool has_slash_before = false;
            while (slash > cmdline && *slash != '"' && *slash != '-') {
                if (*slash == '/' || *slash == '\\') { has_slash_before = true; break; }
                slash--;
            }
            if (!has_slash_before) break;
        }
        start--;
    }
    size_t len = (size_t)(end - start);
    if (len >= out_sz) len = out_sz - 1;
    memcpy(out, start, len);
    out[len] = '\0';
}

static int cmp_rows(const void *a, const void *b) {
    const TaskRow *ra = (const TaskRow *)a;
    const TaskRow *rb = (const TaskRow *)b;
    if (!g_show_all_procs) {
        /* Keep windowed / active games near top when CPU is tied */
        if (g_sort_mode == 0) {
            if (ra->cpu_pct != rb->cpu_pct) return (rb->cpu_pct > ra->cpu_pct) ? 1 : -1;
            if (ra->has_window != rb->has_window) return rb->has_window - ra->has_window;
            return (rb->mem_mb > ra->mem_mb) ? 1 : -1;
        }
    }
    if (g_sort_mode == 0) {
        if (rb->cpu_pct != ra->cpu_pct) return (rb->cpu_pct > ra->cpu_pct) ? 1 : -1;
        return (rb->mem_mb > ra->mem_mb) ? 1 : -1;
    } else if (g_sort_mode == 1) {
        if (rb->mem_mb != ra->mem_mb) return (rb->mem_mb > ra->mem_mb) ? 1 : -1;
        return (rb->cpu_pct > ra->cpu_pct) ? 1 : -1;
    } else {
        int c = strcasecmp(ra->display_name, rb->display_name);
        if (c != 0) return c;
        return (int)(ra->pid - rb->pid);
    }
}

static void refresh_process_list(void) {
    if (g_demo_mode) {
        static const struct { int pid; double cpu; double mem; char st; const char *name; } demo[] = {
            { 4120, 11.4, 184.2, 'R', "[WIN] dtWrite - DT-SPEC-2026.odt (dtwrite)" },
            { 4388,  6.8, 162.5, 'S', "[WIN] dtSheets - FY_Operating_Budget.xlsx (dtsheets)" },
            { 3812,  4.2,  48.0, 'S', "[WIN] dtScope - Tektronix 2235 CRT (dtscope)" },
            { 5014,  3.5,  94.6, 'S', "[WIN] SimTower - The Vertical Empire (SIMTOWER.EXE)" },
            { 2940,  1.9,  36.4, 'S', "[WIN] dtMail - Inbox (cde-mail)" },
            { 3105,  1.2,  29.8, 'S', "[WIN] dtRadio - 14.074 MHz USB (dtradio)" },
            { 2618,  0.6,  18.2, 'S', "[WIN] dtTerm - ksh93 (cde-term)" },
            { 2790,  0.4,  22.1, 'S', "[WIN] dtCalendar - Week View (dtcm)" },
        };
        g_num_rows = 8;
        XmString items[8];
        for (int i = 0; i < 8; i++) {
            g_rows[i].pid = demo[i].pid;
            g_rows[i].cpu_pct = demo[i].cpu;
            g_rows[i].mem_mb = demo[i].mem;
            g_rows[i].state = demo[i].st;
            g_rows[i].has_window = true;
            snprintf(g_rows[i].display_name, sizeof(g_rows[i].display_name), "%s", demo[i].name);
            char line[256];
            snprintf(line, sizeof(line), " %5d  %5.1f%%  %5.0fM    %c     %s",
                     demo[i].pid, demo[i].cpu, demo[i].mem, demo[i].st, demo[i].name);
            items[i] = XmStringCreateLocalized(line);
        }
        cde_set_label_text(g_hdr_lbl, "CPU:  18.4%   |   Memory: 2.41 / 7.68 GB (31%)   |   Active Apps & Games: 8");
        XmListDeleteAllItems(g_list);
        XmListAddItemsUnselected(g_list, items, 8, 0);
        for (int i = 0; i < 8; i++) XmStringFree(items[i]);
        XmListSelectPos(g_list, 1, False);
        return;
    }

    /* 1. System CPU & Memory header */
    double sys_cpu_pct = 0.0;
    unsigned long long total_jiffies_delta = 0;

    FILE *sf = fopen("/proc/stat", "r");
    if (sf) {
        char line[256];
        unsigned long long u = 0, n = 0, s = 0, id = 0, io = 0, irq = 0, si = 0, st = 0;
        int cores = 0;
        while (fgets(line, sizeof(line), sf)) {
            if (strncmp(line, "cpu ", 4) == 0) {
                sscanf(line + 4, "%llu %llu %llu %llu %llu %llu %llu %llu",
                       &u, &n, &s, &id, &io, &irq, &si, &st);
            } else if (strncmp(line, "cpu", 3) == 0 && isdigit((unsigned char)line[3])) {
                cores++;
            }
        }
        fclose(sf);
        if (cores > 0) g_num_cpu_cores = cores;

        unsigned long long cur_idle = id + io;
        unsigned long long cur_tot  = cur_idle + u + n + s + irq + si + st;
        if (g_prev_total_jiffies > 0 && cur_tot > g_prev_total_jiffies) {
            total_jiffies_delta = cur_tot - g_prev_total_jiffies;
            unsigned long long idle_delta = (cur_idle >= g_prev_idle_jiffies) ? (cur_idle - g_prev_idle_jiffies) : 0;
            sys_cpu_pct = (double)(total_jiffies_delta - idle_delta) * 100.0 / (double)total_jiffies_delta;
            if (sys_cpu_pct < 0.0) sys_cpu_pct = 0.0;
            if (sys_cpu_pct > 100.0) sys_cpu_pct = 100.0;
        }
        g_prev_total_jiffies = cur_tot;
        g_prev_idle_jiffies  = cur_idle;
    }

    double mem_used_gb = 0.0, mem_tot_gb = 0.0;
    int mem_pct = 0;
    FILE *mf = fopen("/proc/meminfo", "r");
    if (mf) {
        char line[128];
        unsigned long long mt = 0, ma = 0;
        while (fgets(line, sizeof(line), mf)) {
            sscanf(line, "MemTotal: %llu kB", &mt);
            sscanf(line, "MemAvailable: %llu kB", &ma);
        }
        fclose(mf);
        if (mt > 0) {
            unsigned long long used = (mt > ma) ? (mt - ma) : 0;
            mem_tot_gb  = (double)mt / (1024.0 * 1024.0);
            mem_used_gb = (double)used / (1024.0 * 1024.0);
            mem_pct     = (int)((used * 100ULL) / mt);
        }
    }

    /* 2. Collect mapped X11 client windows */
    WinEntry wins[MAX_WIN_MAP];
    int num_wins = 0;
    if (g_dpy) {
        collect_x11_windows_rec(g_root, 0, wins, &num_wins);
    }

    /* 3. Scan /proc for current user's processes */
    uid_t my_uid = getuid();
    pid_t self_pid = getpid();
    long page_kb = sysconf(_SC_PAGESIZE) / 1024;
    if (page_kb <= 0) page_kb = 4;

    char *filter_str = g_filter_tf ? XmTextFieldGetString(g_filter_tf) : NULL;
    const char *flt = (filter_str && filter_str[0]) ? filter_str : NULL;

    PrevProcTicks next_prev[2048];
    int next_prev_cnt = 0;
    g_num_rows = 0;

    DIR *pd = opendir("/proc");
    if (pd) {
        struct dirent *de;
        while ((de = readdir(pd)) != NULL && g_num_rows < MAX_PROCS) {
            if (!isdigit((unsigned char)de->d_name[0])) continue;
            pid_t pid = (pid_t)atoi(de->d_name);
            if (pid <= 1 || pid == self_pid) continue;

            char path[320];
            struct stat st;
            snprintf(path, sizeof(path), "/proc/%s", de->d_name);
            if (stat(path, &st) != 0 || st.st_uid != my_uid) continue;

            /* Parse /proc/<pid>/stat */
            snprintf(path, sizeof(path), "/proc/%s/stat", de->d_name);
            FILE *pf = fopen(path, "r");
            if (!pf) continue;
            char sbuf[1024];
            if (!fgets(sbuf, sizeof(sbuf), pf)) { fclose(pf); continue; }
            fclose(pf);

            char *lp = strchr(sbuf, '(');
            char *rp = strrchr(sbuf, ')');
            if (!lp || !rp || rp <= lp) continue;

            char comm[64];
            size_t clen = (size_t)(rp - lp - 1);
            if (clen >= sizeof(comm)) clen = sizeof(comm) - 1;
            memcpy(comm, lp + 1, clen);
            comm[clen] = '\0';

            char state = 'S';
            int ppid = 0;
            unsigned long utime = 0, stime = 0;
            long rss_pages = 0;
            if (sscanf(rp + 2, "%c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu %*d %*d %*d %*d %*d %*d %*u %*u %ld",
                       &state, &ppid, &utime, &stime, &rss_pages) < 5) {
                continue;
            }

            double cpu_pct = 0.0;
            if (total_jiffies_delta > 0) {
                for (int i = 0; i < g_num_prev_procs; i++) {
                    if (g_prev_procs[i].pid == pid) {
                        unsigned long prev_t = g_prev_procs[i].utime_ticks + g_prev_procs[i].stime_ticks;
                        unsigned long cur_t  = utime + stime;
                        if (cur_t >= prev_t) {
                            cpu_pct = (double)(cur_t - prev_t) * 100.0 * (double)g_num_cpu_cores / (double)total_jiffies_delta;
                            if (cpu_pct > 100.0 * g_num_cpu_cores) cpu_pct = 100.0 * g_num_cpu_cores;
                        }
                        break;
                    }
                }
            }
            if (next_prev_cnt < 2048) {
                next_prev[next_prev_cnt].pid = pid;
                next_prev[next_prev_cnt].utime_ticks = utime;
                next_prev[next_prev_cnt].stime_ticks = stime;
                next_prev_cnt++;
            }

            /* Read /proc/<pid>/cmdline */
            char cmdline[256] = "";
            snprintf(path, sizeof(path), "/proc/%s/cmdline", de->d_name);
            FILE *cf = fopen(path, "rb");
            if (cf) {
                size_t nr = fread(cmdline, 1, sizeof(cmdline) - 1, cf);
                fclose(cf);
                for (size_t i = 0; i < nr; i++) {
                    if (cmdline[i] == '\0') cmdline[i] = ' ';
                }
                cmdline[nr] = '\0';
            }
            if (cmdline[0] == '\0') {
                snprintf(cmdline, sizeof(cmdline), "%s", comm);
            }

            bool is_wine = (strcasestr(cmdline, ".exe") != NULL || strcmp(comm, "wineserver") == 0 ||
                            strncmp(comm, "wine", 4) == 0);

            /* Match with X11 window if any */
            Window matched_win = None;
            const char *win_title = NULL;
            for (int w = 0; w < num_wins; w++) {
                if (wins[w].pid == pid) {
                    matched_win = wins[w].win;
                    win_title = wins[w].title;
                    break;
                }
            }
            /* Also match Wine .exe windows where _NET_WM_PID may not be set */
            char exe_base[96] = "";
            if (is_wine) {
                extract_exe_basename(cmdline, exe_base, sizeof(exe_base));
                if (matched_win == None && exe_base[0] != '\0') {
                    for (int w = 0; w < num_wins; w++) {
                        if (wins[w].pid <= 0 &&
                            (strcasestr(wins[w].res_class, exe_base) != NULL ||
                             strcasestr(wins[w].title, exe_base) != NULL ||
                             strcasecmp(wins[w].res_class, "Wine") == 0)) {
                            matched_win = wins[w].win;
                            win_title = wins[w].title;
                            break;
                        }
                    }
                }
            }

            bool is_app_row = false;
            if (matched_win != None) {
                is_app_row = true;
            } else if (is_wine && !is_wine_infra_helper(cmdline)) {
                is_app_row = true;
            } else if (!is_core_cde_infra_proc(comm, cmdline) &&
                       strcmp(comm, "bash") != 0 && strcmp(comm, "sh") != 0 &&
                       strcmp(comm, "ps") != 0 && strcmp(comm, "sleep") != 0) {
                /* Include active user GUI/game apps or runaway CPU hogs (>15% CPU) */
                if (cpu_pct >= 15.0 || state == 'D' || state == 'T' ||
                    strncmp(comm, "cde-", 4) == 0 || strncmp(comm, "dt", 2) == 0 ||
                    strstr(cmdline, "python3") != NULL || strstr(cmdline, "code") != NULL ||
                    strstr(cmdline, "msedge") != NULL || strstr(cmdline, "firefox") != NULL ||
                    strstr(cmdline, "gimp") != NULL || strstr(cmdline, "vlc") != NULL ||
                    strstr(cmdline, "dtwine") != NULL) {
                    is_app_row = true;
                }
            }

            if (!g_show_all_procs && !is_app_row) continue;

            char disp[192];
            if (win_title && win_title[0]) {
                if (exe_base[0]) {
                    snprintf(disp, sizeof(disp), "[WIN] %s (%s)", win_title, exe_base);
                } else {
                    snprintf(disp, sizeof(disp), "[WIN] %s (%s)", win_title, comm);
                }
            } else if (exe_base[0]) {
                snprintf(disp, sizeof(disp), "[WINE] %s", exe_base);
            } else {
                snprintf(disp, sizeof(disp), "%s  -  %s", comm, cmdline);
            }

            if (flt && strcasestr(disp, flt) == NULL && strcasestr(cmdline, flt) == NULL) {
                char pid_s[32];
                snprintf(pid_s, sizeof(pid_s), "%d", (int)pid);
                if (strstr(pid_s, flt) == NULL) continue;
            }

            TaskRow *r = &g_rows[g_num_rows++];
            r->pid        = pid;
            r->ppid       = (pid_t)ppid;
            r->state      = state;
            r->cpu_pct    = cpu_pct;
            r->mem_mb     = (double)(rss_pages * page_kb) / 1024.0;
            r->win        = matched_win;
            r->has_window = (matched_win != None);
            r->is_wine    = is_wine;
            r->is_gui_app = is_app_row;
            snprintf(r->comm, sizeof(r->comm), "%s", comm);
            snprintf(r->display_name, sizeof(r->display_name), "%s", disp);
            snprintf(r->cmdline, sizeof(r->cmdline), "%s", cmdline);
        }
        closedir(pd);
    }

    /* Also surface any orphan X11 window that had no local /proc PID (e.g. X11 client without _NET_WM_PID) */
    if (!g_show_all_procs) {
        for (int w = 0; w < num_wins && g_num_rows < MAX_PROCS; w++) {
            bool already = false;
            for (int i = 0; i < g_num_rows; i++) {
                if (g_rows[i].win == wins[w].win || (wins[w].pid > 0 && g_rows[i].pid == wins[w].pid)) {
                    already = true;
                    break;
                }
            }
            if (!already) {
                if (flt && strcasestr(wins[w].title, flt) == NULL && strcasestr(wins[w].res_class, flt) == NULL)
                    continue;
                TaskRow *r = &g_rows[g_num_rows++];
                memset(r, 0, sizeof(*r));
                r->pid        = wins[w].pid;
                r->state      = 'S';
                r->win        = wins[w].win;
                r->has_window = true;
                r->is_gui_app = true;
                snprintf(r->comm, sizeof(r->comm), "%s", wins[w].res_class);
                snprintf(r->display_name, sizeof(r->display_name), "[WIN] %s", wins[w].title);
            }
        }
    }

    if (filter_str) XtFree(filter_str);

    memcpy(g_prev_procs, next_prev, sizeof(PrevProcTicks) * (size_t)next_prev_cnt);
    g_num_prev_procs = next_prev_cnt;

    qsort(g_rows, (size_t)g_num_rows, sizeof(TaskRow), cmp_rows);

    char hdr[192];
    snprintf(hdr, sizeof(hdr),
             "CPU: %5.1f%%   |   Memory: %.2f / %.2f GB (%d%%)   |   %s: %d",
             sys_cpu_pct, mem_used_gb, mem_tot_gb, mem_pct,
             g_show_all_procs ? "User Processes" : "Active Apps & Games", g_num_rows);
    cde_set_label_text(g_hdr_lbl, hdr);

    /* Populate XmList while preserving selection across refreshes */
    XmString *items = (XmString *)XtMalloc(sizeof(XmString) * (size_t)(g_num_rows > 0 ? g_num_rows : 1));
    int restore_pos = 0;

    if (g_num_rows == 0) {
        items[0] = XmStringCreateLocalized((char *)"  (No matching applications or processes)");
        XtVaSetValues(g_list, XmNitems, items, XmNitemCount, 1, NULL);
        XmStringFree(items[0]);
    } else {
        for (int i = 0; i < g_num_rows; i++) {
            const TaskRow *r = &g_rows[i];
            const char *st_str = "SLEEP";
            if (r->state == 'R')      st_str = (r->cpu_pct >= 80.0) ? "BUSY!" : "RUN  ";
            else if (r->state == 'D') st_str = "HUNG?";
            else if (r->state == 'T') st_str = "STOP ";
            else if (r->state == 'Z') st_str = "ZOMB ";

            char pid_col[16];
            if (r->pid > 0) snprintf(pid_col, sizeof(pid_col), "%6d", (int)r->pid);
            else            snprintf(pid_col, sizeof(pid_col), "   X11");

            char line[256];
            snprintf(line, sizeof(line), "%s  %5.1f%%  %6.1fM  %-5s  %.68s",
                     pid_col, r->cpu_pct, r->mem_mb, st_str, r->display_name);
            items[i] = XmStringCreateLocalized(line);

            if ((g_selected_pid > 0 && r->pid == g_selected_pid) ||
                (g_selected_pid <= 0 && g_selected_win != None && r->win == g_selected_win)) {
                restore_pos = i + 1;
            }
        }
        XtVaSetValues(g_list, XmNitems, items, XmNitemCount, g_num_rows, NULL);
        for (int i = 0; i < g_num_rows; i++) XmStringFree(items[i]);
        if (restore_pos > 0) {
            XmListSelectPos(g_list, restore_pos, False);
        }
    }
    XtFree((char *)items);
}

static const TaskRow *get_selected_row(void) {
    int *pos_list = NULL, pos_cnt = 0;
    if (XmListGetSelectedPos(g_list, &pos_list, &pos_cnt) && pos_cnt > 0 && pos_list) {
        int idx = pos_list[0] - 1;
        XtFree((char *)pos_list);
        if (idx >= 0 && idx < g_num_rows) {
            return &g_rows[idx];
        }
    }
    return NULL;
}

static void on_list_select_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd;
    XmListCallbackStruct *cbs = (XmListCallbackStruct *)call;
    if (!cbs) return;
    int idx = cbs->item_position - 1;
    if (idx >= 0 && idx < g_num_rows) {
        g_selected_pid = g_rows[idx].pid;
        g_selected_win = g_rows[idx].win;
    }
}

static void send_wm_delete(Window w) {
    if (!g_dpy || w == None || g_xa_wm_protocols == None || g_xa_wm_delete_window == None) return;
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = g_xa_wm_protocols;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = (long)g_xa_wm_delete_window;
    ev.xclient.data.l[1] = CurrentTime;
    XSendEvent(g_dpy, w, False, NoEventMask, &ev);
    XFlush(g_dpy);
}

static void kill_matching_wine_exe(const char *exe_name) {
    if (!exe_name || !exe_name[0]) return;
    uid_t my_uid = getuid();
    pid_t self_pid = getpid();
    DIR *pd = opendir("/proc");
    if (!pd) return;
    struct dirent *de;
    while ((de = readdir(pd)) != NULL) {
        if (!isdigit((unsigned char)de->d_name[0])) continue;
        pid_t pid = (pid_t)atoi(de->d_name);
        if (pid <= 1 || pid == self_pid) continue;
        char p[320];
        struct stat st;
        snprintf(p, sizeof(p), "/proc/%s", de->d_name);
        if (stat(p, &st) != 0 || st.st_uid != my_uid) continue;
        snprintf(p, sizeof(p), "/proc/%s/cmdline", de->d_name);
        FILE *cf = fopen(p, "rb");
        if (!cf) continue;
        char cmd[512];
        size_t nr = fread(cmd, 1, sizeof(cmd) - 1, cf);
        fclose(cf);
        for (size_t i = 0; i < nr; i++) if (cmd[i] == '\0') cmd[i] = ' ';
        cmd[nr] = '\0';
        if (strcasestr(cmd, exe_name) != NULL) {
            kill(pid, SIGKILL);
        }
    }
    closedir(pd);
}

static void on_end_task_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd; (void)call;
    const TaskRow *r = get_selected_row();
    if (!r) {
        set_status_msg("Select a program in the list first.");
        return;
    }
    char msg[192];
    if (r->win != None) {
        send_wm_delete(r->win);
    }
    if (r->pid > 1) {
        if (r->state == 'T') kill(r->pid, SIGCONT);
        kill(r->pid, SIGTERM);
        snprintf(msg, sizeof(msg), "Sent polite End Task (SIGTERM) to PID %d (%s).", (int)r->pid, r->comm);
    } else if (r->win != None) {
        snprintf(msg, sizeof(msg), "Sent close request to window 0x%lx.", (unsigned long)r->win);
    } else {
        snprintf(msg, sizeof(msg), "Cannot signal selected entry.");
    }
    set_status_msg(msg);
    struct timespec ts = {0, 150000000L};
    nanosleep(&ts, NULL);
    refresh_process_list();
}

static void on_force_kill_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd; (void)call;
    const TaskRow *r = get_selected_row();
    if (!r) {
        set_status_msg("Select a hung program in the list to Force Kill.");
        return;
    }
    char name_copy[64], cmd_copy[256];
    pid_t pid = r->pid;
    Window win = r->win;
    bool is_wine = r->is_wine;
    snprintf(name_copy, sizeof(name_copy), "%s", r->comm);
    snprintf(cmd_copy, sizeof(cmd_copy), "%s", r->cmdline);

    if (is_wine) {
        char exe_base[96] = "";
        extract_exe_basename(cmd_copy, exe_base, sizeof(exe_base));
        if (exe_base[0]) kill_matching_wine_exe(exe_base);
    }
    if (pid > 1) {
        kill(pid, SIGKILL);
    }
    if (win != None && g_dpy) {
        XKillClient(g_dpy, win);
        XFlush(g_dpy);
    }

    char msg[192];
    if (pid > 1)
        snprintf(msg, sizeof(msg), "Force-killed PID %d (%s) with SIGKILL (-9).", (int)pid, name_copy);
    else
        snprintf(msg, sizeof(msg), "Force-disconnected X11 client window 0x%lx.", (unsigned long)win);
    set_status_msg(msg);

    g_selected_pid = -1;
    g_selected_win = None;
    struct timespec ts = {0, 180000000L};
    nanosleep(&ts, NULL);
    refresh_process_list();
}

/* Interactive crosshair window killer (built-in xkill + _NET_WM_PID SIGKILL) */
static void on_pick_window_kill_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd; (void)call;
    if (!g_dpy) return;

    Cursor cur = XCreateFontCursor(g_dpy, XC_pirate);
    if (!cur) cur = XCreateFontCursor(g_dpy, XC_crosshair);

    set_status_msg("CROSSHAIR ACTIVE: Left-click any hung window to Force Kill it (Right-click or Esc to cancel)...");
    XmUpdateDisplay(g_toplevel);

    if (XGrabPointer(g_dpy, g_root, False, ButtonPressMask | ButtonReleaseMask,
                     GrabModeSync, GrabModeAsync, g_root, cur, CurrentTime) != GrabSuccess) {
        if (cur) XFreeCursor(g_dpy, cur);
        set_status_msg("Could not grab pointer (close any open popup menu first).");
        return;
    }
    XGrabKeyboard(g_dpy, g_root, False, GrabModeAsync, GrabModeAsync, CurrentTime);

    Window target_sub = None;
    bool cancelled = false;
    bool done = false;

    while (!done) {
        XAllowEvents(g_dpy, SyncPointer, CurrentTime);
        XEvent ev;
        XNextEvent(g_dpy, &ev);
        if (ev.type == ButtonPress) {
            if (ev.xbutton.button == Button1) {
                target_sub = ev.xbutton.subwindow;
                done = true;
            } else {
                cancelled = true;
                done = true;
            }
        } else if (ev.type == KeyPress) {
            KeySym ks = XLookupKeysym(&ev.xkey, 0);
            if (ks == XK_Escape) {
                cancelled = true;
                done = true;
            }
        }
    }

    XUngrabKeyboard(g_dpy, CurrentTime);
    XUngrabPointer(g_dpy, CurrentTime);
    if (cur) XFreeCursor(g_dpy, cur);
    XSync(g_dpy, False);

    if (cancelled || target_sub == None) {
        set_status_msg("Window pick cancelled.");
        return;
    }

    Window my_top = get_root_frame_window(g_dpy, g_root, XtWindow(g_toplevel));
    if (target_sub == my_top || is_front_panel_tree(g_dpy, target_sub)) {
        set_status_msg("Protected window (dtTask / CDE Front Panel) — not killed.");
        return;
    }

    /* Descend dtwm frame to find real client window with WM_STATE / _NET_WM_PID */
    Window client_w = target_sub;
    WinEntry cands[16];
    int nc = 0;
    collect_x11_windows_rec(target_sub, 0, cands, &nc);
    pid_t kpid = -1;
    char ktitle[128] = "window";
    if (nc > 0) {
        client_w = cands[0].win;
        kpid = cands[0].pid;
        snprintf(ktitle, sizeof(ktitle), "%s", cands[0].title);
    } else {
        kpid = get_window_pid(g_dpy, target_sub);
    }

    if (kpid > 1 && kpid != getpid()) {
        kill(kpid, SIGKILL);
    }
    XKillClient(g_dpy, client_w);
    XFlush(g_dpy);

    char msg[192];
    if (kpid > 1)
        snprintf(msg, sizeof(msg), "Force-killed window '%s' (PID %d).", ktitle, (int)kpid);
    else
        snprintf(msg, sizeof(msg), "Force-killed X11 client window '%s' (0x%lx).", ktitle, (unsigned long)client_w);
    set_status_msg(msg);

    struct timespec ts = {0, 180000000L};
    nanosleep(&ts, NULL);
    refresh_process_list();
    maintain_always_on_top(true);
}

/* Emergency Wine + Display recovery (kills hung Wine games, unpauses daemons, restores 1366x768) */
static void on_reset_wine_screen_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd; (void)call;
    set_status_msg("Stopping Wine game processes and restoring native 1366x768 display...");
    XmUpdateDisplay(g_toplevel);

    int rc = system(
        "pkill -CONT -x hamclock-daemon >/dev/null 2>&1; "
        "pkill -f 'dtwine-scale' >/dev/null 2>&1; "
        "pkill -f 'dtwine-frame' >/dev/null 2>&1; "
        "wineserver -k >/dev/null 2>&1; "
        "for pfx in \"$HOME\"/Games/*-wine; do "
        "  [ -d \"$pfx\" ] && WINEPREFIX=\"$pfx\" wineserver -k >/dev/null 2>&1; "
        "done; "
        "pkill -9 -f '\\.exe' >/dev/null 2>&1; "
        "/usr/bin/xrandr --output eDP-1 --set 'scaling mode' 'Full aspect' --mode 1366x768 --filter bilinear --scale 1x1 --panning 0x0 --fb 1366x768 >/dev/null 2>&1 || "
        "/usr/bin/xrandr --preferred --scale 1x1 >/dev/null 2>&1; "
        "\"$HOME/.local/bin/cde-panel-tray\" --center-only >/dev/null 2>&1 || true"
    );
    (void)rc;

    set_status_msg("Stopped all Wine processes and restored native CDE screen resolution.");
    refresh_process_list();
    maintain_always_on_top(true);
}

static void on_mode_toggled_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call;
    if (!cbs || !cbs->set) return;
    g_show_all_procs = (w == g_rb_all);
    refresh_process_list();
}

static void on_sort_toggled_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)cd;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call;
    if (!cbs || !cbs->set) return;
    if (w == g_rb_sort_cpu)       g_sort_mode = 0;
    else if (w == g_rb_sort_mem)  g_sort_mode = 1;
    else if (w == g_rb_sort_name) g_sort_mode = 2;
    refresh_process_list();
}

static void on_ontop_toggled_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call;
    g_always_on_top = (cbs && cbs->set);
    if (g_always_on_top) {
        maintain_always_on_top(true);
        set_status_msg("Always On Top enabled.");
    } else {
        if (g_dpy && g_toplevel && XtIsRealized(g_toplevel) && g_xa_net_wm_state != None) {
            XDeleteProperty(g_dpy, XtWindow(g_toplevel), g_xa_net_wm_state);
            XFlush(g_dpy);
        }
        set_status_msg("Always On Top disabled.");
    }
}

static void on_filter_changed_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd; (void)call;
    refresh_process_list();
}

static void on_clear_filter_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd; (void)call;
    if (g_filter_tf) XmTextFieldSetString(g_filter_tf, (char *)"");
    refresh_process_list();
}

static void on_refresh_btn_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd; (void)call;
    refresh_process_list();
    set_status_msg("Process list refreshed.");
}

static void on_close_cb(Widget w, XtPointer cd, XtPointer call) {
    (void)w; (void)cd; (void)call;
    exit(0);
}

static void on_list_key_eh(Widget w, XtPointer cd, XEvent *ev, Boolean *cont) {
    (void)w; (void)cd;
    if (ev->type == KeyPress) {
        KeySym ks = XLookupKeysym(&ev->xkey, 0);
        if (ks == XK_Delete || ks == XK_KP_Delete) {
            *cont = False;
            if (ev->xkey.state & ShiftMask) on_force_kill_cb(w, NULL, NULL);
            else                            on_end_task_cb(w, NULL, NULL);
        } else if (ks == XK_Escape) {
            *cont = False;
            exit(0);
        }
    }
}

static void startup_raise_timer_cb(XtPointer cd, XtIntervalId *id) {
    (void)id;
    long pass = (long)(intptr_t)cd;
    maintain_always_on_top(true);
    if (pass == 0) {
        XtAppAddTimeOut(g_app, 180, startup_raise_timer_cb, (XtPointer)(intptr_t)1);
    } else if (pass == 1) {
        refresh_process_list();
        maintain_always_on_top(true);
    }
}

static void periodic_timer_cb(XtPointer cd, XtIntervalId *id) {
    (void)cd; (void)id;
    refresh_process_list();
    maintain_always_on_top(false);
    XtAppAddTimeOut(g_app, REFRESH_MS, periodic_timer_cb, NULL);
}

static void attach_window_icon(Widget shell) {
    Pixmap pix = None, mask = None;
    XpmAttributes xa;
    memset(&xa, 0, sizeof(xa));
    if (XpmCreatePixmapFromData(g_dpy, g_root, (char **)g_dttask_icon_xpm, &pix, &mask, &xa) == XpmSuccess) {
        XWMHints *wmh = XGetWMHints(g_dpy, XtWindow(shell));
        if (!wmh) wmh = XAllocWMHints();
        if (wmh) {
            wmh->flags |= IconPixmapHint | (mask != None ? IconMaskHint : 0) | InputHint | StateHint;
            wmh->icon_pixmap = pix;
            wmh->icon_mask = mask;
            wmh->input = True;
            wmh->initial_state = NormalState;
            XSetWMHints(g_dpy, XtWindow(shell), wmh);
            XFree(wmh);
        }
    }
}

int main(int argc, char **argv) {
    bool allow_dup = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--new") == 0) allow_dup = true;
        if (strcmp(argv[i], "--demo") == 0) { g_demo_mode = true; allow_dup = true; }
    }
    if (!allow_dup && raise_existing_instance_if_any()) {
        return 0;
    }

    XtSetLanguageProc(NULL, NULL, NULL);
    XSetErrorHandler(x_err_ignore);

    g_toplevel = XtVaAppInitialize(
        &g_app, "DtTask", NULL, 0, &argc, argv, NULL,
        XmNtitle, "dtTask",
        XmNiconName, "dtTask",
        NULL
    );

    g_dpy  = XtDisplay(g_toplevel);
    g_scr  = DefaultScreen(g_dpy);
    g_root = RootWindow(g_dpy, g_scr);

    /* Ensure fixed-width monospace list font so PID/CPU%/MEM columns align cleanly */
    cde_init_dark_palette(g_toplevel, "DtTask", &g_pal);
    XrmDatabase db = XtDatabase(g_dpy);
    if (db) {
        XrmPutLineResource(&db, "DtTask*XmList*fontList: 7x14=MONO,fixed=MONO");
    }

    Colormap cmap = DefaultColormap(g_dpy, g_scr);
    Pixel col_kill  = cde_alloc_color(g_dpy, cmap, "#9B2C2C", g_pal.accent_mute);
    Pixel col_end   = cde_alloc_color(g_dpy, cmap, "#2C5282", g_pal.bg_button);
    Pixel col_pick  = cde_alloc_color(g_dpy, cmap, "#744210", g_pal.bg_button);
    Pixel col_reset = cde_alloc_color(g_dpy, cmap, "#234E52", g_pal.bg_button);

    g_xa_net_wm_pid         = XInternAtom(g_dpy, "_NET_WM_PID", False);
    g_xa_net_wm_name        = XInternAtom(g_dpy, "_NET_WM_NAME", False);
    g_xa_utf8_string        = XInternAtom(g_dpy, "UTF8_STRING", False);
    g_xa_wm_protocols       = XInternAtom(g_dpy, "WM_PROTOCOLS", False);
    g_xa_wm_delete_window   = XInternAtom(g_dpy, "WM_DELETE_WINDOW", False);
    g_xa_net_wm_state       = XInternAtom(g_dpy, "_NET_WM_STATE", False);
    g_xa_net_wm_state_above = XInternAtom(g_dpy, "_NET_WM_STATE_ABOVE", False);

    /* Clamp window size to fit even 640x480 / 800x600 XRandR game modes cleanly */
    XWindowAttributes rwa;
    int scr_w = DisplayWidth(g_dpy, g_scr);
    int scr_h = DisplayHeight(g_dpy, g_scr);
    if (XGetWindowAttributes(g_dpy, g_root, &rwa) && rwa.width >= 320 && rwa.height >= 240) {
        scr_w = rwa.width;
        scr_h = rwa.height;
    }
    int win_w = (scr_w >= 760) ? 680 : (scr_w - 24);
    int win_h = (scr_h >= 540) ? 450 : (scr_h - 44);
    if (win_w < 480) win_w = 480;
    if (win_h < 320) win_h = 320;
    int pos_x = (scr_w > win_w) ? (scr_w - win_w) / 2 : 4;
    int pos_y = (scr_h > win_h) ? (scr_h - win_h) / 2 : 4;

    XtVaSetValues(g_toplevel,
                  XmNwidth,  (Dimension)win_w,
                  XmNheight, (Dimension)win_h,
                  XmNx,      (Position)pos_x,
                  XmNy,      (Position)pos_y,
                  NULL);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, g_toplevel,
        XmNmarginWidth, 10,
        XmNmarginHeight, 8,
        NULL
    );

    /* 1. Top Telemetry Banner */
    Widget hdr_frame = XtVaCreateManagedWidget(
        "hdrFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );
    g_hdr_lbl = XtVaCreateManagedWidget(
        "hdrLbl", xmLabelWidgetClass, hdr_frame,
        XmNalignment, XmALIGNMENT_BEGINNING,
        XmNmarginWidth, 8,
        XmNmarginHeight, 5,
        NULL
    );
    cde_set_label_text(g_hdr_lbl, "dtTask  -  Sampling CPU & Memory...");

    /* 2. View Mode + Sort + Filter Controls */
    Widget ctrl_form = XtVaCreateManagedWidget(
        "ctrlForm", xmFormWidgetClass, main_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, hdr_frame,
        XmNtopOffset, 6,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget mode_radio = XmCreateRadioBox(ctrl_form, "modeRadio", NULL, 0);
    XtVaSetValues(mode_radio,
                  XmNorientation, XmHORIZONTAL,
                  XmNspacing, 8,
                  XmNmarginHeight, 0,
                  XmNtopAttachment, XmATTACH_FORM,
                  XmNleftAttachment, XmATTACH_FORM,
                  NULL);
    g_rb_apps = XtVaCreateManagedWidget("rbApps", xmToggleButtonWidgetClass, mode_radio, XmNset, True, NULL);
    cde_set_label_text(g_rb_apps, "Apps & Games");
    XtAddCallback(g_rb_apps, XmNvalueChangedCallback, on_mode_toggled_cb, NULL);

    g_rb_all = XtVaCreateManagedWidget("rbAll", xmToggleButtonWidgetClass, mode_radio, XmNset, False, NULL);
    cde_set_label_text(g_rb_all, "All User Procs");
    XtAddCallback(g_rb_all, XmNvalueChangedCallback, on_mode_toggled_cb, NULL);
    XtManageChild(mode_radio);

    Widget sort_radio = XmCreateRadioBox(ctrl_form, "sortRadio", NULL, 0);
    XtVaSetValues(sort_radio,
                  XmNorientation, XmHORIZONTAL,
                  XmNspacing, 6,
                  XmNmarginHeight, 0,
                  XmNtopAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM,
                  NULL);
    g_rb_sort_cpu = XtVaCreateManagedWidget("sCpu", xmToggleButtonWidgetClass, sort_radio, XmNset, True, NULL);
    cde_set_label_text(g_rb_sort_cpu, "CPU%");
    XtAddCallback(g_rb_sort_cpu, XmNvalueChangedCallback, on_sort_toggled_cb, NULL);

    g_rb_sort_mem = XtVaCreateManagedWidget("sMem", xmToggleButtonWidgetClass, sort_radio, XmNset, False, NULL);
    cde_set_label_text(g_rb_sort_mem, "Mem");
    XtAddCallback(g_rb_sort_mem, XmNvalueChangedCallback, on_sort_toggled_cb, NULL);

    g_rb_sort_name = XtVaCreateManagedWidget("sName", xmToggleButtonWidgetClass, sort_radio, XmNset, False, NULL);
    cde_set_label_text(g_rb_sort_name, "Name");
    XtAddCallback(g_rb_sort_name, XmNvalueChangedCallback, on_sort_toggled_cb, NULL);
    XtManageChild(sort_radio);

    /* Filter Row */
    Widget flt_form = XtVaCreateManagedWidget(
        "fltForm", xmFormWidgetClass, main_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, ctrl_form,
        XmNtopOffset, 4,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget flt_lbl = XtVaCreateManagedWidget(
        "fltLbl", xmLabelWidgetClass, flt_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(flt_lbl, "Filter:");

    g_chk_ontop = XtVaCreateManagedWidget(
        "chkOnTop", xmToggleButtonWidgetClass, flt_form,
        XmNset, True,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(g_chk_ontop, "Always On Top");
    XtAddCallback(g_chk_ontop, XmNvalueChangedCallback, on_ontop_toggled_cb, NULL);

    Widget btn_clr = XtVaCreateManagedWidget(
        "btnClr", xmPushButtonWidgetClass, flt_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, g_chk_ontop,
        XmNrightOffset, 8,
        XmNmarginWidth, 6,
        NULL
    );
    cde_set_label_text(btn_clr, "Clear");
    XtAddCallback(btn_clr, XmNactivateCallback, on_clear_filter_cb, NULL);

    g_filter_tf = XtVaCreateManagedWidget(
        "filterTf", xmTextFieldWidgetClass, flt_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, flt_lbl,
        XmNleftOffset, 6,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, btn_clr,
        XmNrightOffset, 6,
        NULL
    );
    XtAddCallback(g_filter_tf, XmNvalueChangedCallback, on_filter_changed_cb, NULL);

    /* Column Header Label */
    Widget col_lbl = XtVaCreateManagedWidget(
        "colLbl", xmLabelWidgetClass, main_form,
        XmNalignment, XmALIGNMENT_BEGINNING,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, flt_form,
        XmNtopOffset, 6,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(col_lbl, "   PID    CPU%    MEM     STATE  WINDOW / PROGRAM");

    /* 3. Bottom Status + Action Buttons (anchored from bottom up so list stretches) */
    g_status_lbl = XtVaCreateManagedWidget(
        "statusLbl", xmLabelWidgetClass, main_form,
        XmNalignment, XmALIGNMENT_BEGINNING,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(g_status_lbl, "Tip: Select a hung program and click Force Kill (-9), or use Click Window to Kill.");

    Widget btn_row2 = XtVaCreateManagedWidget(
        "btnRow2", xmFormWidgetClass, main_form,
        XmNfractionBase, 100,
        XmNbottomAttachment, XmATTACH_WIDGET,
        XmNbottomWidget, g_status_lbl,
        XmNbottomOffset, 5,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget btn_reset = XtVaCreateManagedWidget(
        "btnReset", xmPushButtonWidgetClass, btn_row2,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_POSITION,
        XmNrightPosition, 54,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_reset, "Reset Wine & 1366x768 Screen");
    XtAddCallback(btn_reset, XmNactivateCallback, on_reset_wine_screen_cb, NULL);

    Widget btn_refresh = XtVaCreateManagedWidget(
        "btnRefresh", xmPushButtonWidgetClass, btn_row2,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_POSITION,
        XmNleftPosition, 56,
        XmNrightAttachment, XmATTACH_POSITION,
        XmNrightPosition, 77,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_refresh, "Refresh");
    XtAddCallback(btn_refresh, XmNactivateCallback, on_refresh_btn_cb, NULL);

    Widget btn_close = XtVaCreateManagedWidget(
        "btnClose", xmPushButtonWidgetClass, btn_row2,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_POSITION,
        XmNleftPosition, 79,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_close, "Close");
    XtAddCallback(btn_close, XmNactivateCallback, on_close_cb, NULL);

    Widget btn_row1 = XtVaCreateManagedWidget(
        "btnRow1", xmFormWidgetClass, main_form,
        XmNfractionBase, 100,
        XmNbottomAttachment, XmATTACH_WIDGET,
        XmNbottomWidget, btn_row2,
        XmNbottomOffset, 5,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget btn_end = XtVaCreateManagedWidget(
        "btnEnd", xmPushButtonWidgetClass, btn_row1,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_POSITION,
        XmNrightPosition, 31,
        XmNmarginHeight, 6,
        NULL
    );
    cde_set_label_text(btn_end, "End Task (Close)");
    XtAddCallback(btn_end, XmNactivateCallback, on_end_task_cb, NULL);

    Widget btn_kill = XtVaCreateManagedWidget(
        "btnKill", xmPushButtonWidgetClass, btn_row1,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_POSITION,
        XmNleftPosition, 33,
        XmNrightAttachment, XmATTACH_POSITION,
        XmNrightPosition, 67,
        XmNmarginHeight, 6,
        NULL
    );
    cde_set_label_text(btn_kill, "Force Kill (-9)");
    XtAddCallback(btn_kill, XmNactivateCallback, on_force_kill_cb, NULL);

    Widget btn_pick = XtVaCreateManagedWidget(
        "btnPick", xmPushButtonWidgetClass, btn_row1,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_POSITION,
        XmNleftPosition, 69,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginHeight, 6,
        NULL
    );
    cde_set_label_text(btn_pick, "Click Window to Kill");
    XtAddCallback(btn_pick, XmNactivateCallback, on_pick_window_kill_cb, NULL);

    /* 4. Scrolled Process List */
    Arg largs[8];
    int ln = 0;
    XtSetArg(largs[ln], XmNselectionPolicy, XmBROWSE_SELECT); ln++;
    XtSetArg(largs[ln], XmNlistSizePolicy, XmCONSTANT); ln++;
    XtSetArg(largs[ln], XmNscrollBarDisplayPolicy, XmSTATIC); ln++;
    g_list = XmCreateScrolledList(main_form, "procList", largs, ln);
    XtManageChild(g_list);

    Widget list_sw = XtParent(g_list);
    XtVaSetValues(list_sw,
                  XmNtopAttachment, XmATTACH_WIDGET,
                  XmNtopWidget, col_lbl,
                  XmNtopOffset, 2,
                  XmNbottomAttachment, XmATTACH_WIDGET,
                  XmNbottomWidget, btn_row1,
                  XmNbottomOffset, 8,
                  XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM,
                  NULL);

    XtAddCallback(g_list, XmNbrowseSelectionCallback, on_list_select_cb, NULL);
    XtAddCallback(g_list, XmNdefaultActionCallback, on_force_kill_cb, NULL);
    XtAddEventHandler(g_list, KeyPressMask, False, on_list_key_eh, NULL);

    /* Apply dark OSF/Motif bevel theme + action button highlights */
    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XmChangeColor(btn_end,   col_end);
    XmChangeColor(btn_kill,  col_kill);
    XmChangeColor(btn_pick,  col_pick);
    XmChangeColor(btn_reset, col_reset);
    XtVaSetValues(col_lbl,      XmNforeground, g_pal.accent_on, NULL);
    XtVaSetValues(g_status_lbl, XmNforeground, g_pal.fg_muted, NULL);

    XtRealizeWidget(g_toplevel);

    /* Set _NET_WM_PID and occupy all CDE workspaces so dtTask follows you everywhere */
    unsigned long my_pid = (unsigned long)getpid();
    if (g_xa_net_wm_pid != None) {
        XChangeProperty(g_dpy, XtWindow(g_toplevel), g_xa_net_wm_pid, XA_CARDINAL, 32,
                        PropModeReplace, (unsigned char *)&my_pid, 1);
    }
    attach_window_icon(g_toplevel);

    void *dtsvc = dlopen("/usr/dt/lib/libDtSvc.so.2", RTLD_LAZY);
    if (dtsvc) {
        typedef void (*fn_OccupyAll)(Display *, Window);
        fn_OccupyAll pOcc = (fn_OccupyAll)dlsym(dtsvc, "DtWsmOccupyAllWorkspaces");
        if (pOcc) pOcc(g_dpy, XtWindow(g_toplevel));
    }

    /* Prime baseline CPU ticks & immediately force window above everything on screen */
    refresh_process_list();
    maintain_always_on_top(true);

    XtAppAddTimeOut(g_app, 70, startup_raise_timer_cb, (XtPointer)(intptr_t)0);
    XtAppAddTimeOut(g_app, REFRESH_MS, periodic_timer_cb, NULL);

    XtAppMainLoop(g_app);
    return 0;
}
