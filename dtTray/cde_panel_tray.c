/*
 * cde-panel-tray: Native CDE Front Panel Mini System Tray & Live Perfmeter
 *
 * Embeds directly into the bottom row of the CDE Front Panel Switch area right
 * underneath workspace buttons [ One ] and [ Two ] (preserving full panel width
 * and authentic 3D OSF/Motif bevel shading resolved directly from CDE's active
 * ColorServer / Xrm palette + XmGetColors, so obscured login windows can NEVER
 * cause black icon backgrounds).
 *
 * Controls:
 *  1. Wi-Fi icon      (Left-click: cde-wifi-manager, Right-click: cde-wwan-gps)
 *  2. Bluetooth icon  (Left-click: cde-bt-manager, Middle/Right-click: toggle BT)
 *  3. Volume icon     (Left-click: cde-audio-mixer, Right/Mid: mute, Wheel: +/-5%)
 *  4. Battery % icon  (Shows BAT% + AC status; Click: cde-power-manager power/backlight)
 *  5. Live Perfmeter  (Real-time CPU + Memory strip-chart; Click: cde-sysmon)
 */

#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XI2.h>

typedef struct {
    int           deviceid;
    int           mask_len;
    unsigned char *mask;
} TrayXIEventMask;

typedef struct {
    int           type;
    unsigned long serial;
    Bool          send_event;
    Display       *display;
    int           extension;
    int           evtype;
    Time          time;
    int           deviceid;
    int           sourceid;
    int           detail;
    int           flags;
} TrayXIRawEvent;

static int setup_xi2_raw_keys(Display *dpy, Window root) {
    int xi_op = -1, xi_ev = 0, xi_err = 0;
    if (!XQueryExtension(dpy, "XInputExtension", &xi_op, &xi_ev, &xi_err))
        return -1;
    void *hxi = dlopen("libXi.so.6", RTLD_LAZY);
    if (!hxi) return -1;
    typedef int (*pfn_XIQueryVersion)(Display *, int *, int *);
    typedef int (*pfn_XISelectEvents)(Display *, Window, TrayXIEventMask *, int);
    pfn_XIQueryVersion fn_ver = (pfn_XIQueryVersion)dlsym(hxi, "XIQueryVersion");
    pfn_XISelectEvents fn_sel = (pfn_XISelectEvents)dlsym(hxi, "XISelectEvents");
    if (!fn_sel) return -1;
    if (fn_ver) {
        int maj = 2, min = 0;
        fn_ver(dpy, &maj, &min);
    }
    unsigned char mask_bytes[4];
    memset(mask_bytes, 0, sizeof(mask_bytes));
    XISetMask(mask_bytes, XI_RawKeyPress);
    XISetMask(mask_bytes, XI_RawKeyRelease);
    TrayXIEventMask em;
    em.deviceid = XIAllMasterDevices;
    em.mask_len = sizeof(mask_bytes);
    em.mask = mask_bytes;
    fn_sel(dpy, root, &em, 1);
    XFlush(dpy);
    return xi_op;
}

static void compute_motif_bevel_colors(Display *dpy, int scr, Colormap cmap, unsigned long bg_px,
                                       unsigned long *top_sh, unsigned long *bot_sh, unsigned long *sel_px) {
    /* Pure-Xlib authentic OSF/Motif 3D bevel luminance curves (no XtDisplay required) */
    XColor bg;
    memset(&bg, 0, sizeof(bg));
    bg.pixel = bg_px;
    XQueryColor(dpy, cmap, &bg);

    XColor tc = bg, bc = bg, sc = bg;
    unsigned int tr = (unsigned int)bg.red   + (65535U - bg.red)   * 48U / 100U;
    unsigned int tg = (unsigned int)bg.green + (65535U - bg.green) * 48U / 100U;
    unsigned int tb = (unsigned int)bg.blue  + (65535U - bg.blue)  * 48U / 100U;
    tc.red   = (unsigned short)(tr > 65535U ? 65535U : tr);
    tc.green = (unsigned short)(tg > 65535U ? 65535U : tg);
    tc.blue  = (unsigned short)(tb > 65535U ? 65535U : tb);

    bc.red   = (unsigned short)((unsigned int)bg.red   * 46U / 100U);
    bc.green = (unsigned short)((unsigned int)bg.green * 46U / 100U);
    bc.blue  = (unsigned short)((unsigned int)bg.blue  * 46U / 100U);

    sc.red   = (unsigned short)((unsigned int)bg.red   * 85U / 100U);
    sc.green = (unsigned short)((unsigned int)bg.green * 85U / 100U);
    sc.blue  = (unsigned short)((unsigned int)bg.blue  * 85U / 100U);

    *top_sh = XAllocColor(dpy, cmap, &tc) ? tc.pixel : WhitePixel(dpy, scr);
    *bot_sh = XAllocColor(dpy, cmap, &bc) ? bc.pixel : BlackPixel(dpy, scr);
    *sel_px = XAllocColor(dpy, cmap, &sc) ? sc.pixel : bg_px;
}

static int is_valid_panel_color(Display *dpy, Colormap cmap, unsigned long px) {
    XColor qc;
    memset(&qc, 0, sizeof(qc));
    qc.pixel = px;
    XQueryColor(dpy, cmap, &qc);
    /* Reject black (#000000 from obscured XGetImage) or near-black pixels */
    return (qc.red >= 0x2000 || qc.green >= 0x2000 || qc.blue >= 0x2000);
}

static int read_palette_line_color(const char *pal_name, int target_line, char *out_hex, size_t out_sz) {
    if (!pal_name || !pal_name[0] || target_line < 1) return 0;
    const char *home = getenv("HOME");
    if (!home) home = "/tmp";

    char paths[2][512];
    snprintf(paths[0], sizeof(paths[0]), "%.420s/.dt/palettes/%.64s", home, pal_name);
    snprintf(paths[1], sizeof(paths[1]), "/usr/dt/palettes/%.64s", pal_name);

    for (int p = 0; p < 2; p++) {
        FILE *fp = fopen(paths[p], "r");
        if (!fp) continue;
        char line[128];
        int ln = 0;
        while (fgets(line, sizeof(line), fp)) {
            char *s = line;
            while (*s && isspace((unsigned char)*s)) s++;
            if (*s != '#') continue;
            ln++;
            if (ln == target_line) {
                size_t len = strcspn(s, "\r\n \t");
                if (len > 0 && len < out_sz) {
                    memcpy(out_hex, s, len);
                    out_hex[len] = '\0';
                    fclose(fp);
                    return 1;
                }
            }
        }
        fclose(fp);
    }
    return 0;
}

static void resolve_cde_panel_colors(Display *dpy, int scr, Colormap cmap,
                                     unsigned long *out_bg, unsigned long *out_top,
                                     unsigned long *out_bot, unsigned long *out_sel) {
    static int xrm_inited = 0;
    if (!xrm_inited) {
        XrmInitialize();
        xrm_inited = 1;
    }

    char chosen_hex[128] = "#AEB2C3"; /* Authentic CDE Motif default grey */

    /* Read fresh RESOURCE_MANAGER string directly from root window */
    Atom actual_type = None;
    int actual_fmt = 0;
    unsigned long nitems = 0, bytes_after = 0;
    unsigned char *prop = NULL;
    char *res_str = NULL;

    if (XGetWindowProperty(dpy, RootWindow(dpy, scr), XA_RESOURCE_MANAGER,
                           0, 65536, False, XA_STRING,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) == Success &&
        prop && actual_fmt == 8 && nitems > 0) {
        res_str = (char *)prop;
    } else {
        if (prop) { XFree(prop); prop = NULL; }
        res_str = XResourceManagerString(dpy);
    }

    if (res_str) {
        XrmDatabase db = XrmGetStringDatabase(res_str);
        if (db) {
            char *str_type = NULL;
            XrmValue val = {0, NULL};
            char pal_name[64] = "";
            int high_color = 0;

            if (XrmGetResource(db, "dtwm.0.ColorPalette", "Dtwm.0.ColorPalette", &str_type, &val) && val.addr) {
                snprintf(pal_name, sizeof(pal_name), "%s", (char *)val.addr);
            }
            if (XrmGetResource(db, "dtwm.0.ColorUse", "Dtwm.0.ColorUse", &str_type, &val) && val.addr) {
                if (strstr((char *)val.addr, "HIGH_COLOR") != NULL) high_color = 1;
            }

            if (XrmGetResource(db, "Dtwm.0.FrontPanel.background", "Dtwm.0.FrontPanel.Background", &str_type, &val) &&
                val.addr && ((char *)val.addr)[0]) {
                snprintf(chosen_hex, sizeof(chosen_hex), "%s", (char *)val.addr);
            } else if (high_color && pal_name[0] &&
                       read_palette_line_color(pal_name, 8, chosen_hex, sizeof(chosen_hex))) {
                /* In CDE HIGH_COLOR mode, FrontPanel uses primaryColorSetId 8 */
            } else if (XrmGetResource(db, "dtwm.background", "Dtwm.Background", &str_type, &val) &&
                       val.addr && ((char *)val.addr)[0]) {
                snprintf(chosen_hex, sizeof(chosen_hex), "%s", (char *)val.addr);
            } else if (pal_name[0]) {
                read_palette_line_color(pal_name, 2, chosen_hex, sizeof(chosen_hex));
            }
            XrmDestroyDatabase(db);
        }
    }
    if (prop) XFree(prop);

    XColor parsed, exact;
    unsigned long bg_px = WhitePixel(dpy, scr);
    if (XAllocNamedColor(dpy, cmap, chosen_hex, &parsed, &exact) &&
        is_valid_panel_color(dpy, cmap, parsed.pixel)) {
        bg_px = parsed.pixel;
    } else if (XAllocNamedColor(dpy, cmap, "#AEB2C3", &parsed, &exact)) {
        bg_px = parsed.pixel;
    }

    *out_bg = bg_px;
    compute_motif_bevel_colors(dpy, scr, cmap, bg_px, out_top, out_bot, out_sel);
}

#define PERF_SAMPLES 64

static volatile sig_atomic_t g_running = 1;
static int g_xerr = 0;

static int ignore_xerr(Display *dpy, XErrorEvent *ev) {
    (void)dpy; (void)ev;
    g_xerr = 1;
    return 0;
}

static void on_sig(int sig) {
    (void)sig;
    g_running = 0;
}

static void spawn_Or_raise(Display *dpy, const char *res_class, const char *bin_name) {
    if (dpy && res_class) {
        Window root = DefaultRootWindow(dpy);
        Window rr, pr, *children = NULL;
        unsigned int nc = 0;
        if (XQueryTree(dpy, root, &rr, &pr, &children, &nc) && children) {
            for (unsigned int i = 0; i < nc; i++) {
                Window sub_r, sub_p, *subs = NULL;
                unsigned int nsub = 0;
                XClassHint ch = {NULL, NULL};
                if (XGetClassHint(dpy, children[i], &ch)) {
                    int match = (ch.res_class && strcmp(ch.res_class, res_class) == 0);
                    if (ch.res_name) XFree(ch.res_name);
                    if (ch.res_class) XFree(ch.res_class);
                    if (match) {
                        XMapRaised(dpy, children[i]);
                        XFlush(dpy);
                        XFree(children);
                        return;
                    }
                }
                if (XQueryTree(dpy, children[i], &sub_r, &sub_p, &subs, &nsub) && subs) {
                    for (unsigned int j = 0; j < nsub; j++) {
                        XClassHint sch = {NULL, NULL};
                        if (XGetClassHint(dpy, subs[j], &sch)) {
                            int match = (sch.res_class && strcmp(sch.res_class, res_class) == 0);
                            if (sch.res_name) XFree(sch.res_name);
                            if (sch.res_class) XFree(sch.res_class);
                            if (match) {
                                XMapRaised(dpy, children[i]);
                                XMapRaised(dpy, subs[j]);
                                XFlush(dpy);
                                XFree(subs);
                                XFree(children);
                                return;
                            }
                        }
                    }
                    XFree(subs);
                }
            }
            XFree(children);
        }
    }

    const char *home = getenv("HOME");
    if (!home) home = "/tmp";
    char path[512];
    snprintf(path, sizeof(path), "%s/.local/bin/%s", home, bin_name);

    pid_t pid = fork();
    if (pid == 0) {
        if (fork() == 0) {
            setsid();
            execl(path, path, NULL);
            _exit(127);
        }
        _exit(0);
    } else if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
    }
}

static void run_quick_cmd(char *const argv[]) {
    pid_t pid = fork();
    if (pid == 0) {
        execvp(argv[0], argv);
        _exit(127);
    } else if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
    }
}

static int read_cmd_short(char *const argv[], char *buf, size_t sz) {
    int pfd[2];
    buf[0] = '\0';
    if (pipe(pfd) != 0) return -1;
    pid_t p = fork();
    if (p == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        execvp(argv[0], argv);
        _exit(127);
    } else if (p < 0) {
        close(pfd[0]); close(pfd[1]); return -1;
    }
    close(pfd[1]);
    ssize_t n = read(pfd[0], buf, sz - 1);
    if (n > 0) buf[n] = '\0';
    close(pfd[0]);
    int st = 0;
    waitpid(p, &st, 0);
    return 0;
}

static int find_switch_containers_rec(Display *dpy, Window w, int depth,
                                      Window *out_switch_form, Window *out_switch_rc) {
    if (depth > 10) return 0;
    XWindowAttributes wa;
    g_xerr = 0;
    if (!XGetWindowAttributes(dpy, w, &wa) || g_xerr || wa.map_state != IsViewable) {
        return 0;
    }

    Window rr, pr, *children = NULL;
    unsigned int nc = 0;
    if (!XQueryTree(dpy, w, &rr, &pr, &children, &nc) || !children) {
        return 0;
    }

    if (wa.width >= 90 && wa.width <= 900 && wa.height >= 40 && wa.height <= 160) {
        int viewable_kids = 0;
        Window cand_rc = None;
        for (unsigned int i = 0; i < nc; i++) {
            XWindowAttributes cwa;
            g_xerr = 0;
            if (!XGetWindowAttributes(dpy, children[i], &cwa) || g_xerr || cwa.map_state != IsViewable) {
                continue;
            }
            XClassHint ch = {NULL, NULL};
            int is_tray = 0;
            if (XGetClassHint(dpy, children[i], &ch)) {
                if (ch.res_name && strcmp(ch.res_name, "cdePanelTray") == 0) is_tray = 1;
                if (ch.res_name) XFree(ch.res_name);
                if (ch.res_class) XFree(ch.res_class);
            }
            if (is_tray) continue;

            viewable_kids++;
            int right_margin = wa.width - (cwa.x + cwa.width);
            if (cwa.width >= 48 && cwa.width <= 800 && cwa.height >= 20 &&
                cwa.x >= 8 && right_margin >= 8) {
                cand_rc = children[i];
            }
        }
        if (cand_rc != None && viewable_kids == 1) {
            *out_switch_form = w;
            *out_switch_rc   = cand_rc;
            XFree(children);
            return 1;
        }
    }

    for (unsigned int i = 0; i < nc; i++) {
        if (find_switch_containers_rec(dpy, children[i], depth + 1, out_switch_form, out_switch_rc)) {
            XFree(children);
            return 1;
        }
    }
    XFree(children);
    return 0;
}

static int find_front_panel_windows(Display *dpy, Window *out_frame, Window *out_client,
                                    Window *out_form, Window *out_rc) {
    int scr = DefaultScreen(dpy);
    Window root = RootWindow(dpy, scr);
    Window rr, pr, *tops = NULL;
    unsigned int ntops = 0;
    if (!XQueryTree(dpy, root, &rr, &pr, &tops, &ntops) || !tops) return 0;

    for (unsigned int i = 0; i < ntops; i++) {
        XWindowAttributes wa;
        g_xerr = 0;
        if (!XGetWindowAttributes(dpy, tops[i], &wa) || g_xerr || wa.map_state != IsViewable) continue;

        /* Locate actual FrontPanel client shell inside dtwm's reparenting frame */
        Window found_client = None;
        XClassHint ch = {NULL, NULL};
        if (XGetClassHint(dpy, tops[i], &ch)) {
            if (ch.res_name && strcmp(ch.res_name, "FrontPanel") == 0) found_client = tops[i];
            if (ch.res_name) XFree(ch.res_name);
            if (ch.res_class) XFree(ch.res_class);
        }
        if (found_client == None) {
            Window sr, sp, *kids = NULL;
            unsigned int nk = 0;
            if (XQueryTree(dpy, tops[i], &sr, &sp, &kids, &nk) && kids) {
                for (unsigned int k = 0; k < nk && found_client == None; k++) {
                    XClassHint kch = {NULL, NULL};
                    if (XGetClassHint(dpy, kids[k], &kch)) {
                        if (kch.res_name && strcmp(kch.res_name, "FrontPanel") == 0) found_client = kids[k];
                        if (kch.res_name) XFree(kch.res_name);
                        if (kch.res_class) XFree(kch.res_class);
                    }
                    if (found_client == None) {
                        Window sr2, sp2, *kids2 = NULL;
                        unsigned int nk2 = 0;
                        if (XQueryTree(dpy, kids[k], &sr2, &sp2, &kids2, &nk2) && kids2) {
                            for (unsigned int m = 0; m < nk2 && found_client == None; m++) {
                                XClassHint mch = {NULL, NULL};
                                if (XGetClassHint(dpy, kids2[m], &mch)) {
                                    if (mch.res_name && strcmp(mch.res_name, "FrontPanel") == 0) found_client = kids2[m];
                                    if (mch.res_name) XFree(mch.res_name);
                                    if (mch.res_class) XFree(mch.res_class);
                                }
                            }
                            XFree(kids2);
                        }
                    }
                }
                XFree(kids);
            }
        }

        if (found_client != None) {
            if (out_frame)  *out_frame  = tops[i];
            if (out_client) *out_client = found_client;
            if (!out_form || !out_rc || find_switch_containers_rec(dpy, tops[i], 0, out_form, out_rc)) {
                XFree(tops);
                return 1;
            }
        }
    }
    XFree(tops);
    return 0;
}

static void strip_frontpanel_geometry_resource(Display *dpy, Window root) {
    Atom actual_type = None;
    int actual_fmt = 0;
    unsigned long nitems = 0, bytes_after = 0;
    unsigned char *prop = NULL;

    if (XGetWindowProperty(dpy, root, XA_RESOURCE_MANAGER, 0, 65536, False, XA_STRING,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) != Success ||
        !prop || actual_fmt != 8 || nitems == 0) {
        if (prop) XFree(prop);
        return;
    }

    char *src = (char *)prop;
    if (strstr(src, "FrontPanel") == NULL) {
        XFree(prop);
        return;
    }

    char *cleaned = (char *)malloc(nitems + 2);
    if (cleaned) {
        size_t out_len = 0;
        const char *p = src;
        while (*p) {
            const char *nl = strchr(p, '\n');
            size_t len = nl ? (size_t)(nl - p + 1) : strlen(p);
            int is_fp_geom = 0;
            for (size_t i = 0; i + 10 <= len; i++) {
                if (strncmp(p + i, "FrontPanel*geometry", 19) == 0 ||
                    strncmp(p + i, "FrontPanel.geometry", 19) == 0 ||
                    strncmp(p + i, "FrontPanel*x:", 13) == 0 ||
                    strncmp(p + i, "FrontPanel.x:", 13) == 0 ||
                    strncmp(p + i, "FrontPanel*y:", 13) == 0 ||
                    strncmp(p + i, "FrontPanel.y:", 13) == 0) {
                    is_fp_geom = 1;
                    break;
                }
            }
            if (!is_fp_geom) {
                memcpy(cleaned + out_len, p, len);
                out_len += len;
            }
            p += len;
        }
        cleaned[out_len] = '\0';
        XChangeProperty(dpy, root, XA_RESOURCE_MANAGER, XA_STRING, 8, PropModeReplace,
                        (const unsigned char *)cleaned, (int)out_len);
        XFlush(dpy);
        free(cleaned);
    }
    XFree(prop);
}

static void center_front_panel_bottom(Display *dpy, int scr) {
    Window root = RootWindow(dpy, scr);
    strip_frontpanel_geometry_resource(dpy, root);

    XWindowAttributes rwa;
    g_xerr = 0;
    if (!XGetWindowAttributes(dpy, root, &rwa) || g_xerr || rwa.width < 100 || rwa.height < 100) return;

    Window frame_w = None, client_w = None;
    if (!find_front_panel_windows(dpy, &frame_w, &client_w, NULL, NULL) || frame_w == None) return;

    XWindowAttributes fwa;
    g_xerr = 0;
    if (!XGetWindowAttributes(dpy, frame_w, &fwa) || g_xerr || fwa.width < 80) return;

    int target_x = (rwa.width - fwa.width) / 2;
    int target_y = rwa.height - fwa.height;
    if (abs(fwa.x - target_x) <= 1 && abs(fwa.y - target_y) <= 1) return;

    /* Move the top-level dtwm frame window directly on root so inner FrontPanel
     * wrapper/client offsets (+4+4 and +0+0) remain completely intact! */
    XMoveWindow(dpy, frame_w, target_x, target_y);
    if (client_w != None && client_w != frame_w) {
        /* Notify Motif shell of new root coordinates so popup subpanels align */
        XWindowAttributes cwa;
        Window child_ret = None;
        int rx = 0, ry = 0;
        if (XGetWindowAttributes(dpy, client_w, &cwa) &&
            XTranslateCoordinates(dpy, client_w, root, 0, 0, &rx, &ry, &child_ret)) {
            XConfigureEvent ce;
            memset(&ce, 0, sizeof(ce));
            ce.type = ConfigureNotify;
            ce.display = dpy;
            ce.event = client_w;
            ce.window = client_w;
            ce.x = rx;
            ce.y = ry;
            ce.width = cwa.width;
            ce.height = cwa.height;
            ce.border_width = cwa.border_width;
            ce.above = None;
            ce.override_redirect = False;
            XSendEvent(dpy, client_w, False, StructureNotifyMask, (XEvent *)&ce);
        }
    }
    XSync(dpy, False);
}

static int find_front_panel_any_state(Display *dpy, Window *out_frame, Window *out_client) {
    int scr = DefaultScreen(dpy);
    Window root = RootWindow(dpy, scr);
    Window rr, pr, *tops = NULL;
    unsigned int ntops = 0;
    if (!XQueryTree(dpy, root, &rr, &pr, &tops, &ntops) || !tops) return 0;

    for (unsigned int i = 0; i < ntops; i++) {
        Window found_client = None;
        XClassHint ch = {NULL, NULL};
        if (XGetClassHint(dpy, tops[i], &ch)) {
            if (ch.res_name && strcmp(ch.res_name, "FrontPanel") == 0) found_client = tops[i];
            if (ch.res_name) XFree(ch.res_name);
            if (ch.res_class) XFree(ch.res_class);
        }
        if (found_client == None) {
            Window sr, sp, *kids = NULL;
            unsigned int nk = 0;
            if (XQueryTree(dpy, tops[i], &sr, &sp, &kids, &nk) && kids) {
                for (unsigned int k = 0; k < nk && found_client == None; k++) {
                    XClassHint kch = {NULL, NULL};
                    if (XGetClassHint(dpy, kids[k], &kch)) {
                        if (kch.res_name && strcmp(kch.res_name, "FrontPanel") == 0) found_client = kids[k];
                        if (kch.res_name) XFree(kch.res_name);
                        if (kch.res_class) XFree(kch.res_class);
                    }
                    if (found_client == None) {
                        Window sr2, sp2, *kids2 = NULL;
                        unsigned int nk2 = 0;
                        if (XQueryTree(dpy, kids[k], &sr2, &sp2, &kids2, &nk2) && kids2) {
                            for (unsigned int m = 0; m < nk2 && found_client == None; m++) {
                                XClassHint mch = {NULL, NULL};
                                if (XGetClassHint(dpy, kids2[m], &mch)) {
                                    if (mch.res_name && strcmp(mch.res_name, "FrontPanel") == 0) found_client = kids2[m];
                                    if (mch.res_name) XFree(mch.res_name);
                                    if (mch.res_class) XFree(mch.res_class);
                                }
                            }
                            XFree(kids2);
                        }
                    }
                }
                XFree(kids);
            }
        }
        if (found_client != None) {
            if (out_frame)  *out_frame  = tops[i];
            if (out_client) *out_client = found_client;
            XFree(tops);
            return 1;
        }
    }
    XFree(tops);
    return 0;
}

/* Deiconify (if minimized) and raise CDE Front Panel above ALL windows on root */
static void raise_front_panel_foreground(Display *dpy, int scr) {
    Window root = RootWindow(dpy, scr);
    Window frame_w = None, client_w = None;
    if (!find_front_panel_any_state(dpy, &frame_w, &client_w) || frame_w == None) return;

    if (client_w != None) {
        XMapWindow(dpy, client_w);
        XRaiseWindow(dpy, client_w);
    }
    XMapRaised(dpy, frame_w);

    /* Bypass SubstructureRedirectMask briefly so Xorg stacks frame_w above fullscreen/above windows */
    XWindowAttributes wa;
    g_xerr = 0;
    Bool orig_or = (XGetWindowAttributes(dpy, frame_w, &wa) && !g_xerr) ? wa.override_redirect : False;
    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.override_redirect = True;
    XChangeWindowAttributes(dpy, frame_w, CWOverrideRedirect, &swa);
    XRaiseWindow(dpy, frame_w);
    if (!orig_or) {
        swa.override_redirect = False;
        XChangeWindowAttributes(dpy, frame_w, CWOverrideRedirect, &swa);
    }

    /* Also keep any currently-open CDE Subpanel stacked directly above FrontPanel */
    Window rr, pr, *tops = NULL;
    unsigned int ntops = 0;
    if (XQueryTree(dpy, root, &rr, &pr, &tops, &ntops) && tops) {
        for (unsigned int i = 0; i < ntops; i++) {
            if (tops[i] == frame_w) continue;
            XWindowAttributes twa;
            g_xerr = 0;
            if (!XGetWindowAttributes(dpy, tops[i], &twa) || g_xerr || twa.map_state != IsViewable)
                continue;
            Window sr, sp, *kids = NULL;
            unsigned int nk = 0;
            int is_subpanel = 0;
            if (XQueryTree(dpy, tops[i], &sr, &sp, &kids, &nk) && kids) {
                for (unsigned int k = 0; k < nk && !is_subpanel; k++) {
                    XClassHint kch = {NULL, NULL};
                    if (XGetClassHint(dpy, kids[k], &kch)) {
                        if (kch.res_class && strcmp(kch.res_class, "Dtwm") == 0 &&
                            (!kch.res_name || strcmp(kch.res_name, "FrontPanel") != 0)) {
                            is_subpanel = 1;
                        }
                        if (kch.res_name) XFree(kch.res_name);
                        if (kch.res_class) XFree(kch.res_class);
                    }
                }
                XFree(kids);
            }
            if (is_subpanel) {
                Bool sp_or = twa.override_redirect;
                swa.override_redirect = True;
                XChangeWindowAttributes(dpy, tops[i], CWOverrideRedirect, &swa);
                XRaiseWindow(dpy, tops[i]);
                if (!sp_or) {
                    swa.override_redirect = False;
                    XChangeWindowAttributes(dpy, tops[i], CWOverrideRedirect, &swa);
                }
            }
        }
        XFree(tops);
    }

    center_front_panel_bottom(dpy, scr);
    XSync(dpy, False);
}

static void launch_helper_async(const char *bin_name) {
    const char *home = getenv("HOME");
    if (!home) home = "/tmp";
    char path[512];
    snprintf(path, sizeof(path), "%s/.local/bin/%s", home, bin_name);

    pid_t pid = fork();
    if (pid == 0) {
        if (fork() == 0) {
            setsid();
            execl(path, path, NULL);
            _exit(127);
        }
        _exit(0);
    } else if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
    }
}

static int is_keycode_down(Display *dpy, KeyCode kc) {
    if (!kc) return 0;
    char keys[32];
    memset(keys, 0, sizeof(keys));
    XQueryKeymap(dpy, keys);
    return (keys[kc >> 3] & (1 << (kc & 7))) ? 1 : 0;
}

static void grab_global_hotkeys(Display *dpy, Window root) {
    unsigned int lock_mods[] = { 0, LockMask, Mod2Mask, LockMask | Mod2Mask };
    KeySym super_syms[] = { XK_Super_L, XK_Super_R };
    for (size_t s = 0; s < sizeof(super_syms) / sizeof(super_syms[0]); s++) {
        KeyCode kc = XKeysymToKeycode(dpy, super_syms[s]);
        if (!kc) continue;
        for (size_t m = 0; m < sizeof(lock_mods) / sizeof(lock_mods[0]); m++) {
            XGrabKey(dpy, kc, lock_mods[m], root, True, GrabModeAsync, GrabModeAsync);
            XGrabKey(dpy, kc, lock_mods[m] | Mod4Mask, root, True, GrabModeAsync, GrabModeAsync);
        }
    }

    /* Fn + Windows on Toughbook CF-C2 emits XK_Menu (KEY_COMPOSE, keycode 135) or Fn(XF86WakeUp)+Super */
    KeyCode kc_menu = XKeysymToKeycode(dpy, XK_Menu);
    if (kc_menu) {
        for (size_t m = 0; m < sizeof(lock_mods) / sizeof(lock_mods[0]); m++) {
            XGrabKey(dpy, kc_menu, lock_mods[m], root, True, GrabModeAsync, GrabModeAsync);
            XGrabKey(dpy, kc_menu, lock_mods[m] | Mod4Mask, root, True, GrabModeAsync, GrabModeAsync);
        }
    }
    KeyCode kc_fn = XKeysymToKeycode(dpy, 0x1008FF2B); /* XF86XK_WakeUp */
    if (kc_fn) {
        for (size_t m = 0; m < sizeof(lock_mods) / sizeof(lock_mods[0]); m++) {
            XGrabKey(dpy, kc_fn, Mod4Mask | lock_mods[m], root, True, GrabModeAsync, GrabModeAsync);
        }
    }

    KeySym del_syms[] = { XK_Delete, XK_KP_Delete };
    for (size_t s = 0; s < sizeof(del_syms) / sizeof(del_syms[0]); s++) {
        KeyCode kc = XKeysymToKeycode(dpy, del_syms[s]);
        if (!kc) continue;
        for (size_t m = 0; m < sizeof(lock_mods) / sizeof(lock_mods[0]); m++) {
            XGrabKey(dpy, kc, ControlMask | Mod1Mask | lock_mods[m],
                     root, True, GrabModeAsync, GrabModeAsync);
        }
    }

    /* Toughbook CF-C2 physical A1 screen bezel button (KEY_PROG1 / X11 keycode 156 / XF86XK_Launch1) */
    KeyCode kc_a1 = XKeysymToKeycode(dpy, 0x1008FF41); /* XF86XK_Launch1 */
    if (!kc_a1) kc_a1 = 156;
    for (size_t m = 0; m < sizeof(lock_mods) / sizeof(lock_mods[0]); m++) {
        XGrabKey(dpy, kc_a1, lock_mods[m], root, True, GrabModeAsync, GrabModeAsync);
    }
    XFlush(dpy);
}

static void measure_switch_buttons(Display *dpy, Colormap cmap, Window switch_rc,
                                   int fwa_h, int rwa_w, int rwa_h, int rwa_y,
                                   unsigned long *io_bg, unsigned long *io_top,
                                   unsigned long *io_bot, unsigned long *io_sel,
                                   int *out_btn_top, int *out_btn_h,
                                   int *out_left, int *out_right,
                                   int *out_one_end, int *out_two_start,
                                   int *out_measured) {
    int btn_top = (rwa_h - 31) / 2;
    if (btn_top < 0) btn_top = 0;
    int btn_h = 31;
    int x_left = 4;
    int x_right = rwa_w - 5;
    int span = x_right - x_left + 1;
    /* Motif XmRowColumn default spacing between [One] and [Two] is 4px */
    int one_end = x_left + (span - 4) / 2 - 1;
    int two_start = one_end + 5;
    int measured = 0;

    int y_min = (rwa_y < 0) ? (-rwa_y + 1) : 2;
    int y_max = (rwa_y + rwa_h > fwa_h) ? (fwa_h - rwa_y - 1) : (rwa_h - 2);
    if (y_min < 1) y_min = 1;
    if (y_max > rwa_h - 2) y_max = rwa_h - 2;

    g_xerr = 0;
    XImage *simg = (y_max > y_min + 16)
        ? XGetImage(dpy, switch_rc, 0, 0, (unsigned)rwa_w, (unsigned)rwa_h, AllPlanes, ZPixmap)
        : NULL;
    if (simg && !g_xerr) {
        int sample_y = y_min;
        unsigned long rc_bg = XGetPixel(simg, 1, sample_y);
        if (is_valid_panel_color(dpy, cmap, rc_bg)) {
            int scr = DefaultScreen(dpy);
            *io_bg = rc_bg;
            compute_motif_bevel_colors(dpy, scr, cmap, *io_bg, io_top, io_bot, io_sel);

            int probe_x = rwa_w / 4;
            int first_y = -1, last_y = -1;
            for (int y = y_min; y < y_max; y++) {
                if (XGetPixel(simg, probe_x, y) != rc_bg) {
                    if (first_y < 0) first_y = y;
                    last_y = y;
                } else if (first_y >= 0 && last_y >= first_y + 18 &&
                           y + 1 < y_max && XGetPixel(simg, probe_x, y + 1) == rc_bg) {
                    break;
                }
            }
            if (first_y >= 0 && last_y >= first_y + 21 && (last_y - first_y + 1) <= 38) {
                btn_top = first_y;
                btn_h = last_y - first_y + 1;
                int mid_y = (first_y + last_y) / 2;
                for (int x = 1; x < rwa_w / 2; x++) {
                    if (XGetPixel(simg, x, mid_y) != rc_bg) { x_left = x; break; }
                }
                for (int x = rwa_w - 2; x > rwa_w / 2; x--) {
                    if (XGetPixel(simg, x, mid_y) != rc_bg) { x_right = x; break; }
                }

                /* Scan the central gap between [One] and [Two] along top bevel line */
                int bev_y = first_y + 1;
                int mid_x = (x_left + x_right) / 2;
                int gap_l = -1, gap_r = -1;
                for (int dx = 0; dx < 24; dx++) {
                    int tx1 = mid_x - dx;
                    int tx2 = mid_x + dx;
                    if (tx1 > x_left + 20 && XGetPixel(simg, tx1, bev_y) == rc_bg &&
                        XGetPixel(simg, tx1, mid_y) == rc_bg) {
                        gap_l = gap_r = tx1;
                        break;
                    }
                    if (tx2 < x_right - 20 && XGetPixel(simg, tx2, bev_y) == rc_bg &&
                        XGetPixel(simg, tx2, mid_y) == rc_bg) {
                        gap_l = gap_r = tx2;
                        break;
                    }
                }
                if (gap_l > 0) {
                    while (gap_l > x_left + 16 &&
                           XGetPixel(simg, gap_l - 1, bev_y) == rc_bg &&
                           XGetPixel(simg, gap_l - 1, mid_y) == rc_bg) {
                        gap_l--;
                    }
                    while (gap_r < x_right - 16 &&
                           XGetPixel(simg, gap_r + 1, bev_y) == rc_bg &&
                           XGetPixel(simg, gap_r + 1, mid_y) == rc_bg) {
                        gap_r++;
                    }
                    one_end = gap_l - 1;
                    two_start = gap_r + 1;
                } else {
                    int spn = x_right - x_left + 1;
                    one_end = x_left + (spn - 4) / 2 - 1;
                    two_start = one_end + 5;
                }
                measured = 1;
            }
        }
        XDestroyImage(simg);
    }

    *out_btn_top = btn_top;
    *out_btn_h = btn_h;
    *out_left = x_left;
    *out_right = x_right;
    *out_one_end = one_end;
    *out_two_start = two_start;
    if (out_measured) *out_measured = measured;
}

static void try_sync_unobscured_switch_color(Display *dpy, int scr, Colormap cmap,
                                             Window switch_form, Window tray_win,
                                             int fwa_w, int tray_x, int tray_y, int tray_h,
                                             unsigned long *io_bg, unsigned long *io_top,
                                             unsigned long *io_bot, unsigned long *io_sel,
                                             int *out_changed) {
    if (switch_form == None || tray_win == None || tray_x < 6 || fwa_w < 40) return;

    int sy = tray_y + tray_h / 2;
    int sx1 = 3;
    int sx2 = tray_x - 3;
    int sx3 = fwa_w - 4;

    g_xerr = 0;
    XImage *i1 = XGetImage(dpy, switch_form, sx1, sy, 1, 1, AllPlanes, ZPixmap);
    XImage *i2 = XGetImage(dpy, switch_form, sx2, sy, 1, 1, AllPlanes, ZPixmap);
    XImage *i3 = XGetImage(dpy, switch_form, sx3, sy, 1, 1, AllPlanes, ZPixmap);

    if (i1 && i2 && i3 && !g_xerr) {
        unsigned long p1 = XGetPixel(i1, 0, 0);
        unsigned long p2 = XGetPixel(i2, 0, 0);
        unsigned long p3 = XGetPixel(i3, 0, 0);
        if (p1 == p2 && p2 == p3 && p1 != *io_bg && is_valid_panel_color(dpy, cmap, p1)) {
            *io_bg = p1;
            compute_motif_bevel_colors(dpy, scr, cmap, p1, io_top, io_bot, io_sel);
            XSetWindowBackground(dpy, tray_win, *io_bg);
            if (out_changed) *out_changed = 1;
        }
    }
    if (i1) XDestroyImage(i1);
    if (i2) XDestroyImage(i2);
    if (i3) XDestroyImage(i3);
}

static void draw_bevel_box(Display *dpy, Drawable d, GC gc,
                           int x, int y, int w, int h,
                           unsigned long fill, unsigned long top_sh, unsigned long bot_sh, int sunken) {
    unsigned long tl = sunken ? bot_sh : top_sh;
    unsigned long br = sunken ? top_sh : bot_sh;

    XSetForeground(dpy, gc, fill);
    XFillRectangle(dpy, d, gc, x, y, (unsigned)w, (unsigned)h);

    XSetLineAttributes(dpy, gc, 1, LineSolid, CapButt, JoinMiter);
    XSetForeground(dpy, gc, tl);
    XDrawLine(dpy, d, gc, x, y, x + w - 1, y);
    XDrawLine(dpy, d, gc, x, y, x, y + h - 1);
    XDrawLine(dpy, d, gc, x + 1, y + 1, x + w - 2, y + 1);
    XDrawLine(dpy, d, gc, x + 1, y + 1, x + 1, y + h - 2);

    XSetForeground(dpy, gc, br);
    XDrawLine(dpy, d, gc, x, y + h - 1, x + w - 1, y + h - 1);
    XDrawLine(dpy, d, gc, x + w - 1, y, x + w - 1, y + h - 1);
    XDrawLine(dpy, d, gc, x + 1, y + h - 2, x + w - 2, y + h - 2);
    XDrawLine(dpy, d, gc, x + w - 2, y + 1, x + w - 2, y + h - 2);
}

static void draw_wifi_glyph(Display *dpy, Drawable d, GC gc, int bx, int by, int bw, int bh,
                            int wifi_on, int sig_pct,
                            unsigned long fg_dark, unsigned long col_ok, unsigned long col_off, unsigned long col_dim) {
    int cx = bx + bw / 2;
    int cy = by + (bh + 13) / 2;

    if (!wifi_on) {
        XSetForeground(dpy, gc, col_dim);
        for (int i = 0; i < 4; i++) {
            int sx = cx - 8 + i * 4;
            int sh = 4 + i * 3;
            XFillRectangle(dpy, d, gc, sx, cy - sh, 3, (unsigned)sh);
        }
        XSetLineAttributes(dpy, gc, 2, LineSolid, CapRound, JoinRound);
        XSetForeground(dpy, gc, col_off);
        XDrawLine(dpy, d, gc, cx - 7, by + bh / 2 - 6, cx + 7, by + bh / 2 + 6);
        XSetLineAttributes(dpy, gc, 1, LineSolid, CapButt, JoinMiter);
        return;
    }

    int bars = (sig_pct <= 5) ? 0 : (sig_pct < 35) ? 1 : (sig_pct < 60) ? 2 : (sig_pct < 82) ? 3 : 4;
    for (int i = 0; i < 4; i++) {
        int sx = cx - 8 + i * 4;
        int sh = 4 + i * 3;
        XSetForeground(dpy, gc, (i < bars) ? col_ok : col_dim);
        XFillRectangle(dpy, d, gc, sx, cy - sh + 1, 3, (unsigned)sh);
        XSetForeground(dpy, gc, fg_dark);
        XDrawPoint(dpy, d, gc, sx, cy - sh);
    }
}

static void draw_bt_glyph(Display *dpy, Drawable d, GC gc, int bx, int by, int bw, int bh,
                          int bt_on, int bt_conn,
                          unsigned long col_bt, unsigned long col_ok, unsigned long col_dim) {
    int cx = bx + bw / 2;
    int gh = (bh > 26) ? 16 : (bh - 8);
    if (gh < 10) gh = 10;
    int top = by + (bh - gh) / 2;
    int bot = top + gh;
    int mid = (top + bot) / 2;

    XSetLineAttributes(dpy, gc, 1, LineSolid, CapRound, JoinRound);
    XSetForeground(dpy, gc, bt_on ? col_bt : col_dim);
    XDrawLine(dpy, d, gc, cx, top, cx, bot);
    XDrawLine(dpy, d, gc, cx + 1, top, cx + 1, bot);
    XDrawLine(dpy, d, gc, cx, top, cx + 5, (top + mid) / 2);
    XDrawLine(dpy, d, gc, cx + 5, (top + mid) / 2, cx - 4, mid + 3);
    XDrawLine(dpy, d, gc, cx, bot, cx + 5, (mid + bot) / 2);
    XDrawLine(dpy, d, gc, cx + 5, (mid + bot) / 2, cx - 4, mid - 3);

    if (bt_conn) {
        XSetForeground(dpy, gc, col_ok);
        XFillRectangle(dpy, d, gc, bx + bw - 6, by + 4, 3, 3);
    }
}

static void draw_vol_glyph(Display *dpy, Drawable d, GC gc, int bx, int by, int bw, int bh,
                           int muted, int vol_pct,
                           unsigned long fg_dark, unsigned long col_ok, unsigned long col_off) {
    int cy = by + bh / 2;
    int sx = bx + (bw - 18) / 2;
    if (sx < bx + 4) sx = bx + 4;

    XSetForeground(dpy, gc, fg_dark);
    XFillRectangle(dpy, d, gc, sx, cy - 2, 3, 5);
    XPoint cone[4] = {
        {(short)(sx + 2), (short)(cy - 2)},
        {(short)(sx + 7), (short)(cy - 6)},
        {(short)(sx + 7), (short)(cy + 6)},
        {(short)(sx + 2), (short)(cy + 2)}
    };
    XFillPolygon(dpy, d, gc, cone, 4, Convex, CoordModeOrigin);

    if (muted || vol_pct <= 0) {
        XSetLineAttributes(dpy, gc, 2, LineSolid, CapRound, JoinRound);
        XSetForeground(dpy, gc, col_off);
        XDrawLine(dpy, d, gc, sx + 10, cy - 4, sx + 16, cy + 4);
        XDrawLine(dpy, d, gc, sx + 16, cy - 4, sx + 10, cy + 4);
        XSetLineAttributes(dpy, gc, 1, LineSolid, CapButt, JoinMiter);
    } else {
        XSetForeground(dpy, gc, col_ok);
        if (vol_pct > 5)  XDrawArc(dpy, d, gc, sx + 6, cy - 4, 6, 8, -55 * 64, 110 * 64);
        if (vol_pct > 40) XDrawArc(dpy, d, gc, sx + 8, cy - 6, 8, 12, -55 * 64, 110 * 64);
        if (vol_pct > 75) XDrawArc(dpy, d, gc, sx + 10, cy - 8, 10, 16, -55 * 64, 110 * 64);
    }
}

/* Crisp 4x7 pixel bitmap font for 0-9 and '%' inside compact CDE tray button */
static const unsigned char MINI_FONT_4X7[11][7] = {
    {0x6, 0x9, 0x9, 0x9, 0x9, 0x9, 0x6}, /* 0 */
    {0x2, 0x6, 0x2, 0x2, 0x2, 0x2, 0x7}, /* 1 */
    {0x6, 0x9, 0x1, 0x2, 0x4, 0x8, 0xF}, /* 2 */
    {0xE, 0x1, 0x1, 0x6, 0x1, 0x1, 0xE}, /* 3 */
    {0x2, 0x6, 0xA, 0xA, 0xF, 0x2, 0x2}, /* 4 */
    {0xF, 0x8, 0xE, 0x1, 0x1, 0x9, 0x6}, /* 5 */
    {0x6, 0x8, 0xE, 0x9, 0x9, 0x9, 0x6}, /* 6 */
    {0xF, 0x1, 0x2, 0x2, 0x4, 0x4, 0x4}, /* 7 */
    {0x6, 0x9, 0x9, 0x6, 0x9, 0x9, 0x6}, /* 8 */
    {0x6, 0x9, 0x9, 0x7, 0x1, 0x1, 0x6}, /* 9 */
    {0x9, 0x9, 0x2, 0x4, 0x9, 0x9, 0x0}  /* % (5x7-ish compact) */
};

static void draw_mini_str_4x7(Display *dpy, Drawable d, GC gc, int cx, int y, const char *s) {
    int len = (int)strlen(s);
    int total_w = len * 5 - 1;
    int x = cx - total_w / 2;
    for (int i = 0; i < len; i++) {
        int gi = -1;
        if (s[i] >= '0' && s[i] <= '9') gi = s[i] - '0';
        else if (s[i] == '%') gi = 10;
        if (gi >= 0) {
            for (int r = 0; r < 7; r++) {
                unsigned char row = MINI_FONT_4X7[gi][r];
                for (int c = 0; c < 4; c++) {
                    if (row & (1 << (3 - c))) {
                        XDrawPoint(dpy, d, gc, x + c, y + r);
                    }
                }
            }
        }
        x += 5;
    }
}

static void read_battery_status(int *out_pct, int *out_ac) {
    int pct = -1;
    int ac = 0;
    FILE *af = fopen("/sys/class/power_supply/AC/online", "r");
    if (!af) af = fopen("/sys/class/power_supply/ADP1/online", "r");
    if (af) {
        if (fscanf(af, "%d", &ac) != 1) ac = 0;
        fclose(af);
    }

    DIR *dir = opendir("/sys/class/power_supply");
    if (dir) {
        struct dirent *ent;
        int sum_pct = 0, cnt = 0;
        while ((ent = readdir(dir)) != NULL) {
            if (strncmp(ent->d_name, "BAT", 3) != 0) continue;
            char pbuf[320];
            snprintf(pbuf, sizeof(pbuf), "/sys/class/power_supply/%s/capacity", ent->d_name);
            FILE *cf = fopen(pbuf, "r");
            if (cf) {
                int v = -1;
                if (fscanf(cf, "%d", &v) == 1 && v >= 0 && v <= 150) {
                    if (v > 100) v = 100;
                    sum_pct += v;
                    cnt++;
                }
                fclose(cf);
            }
            if (!ac) {
                snprintf(pbuf, sizeof(pbuf), "/sys/class/power_supply/%s/status", ent->d_name);
                FILE *sf = fopen(pbuf, "r");
                if (sf) {
                    char sline[64] = "";
                    if (fgets(sline, sizeof(sline), sf) && strncmp(sline, "Charging", 8) == 0) {
                        ac = 1;
                    }
                    fclose(sf);
                }
            }
        }
        closedir(dir);
        if (cnt > 0) pct = sum_pct / cnt;
    }
    if (pct < 0) pct = 100;
    *out_pct = pct;
    *out_ac  = ac;
}

static void draw_bat_glyph(Display *dpy, Drawable d, GC gc, int bx, int by, int bw, int bh,
                           int bat_pct, int ac_on,
                           unsigned long fg_dark, unsigned long col_ok,
                           unsigned long col_warn, unsigned long col_off, unsigned long col_bolt) {
    int cx = bx + bw / 2;
    /* Upper battery icon body (width 20 + 2px nub, height 9) */
    int body_w = 20;
    int body_h = (bh >= 29) ? 9 : 8;
    int body_x = cx - (body_w + 2) / 2;
    int body_y = by + 4;

    XSetLineAttributes(dpy, gc, 1, LineSolid, CapButt, JoinMiter);
    XSetForeground(dpy, gc, fg_dark);
    XDrawRectangle(dpy, d, gc, body_x, body_y, (unsigned)(body_w - 1), (unsigned)(body_h - 1));
    /* Positive terminal cap on right */
    XFillRectangle(dpy, d, gc, body_x + body_w, body_y + 2, 2, (unsigned)(body_h - 4));

    int inner_max = body_w - 4;
    int fill_w = (bat_pct * inner_max + 50) / 100;
    if (bat_pct > 0 && fill_w < 1) fill_w = 1;
    if (fill_w > inner_max) fill_w = inner_max;

    unsigned long bar_col = (bat_pct <= 15) ? col_off : (bat_pct <= 30) ? col_warn : col_ok;
    if (fill_w > 0) {
        XSetForeground(dpy, gc, bar_col);
        XFillRectangle(dpy, d, gc, body_x + 2, body_y + 2, (unsigned)fill_w, (unsigned)(body_h - 4));
    }

    /* Small AC / charging lightning marker on right of battery if plugged in */
    if (ac_on) {
        XSetForeground(dpy, gc, col_bolt);
        int lx = body_x + body_w / 2;
        int ly = body_y + 1;
        XDrawLine(dpy, d, gc, lx + 1, ly, lx - 1, ly + 3);
        XDrawLine(dpy, d, gc, lx - 1, ly + 3, lx + 2, ly + 3);
        XDrawLine(dpy, d, gc, lx + 2, ly + 3, lx, ly + 6);
    }

    /* Crisp percentage readout directly underneath battery cell */
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%d%%", bat_pct);
    int ty = body_y + body_h + ((bh >= 30) ? 3 : 2);
    XSetForeground(dpy, gc, fg_dark);
    draw_mini_str_4x7(dpy, d, gc, cx, ty, pstr);
}

int main(int argc, char **argv) {
    int center_only = 0;
    int raise_panel = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--daemon") == 0) {
            pid_t p = fork();
            if (p < 0) return 1;
            if (p > 0) return 0;
            setsid();
        } else if (strcmp(argv[i], "--center-only") == 0) {
            center_only = 1;
        } else if (strcmp(argv[i], "--raise-panel") == 0) {
            raise_panel = 1;
        }
    }

    if (center_only || raise_panel) {
        XSetErrorHandler(ignore_xerr);
        Display *cdpy = XOpenDisplay(NULL);
        if (!cdpy) return 1;
        if (raise_panel) {
            raise_front_panel_foreground(cdpy, DefaultScreen(cdpy));
        } else {
            center_front_panel_bottom(cdpy, DefaultScreen(cdpy));
        }
        XCloseDisplay(cdpy);
        return 0;
    }

    const char *disp_env = getenv("DISPLAY");
    char disp_tag[32] = "0";
    if (disp_env && disp_env[0]) {
        size_t j = 0;
        for (size_t i = 0; disp_env[i] && j + 1 < sizeof(disp_tag); i++) {
            if (isalnum((unsigned char)disp_env[i])) disp_tag[j++] = disp_env[i];
        }
        disp_tag[j] = '\0';
    }
    char pidfile[128];
    snprintf(pidfile, sizeof(pidfile), "/tmp/cde-panel-tray-%u-%s.pid", (unsigned)getuid(), disp_tag);
    FILE *pf = fopen(pidfile, "r");
    if (pf) {
        int opid = 0;
        if (fscanf(pf, "%d", &opid) == 1 && opid > 1 && opid != (int)getpid() && kill(opid, 0) == 0) {
            fclose(pf);
            return 0;
        }
        fclose(pf);
    }
    pf = fopen(pidfile, "w");
    if (pf) { fprintf(pf, "%d\n", (int)getpid()); fclose(pf); }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    XSetErrorHandler(ignore_xerr);

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) return 1;
    int scr = DefaultScreen(dpy);
    Window root = RootWindow(dpy, scr);
    Colormap cmap = DefaultColormap(dpy, scr);
    unsigned long blk = BlackPixel(dpy, scr);
    unsigned long wht = WhitePixel(dpy, scr);

    XSelectInput(dpy, root, PropertyChangeMask | StructureNotifyMask | KeyPressMask);
    grab_global_hotkeys(dpy, root);

    unsigned long col_crt   = blk, col_grid = blk, col_cpu = wht, col_mem = wht;
    unsigned long col_ok    = wht, col_bt   = wht, col_off = wht, col_dim = blk, col_ink = blk;
    unsigned long col_warn  = wht, col_bolt = wht;
    {
        XColor c, ex;
        if (XAllocNamedColor(dpy, cmap, "#12161F", &c, &ex)) col_crt  = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#232B3A", &c, &ex)) col_grid = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#4FD1C5", &c, &ex)) col_cpu  = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#F6AD55", &c, &ex)) col_mem  = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#1B7A58", &c, &ex)) col_ok   = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#1E4E8C", &c, &ex)) col_bt   = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#B83232", &c, &ex)) col_off  = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#6E7382", &c, &ex)) col_dim  = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#1A1D24", &c, &ex)) col_ink  = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#C06C14", &c, &ex)) col_warn = c.pixel;
        if (XAllocNamedColor(dpy, cmap, "#FFE66D", &c, &ex)) col_bolt = c.pixel;
    }

    Window switch_form = None, switch_rc = None;
    Window tray_win = None;
    Pixmap backbuf = None;
    GC gc = NULL;

    int fwa_width = 341, fwa_height = 75;
    int rwa_width = 274, rwa_height = 73, rwa_y = -17;
    int tray_x = 38, tray_y = 40;
    int tray_w = 266, tray_h = 31;
    int one_w = 131, two_rel_x = 135, two_w = 131;
    int geom_measured_live = 0;
    unsigned long cde_bg = wht, cde_top = wht, cde_bot = blk, cde_sel = wht;
    resolve_cde_panel_colors(dpy, scr, cmap, &cde_bg, &cde_top, &cde_bot, &cde_sel);

    double cpu_hist[PERF_SAMPLES] = {0};
    double mem_hist[PERF_SAMPLES] = {0};
    unsigned long long prev_idle = 0, prev_tot = 0;
    int have_cpu = 0;

    int wifi_on = 1, wifi_sig = 75;
    int bt_on = 0, bt_conn = 0;
    int vol_muted = 0, vol_pct = 70;
    int bat_pct = 100, bat_ac = 1;
    int pressed_btn = -1;
    read_battery_status(&bat_pct, &bat_ac);

    long last_fast_ms = 0;
    long last_slow_ms = 0;
    long recheck_center_at_ms = 0;

    /* XInput2 non-intrusive raw key tracking for Fn + Spacebar -> dtPad */
    int xi_opcode = setup_xi2_raw_keys(dpy, root);
    int xi_fn_down = 0;
    int xi_space_down = 0;
    long last_fn_press_ms = -99999L;
    long last_fn_rel_ms = -99999L;
    long last_space_press_ms = -99999L;
    long last_dtpad_launch_ms = -99999L;

    while (g_running) {
        /* 1. Ensure we are docked inside the live CDE Front Panel Switch box */
        int docked_ok = 0;
        if (switch_form != None && tray_win != None) {
            XWindowAttributes wa;
            g_xerr = 0;
            if (XGetWindowAttributes(dpy, switch_form, &wa) && !g_xerr && wa.map_state == IsViewable) {
                docked_ok = 1;
            }
        }

        if (!docked_ok) {
            if (tray_win != None) {
                XDestroyWindow(dpy, tray_win);
                tray_win = None;
            }
            if (backbuf != None) {
                XFreePixmap(dpy, backbuf);
                backbuf = None;
            }
            switch_form = switch_rc = None;

            if (!find_front_panel_windows(dpy, NULL, NULL, &switch_form, &switch_rc)) {
                struct timespec ts = {0, 350000000L};
                nanosleep(&ts, NULL);
                continue;
            }

            /* Always snap Front Panel to bottom-center right after dtwm starts/restarts */
            center_front_panel_bottom(dpy, scr);
            grab_global_hotkeys(dpy, root);
            {
                struct timeval ctv;
                gettimeofday(&ctv, NULL);
                recheck_center_at_ms = (long)ctv.tv_sec * 1000L + (long)(ctv.tv_usec / 1000) + 450L;
            }

            /* Resolve authentic CDE palette grey + Motif 3D bevels (never depends on unobscured window!) */
            resolve_cde_panel_colors(dpy, scr, cmap, &cde_bg, &cde_top, &cde_bot, &cde_sel);

            XWindowAttributes fwa, rwa;
            XGetWindowAttributes(dpy, switch_form, &fwa);
            XGetWindowAttributes(dpy, switch_rc, &rwa);
            fwa_width = fwa.width;
            fwa_height = fwa.height;
            rwa_width = rwa.width;
            rwa_height = rwa.height;

            int btn_top_in_rc = 21, btn_h = 31;
            int btn_x_left = 4, btn_x_right = rwa.width - 5;
            int btn_one_end = 134, btn_two_start = 139;
            measure_switch_buttons(dpy, cmap, switch_rc,
                                   fwa.height, rwa.width, rwa.height, rwa.y,
                                   &cde_bg, &cde_top, &cde_bot, &cde_sel,
                                   &btn_top_in_rc, &btn_h,
                                   &btn_x_left, &btn_x_right,
                                   &btn_one_end, &btn_two_start,
                                   &geom_measured_live);

            int avail_for_tray = fwa.height - btn_h - 6;
            int actual_tray_h = btn_h;
            if (actual_tray_h > avail_for_tray) actual_tray_h = avail_for_tray;
            if (actual_tray_h < 22) actual_tray_h = 22;

            int gap = (fwa.height - btn_h - actual_tray_h) / 3;
            if (gap < 2) gap = 2;
            int desired_row1_y = gap;
            int rc_new_y = desired_row1_y - btn_top_in_rc;
            rwa_y = rc_new_y;
            XMoveWindow(dpy, switch_rc, rwa.x, rc_new_y);

            tray_x = rwa.x + btn_x_left;
            tray_y = desired_row1_y + btn_h + gap;
            if (tray_y + actual_tray_h > fwa.height - 2) {
                tray_y = fwa.height - actual_tray_h - 2;
            }
            tray_w = btn_x_right - btn_x_left + 1;
            tray_h = actual_tray_h;
            if (tray_w < 90) tray_w = rwa.width - 8;

            one_w = btn_one_end - btn_x_left + 1;
            two_rel_x = btn_two_start - btn_x_left;
            two_w = tray_w - two_rel_x;
            if (one_w < 40 || two_w < 40 || two_rel_x <= one_w) {
                one_w = (tray_w - 4) / 2;
                two_rel_x = tray_w - one_w;
                two_w = one_w;
            }

            XSetWindowAttributes swa;
            memset(&swa, 0, sizeof(swa));
            swa.background_pixel = cde_bg;
            swa.event_mask = ExposureMask | VisibilityChangeMask | ButtonPressMask | ButtonReleaseMask | StructureNotifyMask;

            tray_win = XCreateWindow(dpy, switch_form,
                                     tray_x, tray_y, (unsigned)tray_w, (unsigned)tray_h,
                                     0, CopyFromParent, InputOutput, CopyFromParent,
                                     CWBackPixel | CWEventMask, &swa);

            XClassHint ch;
            ch.res_name = (char *)"cdePanelTray";
            ch.res_class = (char *)"CdePanelTray";
            XSetClassHint(dpy, tray_win, &ch);

            XMapRaised(dpy, tray_win);
            backbuf = XCreatePixmap(dpy, tray_win, (unsigned)tray_w, (unsigned)tray_h, (unsigned)DefaultDepth(dpy, scr));
            if (!gc) gc = XCreateGC(dpy, tray_win, 0, NULL);
            XFlush(dpy);

            FILE *lf = fopen("/tmp/cde-panel-tray.log", "w");
            if (lf) {
                fprintf(lf, "Docked tray_win=0x%lx in switch_form=0x%lx (%dx%d), switch_rc=0x%lx (%dx%d -> y=%d), btn_top=%d btn_h=%d, tray=(%d,%d %dx%d), one_w=%d two=(%d,%d), live=%d, bg=0x%06lx\n",
                        (unsigned long)tray_win, (unsigned long)switch_form, fwa.width, fwa.height,
                        (unsigned long)switch_rc, rwa.width, rwa.height, rc_new_y,
                        btn_top_in_rc, btn_h,
                        tray_x, tray_y, tray_w, tray_h, one_w, two_rel_x, two_w, geom_measured_live, cde_bg);
                fclose(lf);
            }
        }

        /* 2. Compute tray button rectangles:
         *    - Span [Wi-Fi] [Bluetooth] [Volume] [Battery %] across the EXACT width
         *      of [One] (0 .. one_w)
         *    - Size & align [Perfmeter] to match [Two] pixel-for-pixel */
        int sp = 2;
        int avail_4 = one_w - 3 * sp;
        if (avail_4 < 64) avail_4 = 64;
        int btn_w = (avail_4 - 6) / 4;
        if (btn_w < 16) btn_w = avail_4 / 4;
        int w_bat = one_w - 3 * (btn_w + sp);
        if (w_bat < btn_w) w_bat = btn_w;
        int x_wifi = 0;
        int x_bt   = x_wifi + btn_w + sp;
        int x_vol  = x_bt   + btn_w + sp;
        int x_bat  = x_vol  + btn_w + sp;
        int x_perf = two_rel_x;
        int w_perf = two_w;
        if (w_perf < 36) w_perf = 36;

        /* 3. Process X11 input, visibility, and palette events */
        int need_redraw = 0;
        while (XPending(dpy)) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (ev.type == Expose) {
                need_redraw = 1;
            } else if (ev.type == KeyPress) {
                KeySym ks0 = XLookupKeysym(&ev.xkey, 0);
                KeySym ks1 = XLookupKeysym(&ev.xkey, 1);
                KeyCode kc_fn   = XKeysymToKeycode(dpy, 0x1008FF2B); /* XF86XK_WakeUp */
                KeyCode kc_supL = XKeysymToKeycode(dpy, XK_Super_L);
                KeyCode kc_supR = XKeysymToKeycode(dpy, XK_Super_R);

                if ((ks0 == XK_Menu || ks1 == XK_Menu) &&
                    (ev.xkey.state & (ControlMask | Mod1Mask | ShiftMask)) == 0) {
                    launch_helper_async("cde-restart-wm");
                } else if ((ks0 == 0x1008FF2B || ks1 == 0x1008FF2B) &&
                           ((ev.xkey.state & Mod4Mask) || is_keycode_down(dpy, kc_supL) || is_keycode_down(dpy, kc_supR))) {
                    launch_helper_async("cde-restart-wm");
                } else if ((ks0 == XK_Super_L || ks0 == XK_Super_R || ks1 == XK_Super_L || ks1 == XK_Super_R) &&
                           (ev.xkey.state & (ControlMask | Mod1Mask | ShiftMask)) == 0) {
                    if (is_keycode_down(dpy, kc_fn)) {
                        launch_helper_async("cde-restart-wm");
                    } else {
                        raise_front_panel_foreground(dpy, scr);
                    }
                } else if ((ks0 == XK_Delete || ks0 == XK_KP_Delete || ks1 == XK_Delete || ks1 == XK_KP_Delete) &&
                           (ev.xkey.state & ControlMask) && (ev.xkey.state & Mod1Mask)) {
                    launch_helper_async("dtTask");
                } else if (ks0 == 0x1008FF41 || ks1 == 0x1008FF41 || ev.xkey.keycode == 156) {
                    launch_helper_async("dtPad");
                }
            } else if (ev.type == GenericEvent && xi_opcode >= 0 && ev.xcookie.extension == xi_opcode) {
                if (XGetEventData(dpy, &ev.xcookie)) {
                    if (ev.xcookie.evtype == XI_RawKeyPress || ev.xcookie.evtype == XI_RawKeyRelease) {
                        TrayXIRawEvent *raw = (TrayXIRawEvent *)ev.xcookie.data;
                        int rkc = raw->detail;
                        int is_press = (ev.xcookie.evtype == XI_RawKeyPress);
                        struct timeval ktv;
                        gettimeofday(&ktv, NULL);
                        long kms = (long)ktv.tv_sec * 1000L + (long)(ktv.tv_usec / 1000);

                        KeyCode kc_fn_xi = XKeysymToKeycode(dpy, 0x1008FF2B); /* XF86XK_WakeUp (Fn) */
                        if (!kc_fn_xi) kc_fn_xi = 151;
                        KeyCode kc_sp_xi = XKeysymToKeycode(dpy, XK_space);
                        if (!kc_sp_xi) kc_sp_xi = 65;

                        if (rkc == (int)kc_fn_xi) {
                            if (is_press) {
                                xi_fn_down = 1;
                                last_fn_press_ms = kms;
                                if ((xi_space_down || (kms - last_space_press_ms <= 350L)) &&
                                    (kms - last_dtpad_launch_ms > 650L)) {
                                    last_dtpad_launch_ms = kms;
                                    last_space_press_ms = -99999L;
                                    launch_helper_async("dtPad");
                                }
                            } else {
                                xi_fn_down = 0;
                                last_fn_rel_ms = kms;
                            }
                        } else if (rkc == (int)kc_sp_xi) {
                            if (is_press) {
                                xi_space_down = 1;
                                last_space_press_ms = kms;
                                if ((xi_fn_down || is_keycode_down(dpy, kc_fn_xi) ||
                                     (kms - last_fn_press_ms <= 450L) ||
                                     (kms - last_fn_rel_ms <= 220L)) &&
                                    (kms - last_dtpad_launch_ms > 650L)) {
                                    last_dtpad_launch_ms = kms;
                                    launch_helper_async("dtPad");
                                }
                            } else {
                                xi_space_down = 0;
                            }
                        } else if (is_press && (rkc == 156 || rkc == 248)) {
                            /* Panasonic A1 / HKEY unmapped Fn+Space fallback */
                            if (kms - last_dtpad_launch_ms > 650L) {
                                last_dtpad_launch_ms = kms;
                                launch_helper_async("dtPad");
                            }
                        } else if (is_press) {
                            /* Any regular non-Fn key clears recent Space window so typing never misfires */
                            last_space_press_ms = -99999L;
                        }
                    }
                    XFreeEventData(dpy, &ev.xcookie);
                }
            } else if (ev.type == VisibilityNotify && ev.xvisibility.window == tray_win &&
                       ev.xvisibility.state == VisibilityUnobscured) {
                try_sync_unobscured_switch_color(dpy, scr, cmap, switch_form, tray_win,
                                                 fwa_width, tray_x, tray_y, tray_h,
                                                 &cde_bg, &cde_top, &cde_bot, &cde_sel, &need_redraw);
                if (!geom_measured_live && switch_rc != None) {
                    int bt = 0, bh = 0, xl = 0, xr = 0, oe = 0, ts = 0, m_ok = 0;
                    measure_switch_buttons(dpy, cmap, switch_rc,
                                           fwa_height, rwa_width, rwa_height, rwa_y,
                                           &cde_bg, &cde_top, &cde_bot, &cde_sel,
                                           &bt, &bh, &xl, &xr, &oe, &ts, &m_ok);
                    if (m_ok) {
                        int nw1 = oe - xl + 1;
                        int nt2 = ts - xl;
                        int nw2 = (xr - xl + 1) - nt2;
                        if (nw1 >= 40 && nw2 >= 40 && nt2 > nw1) {
                            one_w = nw1;
                            two_rel_x = nt2;
                            two_w = nw2;
                            geom_measured_live = 1;
                            need_redraw = 1;
                        }
                    }
                }
            } else if (ev.type == ConfigureNotify && ev.xconfigure.window == root) {
                /* Screen resolution / rotation changed — re-center Front Panel at bottom */
                center_front_panel_bottom(dpy, scr);
                recheck_center_at_ms = 1;
            } else if (ev.type == PropertyNotify && ev.xproperty.window == root &&
                       ev.xproperty.atom == XA_RESOURCE_MANAGER) {
                resolve_cde_panel_colors(dpy, scr, cmap, &cde_bg, &cde_top, &cde_bot, &cde_sel);
                if (tray_win != None) XSetWindowBackground(dpy, tray_win, cde_bg);
                need_redraw = 1;
            } else if (ev.type == ButtonPress && ev.xbutton.window == tray_win) {
                int mx = ev.xbutton.x;
                unsigned int mb = ev.xbutton.button;
                int hit = -1;
                if (mx >= x_wifi && mx < x_wifi + btn_w) hit = 0;
                else if (mx >= x_bt && mx < x_bt + btn_w) hit = 1;
                else if (mx >= x_vol && mx < x_vol + btn_w) hit = 2;
                else if (mx >= x_bat && mx < x_bat + w_bat) hit = 3;
                else if (mx >= x_perf) hit = 4;

                if (hit == 2 && (mb == Button4 || mb == Button5)) {
                    if (mb == Button4) {
                        char *u1[] = {"/usr/bin/wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "0", NULL};
                        char *u2[] = {"/usr/bin/wpctl", "set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@", "5%+", NULL};
                        run_quick_cmd(u1);
                        run_quick_cmd(u2);
                    } else {
                        char *d1[] = {"/usr/bin/wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", "5%-", NULL};
                        run_quick_cmd(d1);
                    }
                    last_slow_ms = 0;
                    need_redraw = 1;
                } else if (mb == Button1) {
                    pressed_btn = hit;
                    need_redraw = 1;
                } else if (mb == Button2 || mb == Button3) {
                    if (hit == 0) {
                        spawn_Or_raise(dpy, "CdeWwanGps", "cde-wwan-gps");
                    } else if (hit == 1) {
                        const char *home = getenv("HOME");
                        char bbin[512];
                        snprintf(bbin, sizeof(bbin), "%s/.local/bin/cde-bt-manager", home ? home : "/tmp");
                        char *bargv[] = {bbin, bt_on ? "--bt-off" : "--bt-on", NULL};
                        run_quick_cmd(bargv);
                        last_slow_ms = 0;
                    } else if (hit == 2) {
                        char *margv[] = {"/usr/bin/wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle", NULL};
                        run_quick_cmd(margv);
                        last_slow_ms = 0;
                    } else if (hit == 3) {
                        spawn_Or_raise(dpy, "CdePowerManager", "cde-power-manager");
                    } else if (hit == 4) {
                        spawn_Or_raise(dpy, "CdeSensorDeck", "cde-sensor-deck");
                    }
                    need_redraw = 1;
                }
            } else if (ev.type == ButtonRelease && ev.xbutton.window == tray_win && ev.xbutton.button == Button1) {
                int act = pressed_btn;
                pressed_btn = -1;
                need_redraw = 1;
                if (act == 0) spawn_Or_raise(dpy, "CdeWifiManager", "cde-wifi-manager");
                else if (act == 1) spawn_Or_raise(dpy, "CdeBtManager", "cde-bt-manager");
                else if (act == 2) spawn_Or_raise(dpy, "CdeAudioMixer", "cde-audio-mixer");
                else if (act == 3) spawn_Or_raise(dpy, "CdePowerManager", "cde-power-manager");
                else if (act == 4) spawn_Or_raise(dpy, "CdeSysmon", "cde-sysmon");
            }
        }

        struct timeval tv;
        gettimeofday(&tv, NULL);
        long now_ms = (long)tv.tv_sec * 1000L + (long)(tv.tv_usec / 1000);

        if (recheck_center_at_ms > 0 && now_ms >= recheck_center_at_ms) {
            if (recheck_center_at_ms == 1) {
                recheck_center_at_ms = now_ms + 350L;
            } else {
                recheck_center_at_ms = 0;
                center_front_panel_bottom(dpy, scr);
            }
        }

        /* 4. Every 1000ms: keep Front Panel centered at bottom & sample CPU/Memory */
        if (now_ms - last_fast_ms >= 1000) {
            last_fast_ms = now_ms;
            need_redraw = 1;
            center_front_panel_bottom(dpy, scr);

            FILE *fp = fopen("/proc/stat", "r");
            if (fp) {
                unsigned long long u = 0, n = 0, s = 0, id = 0, io = 0, irq = 0, si = 0, st = 0;
                if (fscanf(fp, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                           &u, &n, &s, &id, &io, &irq, &si, &st) >= 4) {
                    unsigned long long idle = id + io;
                    unsigned long long tot = idle + u + n + s + irq + si + st;
                    if (have_cpu && tot > prev_tot) {
                        double pct = (double)((tot - prev_tot) - (idle - prev_idle)) * 100.0 / (double)(tot - prev_tot);
                        if (pct < 0.0) pct = 0.0;
                        if (pct > 100.0) pct = 100.0;
                        memmove(cpu_hist, cpu_hist + 1, sizeof(double) * (PERF_SAMPLES - 1));
                        cpu_hist[PERF_SAMPLES - 1] = pct;
                    }
                    prev_idle = idle;
                    prev_tot  = tot;
                    have_cpu  = 1;
                }
                fclose(fp);
            }

            fp = fopen("/proc/meminfo", "r");
            if (fp) {
                char line[128];
                unsigned long long mt = 0, ma = 0;
                while (fgets(line, sizeof(line), fp)) {
                    sscanf(line, "MemTotal: %llu kB", &mt);
                    sscanf(line, "MemAvailable: %llu kB", &ma);
                }
                fclose(fp);
                if (mt > 0) {
                    double mpct = (double)((mt > ma) ? (mt - ma) : 0) * 100.0 / (double)mt;
                    memmove(mem_hist, mem_hist + 1, sizeof(double) * (PERF_SAMPLES - 1));
                    mem_hist[PERF_SAMPLES - 1] = mpct;
                }
            }
        }

        /* 5. Every 3000ms: poll Wi-Fi, Bluetooth, PipeWire Volume, and Battery status */
        if (now_ms - last_slow_ms >= 3000) {
            last_slow_ms = now_ms;
            need_redraw = 1;
            read_battery_status(&bat_pct, &bat_ac);

            wifi_on = 0;
            wifi_sig = 0;
            FILE *wf = fopen("/proc/net/wireless", "r");
            if (wf) {
                char line[256];
                int ln = 0;
                while (fgets(line, sizeof(line), wf)) {
                    if (++ln <= 2) continue;
                    char *colon = strchr(line, ':');
                    if (colon) {
                        int st = 0;
                        double link = 0.0;
                        if (sscanf(colon + 1, "%d %lf", &st, &link) >= 2) {
                            wifi_on = 1;
                            wifi_sig = (int)lround((link / 70.0) * 100.0);
                            if (wifi_sig > 100) wifi_sig = 100;
                            if (wifi_sig < 10) wifi_sig = 15;
                        }
                    }
                }
                fclose(wf);
            }
            if (!wifi_on) {
                FILE *uf = fopen("/sys/class/net/wlan0/flags", "r");
                if (uf) {
                    unsigned int fl = 0;
                    if (fscanf(uf, "0x%x", &fl) == 1 && (fl & 1)) wifi_on = 1;
                    fclose(uf);
                }
            }

            char vbuf[128];
            char *vargv[] = {"/usr/bin/wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", NULL};
            if (read_cmd_short(vargv, vbuf, sizeof(vbuf)) == 0 && vbuf[0]) {
                vol_muted = (strstr(vbuf, "MUTED") != NULL) ? 1 : 0;
                const char *vp = strchr(vbuf, ':');
                if (vp) {
                    vol_pct = (int)lround(atof(vp + 1) * 100.0);
                    if (vol_pct < 0) vol_pct = 0;
                    if (vol_pct > 100) vol_pct = 100;
                }
            }

            bt_on = 0;
            bt_conn = 0;
            char btbuf[512];
            char *bargv[] = {"/usr/bin/bluetoothctl", "show", NULL};
            if (read_cmd_short(bargv, btbuf, sizeof(btbuf)) == 0) {
                if (strstr(btbuf, "Powered: yes") != NULL) bt_on = 1;
            }
            if (bt_on) {
                char cbuf[512];
                char *cargv[] = {"/usr/bin/bluetoothctl", "devices", "Connected", NULL};
                if (read_cmd_short(cargv, cbuf, sizeof(cbuf)) == 0 && strstr(cbuf, "Device ") != NULL) {
                    bt_conn = 1;
                }
            }
        }

        /* 6. Render chiseled CDE Mini System Tray + Live Perfmeter */
        if (need_redraw && tray_win != None && backbuf != None) {
            XSetForeground(dpy, gc, cde_bg);
            XFillRectangle(dpy, backbuf, gc, 0, 0, (unsigned)tray_w, (unsigned)tray_h);

            draw_bevel_box(dpy, backbuf, gc, x_wifi, 0, btn_w, tray_h,
                           (pressed_btn == 0) ? cde_sel : cde_bg, cde_top, cde_bot, pressed_btn == 0);
            draw_wifi_glyph(dpy, backbuf, gc, x_wifi, 0, btn_w, tray_h,
                            wifi_on, wifi_sig, col_ink, col_ok, col_off, col_dim);

            draw_bevel_box(dpy, backbuf, gc, x_bt, 0, btn_w, tray_h,
                           (pressed_btn == 1) ? cde_sel : cde_bg, cde_top, cde_bot, pressed_btn == 1);
            draw_bt_glyph(dpy, backbuf, gc, x_bt, 0, btn_w, tray_h,
                          bt_on, bt_conn, col_bt, col_ok, col_dim);

            draw_bevel_box(dpy, backbuf, gc, x_vol, 0, btn_w, tray_h,
                           (pressed_btn == 2) ? cde_sel : cde_bg, cde_top, cde_bot, pressed_btn == 2);
            draw_vol_glyph(dpy, backbuf, gc, x_vol, 0, btn_w, tray_h,
                           vol_muted, vol_pct, col_ink, col_ok, col_off);

            draw_bevel_box(dpy, backbuf, gc, x_bat, 0, w_bat, tray_h,
                           (pressed_btn == 3) ? cde_sel : cde_bg, cde_top, cde_bot, pressed_btn == 3);
            draw_bat_glyph(dpy, backbuf, gc, x_bat, 0, w_bat, tray_h,
                           bat_pct, bat_ac, col_ink, col_ok, col_warn, col_off, col_bolt);

            draw_bevel_box(dpy, backbuf, gc, x_perf, 0, w_perf, tray_h,
                           col_crt, cde_top, cde_bot, 1);

            int gx0 = x_perf + 2;
            int gy0 = 2;
            int gw  = w_perf - 4;
            int gh  = tray_h - 4;
            if (gw > 10 && gh > 8) {
                XSetForeground(dpy, gc, col_grid);
                XDrawLine(dpy, backbuf, gc, gx0, gy0 + gh / 2, gx0 + gw - 1, gy0 + gh / 2);
                XDrawLine(dpy, backbuf, gc, gx0 + gw / 2, gy0, gx0 + gw / 2, gy0 + gh - 1);

                for (int px = 0; px < gw; px++) {
                    int idx = (PERF_SAMPLES - gw) + px;
                    if (idx < 0) idx = (px * PERF_SAMPLES) / gw;
                    if (idx >= PERF_SAMPLES) idx = PERF_SAMPLES - 1;

                    int ch_px = (int)lround((cpu_hist[idx] / 100.0) * (gh - 1));
                    if (ch_px > 0) {
                        XSetForeground(dpy, gc, col_cpu);
                        XDrawLine(dpy, backbuf, gc,
                                  gx0 + px, gy0 + gh - 1,
                                  gx0 + px, gy0 + gh - 1 - ch_px);
                    }

                    int my = gy0 + gh - 1 - (int)lround((mem_hist[idx] / 100.0) * (gh - 1));
                    XSetForeground(dpy, gc, col_mem);
                    XDrawPoint(dpy, backbuf, gc, gx0 + px, my);
                }
            }

            XCopyArea(dpy, backbuf, tray_win, gc, 0, 0, (unsigned)tray_w, (unsigned)tray_h, 0, 0);
            XFlush(dpy);
        }

        struct timespec ts = {0, 60000000L};
        nanosleep(&ts, NULL);
    }

    unlink(pidfile);
    XCloseDisplay(dpy);
    return 0;
}
