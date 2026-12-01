/*
 * cde-notifyd: Native Dark OSF/Motif Desktop Notification Daemon for CDE
 * Implements org.freedesktop.Notifications on the session D-Bus via libdbus-1.so.3,
 * rendering non-focus-stealing dark 3D beveled Motif toast popups.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <dlfcn.h>
#include <signal.h>
#include <stdint.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

/* Minimal stable libdbus-1 ABI declarations */
typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;

typedef struct {
    const char *name;
    const char *message;
    unsigned int dummy1;
    void *padding[8];
} DBusError;

typedef struct {
    void *dummy1;
    void *dummy2;
    uint32_t dummy3;
    int dummy4, dummy5, dummy6, dummy7, dummy8, dummy9, dummy10, dummy11;
    int pad1;
    void *pad2;
    void *pad3;
} DBusMessageIter;

typedef void (*fn_dbus_error_init)(DBusError *);
typedef int  (*fn_dbus_error_is_set)(const DBusError *);
typedef void (*fn_dbus_error_free)(DBusError *);
typedef DBusConnection *(*fn_dbus_bus_get)(int, DBusError *);
typedef int  (*fn_dbus_bus_request_name)(DBusConnection *, const char *, unsigned int, DBusError *);
typedef int  (*fn_dbus_connection_read_write)(DBusConnection *, int);
typedef DBusMessage *(*fn_dbus_connection_pop_message)(DBusConnection *);
typedef int  (*fn_dbus_connection_send)(DBusConnection *, DBusMessage *, uint32_t *);
typedef void (*fn_dbus_connection_flush)(DBusConnection *);
typedef int  (*fn_dbus_message_is_method_call)(DBusMessage *, const char *, const char *);
typedef DBusMessage *(*fn_dbus_message_new_method_return)(DBusMessage *);
typedef void (*fn_dbus_message_unref)(DBusMessage *);
typedef int  (*fn_dbus_message_iter_init)(DBusMessage *, DBusMessageIter *);
typedef int  (*fn_dbus_message_iter_get_arg_type)(DBusMessageIter *);
typedef void (*fn_dbus_message_iter_get_basic)(DBusMessageIter *, void *);
typedef int  (*fn_dbus_message_iter_next)(DBusMessageIter *);
typedef void (*fn_dbus_message_iter_init_append)(DBusMessage *, DBusMessageIter *);
typedef int  (*fn_dbus_message_iter_append_basic)(DBusMessageIter *, int, const void *);
typedef int  (*fn_dbus_message_iter_open_container)(DBusMessageIter *, int, const char *, DBusMessageIter *);
typedef int  (*fn_dbus_message_iter_close_container)(DBusMessageIter *, DBusMessageIter *);

#define DBUS_BUS_SESSION 0
#define DBUS_NAME_FLAG_ALLOW_REPLACEMENT 0x1
#define DBUS_NAME_FLAG_REPLACE_EXISTING  0x2
#define DBUS_NAME_FLAG_DO_NOT_QUEUE      0x4

#define MAX_TOASTS 4

typedef struct {
    Widget   shell;
    Widget   app_lbl;
    Widget   sum_lbl;
    Widget   body_lbl;
    Widget   stripe;
    uint32_t id;
    long     expire_ms;
    int      active;
} ToastSlot;

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static ToastSlot g_toasts[MAX_TOASTS];
static uint32_t g_next_id = 1;

static void *g_dbus = NULL;
static DBusConnection *g_conn = NULL;
static fn_dbus_error_init p_err_init;
static fn_dbus_error_is_set p_err_is_set;
static fn_dbus_error_free p_err_free;
static fn_dbus_bus_get p_bus_get;
static fn_dbus_bus_request_name p_req_name;
static fn_dbus_connection_read_write p_rw;
static fn_dbus_connection_pop_message p_pop;
static fn_dbus_connection_send p_send;
static fn_dbus_connection_flush p_flush;
static fn_dbus_message_is_method_call p_is_call;
static fn_dbus_message_new_method_return p_new_ret;
static fn_dbus_message_unref p_unref;
static fn_dbus_message_iter_init p_iter_init;
static fn_dbus_message_iter_get_arg_type p_iter_type;
static fn_dbus_message_iter_get_basic p_iter_basic;
static fn_dbus_message_iter_next p_iter_next;
static fn_dbus_message_iter_init_append p_iter_append_init;
static fn_dbus_message_iter_append_basic p_iter_append_basic;
static fn_dbus_message_iter_open_container p_iter_open;
static fn_dbus_message_iter_close_container p_iter_close;

static long now_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long)tv.tv_sec * 1000L + (long)(tv.tv_usec / 1000);
}

static void restack_toasts(Widget ref) {
    Display *dpy = XtDisplay(ref);
    int sw = DisplayWidth(dpy, DefaultScreen(dpy));
    int y = 22;
    for (int i = 0; i < MAX_TOASTS; i++) {
        if (!g_toasts[i].active) continue;
        Dimension w = 350, h = 80;
        XtVaGetValues(g_toasts[i].shell, XmNwidth, &w, XmNheight, &h, NULL);
        XtVaSetValues(g_toasts[i].shell,
                      XmNx, (Position)(sw - (int)w - 20),
                      XmNy, (Position)y,
                      NULL);
        XRaiseWindow(dpy, XtWindow(g_toasts[i].shell));
        y += (int)h + 10;
    }
}

static void dismiss_slot(int idx, Widget ref) {
    if (idx < 0 || idx >= MAX_TOASTS || !g_toasts[idx].active) return;
    g_toasts[idx].active = 0;
    XtPopdown(g_toasts[idx].shell);
    restack_toasts(ref);
}

static void on_toast_click(Widget w, XtPointer client_data, XEvent *ev, Boolean *cont) {
    int idx = (int)(intptr_t)client_data;
    if (ev->type == ButtonPress) {
        dismiss_slot(idx, g_toasts[idx].shell);
    }
}

static void create_toast_slots(Widget parent) {
    for (int i = 0; i < MAX_TOASTS; i++) {
        Widget sh = XtVaCreatePopupShell(
            "toastPopup", overrideShellWidgetClass, parent,
            XmNwidth, 356,
            NULL
        );

        Widget outer = XtVaCreateManagedWidget(
            "toastFrame", xmFrameWidgetClass, sh,
            XmNshadowType, XmSHADOW_OUT,
            XmNshadowThickness, 2,
            XmNwidth, 356,
            NULL
        );

        Widget form = XtVaCreateManagedWidget(
            "toastForm", xmFormWidgetClass, outer,
            XmNmarginWidth, 8,
            XmNmarginHeight, 8,
            XmNwidth, 352,
            NULL
        );

        Widget stripe = XtVaCreateManagedWidget(
            "stripe", xmDrawingAreaWidgetClass, form,
            XmNwidth, 5,
            XmNtopAttachment, XmATTACH_FORM,
            XmNbottomAttachment, XmATTACH_FORM,
            XmNleftAttachment, XmATTACH_FORM,
            NULL
        );

        Widget app_lbl = XtVaCreateManagedWidget(
            "appLbl", xmLabelWidgetClass, form,
            XmNtopAttachment, XmATTACH_FORM,
            XmNleftAttachment, XmATTACH_WIDGET,
            XmNleftWidget, stripe,
            XmNleftOffset, 10,
            XmNrightAttachment, XmATTACH_FORM,
            XmNalignment, XmALIGNMENT_BEGINNING,
            NULL
        );

        Widget sum_lbl = XtVaCreateManagedWidget(
            "sumLbl", xmLabelWidgetClass, form,
            XmNtopAttachment, XmATTACH_WIDGET,
            XmNtopWidget, app_lbl,
            XmNtopOffset, 2,
            XmNleftAttachment, XmATTACH_WIDGET,
            XmNleftWidget, stripe,
            XmNleftOffset, 10,
            XmNrightAttachment, XmATTACH_FORM,
            XmNalignment, XmALIGNMENT_BEGINNING,
            NULL
        );

        Widget body_lbl = XtVaCreateManagedWidget(
            "bodyLbl", xmLabelWidgetClass, form,
            XmNtopAttachment, XmATTACH_WIDGET,
            XmNtopWidget, sum_lbl,
            XmNtopOffset, 4,
            XmNbottomAttachment, XmATTACH_FORM,
            XmNleftAttachment, XmATTACH_WIDGET,
            XmNleftWidget, stripe,
            XmNleftOffset, 10,
            XmNrightAttachment, XmATTACH_FORM,
            XmNalignment, XmALIGNMENT_BEGINNING,
            NULL
        );

        cde_theme_widget_tree(outer, &g_pal, g_pal.bg_card);
        XtVaSetValues(stripe, XmNbackground, g_pal.accent_on, NULL);
        XtVaSetValues(app_lbl, XmNforeground, g_pal.accent_on, NULL);
        XtVaSetValues(sum_lbl, XmNforeground, g_pal.fg_primary, NULL);
        XtVaSetValues(body_lbl, XmNforeground, g_pal.fg_muted, NULL);

        XtAddEventHandler(outer, ButtonPressMask, False, on_toast_click, (XtPointer)(intptr_t)i);
        XtAddEventHandler(form, ButtonPressMask, False, on_toast_click, (XtPointer)(intptr_t)i);
        XtAddEventHandler(sum_lbl, ButtonPressMask, False, on_toast_click, (XtPointer)(intptr_t)i);
        XtAddEventHandler(body_lbl, ButtonPressMask, False, on_toast_click, (XtPointer)(intptr_t)i);

        XtRealizeWidget(sh);
        g_toasts[i].shell = sh;
        g_toasts[i].app_lbl = app_lbl;
        g_toasts[i].sum_lbl = sum_lbl;
        g_toasts[i].body_lbl = body_lbl;
        g_toasts[i].stripe = stripe;
        g_toasts[i].active = 0;
    }
}

static uint32_t show_notification(Widget ref, const char *app, uint32_t repl_id,
                                  const char *summary, const char *body, int timeout_ms) {
    int slot = -1;
    if (repl_id > 0) {
        for (int i = 0; i < MAX_TOASTS; i++) {
            if (g_toasts[i].active && g_toasts[i].id == repl_id) {
                slot = i;
                break;
            }
        }
    }
    if (slot < 0) {
        for (int i = 0; i < MAX_TOASTS; i++) {
            if (!g_toasts[i].active) { slot = i; break; }
        }
    }
    if (slot < 0) slot = 0; /* Recycle oldest slot */

    uint32_t nid = (repl_id > 0) ? repl_id : g_next_id++;
    char hdr[96], sum_clean[128], body_clean[256];
    snprintf(hdr, sizeof(hdr), "[%s]", (app && app[0]) ? app : "CDE System");
    snprintf(sum_clean, sizeof(sum_clean), "%.120s", (summary && summary[0]) ? summary : "Notification");
    snprintf(body_clean, sizeof(body_clean), "%.240s", (body && body[0]) ? body : " ");

    cde_set_label_text(g_toasts[slot].app_lbl, hdr);
    cde_set_label_text(g_toasts[slot].sum_lbl, sum_clean);
    cde_set_label_text(g_toasts[slot].body_lbl, body_clean);

    int dur = (timeout_ms > 0) ? timeout_ms : 5500;
    if (dur < 1500) dur = 1500;
    if (dur > 20000) dur = 20000;

    g_toasts[slot].id = nid;
    g_toasts[slot].expire_ms = now_ms() + dur;
    g_toasts[slot].active = 1;

    XtPopup(g_toasts[slot].shell, XtGrabNone);
    restack_toasts(ref);
    return nid;
}

static const char *k_introspect_xml =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    "  <interface name=\"org.freedesktop.Notifications\">\n"
    "    <method name=\"GetCapabilities\"><arg direction=\"out\" name=\"caps\" type=\"as\"/></method>\n"
    "    <method name=\"Notify\">\n"
    "      <arg direction=\"in\" type=\"s\"/><arg direction=\"in\" type=\"u\"/>\n"
    "      <arg direction=\"in\" type=\"s\"/><arg direction=\"in\" type=\"s\"/>\n"
    "      <arg direction=\"in\" type=\"s\"/><arg direction=\"in\" type=\"as\"/>\n"
    "      <arg direction=\"in\" type=\"a{sv}\"/><arg direction=\"in\" type=\"i\"/>\n"
    "      <arg direction=\"out\" type=\"u\"/>\n"
    "    </method>\n"
    "    <method name=\"CloseNotification\"><arg direction=\"in\" type=\"u\"/></method>\n"
    "    <method name=\"GetServerInformation\">\n"
    "      <arg direction=\"out\" type=\"s\"/><arg direction=\"out\" type=\"s\"/>\n"
    "      <arg direction=\"out\" type=\"s\"/><arg direction=\"out\" type=\"s\"/>\n"
    "    </method>\n"
    "  </interface>\n"
    "</node>\n";

static void pump_dbus(Widget ref) {
    if (!g_conn) return;
    p_rw(g_conn, 0);

    DBusMessage *msg = NULL;
    while ((msg = p_pop(g_conn)) != NULL) {
        if (p_is_call(msg, "org.freedesktop.Notifications", "GetServerInformation")) {
            DBusMessage *ret = p_new_ret(msg);
            if (ret) {
                DBusMessageIter it;
                p_iter_append_init(ret, &it);
                const char *n = "cde-notifyd", *v = "CDE-Motif", *ver = "1.0", *spec = "1.2";
                p_iter_append_basic(&it, 's', &n);
                p_iter_append_basic(&it, 's', &v);
                p_iter_append_basic(&it, 's', &ver);
                p_iter_append_basic(&it, 's', &spec);
                p_send(g_conn, ret, NULL);
                p_unref(ret);
            }
        } else if (p_is_call(msg, "org.freedesktop.Notifications", "GetCapabilities")) {
            DBusMessage *ret = p_new_ret(msg);
            if (ret) {
                DBusMessageIter it, sub;
                p_iter_append_init(ret, &it);
                if (p_iter_open(&it, 'a', "s", &sub)) {
                    const char *c1 = "body";
                    p_iter_append_basic(&sub, 's', &c1);
                    p_iter_close(&it, &sub);
                }
                p_send(g_conn, ret, NULL);
                p_unref(ret);
            }
        } else if (p_is_call(msg, "org.freedesktop.Notifications", "Notify")) {
            DBusMessageIter it;
            const char *app = "", *icon = "", *sum = "", *body = "";
            uint32_t repl = 0;
            int32_t timeout = -1;

            if (p_iter_init(msg, &it)) {
                if (p_iter_type(&it) == 's') { p_iter_basic(&it, &app); p_iter_next(&it); }
                if (p_iter_type(&it) == 'u') { p_iter_basic(&it, &repl); p_iter_next(&it); }
                if (p_iter_type(&it) == 's') { p_iter_basic(&it, &icon); p_iter_next(&it); }
                if (p_iter_type(&it) == 's') { p_iter_basic(&it, &sum); p_iter_next(&it); }
                if (p_iter_type(&it) == 's') { p_iter_basic(&it, &body); p_iter_next(&it); }
                p_iter_next(&it); /* actions */
                p_iter_next(&it); /* hints */
                if (p_iter_type(&it) == 'i') { p_iter_basic(&it, &timeout); }
            }
            (void)icon;
            uint32_t nid = show_notification(ref, app, repl, sum, body, timeout);

            DBusMessage *ret = p_new_ret(msg);
            if (ret) {
                DBusMessageIter rit;
                p_iter_append_init(ret, &rit);
                p_iter_append_basic(&rit, 'u', &nid);
                p_send(g_conn, ret, NULL);
                p_unref(ret);
            }
        } else if (p_is_call(msg, "org.freedesktop.Notifications", "CloseNotification")) {
            DBusMessageIter it;
            uint32_t cid = 0;
            if (p_iter_init(msg, &it) && p_iter_type(&it) == 'u') {
                p_iter_basic(&it, &cid);
                for (int i = 0; i < MAX_TOASTS; i++) {
                    if (g_toasts[i].active && g_toasts[i].id == cid) dismiss_slot(i, ref);
                }
            }
            DBusMessage *ret = p_new_ret(msg);
            if (ret) { p_send(g_conn, ret, NULL); p_unref(ret); }
        } else if (p_is_call(msg, "org.freedesktop.DBus.Introspectable", "Introspect")) {
            DBusMessage *ret = p_new_ret(msg);
            if (ret) {
                DBusMessageIter rit;
                p_iter_append_init(ret, &rit);
                p_iter_append_basic(&rit, 's', &k_introspect_xml);
                p_send(g_conn, ret, NULL);
                p_unref(ret);
            }
        } else if (p_is_call(msg, "org.freedesktop.DBus.Peer", "Ping")) {
            DBusMessage *ret = p_new_ret(msg);
            if (ret) { p_send(g_conn, ret, NULL); p_unref(ret); }
        }
        p_unref(msg);
    }
    p_flush(g_conn);
}

static void on_tick(XtPointer client_data, XtIntervalId *id) {
    Widget top = (Widget)client_data;
    pump_dbus(top);

    long t = now_ms();
    for (int i = 0; i < MAX_TOASTS; i++) {
        if (g_toasts[i].active && t >= g_toasts[i].expire_ms) {
            dismiss_slot(i, top);
        }
    }
    XtAppAddTimeOut(g_app, 80, on_tick, client_data);
}

static int send_test_toast(const char *title, const char *body) {
    char *argv[] = {
        "/usr/bin/gdbus", "call", "--session",
        "--dest", "org.freedesktop.Notifications",
        "--object-path", "/org/freedesktop/Notifications",
        "--method", "org.freedesktop.Notifications.Notify",
        "CDE Desktop", "0", "", (char *)title, (char *)body,
        "[]", "{}", "4500", NULL
    };
    pid_t p = fork();
    if (p == 0) {
        execvp(argv[0], argv);
        _exit(127);
    } else if (p > 0) {
        int st = 0;
        waitpid(p, &st, 0);
        return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    }
    return 1;
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--test") == 0) {
            const char *t = (i + 1 < argc) ? argv[i + 1] : "Motif Notification Daemon Active";
            const char *b = (i + 2 < argc) ? argv[i + 2] : "Desktop notifications now render in native dark 3D OSF/Motif.";
            return send_test_toast(t, b);
        }
        if (strcmp(argv[i], "--daemon") == 0) {
            pid_t p = fork();
            if (p < 0) return 1;
            if (p > 0) return 0;
            setsid();
        }
    }

    g_dbus = dlopen("libdbus-1.so.3", RTLD_LAZY);
    if (!g_dbus) return 1;

    p_err_init          = (fn_dbus_error_init)dlsym(g_dbus, "dbus_error_init");
    p_err_is_set        = (fn_dbus_error_is_set)dlsym(g_dbus, "dbus_error_is_set");
    p_err_free          = (fn_dbus_error_free)dlsym(g_dbus, "dbus_error_free");
    p_bus_get           = (fn_dbus_bus_get)dlsym(g_dbus, "dbus_bus_get");
    p_req_name          = (fn_dbus_bus_request_name)dlsym(g_dbus, "dbus_bus_request_name");
    p_rw                = (fn_dbus_connection_read_write)dlsym(g_dbus, "dbus_connection_read_write");
    p_pop               = (fn_dbus_connection_pop_message)dlsym(g_dbus, "dbus_connection_pop_message");
    p_send              = (fn_dbus_connection_send)dlsym(g_dbus, "dbus_connection_send");
    p_flush             = (fn_dbus_connection_flush)dlsym(g_dbus, "dbus_connection_flush");
    p_is_call           = (fn_dbus_message_is_method_call)dlsym(g_dbus, "dbus_message_is_method_call");
    p_new_ret           = (fn_dbus_message_new_method_return)dlsym(g_dbus, "dbus_message_new_method_return");
    p_unref             = (fn_dbus_message_unref)dlsym(g_dbus, "dbus_message_unref");
    p_iter_init         = (fn_dbus_message_iter_init)dlsym(g_dbus, "dbus_message_iter_init");
    p_iter_type         = (fn_dbus_message_iter_get_arg_type)dlsym(g_dbus, "dbus_message_iter_get_arg_type");
    p_iter_basic        = (fn_dbus_message_iter_get_basic)dlsym(g_dbus, "dbus_message_iter_get_basic");
    p_iter_next         = (fn_dbus_message_iter_next)dlsym(g_dbus, "dbus_message_iter_next");
    p_iter_append_init  = (fn_dbus_message_iter_init_append)dlsym(g_dbus, "dbus_message_iter_init_append");
    p_iter_append_basic = (fn_dbus_message_iter_append_basic)dlsym(g_dbus, "dbus_message_iter_append_basic");
    p_iter_open         = (fn_dbus_message_iter_open_container)dlsym(g_dbus, "dbus_message_iter_open_container");
    p_iter_close        = (fn_dbus_message_iter_close_container)dlsym(g_dbus, "dbus_message_iter_close_container");

    if (!p_bus_get || !p_req_name || !p_rw || !p_pop) return 1;

    DBusError err;
    memset(&err, 0, sizeof(err));
    p_err_init(&err);
    g_conn = p_bus_get(DBUS_BUS_SESSION, &err);
    if (!g_conn || p_err_is_set(&err)) {
        p_err_free(&err);
        return 1;
    }
    p_req_name(g_conn, "org.freedesktop.Notifications",
               DBUS_NAME_FLAG_ALLOW_REPLACEMENT | DBUS_NAME_FLAG_REPLACE_EXISTING | DBUS_NAME_FLAG_DO_NOT_QUEUE,
               &err);
    if (p_err_is_set(&err)) p_err_free(&err);

    XtSetLanguageProc(NULL, NULL, NULL);
    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdeNotifyd", NULL, 0, &argc, argv, NULL,
        XmNmappedWhenManaged, False,
        XmNwidth, 10,
        XmNheight, 10,
        NULL
    );

    cde_init_dark_palette(toplevel, "CdeNotifyd", &g_pal);
    XtRealizeWidget(toplevel);
    create_toast_slots(toplevel);

    XtAppAddTimeOut(g_app, 80, on_tick, (XtPointer)toplevel);
    XtAppMainLoop(g_app);
    return 0;
}
