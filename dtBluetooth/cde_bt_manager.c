/*
 * cde-bt-manager: Dark OSF/Motif Bluetooth Manager for CDE
 * Powered by BlueZ (bluetoothctl) on Debian 13.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_BT_DEVS 128

typedef struct {
    char mac[32];
    char name[128];
    int paired;
    int connected;
} BtDev;

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_toplevel = NULL;
static Widget g_adapter_lbl = NULL;
static Widget g_power_tb = NULL;
static Widget g_list = NULL;
static Widget g_msg_lbl = NULL;

static BtDev g_devs[MAX_BT_DEVS];
static size_t g_num_devs = 0;
static int g_updating_ui = 0;
static int g_demo_mode = 0;

static pid_t g_scan_pid = -1;
static pid_t g_cmd_pid = -1;
static int g_cmd_pipe = -1;
static char g_cmd_desc[160] = "";

static int read_cmd(char *const argv[], char *buf, size_t bufsz) {
    int pfd[2];
    if (bufsz == 0) return -1;
    buf[0] = '\0';
    if (pipe(pfd) != 0) return -1;

    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);
        execvp(argv[0], argv);
        _exit(127);
    } else if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return -1;
    }

    close(pfd[1]);
    size_t total = 0;
    while (total + 1 < bufsz) {
        ssize_t n = read(pfd[0], buf + total, bufsz - 1 - total);
        if (n <= 0) break;
        total += (size_t)n;
    }
    buf[total] = '\0';
    close(pfd[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int mac_in_output(const char *out, const char *mac) {
    return (out && mac && strstr(out, mac) != NULL) ? 1 : 0;
}

static int cmp_bt(const void *a, const void *b) {
    const BtDev *da = (const BtDev *)a;
    const BtDev *db = (const BtDev *)b;
    if (da->connected != db->connected) return db->connected - da->connected;
    if (da->paired != db->paired) return db->paired - da->paired;
    return strcmp(da->name, db->name);
}

static void refresh_bt_ui(void) {
    if (g_demo_mode) {
        g_updating_ui = 1;
        if (g_power_tb) XmToggleButtonSetState(g_power_tb, True, False);
        g_updating_ui = 0;
        cde_set_label_text(g_adapter_lbl, "Adapter: CDE-Workstation-BT [00:1A:7D:DA:71:10]   |   Status: Powered On");
        static const struct { const char *st; const char *mac; const char *name; } ddevs[] = {
            { "* Connected", "00:1A:7D:DA:71:21", "Studio Monitor Headphones (A2DP)" },
            { "* Connected", "00:1A:7D:DA:71:34", "TrackPoint Wireless Keyboard II" },
            { "  Paired   ", "00:1A:7D:DA:71:48", "Garmin GLO 2 Aviation GNSS" },
            { "  Available", "00:1A:7D:DA:71:62", "Mobilinkd TNC4 Packet Modem" },
        };
        XmListDeleteAllItems(g_list);
        g_num_devs = 4;
        for (size_t i = 0; i < 4; i++) {
            snprintf(g_devs[i].mac, sizeof(g_devs[i].mac), "%s", ddevs[i].mac);
            snprintf(g_devs[i].name, sizeof(g_devs[i].name), "%s", ddevs[i].name);
            g_devs[i].connected = (i < 2);
            g_devs[i].paired = (i < 3);
            char row[256];
            snprintf(row, sizeof(row), "%-13s %-19s %s", ddevs[i].st, ddevs[i].mac, ddevs[i].name);
            XmString item = XmStringCreateLocalized(row);
            XmListAddItemUnselected(g_list, item, 0);
            XmStringFree(item);
        }
        XmListSelectPos(g_list, 1, False);
        return;
    }

    char show_out[4096];
    char *sargv[] = {"/usr/bin/bluetoothctl", "show", NULL};
    int powered = 0;
    char ctrl_name[64] = "Controller";
    char ctrl_mac[32] = "";

    if (read_cmd(sargv, show_out, sizeof(show_out)) == 0) {
        if (strstr(show_out, "Powered: yes") != NULL) powered = 1;
        const char *c = strstr(show_out, "Controller ");
        if (c) {
            sscanf(c + 11, "%31s", ctrl_mac);
        }
        const char *al = strstr(show_out, "Alias: ");
        if (al) {
            const char *end = strchr(al + 7, '\n');
            size_t len = end ? (size_t)(end - (al + 7)) : strlen(al + 7);
            if (len >= sizeof(ctrl_name)) len = sizeof(ctrl_name) - 1;
            memcpy(ctrl_name, al + 7, len);
            ctrl_name[len] = '\0';
        }
    }

    g_updating_ui = 1;
    if (g_power_tb) {
        XmToggleButtonSetState(g_power_tb, powered ? True : False, False);
    }
    g_updating_ui = 0;

    char hdr[200];
    snprintf(hdr, sizeof(hdr), "Adapter: %s [%s]   |   Status: %s%s",
             ctrl_name, ctrl_mac[0] ? ctrl_mac : "default",
             powered ? "Powered On" : "Powered Off",
             (g_scan_pid > 0) ? " (Scanning...)" : "");
    cde_set_label_text(g_adapter_lbl, hdr);

    /*Preserve currently selected MAC*/
    char selected_mac[32] = "";
    int *pos_list = NULL;
    int pos_cnt = 0;
    if (XmListGetSelectedPos(g_list, &pos_list, &pos_cnt) && pos_cnt >= 1) {
        int idx = pos_list[0] - 1;
        if (idx >= 0 && (size_t)idx < g_num_devs) {
            snprintf(selected_mac, sizeof(selected_mac), "%s", g_devs[idx].mac);
        }
        XtFree((char *)pos_list);
    }

    g_num_devs = 0;
    if (powered) {
        char all_out[8192], paired_out[8192], conn_out[8192];
        char *a_argv[] = {"/usr/bin/bluetoothctl", "devices", NULL};
        char *p_argv[] = {"/usr/bin/bluetoothctl", "devices", "Paired", NULL};
        char *c_argv[] = {"/usr/bin/bluetoothctl", "devices", "Connected", NULL};
        read_cmd(a_argv, all_out, sizeof(all_out));
        read_cmd(p_argv, paired_out, sizeof(paired_out));
        read_cmd(c_argv, conn_out, sizeof(conn_out));

        char *saveptr = NULL;
        for (char *line = strtok_r(all_out, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
            if (strncmp(line, "Device ", 7) != 0) continue;
            const char *p = line + 7;
            const char *sp = strchr(p, ' ');
            if (!sp) continue;

            size_t mac_len = (size_t)(sp - p);
            if (mac_len >= 32 || g_num_devs >= MAX_BT_DEVS) continue;

            BtDev *bd = &g_devs[g_num_devs++];
            memcpy(bd->mac, p, mac_len);
            bd->mac[mac_len] = '\0';
            snprintf(bd->name, sizeof(bd->name), "%s", sp + 1);
            bd->paired = mac_in_output(paired_out, bd->mac);
            bd->connected = mac_in_output(conn_out, bd->mac);
        }
        qsort(g_devs, g_num_devs, sizeof(BtDev), cmp_bt);
    }

    XmListDeleteAllItems(g_list);
    if (!powered) {
        XmString item = XmStringCreateLocalized("  (Bluetooth adapter is powered off)");
        XmListAddItemUnselected(g_list, item, 0);
        XmStringFree(item);
        return;
    }
    if (g_num_devs == 0) {
        XmString item = XmStringCreateLocalized("  (No Bluetooth devices listed - click Scan Devices to discover)");
        XmListAddItemUnselected(g_list, item, 0);
        XmStringFree(item);
        return;
    }

    for (size_t i = 0; i < g_num_devs; i++) {
        const BtDev *bd = &g_devs[i];
        const char *state_tag =
            bd->connected ? "[CONNECTED]" :
            bd->paired    ? "[PAIRED]   " :
                            "[AVAILABLE]";
        char row[256];
        snprintf(row, sizeof(row), "%c %-11s  %-17.17s  %.120s",
                 bd->connected ? '*' : ' ',
                 state_tag,
                 bd->mac,
                 bd->name);
        XmString item = XmStringCreateLocalized(row);
        XmListAddItemUnselected(g_list, item, 0);
        XmStringFree(item);
        if (selected_mac[0] && strcmp(selected_mac, bd->mac) == 0) {
            XmListSelectPos(g_list, (int)(i + 1), False);
        }
    }
}

static void poll_cmd_cb(XtPointer client_data, XtIntervalId *id) {
    if (g_cmd_pid <= 0) return;
    int status = 0;
    pid_t r = waitpid(g_cmd_pid, &status, WNOHANG);
    if (r == 0) {
        XtAppAddTimeOut(g_app, 250, poll_cmd_cb, NULL);
        return;
    }

    char out[1024];
    out[0] = '\0';
    if (g_cmd_pipe >= 0) {
        ssize_t n = read(g_cmd_pipe, out, sizeof(out) - 1);
        if (n > 0) out[n] = '\0';
        close(g_cmd_pipe);
        g_cmd_pipe = -1;
    }
    g_cmd_pid = -1;

    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    char msg[240];
    if (code == 0) {
        snprintf(msg, sizeof(msg), "%s: Done.", g_cmd_desc);
    } else {
        char *nl = strchr(out, '\n');
        if (nl) *nl = '\0';
        snprintf(msg, sizeof(msg), "%s failed%s%s", g_cmd_desc, out[0] ? ": " : ".", out);
    }
    cde_set_label_text(g_msg_lbl, msg);
    refresh_bt_ui();
}

static void start_bt_cmd(char *const argv[], const char *desc) {
    if (g_cmd_pid > 0) {
        cde_set_label_text(g_msg_lbl, "Please wait for current Bluetooth action to finish...");
        return;
    }
    int pfd[2];
    if (pipe(pfd) != 0) return;

    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);
        execvp(argv[0], argv);
        _exit(127);
    } else if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return;
    }

    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, O_NONBLOCK);
    g_cmd_pid = pid;
    g_cmd_pipe = pfd[0];
    snprintf(g_cmd_desc, sizeof(g_cmd_desc), "%s", desc);

    char msg[200];
    snprintf(msg, sizeof(msg), "%s...", desc);
    cde_set_label_text(g_msg_lbl, msg);
    XtAppAddTimeOut(g_app, 250, poll_cmd_cb, NULL);
}

static void poll_scan_cb(XtPointer client_data, XtIntervalId *id) {
    if (g_scan_pid <= 0) return;
    int status = 0;
    pid_t r = waitpid(g_scan_pid, &status, WNOHANG);
    refresh_bt_ui();
    if (r == 0) {
        XtAppAddTimeOut(g_app, 1500, poll_scan_cb, NULL);
    } else {
        g_scan_pid = -1;
        refresh_bt_ui();
        cde_set_label_text(g_msg_lbl, "Bluetooth scan finished.");
    }
}

static int get_selected_bt_index(void) {
    int *pos_list = NULL;
    int pos_cnt = 0;
    if (!XmListGetSelectedPos(g_list, &pos_list, &pos_cnt) || pos_cnt < 1) {
        return -1;
    }
    int idx = pos_list[0] - 1;
    XtFree((char *)pos_list);
    if (idx < 0 || (size_t)idx >= g_num_devs) return -1;
    return idx;
}

static void on_power_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    char *argv[] = {"/usr/bin/bluetoothctl", "power", cbs->set ? "on" : "off", NULL};
    start_bt_cmd(argv, cbs->set ? "Powering Bluetooth on" : "Powering Bluetooth off");
}

static void on_scan_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_scan_pid > 0) {
        kill(g_scan_pid, SIGTERM);
        int st = 0;
        waitpid(g_scan_pid, &st, 0);
        g_scan_pid = -1;
        refresh_bt_ui();
        cde_set_label_text(g_msg_lbl, "Stopped Bluetooth scan.");
        return;
    }

    pid_t pid = fork();
    if (pid == 0) {
        int dn = open("/dev/null", O_WRONLY);
        if (dn >= 0) {
            dup2(dn, STDOUT_FILENO);
            dup2(dn, STDERR_FILENO);
            close(dn);
        }
        execl("/usr/bin/bluetoothctl", "bluetoothctl", "--timeout", "10", "scan", "on", (char *)NULL);
        _exit(127);
    } else if (pid > 0) {
        g_scan_pid = pid;
        cde_set_label_text(g_msg_lbl, "Scanning for nearby Bluetooth devices (10s)... Put device in pairing mode.");
        refresh_bt_ui();
        XtAppAddTimeOut(g_app, 1500, poll_scan_cb, NULL);
    }
}

static void on_connect_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    int idx = get_selected_bt_index();
    if (idx < 0) {
        cde_set_label_text(g_msg_lbl, "Select a Bluetooth device from the list first.");
        return;
    }
    const BtDev *bd = &g_devs[idx];
    char desc[200];
    snprintf(desc, sizeof(desc), "Connecting to %s", bd->name);

    if (bd->paired) {
        char *argv[] = {"/usr/bin/bluetoothctl", "connect", (char *)bd->mac, NULL};
        start_bt_cmd(argv, desc);
    } else {
        /* Pair + trust + connect sequence via sh with positional args ($1 = MAC) */
        char *argv[] = {
            "/bin/sh", "-c",
            "bluetoothctl pair \"$1\" && bluetoothctl trust \"$1\" && bluetoothctl connect \"$1\"",
            "sh", (char *)bd->mac, NULL
        };
        start_bt_cmd(argv, desc);
    }
}

static void on_disconnect_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    int idx = get_selected_bt_index();
    if (idx < 0) {
        cde_set_label_text(g_msg_lbl, "Select a Bluetooth device first.");
        return;
    }
    const BtDev *bd = &g_devs[idx];
    char desc[200];
    snprintf(desc, sizeof(desc), "Disconnecting %s", bd->name);
    char *argv[] = {"/usr/bin/bluetoothctl", "disconnect", (char *)bd->mac, NULL};
    start_bt_cmd(argv, desc);
}

static void on_remove_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    int idx = get_selected_bt_index();
    if (idx < 0) {
        cde_set_label_text(g_msg_lbl, "Select a Bluetooth device to remove.");
        return;
    }
    const BtDev *bd = &g_devs[idx];
    char desc[200];
    snprintf(desc, sizeof(desc), "Removing %s", bd->name);
    char *argv[] = {"/usr/bin/bluetoothctl", "remove", (char *)bd->mac, NULL};
    start_bt_cmd(argv, desc);
}

static void on_close_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_scan_pid > 0) {
        kill(g_scan_pid, SIGTERM);
    }
    exit(0);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--demo") == 0) { g_demo_mode = 1; continue; }
        if (strcmp(argv[i], "--bt-on") == 0) {
            execl("/usr/bin/bluetoothctl", "bluetoothctl", "power", "on", (char *)NULL);
            return 1;
        }
        if (strcmp(argv[i], "--bt-off") == 0) {
            execl("/usr/bin/bluetoothctl", "bluetoothctl", "power", "off", (char *)NULL);
            return 1;
        }
    }

    XtSetLanguageProc(NULL, NULL, NULL);

    g_toplevel = XtVaAppInitialize(
        &g_app, "CdeBtManager", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Bluetooth Devices",
        XmNiconName, "Bluetooth",
        XmNwidth, 620,
        XmNheight, 420,
        NULL
    );

    cde_init_dark_palette(g_toplevel, "CdeBtManager", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, g_toplevel,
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

    Widget hdr_form = XtVaCreateManagedWidget(
        "hdrForm", xmFormWidgetClass, hdr_frame,
        XmNmarginWidth, 10,
        XmNmarginHeight, 8,
        NULL
    );

    g_power_tb = XtVaCreateManagedWidget(
        "btPowerTb", xmToggleButtonWidgetClass, hdr_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(g_power_tb, "Bluetooth On");
    XtAddCallback(g_power_tb, XmNvalueChangedCallback, on_power_toggled, NULL);

    g_adapter_lbl = XtVaCreateManagedWidget(
        "adapterLbl", xmLabelWidgetClass, hdr_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, g_power_tb,
        XmNrightOffset, 12,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );

    Widget bot_frame = XtVaCreateManagedWidget(
        "botFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget bot_form = XtVaCreateManagedWidget(
        "botForm", xmFormWidgetClass, bot_frame,
        XmNmarginWidth, 10,
        XmNmarginHeight, 8,
        NULL
    );

    Widget btn_scan = XtVaCreateManagedWidget(
        "btnScan", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_scan, "Scan Devices");
    XtAddCallback(btn_scan, XmNactivateCallback, on_scan_clicked, NULL);

    Widget btn_conn = XtVaCreateManagedWidget(
        "btnConn", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_scan,
        XmNleftOffset, 8,
        XmNmarginWidth, 12,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_conn, "Connect / Pair");
    XtAddCallback(btn_conn, XmNactivateCallback, on_connect_clicked, NULL);

    Widget btn_disc = XtVaCreateManagedWidget(
        "btnDisc", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_conn,
        XmNleftOffset, 8,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_disc, "Disconnect");
    XtAddCallback(btn_disc, XmNactivateCallback, on_disconnect_clicked, NULL);

    Widget btn_rm = XtVaCreateManagedWidget(
        "btnRemove", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_disc,
        XmNleftOffset, 8,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_rm, "Remove");
    XtAddCallback(btn_rm, XmNactivateCallback, on_remove_clicked, NULL);

    Widget btn_close = XtVaCreateManagedWidget(
        "btnClose", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginWidth, 14,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_close, "Close");
    XtAddCallback(btn_close, XmNactivateCallback, on_close_clicked, NULL);

    g_msg_lbl = XtVaCreateManagedWidget(
        "msgLbl", xmLabelWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, btn_scan,
        XmNtopOffset, 8,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(g_msg_lbl, "Click Scan Devices to discover nearby audio, input, or phone devices.");

    Widget list_frame = XtVaCreateManagedWidget(
        "listFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, hdr_frame,
        XmNtopOffset, 10,
        XmNbottomAttachment, XmATTACH_WIDGET,
        XmNbottomWidget, bot_frame,
        XmNbottomOffset, 10,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget list_form = XtVaCreateManagedWidget(
        "listForm", xmFormWidgetClass, list_frame,
        XmNmarginWidth, 8,
        XmNmarginHeight, 8,
        NULL
    );

    Widget cols_lbl = XtVaCreateManagedWidget(
        "colsLbl", xmLabelWidgetClass, list_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(cols_lbl, "  State         MAC Address        Device Name");

    Arg largs[8];
    int ln = 0;
    XtSetArg(largs[ln], XmNselectionPolicy, XmBROWSE_SELECT); ln++;
    XtSetArg(largs[ln], XmNlistSizePolicy, XmCONSTANT); ln++;
    XtSetArg(largs[ln], XmNscrollBarDisplayPolicy, XmAS_NEEDED); ln++;
    XtSetArg(largs[ln], XmNvisibleItemCount, 11); ln++;
    g_list = XmCreateScrolledList(list_form, "btList", largs, ln);
    XtManageChild(g_list);

    XtVaSetValues(XtParent(g_list),
                  XmNtopAttachment, XmATTACH_WIDGET,
                  XmNtopWidget, cols_lbl,
                  XmNtopOffset, 4,
                  XmNbottomAttachment, XmATTACH_FORM,
                  XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM,
                  NULL);
    XtAddCallback(g_list, XmNdefaultActionCallback, on_connect_clicked, NULL);

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XtVaSetValues(g_power_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(cols_lbl, XmNforeground, g_pal.fg_muted, NULL);

    refresh_bt_ui();
    XtRealizeWidget(g_toplevel);
    XtAppMainLoop(g_app);
    return 0;
}
