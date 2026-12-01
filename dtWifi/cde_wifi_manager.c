/*
 * cde-wifi-manager: Dark OSF/Motif Wi-Fi & Network Manager for CDE
 * Powered by NetworkManager (nmcli) on Debian 13.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_NETS 128

typedef struct {
    char ssid[128];
    char security[64];
    int signal;
    int in_use;
} WifiNet;

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_toplevel = NULL;
static Widget g_status_lbl = NULL;
static Widget g_msg_lbl = NULL;
static Widget g_wifi_tb = NULL;
static Widget g_list = NULL;
static Widget g_pwd_dlg = NULL;
static Widget g_pwd_prompt_lbl = NULL;
static Widget g_pwd_tf = NULL;
static Widget g_pwd_show_tb = NULL;

static WifiNet g_nets[MAX_NETS];
static size_t g_num_nets = 0;
static char g_wifi_dev[64] = "wlp2s0";
static char g_pending_ssid[128] = "";
static char g_secret_pwd[256] = "";
static int g_show_pwd = 0;
static int g_updating_ui = 0;
static int g_demo_mode = 0;

/* Async background command tracking */
static pid_t g_bg_pid = -1;
static int g_bg_pipe = -1;
static char g_bg_desc[160] = "";
static int g_bg_need_pwd_retry = 0;
static char g_bg_retry_ssid[128] = "";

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

static void refresh_wifi_ui(int do_rescan);
static void prompt_password_for_ssid(const char *ssid);

static void poll_bg_cmd(XtPointer client_data, XtIntervalId *id) {
    if (g_bg_pid <= 0) return;

    int status = 0;
    pid_t r = waitpid(g_bg_pid, &status, WNOHANG);
    if (r == 0) {
        XtAppAddTimeOut(g_app, 250, poll_bg_cmd, NULL);
        return;
    }

    char out[1024];
    out[0] = '\0';
    if (g_bg_pipe >= 0) {
        ssize_t n = read(g_bg_pipe, out, sizeof(out) - 1);
        if (n > 0) out[n] = '\0';
        close(g_bg_pipe);
        g_bg_pipe = -1;
    }
    g_bg_pid = -1;

    /* Trim newline */
    char *nl = strchr(out, '\n');
    if (nl) *nl = '\0';

    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    if (code == 0) {
        char ok[256];
        snprintf(ok, sizeof(ok), "%s: Done.", g_bg_desc);
        cde_set_label_text(g_msg_lbl, ok);
        g_bg_need_pwd_retry = 0;
        refresh_wifi_ui(0);
    } else {
        if (g_bg_need_pwd_retry &&
            (strstr(out, "Secrets were required") != NULL ||
             strstr(out, "password") != NULL ||
             strstr(out, "no secrets") != NULL)) {
            g_bg_need_pwd_retry = 0;
            cde_set_label_text(g_msg_lbl, "Authentication required; enter Wi-Fi password.");
            prompt_password_for_ssid(g_bg_retry_ssid);
            return;
        }
        char err[320];
        snprintf(err, sizeof(err), "%s failed%s%s",
                 g_bg_desc, out[0] ? ": " : ".", out);
        cde_set_label_text(g_msg_lbl, err);
        refresh_wifi_ui(0);
    }
}

static void start_bg_cmd(char *const argv[], const char *desc, int retry_pwd, const char *ssid) {
    if (g_bg_pid > 0) {
        cde_set_label_text(g_msg_lbl, "An operation is already in progress...");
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
    g_bg_pid = pid;
    g_bg_pipe = pfd[0];
    snprintf(g_bg_desc, sizeof(g_bg_desc), "%s", desc);
    g_bg_need_pwd_retry = retry_pwd;
    snprintf(g_bg_retry_ssid, sizeof(g_bg_retry_ssid), "%s", ssid ? ssid : "");

    char msg[200];
    snprintf(msg, sizeof(msg), "%s...", desc);
    cde_set_label_text(g_msg_lbl, msg);
    XtAppAddTimeOut(g_app, 250, poll_bg_cmd, NULL);
}

static int has_saved_connection(const char *ssid) {
    char out[8192];
    char *argv[] = {"/usr/bin/nmcli", "-t", "-f", "NAME", "connection", "show", NULL};
    if (read_cmd(argv, out, sizeof(out)) != 0) return 0;

    char *saveptr = NULL;
    for (char *line = strtok_r(out, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
        if (strcmp(line, ssid) == 0) return 1;
    }
    return 0;
}

static void update_header_status(void) {
    char out[4096];
    int wifi_enabled = 1;
    char *rargv[] = {"/usr/bin/nmcli", "-t", "-f", "WIFI", "general", NULL};
    if (read_cmd(rargv, out, sizeof(out)) == 0) {
        wifi_enabled = (strncmp(out, "enabled", 7) == 0) ? 1 : 0;
    }

    g_updating_ui = 1;
    if (g_wifi_tb) {
        XmToggleButtonSetState(g_wifi_tb, wifi_enabled ? True : False, False);
    }
    g_updating_ui = 0;

    char wifi_summary[160] = "Wi-Fi: Disconnected";
    char eth_summary[160] = "Ethernet: Disconnected";

    char *dargv[] = {"/usr/bin/nmcli", "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device", "status", NULL};
    if (read_cmd(dargv, out, sizeof(out)) == 0) {
        char *saveptr = NULL;
        for (char *line = strtok_r(out, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
            char *c1 = strchr(line, ':');
            if (!c1) continue;
            *c1 = '\0';
            char *c2 = strchr(c1 + 1, ':');
            if (!c2) continue;
            *c2 = '\0';
            char *c3 = strchr(c2 + 1, ':');
            if (!c3) continue;
            *c3 = '\0';

            const char *dev = line;
            const char *type = c1 + 1;
            const char *state = c2 + 1;
            const char *conn = c3 + 1;

            if (strcmp(type, "wifi") == 0) {
                snprintf(g_wifi_dev, sizeof(g_wifi_dev), "%s", dev);
                if (strcmp(state, "connected") == 0) {
                    snprintf(wifi_summary, sizeof(wifi_summary), "Wi-Fi (%s): %s", dev, conn);
                } else {
                    snprintf(wifi_summary, sizeof(wifi_summary), "Wi-Fi (%s): %s",
                             dev, wifi_enabled ? state : "radio off");
                }
            } else if (strcmp(type, "ethernet") == 0 && strcmp(state, "connected") == 0) {
                snprintf(eth_summary, sizeof(eth_summary), "Ethernet (%s): %s", dev, conn);
            }
        }
    }

    char full[360];
    snprintf(full, sizeof(full), "%s   |   %s", wifi_summary, eth_summary);
    cde_set_label_text(g_status_lbl, full);
}

static int cmp_nets(const void *a, const void *b) {
    const WifiNet *na = (const WifiNet *)a;
    const WifiNet *nb = (const WifiNet *)b;
    if (na->in_use != nb->in_use) return nb->in_use - na->in_use;
    return nb->signal - na->signal;
}

static void refresh_wifi_ui(int do_rescan) {
    if (g_demo_mode) {
        (void)do_rescan;
        g_updating_ui = 1;
        if (g_wifi_tb) XmToggleButtonSetState(g_wifi_tb, True, False);
        g_updating_ui = 0;
        cde_set_label_text(g_status_lbl, "Wi-Fi (wlan0): CDE-Workstation-5G   |   Ethernet (eth0): 1000Mb/s Lab-Core");
        static const struct { int sig; const char *sec; const char *ssid; int use; } dnets[] = {
            { 94, "WPA3-SAE",  "CDE-Workstation-5G",   1 },
            { 82, "WPA2-ENT",  "UNIX-Engineering-Lab", 0 },
            { 71, "WPA2-PSK",  "ARRL-FieldDay-Mesh",   0 },
            { 58, "WPA2-PSK",  "Solaris-Archive-Net",  0 },
            { 41, "OPEN",      "Visitor-Guest-2.4G",   0 },
        };
        g_num_nets = 5;
        XmListDeleteAllItems(g_list);
        for (size_t i = 0; i < g_num_nets; i++) {
            snprintf(g_nets[i].ssid, sizeof(g_nets[i].ssid), "%s", dnets[i].ssid);
            snprintf(g_nets[i].security, sizeof(g_nets[i].security), "%s", dnets[i].sec);
            g_nets[i].signal = dnets[i].sig;
            g_nets[i].in_use = dnets[i].use;
            const char *bars = (dnets[i].sig >= 75) ? "[####]" : (dnets[i].sig >= 50) ? "[###.]" : "[##..]";
            char row[256];
            snprintf(row, sizeof(row), "%c %s %3d%%   %-12.12s  %s",
                     dnets[i].use ? '*' : ' ', bars, dnets[i].sig, dnets[i].sec, dnets[i].ssid);
            XmString item = XmStringCreateLocalized(row);
            XmListAddItemUnselected(g_list, item, 0);
            XmStringFree(item);
            if (dnets[i].use) XmListSelectPos(g_list, (int)(i + 1), False);
        }
        return;
    }

    update_header_status();

    char out[16384];
    char *argv[] = {
        "/usr/bin/nmcli", "-t", "-f", "IN-USE,SIGNAL,SECURITY,SSID",
        "device", "wifi", "list", "--rescan", do_rescan ? "yes" : "no", NULL
    };
    read_cmd(argv, out, sizeof(out));

    g_num_nets = 0;
    char *saveptr = NULL;
    for (char *line = strtok_r(out, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
        char *c1 = strchr(line, ':');
        if (!c1) continue;
        *c1 = '\0';
        char *c2 = strchr(c1 + 1, ':');
        if (!c2) continue;
        *c2 = '\0';
        char *c3 = strchr(c2 + 1, ':');
        if (!c3) continue;
        *c3 = '\0';

        const char *in_use_s = line;
        int sig = atoi(c1 + 1);
        const char *sec_s = c2 + 1;
        const char *ssid_s = c3 + 1;

        if (!ssid_s[0]) continue; /* skip hidden blank SSIDs */

        int in_use = (in_use_s[0] == '*') ? 1 : 0;

        /* Deduplicate multi-BSSID entries: keep active or strongest signal */
        int found = -1;
        for (size_t i = 0; i < g_num_nets; i++) {
            if (strcmp(g_nets[i].ssid, ssid_s) == 0) {
                found = (int)i;
                break;
            }
        }
        if (found >= 0) {
            if (in_use) g_nets[found].in_use = 1;
            if (sig > g_nets[found].signal) g_nets[found].signal = sig;
            continue;
        }
        if (g_num_nets >= MAX_NETS) continue;

        WifiNet *wn = &g_nets[g_num_nets++];
        snprintf(wn->ssid, sizeof(wn->ssid), "%s", ssid_s);
        snprintf(wn->security, sizeof(wn->security), "%s", sec_s[0] ? sec_s : "OPEN");
        wn->signal = sig;
        wn->in_use = in_use;
    }

    qsort(g_nets, g_num_nets, sizeof(WifiNet), cmp_nets);

    XmListDeleteAllItems(g_list);
    if (g_num_nets == 0) {
        XmString item = XmStringCreateLocalized("  (No Wi-Fi networks found - check Wi-Fi Radio or click Rescan)");
        XmListAddItemUnselected(g_list, item, 0);
        XmStringFree(item);
        return;
    }

    for (size_t i = 0; i < g_num_nets; i++) {
        const WifiNet *wn = &g_nets[i];
        const char *bars =
            (wn->signal >= 75) ? "[####]" :
            (wn->signal >= 50) ? "[###.]" :
            (wn->signal >= 25) ? "[##..]" : "[#...]";
        char row[256];
        snprintf(row, sizeof(row), "%c %s %3d%%   %-12.12s  %.120s",
                 wn->in_use ? '*' : ' ',
                 bars,
                 wn->signal,
                 wn->security,
                 wn->ssid);
        XmString item = XmStringCreateLocalized(row);
        XmListAddItemUnselected(g_list, item, 0);
        XmStringFree(item);
        if (wn->in_use) {
            XmListSelectPos(g_list, (int)(i + 1), False);
        }
    }
}

static int get_selected_net_index(void) {
    int *pos_list = NULL;
    int pos_cnt = 0;
    if (!XmListGetSelectedPos(g_list, &pos_list, &pos_cnt) || pos_cnt < 1) {
        return -1;
    }
    int idx = pos_list[0] - 1;
    XtFree((char *)pos_list);
    if (idx < 0 || (size_t)idx >= g_num_nets) return -1;
    return idx;
}

static void on_pwd_modify_verify(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui || g_show_pwd) return;
    XmTextVerifyCallbackStruct *cbs = (XmTextVerifyCallbackStruct *)call_data;
    size_t cur_len = strlen(g_secret_pwd);
    long start = cbs->startPos;
    long end = cbs->endPos;
    if (start < 0) start = 0;
    if (end < start) end = start;
    if ((size_t)start > cur_len) start = (long)cur_len;
    if ((size_t)end > cur_len) end = (long)cur_len;

    int ins_len = (cbs->text && cbs->text->ptr) ? cbs->text->length : 0;
    if ((size_t)(cur_len - (size_t)(end - start) + (size_t)ins_len) >= sizeof(g_secret_pwd) - 1) {
        cbs->doit = False;
        return;
    }

    char updated[256];
    memcpy(updated, g_secret_pwd, (size_t)start);
    if (ins_len > 0) {
        memcpy(updated + start, cbs->text->ptr, (size_t)ins_len);
        for (int i = 0; i < ins_len; i++) {
            cbs->text->ptr[i] = '*';
        }
    }
    strcpy(updated + start + ins_len, g_secret_pwd + end);
    snprintf(g_secret_pwd, sizeof(g_secret_pwd), "%s", updated);
}

static void on_pwd_show_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    if (g_show_pwd && !cbs->set) {
        char *plain = XmTextFieldGetString(g_pwd_tf);
        if (plain) {
            snprintf(g_secret_pwd, sizeof(g_secret_pwd), "%s", plain);
            XtFree(plain);
        }
    }
    g_show_pwd = cbs->set ? 1 : 0;
    g_updating_ui = 1;
    if (g_show_pwd) {
        XmTextFieldSetString(g_pwd_tf, g_secret_pwd);
    } else {
        char stars[256];
        size_t len = strlen(g_secret_pwd);
        if (len >= sizeof(stars)) len = sizeof(stars) - 1;
        memset(stars, '*', len);
        stars[len] = '\0';
        XmTextFieldSetString(g_pwd_tf, stars);
    }
    g_updating_ui = 0;
}

static void on_pwd_connect(Widget w, XtPointer client_data, XtPointer call_data) {
    char pass[256];
    if (g_show_pwd) {
        char *plain = XmTextFieldGetString(g_pwd_tf);
        snprintf(pass, sizeof(pass), "%s", plain ? plain : "");
        if (plain) XtFree(plain);
    } else {
        snprintf(pass, sizeof(pass), "%s", g_secret_pwd);
    }

    XtUnmanageChild(g_pwd_dlg);

    if (!pass[0]) {
        cde_set_label_text(g_msg_lbl, "Connection cancelled (empty password).");
        return;
    }

    char desc[200];
    snprintf(desc, sizeof(desc), "Connecting to %s", g_pending_ssid);
    char *argv[] = {
        "/usr/bin/nmcli", "device", "wifi", "connect", g_pending_ssid,
        "password", pass, NULL
    };
    start_bg_cmd(argv, desc, 0, NULL);
}

static void on_pwd_cancel(Widget w, XtPointer client_data, XtPointer call_data) {
    XtUnmanageChild(g_pwd_dlg);
}

static void prompt_password_for_ssid(const char *ssid) {
    snprintf(g_pending_ssid, sizeof(g_pending_ssid), "%s", ssid);
    g_secret_pwd[0] = '\0';
    g_show_pwd = 0;

    if (!g_pwd_dlg) {
        Arg args[4];
        int n = 0;
        XtSetArg(args[n], XmNtitle, "Wi-Fi Network Password"); n++;
        XtSetArg(args[n], XmNautoUnmanage, False); n++;
        g_pwd_dlg = XmCreateFormDialog(g_toplevel, "pwdDialog", args, n);

        XtVaSetValues(g_pwd_dlg, XmNmarginWidth, 14, XmNmarginHeight, 14, NULL);

        g_pwd_prompt_lbl = XtVaCreateManagedWidget(
            "pwdPrompt", xmLabelWidgetClass, g_pwd_dlg,
            XmNtopAttachment, XmATTACH_FORM,
            XmNleftAttachment, XmATTACH_FORM,
            XmNrightAttachment, XmATTACH_FORM,
            XmNalignment, XmALIGNMENT_BEGINNING,
            NULL
        );

        g_pwd_tf = XtVaCreateManagedWidget(
            "pwdField", xmTextFieldWidgetClass, g_pwd_dlg,
            XmNcolumns, 32,
            XmNtopAttachment, XmATTACH_WIDGET,
            XmNtopWidget, g_pwd_prompt_lbl,
            XmNtopOffset, 8,
            XmNleftAttachment, XmATTACH_FORM,
            XmNrightAttachment, XmATTACH_FORM,
            NULL
        );
        XtAddCallback(g_pwd_tf, XmNmodifyVerifyCallback, on_pwd_modify_verify, NULL);
        XtAddCallback(g_pwd_tf, XmNactivateCallback, on_pwd_connect, NULL);

        g_pwd_show_tb = XtVaCreateManagedWidget(
            "showPwdTb", xmToggleButtonWidgetClass, g_pwd_dlg,
            XmNtopAttachment, XmATTACH_WIDGET,
            XmNtopWidget, g_pwd_tf,
            XmNtopOffset, 8,
            XmNleftAttachment, XmATTACH_FORM,
            NULL
        );
        cde_set_label_text(g_pwd_show_tb, "Show password");
        XtAddCallback(g_pwd_show_tb, XmNvalueChangedCallback, on_pwd_show_toggled, NULL);

        Widget cancel_b = XtVaCreateManagedWidget(
            "pwdCancel", xmPushButtonWidgetClass, g_pwd_dlg,
            XmNtopAttachment, XmATTACH_WIDGET,
            XmNtopWidget, g_pwd_show_tb,
            XmNtopOffset, 12,
            XmNbottomAttachment, XmATTACH_FORM,
            XmNrightAttachment, XmATTACH_FORM,
            XmNmarginWidth, 12,
            XmNmarginHeight, 4,
            NULL
        );
        cde_set_label_text(cancel_b, "Cancel");
        XtAddCallback(cancel_b, XmNactivateCallback, on_pwd_cancel, NULL);

        Widget ok_b = XtVaCreateManagedWidget(
            "pwdConnect", xmPushButtonWidgetClass, g_pwd_dlg,
            XmNtopAttachment, XmATTACH_WIDGET,
            XmNtopWidget, g_pwd_show_tb,
            XmNtopOffset, 12,
            XmNbottomAttachment, XmATTACH_FORM,
            XmNrightAttachment, XmATTACH_WIDGET,
            XmNrightWidget, cancel_b,
            XmNrightOffset, 10,
            XmNmarginWidth, 14,
            XmNmarginHeight, 4,
            NULL
        );
        cde_set_label_text(ok_b, "Connect");
        XtAddCallback(ok_b, XmNactivateCallback, on_pwd_connect, NULL);

        cde_theme_widget_tree(g_pwd_dlg, &g_pal, g_pal.bg_window);
        XtVaSetValues(g_pwd_show_tb, XmNselectColor, g_pal.accent_on, NULL);
    }

    char prompt[200];
    snprintf(prompt, sizeof(prompt), "Enter WPA/WPA2/WPA3 password for \"%s\":", ssid);
    cde_set_label_text(g_pwd_prompt_lbl, prompt);

    g_updating_ui = 1;
    XmToggleButtonSetState(g_pwd_show_tb, False, False);
    XmTextFieldSetString(g_pwd_tf, "");
    g_updating_ui = 0;

    XtManageChild(g_pwd_dlg);
    XmProcessTraversal(g_pwd_tf, XmTRAVERSE_CURRENT);
}

static void on_connect_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    int idx = get_selected_net_index();
    if (idx < 0) {
        cde_set_label_text(g_msg_lbl, "Select a Wi-Fi network from the list first.");
        return;
    }
    const WifiNet *wn = &g_nets[idx];
    int is_open = (strcmp(wn->security, "OPEN") == 0 || strcmp(wn->security, "--") == 0);

    if (is_open || has_saved_connection(wn->ssid)) {
        char desc[200];
        snprintf(desc, sizeof(desc), "Connecting to %s", wn->ssid);
        char *argv[] = {"/usr/bin/nmcli", "device", "wifi", "connect", (char *)wn->ssid, NULL};
        start_bg_cmd(argv, desc, !is_open, wn->ssid);
    } else {
        prompt_password_for_ssid(wn->ssid);
    }
}

static void on_disconnect_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    char desc[128];
    snprintf(desc, sizeof(desc), "Disconnecting %s", g_wifi_dev);
    char *argv[] = {"/usr/bin/nmcli", "device", "disconnect", g_wifi_dev, NULL};
    start_bg_cmd(argv, desc, 0, NULL);
}

static void on_rescan_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    cde_set_label_text(g_msg_lbl, "Scanning Wi-Fi channels...");
    XFlush(XtDisplay(g_toplevel));
    refresh_wifi_ui(1);
    cde_set_label_text(g_msg_lbl, "Wi-Fi scan updated.");
}

static void on_wifi_radio_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    char *argv[] = {"/usr/bin/nmcli", "radio", "wifi", cbs->set ? "on" : "off", NULL};
    start_bg_cmd(argv, cbs->set ? "Enabling Wi-Fi radio" : "Disabling Wi-Fi radio", 0, NULL);
}

static void on_editor_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    pid_t pid = fork();
    if (pid == 0) {
        if (fork() == 0) {
            execl("/usr/bin/nm-connection-editor", "nm-connection-editor", (char *)NULL);
            _exit(127);
        }
        _exit(0);
    } else if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
    }
}

static void on_close_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    exit(0);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--demo") == 0) { g_demo_mode = 1; continue; }
        if (strcmp(argv[i], "--wifi-on") == 0) {
            execl("/usr/bin/nmcli", "nmcli", "radio", "wifi", "on", (char *)NULL);
            return 1;
        }
        if (strcmp(argv[i], "--wifi-off") == 0) {
            execl("/usr/bin/nmcli", "nmcli", "radio", "wifi", "off", (char *)NULL);
            return 1;
        }
    }

    XtSetLanguageProc(NULL, NULL, NULL);

    g_toplevel = XtVaAppInitialize(
        &g_app, "CdeWifiManager", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Wi-Fi & Network Connections",
        XmNiconName, "Wi-Fi",
        XmNwidth, 620,
        XmNheight, 430,
        NULL
    );

    cde_init_dark_palette(g_toplevel, "CdeWifiManager", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, g_toplevel,
        XmNmarginWidth, 12,
        XmNmarginHeight, 12,
        NULL
    );

    /* Top status + Wi-Fi radio toggle */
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

    g_wifi_tb = XtVaCreateManagedWidget(
        "wifiToggle", xmToggleButtonWidgetClass, hdr_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(g_wifi_tb, "Wi-Fi Radio");
    XtAddCallback(g_wifi_tb, XmNvalueChangedCallback, on_wifi_radio_toggled, NULL);

    g_status_lbl = XtVaCreateManagedWidget(
        "netStatus", xmLabelWidgetClass, hdr_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, g_wifi_tb,
        XmNrightOffset, 12,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );

    /* Bottom buttons + status bar */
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

    Widget btn_connect = XtVaCreateManagedWidget(
        "btnConnect", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNmarginWidth, 12,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_connect, "Connect");
    XtAddCallback(btn_connect, XmNactivateCallback, on_connect_clicked, NULL);

    Widget btn_disc = XtVaCreateManagedWidget(
        "btnDisc", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_connect,
        XmNleftOffset, 8,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_disc, "Disconnect");
    XtAddCallback(btn_disc, XmNactivateCallback, on_disconnect_clicked, NULL);

    Widget btn_rescan = XtVaCreateManagedWidget(
        "btnRescan", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_disc,
        XmNleftOffset, 8,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_rescan, "Rescan");
    XtAddCallback(btn_rescan, XmNactivateCallback, on_rescan_clicked, NULL);

    Widget btn_adv = XtVaCreateManagedWidget(
        "btnAdv", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_rescan,
        XmNleftOffset, 8,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_adv, "Advanced...");
    XtAddCallback(btn_adv, XmNactivateCallback, on_editor_clicked, NULL);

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
        XmNtopWidget, btn_connect,
        XmNtopOffset, 8,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(g_msg_lbl, "Double-click a network or select one and click Connect.");

    /* Center network list */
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
    cde_set_label_text(cols_lbl, "  Signal         Security      SSID");

    Arg largs[8];
    int ln = 0;
    XtSetArg(largs[ln], XmNselectionPolicy, XmBROWSE_SELECT); ln++;
    XtSetArg(largs[ln], XmNlistSizePolicy, XmCONSTANT); ln++;
    XtSetArg(largs[ln], XmNscrollBarDisplayPolicy, XmAS_NEEDED); ln++;
    XtSetArg(largs[ln], XmNvisibleItemCount, 12); ln++;
    g_list = XmCreateScrolledList(list_form, "wifiList", largs, ln);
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
    XtVaSetValues(g_wifi_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(cols_lbl, XmNforeground, g_pal.fg_muted, NULL);

    refresh_wifi_ui(0);
    XtRealizeWidget(g_toplevel);
    XtAppMainLoop(g_app);
    return 0;
}
