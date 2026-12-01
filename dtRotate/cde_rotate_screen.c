/*
 * cde-rotate-screen: Dark OSF/Motif Display & Touchscreen Rotation Manager
 * Synchronizes xrandr output rotation, Wacom MultiTouch/Stylus input rotation,
 * Synaptics touchpad toggle, and CDE Bing backdrop scaling on Toughbook CF-C2.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <signal.h>
#include "cde_iio_sensors.h"
#include <ctype.h>
#include <dlfcn.h>
#include <X11/Xatom.h>
#include <sys/wait.h>
#include <unistd.h>

typedef enum {
    ROT_NORMAL = 0,
    ROT_LEFT   = 1,
    ROT_INVERT = 2,
    ROT_RIGHT  = 3
} ScreenRot;

static const char *k_xrandr_rot[] = {"normal", "left", "inverted", "right"};
static const char *k_wacom_rot[]  = {"none",   "ccw",  "half",     "cw"};
static const char *k_rot_labels[] = {
    "Landscape (Normal - 0 deg)",
    "Portrait Left (90 deg CCW)",
    "Upside Down (Inverted - 180 deg)",
    "Portrait Right (90 deg CW)"
};

/* Minimal XInput 1/2 ABI definitions for dlopen("libXi.so.6") touchpad toggle */
typedef struct {
    XID   id;
    Atom  type;
    char *name;
    int   num_classes;
    int   use;
    void *inputclassinfo;
} XiDevInfo;

typedef XiDevInfo *(*fn_XListInputDevices)(Display *, int *);
typedef void (*fn_XFreeDeviceList)(XiDevInfo *);
typedef Status (*fn_XIGetProperty)(Display *, int, Atom, long, long, Bool, Atom,
                                   Atom *, int *, unsigned long *, unsigned long *,
                                   unsigned char **);
typedef void (*fn_XIChangeProperty)(Display *, int, Atom, Atom, int, int,
                                    unsigned char *, int);

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_info_lbl = NULL;
static Widget g_status_lbl = NULL;
static Widget g_tpad_tb = NULL;
static Widget g_autorot_tb = NULL;
static int g_updating_ui = 0;

static int run_cmd_sync(char *const argv[]) {
    pid_t pid = fork();
    if (pid == 0) {
        execvp(argv[0], argv);
        _exit(127);
    } else if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
        return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    }
    return -1;
}

static void run_cmd_async(char *const argv[]) {
    pid_t pid = fork();
    if (pid == 0) {
        if (fork() == 0) {
            execvp(argv[0], argv);
            _exit(127);
        }
        _exit(0);
    } else if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
    }
}

static int read_cmd_out(char *const argv[], char *buf, size_t bufsz) {
    int pfd[2];
    if (bufsz == 0) return -1;
    buf[0] = '\0';
    if (pipe(pfd) != 0) return -1;

    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        execvp(argv[0], argv);
        _exit(127);
    } else if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return -1;
    }
    close(pfd[1]);
    size_t tot = 0;
    while (tot + 1 < bufsz) {
        ssize_t n = read(pfd[0], buf + tot, bufsz - 1 - tot);
        if (n <= 0) break;
        tot += (size_t)n;
    }
    buf[tot] = '\0';
    close(pfd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static ScreenRot query_display_state(char *out_name, size_t out_sz, char *res_str, size_t res_sz) {
    snprintf(out_name, out_sz, "eDP-1");
    if (res_str && res_sz > 0) snprintf(res_str, res_sz, "1366x768");

    char buf[8192];
    char *argv[] = {"/usr/bin/xrandr", "--query", NULL};
    if (read_cmd_out(argv, buf, sizeof(buf)) != 0) return ROT_NORMAL;

    char *saveptr = NULL;
    for (char *line = strtok_r(buf, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
        if (strstr(line, " connected") == NULL) continue;
        char dev[64] = "";
        if (sscanf(line, "%63s", dev) == 1) {
            snprintf(out_name, out_sz, "%s", dev);
        }

        /* Extract WxH+0+0 token if present */
        for (const char *p = line; *p; p++) {
            if (isdigit((unsigned char)*p) && strchr(p, 'x') && strchr(p, '+')) {
                const char *plus = strchr(p, '+');
                const char *x = strchr(p, 'x');
                if (x && plus && x < plus && (size_t)(plus - p) < 20) {
                    if (res_str && res_sz > 0) {
                        size_t len = (size_t)(plus - p);
                        if (len >= res_sz) len = res_sz - 1;
                        memcpy(res_str, p, len);
                        res_str[len] = '\0';
                    }
                    break;
                }
            }
        }

        const char *paren = strstr(line, " (normal");
        if (paren && paren > line) {
            /* Check word immediately preceding " (normal" */
            const char *end = paren;
            while (end > line && end[-1] == ' ') end--;
            const char *start = end;
            while (start > line && start[-1] != ' ') start--;
            size_t wlen = (size_t)(end - start);
            if (wlen == 4 && strncmp(start, "left", 4) == 0) return ROT_LEFT;
            if (wlen == 8 && strncmp(start, "inverted", 8) == 0) return ROT_INVERT;
            if (wlen == 5 && strncmp(start, "right", 5) == 0) return ROT_RIGHT;
        }
        break;
    }
    return ROT_NORMAL;
}

static void rotate_wacom_devices(ScreenRot rot) {
    char out[4096];
    char *argv[] = {"/usr/bin/xsetwacom", "--list", "devices", NULL};
    if (read_cmd_out(argv, out, sizeof(out)) != 0) return;

    char *saveptr = NULL;
    for (char *line = strtok_r(out, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
        const char *idp = strstr(line, "id:");
        if (!idp) continue;
        idp += 3;
        while (*idp == ' ' || *idp == '\t') idp++;
        int dev_id = atoi(idp);
        if (dev_id <= 0) continue;

        char id_str[16];
        snprintf(id_str, sizeof(id_str), "%d", dev_id);
        char *sargv[] = {
            "/usr/bin/xsetwacom", "--set", id_str, "Rotate", (char *)k_wacom_rot[rot], NULL
        };
        run_cmd_sync(sargv);
    }
}

static void reapply_bing_backdrop(void) {
    const char *home = getenv("HOME");
    if (!home) return;
    char script[256];
    snprintf(script, sizeof(script), "%s/.local/bin/cde-bing-wallpaper", home);
    if (access(script, X_OK) == 0) {
        char *argv[] = {script, "--reapply", NULL};
        run_cmd_async(argv);
    }
}

static int apply_screen_rotation(ScreenRot rot) {
    char disp_out[64];
    query_display_state(disp_out, sizeof(disp_out), NULL, 0);

    char *xargv[] = {
        "/usr/bin/xrandr", "--output", disp_out, "--rotate", (char *)k_xrandr_rot[rot], NULL
    };
    int rc = run_cmd_sync(xargv);
    rotate_wacom_devices(rot);
    reapply_bing_backdrop();
    return rc;
}

/* Query or set Synaptics TouchPad state via libXi.so.6 ("Device Enabled") */
static int control_touchpad(int action /* -1=query, 0=off, 1=on, 2=toggle */) {
    void *xi = dlopen("libXi.so.6", RTLD_LAZY);
    if (!xi) return -1;

    fn_XListInputDevices pList = (fn_XListInputDevices)dlsym(xi, "XListInputDevices");
    fn_XFreeDeviceList pFree   = (fn_XFreeDeviceList)dlsym(xi, "XFreeDeviceList");
    fn_XIGetProperty pGet      = (fn_XIGetProperty)dlsym(xi, "XIGetProperty");
    fn_XIChangeProperty pSet   = (fn_XIChangeProperty)dlsym(xi, "XIChangeProperty");
    if (!pList || !pFree || !pGet || !pSet) {
        dlclose(xi);
        return -1;
    }

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) {
        dlclose(xi);
        return -1;
    }

    int ndevs = 0;
    XiDevInfo *devs = pList(dpy, &ndevs);
    int tpad_id = -1;
    for (int i = 0; devs && i < ndevs; i++) {
        if (devs[i].name &&
            (strstr(devs[i].name, "TouchPad") != NULL ||
             strstr(devs[i].name, "Touchpad") != NULL ||
             strstr(devs[i].name, "Synaptics") != NULL)) {
            tpad_id = (int)devs[i].id;
            break;
        }
    }
    if (devs) pFree(devs);

    int result_state = -1;
    if (tpad_id > 0) {
        Atom prop_enabled = XInternAtom(dpy, "Device Enabled", False);
        Atom act_type = None;
        int act_fmt = 0;
        unsigned long nitems = 0, bafter = 0;
        unsigned char *data = NULL;

        if (prop_enabled != None &&
            pGet(dpy, tpad_id, prop_enabled, 0, 1, False, XA_INTEGER,
                 &act_type, &act_fmt, &nitems, &bafter, &data) == Success &&
            data && nitems >= 1) {
            int cur = data[0] ? 1 : 0;
            XFree(data);
            if (action == -1) {
                result_state = cur;
            } else {
                unsigned char next = (action == 2) ? (unsigned char)(!cur) : (unsigned char)(action ? 1 : 0);
                pSet(dpy, tpad_id, prop_enabled, XA_INTEGER, 8, PropModeReplace, &next, 1);
                XSync(dpy, False);
                result_state = next;
            }
        }
    }

    XCloseDisplay(dpy);
    dlclose(xi);
    return result_state;
}

static void refresh_rotate_ui(void) {
    char out_name[64], res[32];
    ScreenRot cur = query_display_state(out_name, sizeof(out_name), res, sizeof(res));

    char hdr[200];
    snprintf(hdr, sizeof(hdr),
             "Display: %s (%s)   |   Current: %s",
             out_name, res, k_rot_labels[cur]);
    cde_set_label_text(g_info_lbl, hdr);

    if (g_tpad_tb) {
        int tp = control_touchpad(-1);
        if (tp >= 0) {
            g_updating_ui = 1;
            XmToggleButtonSetState(g_tpad_tb, tp ? True : False, False);
            g_updating_ui = 0;
        }
    }
    if (g_autorot_tb) {
        CdeAutoHwConfig cfg;
        cde_autohw_load(&cfg);
        g_updating_ui = 1;
        XmToggleButtonSetState(g_autorot_tb, cfg.auto_rotate ? True : False, False);
        g_updating_ui = 0;
    }
}

static void on_rot_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    ScreenRot target = (ScreenRot)(intptr_t)client_data;
    apply_screen_rotation(target);
    refresh_rotate_ui();
    char msg[160];
    snprintf(msg, sizeof(msg), "Applied %s (display + Wacom touch synced).", k_rot_labels[target]);
    cde_set_label_text(g_status_lbl, msg);
}

static void on_cycle_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    char out_name[64];
    ScreenRot cur = query_display_state(out_name, sizeof(out_name), NULL, 0);
    ScreenRot next = (ScreenRot)((cur + 1) % 4);
    apply_screen_rotation(next);
    refresh_rotate_ui();
    char msg[160];
    snprintf(msg, sizeof(msg), "Rotated to %s.", k_rot_labels[next]);
    cde_set_label_text(g_status_lbl, msg);
}

static void on_auto_disp_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    char *argv[] = {"/usr/bin/xrandr", "--auto", NULL};
    run_cmd_sync(argv);
    reapply_bing_backdrop();
    refresh_rotate_ui();
    cde_set_label_text(g_status_lbl, "Probed and enabled connected displays (xrandr --auto).");
}

static void on_tpad_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    int st = control_touchpad(cbs->set ? 1 : 0);
    if (st >= 0) {
        cde_set_label_text(g_status_lbl,
                           st ? "Synaptics TouchPad enabled."
                              : "Synaptics TouchPad disabled (tablet mode).");
    }
}

static void on_autorot_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    CdeAutoHwConfig cfg;
    cde_autohw_load(&cfg);
    cfg.auto_rotate = cbs->set ? 1 : 0;
    cde_autohw_save(&cfg);
    if (cfg.auto_rotate) {
        cde_ensure_autohw_daemon();
    }
    cde_set_label_text(g_status_lbl,
                       cfg.auto_rotate
                           ? "IIO Accelerometer Auto-Rotate ENABLED (hands-free tablet tilt)."
                           : "IIO Accelerometer Auto-Rotate disabled (manual orientation lock).");
}

static void on_rot_timer_cb(XtPointer client_data, XtIntervalId *id) {
    refresh_rotate_ui();
    XtAppAddTimeOut(g_app, 2000, on_rot_timer_cb, NULL);
}

static void on_close_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    exit(0);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--normal") == 0)   return apply_screen_rotation(ROT_NORMAL);
        if (strcmp(argv[i], "--left") == 0)     return apply_screen_rotation(ROT_LEFT);
        if (strcmp(argv[i], "--inverted") == 0) return apply_screen_rotation(ROT_INVERT);
        if (strcmp(argv[i], "--right") == 0)    return apply_screen_rotation(ROT_RIGHT);
        if (strcmp(argv[i], "--cycle") == 0) {
            char d[64];
            ScreenRot cur = query_display_state(d, sizeof(d), NULL, 0);
            return apply_screen_rotation((ScreenRot)((cur + 1) % 4));
        }
        if (strcmp(argv[i], "--auto-display") == 0) {
            char *xargv[] = {"/usr/bin/xrandr", "--auto", NULL};
            int rc = run_cmd_sync(xargv);
            reapply_bing_backdrop();
            return rc;
        }
        if (strcmp(argv[i], "--toggle-touchpad") == 0) return control_touchpad(2) >= 0 ? 0 : 1;
        if (strcmp(argv[i], "--touchpad-on") == 0)     return control_touchpad(1) >= 0 ? 0 : 1;
        if (strcmp(argv[i], "--touchpad-off") == 0)    return control_touchpad(0) >= 0 ? 0 : 1;
        if (strcmp(argv[i], "--auto-rotate-on") == 0 ||
            strcmp(argv[i], "--auto-rotate-off") == 0 ||
            strcmp(argv[i], "--toggle-auto-rotate") == 0) {
            CdeAutoHwConfig cfg;
            cde_autohw_load(&cfg);
            if (strcmp(argv[i], "--auto-rotate-on") == 0) cfg.auto_rotate = 1;
            else if (strcmp(argv[i], "--auto-rotate-off") == 0) cfg.auto_rotate = 0;
            else cfg.auto_rotate = !cfg.auto_rotate;
            cde_autohw_save(&cfg);
            if (cfg.auto_rotate) cde_ensure_autohw_daemon();
            return 0;
        }
    }

    XtSetLanguageProc(NULL, NULL, NULL);

    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdeRotateScreen", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Screen & Tablet Rotation",
        XmNiconName, "Rotate",
        XmNwidth, 480,
        NULL
    );

    cde_init_dark_palette(toplevel, "CdeRotateScreen", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, toplevel,
        XmNmarginWidth, 12,
        XmNmarginHeight, 12,
        NULL
    );

    Widget hdr_frame = XtVaCreateManagedWidget(
        "hdrFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    g_info_lbl = XtVaCreateManagedWidget(
        "infoLbl", xmLabelWidgetClass, hdr_frame,
        XmNalignment, XmALIGNMENT_BEGINNING,
        XmNmarginWidth, 10,
        XmNmarginHeight, 8,
        NULL
    );

    /* Touch-friendly 2x2 grid of orientation buttons */
    Widget grid_frame = XtVaCreateManagedWidget(
        "gridFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, hdr_frame,
        XmNtopOffset, 10,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget grid = XtVaCreateManagedWidget(
        "rotGrid", xmFormWidgetClass, grid_frame,
        XmNfractionBase, 100,
        XmNmarginWidth, 10,
        XmNmarginHeight, 10,
        NULL
    );

    for (int i = 0; i < 4; i++) {
        int row = i / 2;
        int col = i % 2;
        Widget pb = XtVaCreateManagedWidget(
            "rotBtn", xmPushButtonWidgetClass, grid,
            XmNtopAttachment, XmATTACH_POSITION,
            XmNtopPosition, row * 50,
            XmNtopOffset, row ? 5 : 0,
            XmNbottomAttachment, XmATTACH_POSITION,
            XmNbottomPosition, (row + 1) * 50,
            XmNbottomOffset, row ? 0 : 5,
            XmNleftAttachment, XmATTACH_POSITION,
            XmNleftPosition, col * 50,
            XmNleftOffset, col ? 5 : 0,
            XmNrightAttachment, XmATTACH_POSITION,
            XmNrightPosition, (col + 1) * 50,
            XmNrightOffset, col ? 0 : 5,
            XmNmarginHeight, 14,
            NULL
        );
        cde_set_label_text(pb, k_rot_labels[i]);
        XtAddCallback(pb, XmNactivateCallback, on_rot_clicked, (XtPointer)(intptr_t)i);
    }

    /* Tablet options + action bar */
    Widget bot_frame = XtVaCreateManagedWidget(
        "botFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, grid_frame,
        XmNtopOffset, 10,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget bot_form = XtVaCreateManagedWidget(
        "botForm", xmFormWidgetClass, bot_frame,
        XmNmarginWidth, 10,
        XmNmarginHeight, 10,
        NULL
    );

    g_tpad_tb = XtVaCreateManagedWidget(
        "tpadTb", xmToggleButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(g_tpad_tb, "TouchPad Enabled");
    XtAddCallback(g_tpad_tb, XmNvalueChangedCallback, on_tpad_toggled, NULL);

    g_autorot_tb = XtVaCreateManagedWidget(
        "autoRotTb", xmToggleButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, g_tpad_tb,
        XmNleftOffset, 18,
        NULL
    );
    cde_set_label_text(g_autorot_tb, "Auto-Rotate (Accelerometer)");
    XtAddCallback(g_autorot_tb, XmNvalueChangedCallback, on_autorot_toggled, NULL);

    Widget btn_cycle = XtVaCreateManagedWidget(
        "btnCycle", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, g_tpad_tb,
        XmNtopOffset, 10,
        XmNleftAttachment, XmATTACH_FORM,
        XmNmarginWidth, 10,
        XmNmarginHeight, 5,
        NULL
    );
    cde_set_label_text(btn_cycle, "Rotate Next (90 deg)");
    XtAddCallback(btn_cycle, XmNactivateCallback, on_cycle_clicked, NULL);

    Widget btn_auto = XtVaCreateManagedWidget(
        "btnAuto", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, g_tpad_tb,
        XmNtopOffset, 10,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_cycle,
        XmNleftOffset, 8,
        XmNmarginWidth, 10,
        XmNmarginHeight, 5,
        NULL
    );
    cde_set_label_text(btn_auto, "External Display Auto");
    XtAddCallback(btn_auto, XmNactivateCallback, on_auto_disp_clicked, NULL);

    Widget btn_close = XtVaCreateManagedWidget(
        "btnClose", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, g_tpad_tb,
        XmNtopOffset, 10,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginWidth, 14,
        XmNmarginHeight, 5,
        NULL
    );
    cde_set_label_text(btn_close, "Close");
    XtAddCallback(btn_close, XmNactivateCallback, on_close_clicked, NULL);

    g_status_lbl = XtVaCreateManagedWidget(
        "statusLbl", xmLabelWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, btn_cycle,
        XmNtopOffset, 8,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(g_status_lbl, "Hotkey Ctrl+Alt+R or CF-C2 A1 button cycles screen & Wacom touch.");

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XtVaSetValues(g_tpad_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_autorot_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_status_lbl, XmNforeground, g_pal.fg_muted, NULL);

    refresh_rotate_ui();
    XtRealizeWidget(toplevel);
    XtAppAddTimeOut(g_app, 2000, on_rot_timer_cb, NULL);
    XtAppMainLoop(g_app);
    return 0;
}
