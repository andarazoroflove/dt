/*
 * vscode_cde_wm.c — CDE (dtwm) Native Motif Frame & Resize Enforcer for VS Code
 *
 * Ensures every Visual Studio Code top-level window (main workbench, auxiliary
 * floating editors, and agent/session windows) receives full OSF/Motif CDE
 * window decorations (3D resize borders, 4 corner resize handles, draggable
 * Motif titlebar, Minimize, Maximize, and Window Menu) under dtwm, and clamps
 * oversized initial frameless-maximized windows cleanly above the Front Panel.
 *
 * Modes:
 *   vscode-cde-wm --apply-now   Fix any currently running VS Code windows and exit
 *   vscode-cde-wm --daemon      Event-driven X11 watcher (0% idle CPU); exits
 *                               automatically once VS Code closes after startup
 */

#define _GNU_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define MWM_HINTS_FUNCTIONS   (1UL << 0)
#define MWM_HINTS_DECORATIONS (1UL << 1)
#define MWM_FUNC_ALL          (1UL << 0)
#define MWM_DECOR_ALL         (1UL << 0)

#define MAX_TRACKED 64

typedef struct {
    Window win;
    bool   sized_once;
} TrackedWin;

static Display   *g_dpy = NULL;
static int        g_screen = 0;
static Window     g_root = None;
static Atom       g_xa_mwm_hints = None;
static Atom       g_xa_wm_role = None;
static Atom       g_xa_wm_state = None;
static Atom       g_xa_net_wm_state = None;
static Atom       g_xa_net_wm_win_type = None;
static Atom       g_xa_net_wm_win_type_normal = None;

static TrackedWin g_tracked[MAX_TRACKED];
static int        g_num_tracked = 0;

static int x_err_ignore(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    return 0;
}

static TrackedWin *find_tracked(Window w) {
    for (int i = 0; i < g_num_tracked; i++) {
        if (g_tracked[i].win == w) return &g_tracked[i];
    }
    return NULL;
}

static TrackedWin *get_or_add_tracked(Window w) {
    TrackedWin *t = find_tracked(w);
    if (t) return t;
    if (g_num_tracked >= MAX_TRACKED) {
        memmove(&g_tracked[0], &g_tracked[1], sizeof(TrackedWin) * (MAX_TRACKED - 1));
        g_num_tracked = MAX_TRACKED - 1;
    }
    t = &g_tracked[g_num_tracked++];
    t->win = w;
    t->sized_once = false;
    XSelectInput(g_dpy, w, PropertyChangeMask | StructureNotifyMask);
    return t;
}

static void remove_tracked(Window w) {
    for (int i = 0; i < g_num_tracked; i++) {
        if (g_tracked[i].win == w) {
            memmove(&g_tracked[i], &g_tracked[i + 1],
                    sizeof(TrackedWin) * (size_t)(g_num_tracked - i - 1));
            g_num_tracked--;
            return;
        }
    }
}

static bool get_string_prop(Window w, Atom prop, char *buf, size_t bufsz) {
    buf[0] = '\0';
    if (prop == None) return false;
    Atom actual_type = None;
    int actual_fmt = 0;
    unsigned long nitems = 0, bytes_after = 0;
    unsigned char *data = NULL;
    if (XGetWindowProperty(g_dpy, w, prop, 0, 256, False, AnyPropertyType,
                           &actual_type, &actual_fmt, &nitems, &bytes_after,
                           &data) != Success || !data) {
        return false;
    }
    if (actual_fmt == 8 && nitems > 0) {
        size_t copy_len = nitems < (bufsz - 1) ? (size_t)nitems : (bufsz - 1);
        memcpy(buf, data, copy_len);
        buf[copy_len] = '\0';
        XFree(data);
        return true;
    }
    XFree(data);
    return false;
}

static bool has_wm_state(Window w) {
    if (g_xa_wm_state == None) return false;
    Atom actual_type = None;
    int actual_fmt = 0;
    unsigned long nitems = 0, bytes_after = 0;
    unsigned char *data = NULL;
    if (XGetWindowProperty(g_dpy, w, g_xa_wm_state, 0, 2, False, AnyPropertyType,
                           &actual_type, &actual_fmt, &nitems, &bytes_after,
                           &data) == Success && data) {
        XFree(data);
        return nitems > 0;
    }
    return false;
}

static bool is_vscode_client_window(Window w) {
    if (w == None || w == g_root) return false;

    XWindowAttributes wa;
    if (!XGetWindowAttributes(g_dpy, w, &wa)) return false;
    if (wa.override_redirect) return false;
    if (wa.class != InputOutput) return false;

    XClassHint ch = { NULL, NULL };
    if (!XGetClassHint(g_dpy, w, &ch)) return false;

    bool match_class = false;
    if (ch.res_name && (strcasestr(ch.res_name, "vscode") != NULL ||
                        strcasecmp(ch.res_name, "code") == 0)) {
        match_class = true;
    }
    if (ch.res_class && (strcasestr(ch.res_class, "vscode") != NULL ||
                         strcasecmp(ch.res_class, "code") == 0)) {
        match_class = true;
    }
    if (ch.res_name) XFree(ch.res_name);
    if (ch.res_class) XFree(ch.res_class);
    if (!match_class) return false;

    char role[128];
    if (get_string_prop(w, g_xa_wm_role, role, sizeof(role))) {
        if (strcasecmp(role, "browser-window") == 0) return true;
    }

    if (g_xa_net_wm_win_type != None && g_xa_net_wm_win_type_normal != None) {
        Atom actual_type = None;
        int actual_fmt = 0;
        unsigned long nitems = 0, bytes_after = 0;
        unsigned char *data = NULL;
        if (XGetWindowProperty(g_dpy, w, g_xa_net_wm_win_type, 0, 8, False, XA_ATOM,
                               &actual_type, &actual_fmt, &nitems, &bytes_after,
                               &data) == Success && data) {
            Atom *atoms = (Atom *)data;
            bool is_normal = false;
            for (unsigned long i = 0; i < nitems; i++) {
                if (atoms[i] == g_xa_net_wm_win_type_normal) {
                    is_normal = true;
                    break;
                }
            }
            XFree(data);
            if (is_normal && (wa.width >= 300 && wa.height >= 200)) return true;
        }
    }

    if (has_wm_state(w) && wa.width >= 300 && wa.height >= 200) {
        return true;
    }
    return false;
}

/* Find top Y of CDE Front Panel on screen so windows sit cleanly above it */
static int find_front_panel_top_y(void) {
    int scr_h = DisplayHeight(g_dpy, g_screen);
    int best_y = scr_h - 86;

    Window root_ret = None, parent_ret = None;
    Window *top_children = NULL;
    unsigned int ntop = 0;
    if (!XQueryTree(g_dpy, g_root, &root_ret, &parent_ret, &top_children, &ntop) || !top_children) {
        return best_y;
    }

    for (unsigned int i = 0; i < ntop; i++) {
        Window outer = top_children[i];
        XWindowAttributes owa;
        if (!XGetWindowAttributes(g_dpy, outer, &owa) || owa.map_state != IsViewable) continue;
        if (owa.height < 40 || owa.height > 180 || owa.y < scr_h / 2) continue;

        /* Check outer or up to 2 child levels for res_name == "FrontPanel" */
        Window q1_r, q1_p, *c1 = NULL;
        unsigned int n1 = 0;
        bool is_fp = false;
        XClassHint ch = { NULL, NULL };
        if (XGetClassHint(g_dpy, outer, &ch)) {
            if (ch.res_name && strcmp(ch.res_name, "FrontPanel") == 0) is_fp = true;
            if (ch.res_name) XFree(ch.res_name);
            if (ch.res_class) XFree(ch.res_class);
        }
        if (!is_fp && XQueryTree(g_dpy, outer, &q1_r, &q1_p, &c1, &n1) && c1) {
            for (unsigned int j = 0; j < n1 && !is_fp; j++) {
                if (XGetClassHint(g_dpy, c1[j], &ch)) {
                    if (ch.res_name && strcmp(ch.res_name, "FrontPanel") == 0) is_fp = true;
                    if (ch.res_name) XFree(ch.res_name);
                    if (ch.res_class) XFree(ch.res_class);
                }
                Window q2_r, q2_p, *c2 = NULL;
                unsigned int n2 = 0;
                if (!is_fp && XQueryTree(g_dpy, c1[j], &q2_r, &q2_p, &c2, &n2) && c2) {
                    for (unsigned int k = 0; k < n2 && !is_fp; k++) {
                        if (XGetClassHint(g_dpy, c2[k], &ch)) {
                            if (ch.res_name && strcmp(ch.res_name, "FrontPanel") == 0) is_fp = true;
                            if (ch.res_name) XFree(ch.res_name);
                            if (ch.res_class) XFree(ch.res_class);
                        }
                    }
                    XFree(c2);
                }
            }
            XFree(c1);
        }
        if (is_fp) {
            best_y = owa.y;
            break;
        }
    }
    XFree(top_children);
    return best_y;
}

static bool needs_mwm_decor_fix(Window w) {
    Atom actual_type = None;
    int actual_fmt = 0;
    unsigned long nitems = 0, bytes_after = 0;
    unsigned char *data = NULL;

    if (XGetWindowProperty(g_dpy, w, g_xa_mwm_hints, 0, 5, False, AnyPropertyType,
                           &actual_type, &actual_fmt, &nitems, &bytes_after,
                           &data) != Success || !data) {
        return true;
    }

    bool need = false;
    if (actual_fmt == 32 && nitems >= 3) {
        unsigned long *vals = (unsigned long *)data;
        unsigned long flags = vals[0];
        unsigned long funcs = vals[1];
        unsigned long decors = vals[2];
        if ((flags & MWM_HINTS_DECORATIONS) && decors == 0) need = true;
        if ((flags & MWM_HINTS_FUNCTIONS) && funcs == 0) need = true;
        if (!(flags & MWM_HINTS_DECORATIONS) || !(flags & MWM_HINTS_FUNCTIONS)) need = true;
    } else {
        need = true;
    }
    XFree(data);
    return need;
}

static void enforce_vscode_window(Window w, bool force_fit) {
    if (!is_vscode_client_window(w)) return;
    TrackedWin *trk = get_or_add_tracked(w);

    /* Ensure WM_NORMAL_HINTS never locks maximum size and permits smooth resizing */
    XSizeHints sz;
    long supplied = 0;
    if (XGetWMNormalHints(g_dpy, w, &sz, &supplied)) {
        bool changed_hints = false;
        if (sz.flags & PMaxSize) {
            sz.flags &= ~PMaxSize;
            changed_hints = true;
        }
        if (sz.flags & PResizeInc) {
            if (sz.width_inc <= 0)  { sz.width_inc = 1;  changed_hints = true; }
            if (sz.height_inc <= 0) { sz.height_inc = 1; changed_hints = true; }
        }
        if (changed_hints) {
            XSetWMNormalHints(g_dpy, w, &sz);
        }
    }

    /* Enable full CDE OSF/Motif frame decorations & resize handles */
    bool fixed_decor = false;
    if (needs_mwm_decor_fix(w)) {
        unsigned long hints[5];
        hints[0] = MWM_HINTS_FUNCTIONS | MWM_HINTS_DECORATIONS;
        hints[1] = MWM_FUNC_ALL;
        hints[2] = MWM_DECOR_ALL;
        hints[3] = 0UL;
        hints[4] = 0UL;
        XChangeProperty(g_dpy, w, g_xa_mwm_hints, g_xa_mwm_hints, 32,
                        PropModeReplace, (unsigned char *)hints, 5);
        fixed_decor = true;
    }

    /* If window was stuck frameless-fullscreen/covering Front Panel, fit it nicely */
    if (!trk->sized_once || force_fit) {
        XWindowAttributes wa;
        if (XGetWindowAttributes(g_dpy, w, &wa)) {
            int scr_w = DisplayWidth(g_dpy, g_screen);
            int fp_y  = find_front_panel_top_y();
            int max_usable_h = fp_y - 40; /* room for Motif titlebar (~24px) + borders (~12px) */
            if (max_usable_h < 400) max_usable_h = 400;

            if (wa.width >= scr_w - 16 || wa.height > max_usable_h || fixed_decor) {
                if (g_xa_net_wm_state != None) {
                    XDeleteProperty(g_dpy, w, g_xa_net_wm_state);
                }
                int target_w = scr_w - 166;
                if (target_w > 1240) target_w = 1240;
                if (target_w < 800)  target_w = scr_w - 40;

                int target_h = fp_y - 68;
                if (target_h < 480) target_h = max_usable_h;

                int target_x = (scr_w - (target_w + 12)) / 2;
                if (target_x < 12) target_x = 12;
                int target_y = 20;

                XFlush(g_dpy);
                if (fixed_decor) {
                    /* Let dtwm finish RegenerateClientFrame before ConfigureRequest */
                    struct timespec ts = { 0, 120000000L };
                    nanosleep(&ts, NULL);
                }
                XMoveResizeWindow(g_dpy, w, target_x, target_y,
                                  (unsigned int)target_w, (unsigned int)target_h);
            }
            trk->sized_once = true;
        }
    }
    XFlush(g_dpy);
}

static void scan_tree_recursive(Window node, int depth, bool force_fit) {
    if (depth > 4 || node == None) return;
    if (depth >= 1 && is_vscode_client_window(node)) {
        enforce_vscode_window(node, force_fit);
        return;
    }

    Window root_ret = None, parent_ret = None;
    Window *children = NULL;
    unsigned int nchildren = 0;
    if (!XQueryTree(g_dpy, node, &root_ret, &parent_ret, &children, &nchildren) || !children) {
        return;
    }
    for (unsigned int i = 0; i < nchildren; i++) {
        scan_tree_recursive(children[i], depth + 1, force_fit);
    }
    XFree(children);
}

/* Ensure only one daemon runs per X11 display using a selection owner atom */
static bool acquire_singleton_selection(void) {
    Atom sel = XInternAtom(g_dpy, "_VSCODE_CDE_WM_DAEMON", False);
    if (XGetSelectionOwner(g_dpy, sel) != None) {
        return false;
    }
    Window owner = XCreateSimpleWindow(g_dpy, g_root, -100, -100, 1, 1, 0, 0, 0);
    XSetSelectionOwner(g_dpy, sel, owner, CurrentTime);
    XFlush(g_dpy);
    return XGetSelectionOwner(g_dpy, sel) == owner;
}

int main(int argc, char **argv) {
    bool daemon_mode = false;
    bool apply_now   = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--daemon") == 0) daemon_mode = true;
        else if (strcmp(argv[i], "--apply-now") == 0) apply_now = true;
    }
    if (!daemon_mode && !apply_now) apply_now = true;

    g_dpy = XOpenDisplay(NULL);
    if (!g_dpy) {
        g_dpy = XOpenDisplay(":0");
    }
    if (!g_dpy) {
        fprintf(stderr, "vscode-cde-wm: cannot open X11 display\n");
        return 1;
    }

    XSetErrorHandler(x_err_ignore);
    g_screen = DefaultScreen(g_dpy);
    g_root   = RootWindow(g_dpy, g_screen);

    g_xa_mwm_hints              = XInternAtom(g_dpy, "_MOTIF_WM_HINTS", False);
    g_xa_wm_role                = XInternAtom(g_dpy, "WM_WINDOW_ROLE", False);
    g_xa_wm_state               = XInternAtom(g_dpy, "WM_STATE", False);
    g_xa_net_wm_state           = XInternAtom(g_dpy, "_NET_WM_STATE", False);
    g_xa_net_wm_win_type        = XInternAtom(g_dpy, "_NET_WM_WINDOW_TYPE", False);
    g_xa_net_wm_win_type_normal = XInternAtom(g_dpy, "_NET_WM_WINDOW_TYPE_NORMAL", False);

    if (apply_now && !daemon_mode) {
        scan_tree_recursive(g_root, 0, true);
        XSync(g_dpy, False);
        XCloseDisplay(g_dpy);
        return 0;
    }

    if (!acquire_singleton_selection()) {
        /* Daemon already active; still ensure existing windows are decorated */
        scan_tree_recursive(g_root, 0, false);
        XSync(g_dpy, False);
        XCloseDisplay(g_dpy);
        return 0;
    }

    XSelectInput(g_dpy, g_root, SubstructureNotifyMask);
    scan_tree_recursive(g_root, 0, false);

    bool ever_saw_window = (g_num_tracked > 0);
    time_t start_time = time(NULL);

    for (;;) {
        while (XPending(g_dpy) > 0) {
            XEvent ev;
            XNextEvent(g_dpy, &ev);

            if (ev.type == MapNotify) {
                Window w = ev.xmap.window;
                /* Check mapped window and its immediate children (if frame mapped) */
                scan_tree_recursive(w, 1, false);
                if (g_num_tracked > 0) ever_saw_window = true;
            } else if (ev.type == ReparentNotify) {
                Window w = ev.xreparent.window;
                if (is_vscode_client_window(w)) {
                    enforce_vscode_window(w, false);
                    ever_saw_window = true;
                }
            } else if (ev.type == PropertyNotify) {
                if (ev.xproperty.atom == g_xa_mwm_hints ||
                    ev.xproperty.atom == g_xa_wm_state) {
                    Window w = ev.xproperty.window;
                    if (find_tracked(w) != NULL || is_vscode_client_window(w)) {
                        enforce_vscode_window(w, false);
                    }
                }
            } else if (ev.type == DestroyNotify) {
                remove_tracked(ev.xdestroywindow.window);
            }
        }

        if (ever_saw_window && g_num_tracked == 0) {
            /* Rescan once in case another window is still open */
            scan_tree_recursive(g_root, 0, false);
            if (g_num_tracked == 0) break;
        }
        if (!ever_saw_window && (time(NULL) - start_time) > 45) {
            scan_tree_recursive(g_root, 0, false);
            if (g_num_tracked == 0) break;
            ever_saw_window = true;
        }

        /* Wait on X11 connection fd (with 2s timeout to catch initial reparents) */
        int xfd = ConnectionNumber(g_dpy);
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(xfd, &rfds);
        struct timeval tv = { 2, 0 };
        int r = select(xfd + 1, &rfds, NULL, NULL, &tv);
        if (r == 0 && !ever_saw_window) {
            scan_tree_recursive(g_root, 0, false);
            if (g_num_tracked > 0) ever_saw_window = true;
        }
    }

    XCloseDisplay(g_dpy);
    return 0;
}
