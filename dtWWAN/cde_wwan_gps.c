/*
 * cde-wwan-gps: Dark OSF/Motif 4G LTE Cellular & GPS Field Deck
 * Controls Sierra Wireless EM7305 WWAN + GPS via ModemManager (mmcli) & NetworkManager.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <ctype.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_SMS 64

static XtAppContext g_app;
static CdeDarkPalette g_pal;

static Widget g_modem_hdr_lbl = NULL;
static Widget g_sig_bar_lbl   = NULL;
static Widget g_net_det_lbl   = NULL;
static Widget g_gps_coord_lbl = NULL;
static Widget g_gps_det_lbl   = NULL;
static Widget g_sms_list      = NULL;
static Widget g_sms_body_txt  = NULL;
static Widget g_status_lbl    = NULL;

static int g_modem_idx = -1;
static int g_demo_mode = 0;
static int g_sms_ids[MAX_SMS];
static int g_sms_count = 0;
static char g_last_coords[128] = "";

static int read_cmd_out(char *const argv[], char *buf, size_t bufsz) {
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

/* Parse key=value lines from `mmcli -K` output */
static int find_kv_line(const char *hay, const char *key, char *out, size_t out_sz) {
    out[0] = '\0';
    size_t klen = strlen(key);
    const char *p = hay;
    while (p && *p) {
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, key, klen) == 0) {
            const char *sep = p + klen;
            while (*sep == ' ' || *sep == '\t') sep++;
            if (*sep == ':') {
                sep++;
                while (*sep == ' ' || *sep == '\t') sep++;
                size_t i = 0;
                while (sep[i] && sep[i] != '\n' && sep[i] != '\r' && i + 1 < out_sz) {
                    out[i] = sep[i];
                    i++;
                }
                out[i] = '\0';
                if (strcmp(out, "--") == 0) out[0] = '\0';
                return out[0] ? 0 : -1;
            }
        }
        const char *nl = strchr(p, '\n');
        p = nl ? (nl + 1) : NULL;
    }
    return -1;
}

static int detect_modem_index(void) {
    char out[4096];
    char *argv[] = {"/usr/bin/mmcli", "-L", NULL};
    if (read_cmd_out(argv, out, sizeof(out)) != 0) return -1;
    const char *m = strstr(out, "/Modem/");
    if (!m) return -1;
    return atoi(m + 7);
}

static void refresh_sms_list(void) {
    XmListDeleteAllItems(g_sms_list);
    g_sms_count = 0;
    if (g_modem_idx < 0) return;

    char mid[16], out[8192];
    snprintf(mid, sizeof(mid), "%d", g_modem_idx);
    char *argv[] = {"/usr/bin/mmcli", "-m", mid, "--messaging-list-sms", NULL};
    if (read_cmd_out(argv, out, sizeof(out)) != 0) return;

    const char *p = out;
    while ((p = strstr(p, "/SMS/")) != NULL && g_sms_count < MAX_SMS) {
        p += 5;
        int sid = atoi(p);
        g_sms_ids[g_sms_count] = sid;

        char sid_str[16], sout[2048], num[64] = "", state[64] = "";
        snprintf(sid_str, sizeof(sid_str), "%d", sid);
        char *sargv[] = {"/usr/bin/mmcli", "-s", sid_str, "-K", NULL};
        if (read_cmd_out(sargv, sout, sizeof(sout)) == 0) {
            find_kv_line(sout, "sms.content.number", num, sizeof(num));
            find_kv_line(sout, "sms.properties.state", state, sizeof(state));
        }

        char row[160];
        snprintf(row, sizeof(row), "SMS #%d   From: %-18s [%s]",
                 sid, num[0] ? num : "Unknown", state[0] ? state : "stored");
        XmString xms = XmStringCreateLocalized(row);
        XmListAddItemUnselected(g_sms_list, xms, 0);
        XmStringFree(xms);
        g_sms_count++;
    }

    if (g_sms_count == 0) {
        XmString xms = XmStringCreateLocalized("(No SMS messages stored on modem / SIM)");
        XmListAddItemUnselected(g_sms_list, xms, 0);
        XmStringFree(xms);
    }
}

static void refresh_wwan_ui(void) {
    if (g_demo_mode) {
        cde_set_label_text(g_modem_hdr_lbl, "Modem #0:  Sierra Wireless EM7305   —   State: connected");
        cde_set_label_text(g_sig_bar_lbl,   "[#################...]   84%   |   Carrier: FieldNet LTE   |   Tech: lte");
        cde_set_label_text(g_net_det_lbl,   "IMEI: 359225050000001   |   WWAN Interface: wwan0 (NetworkManager)");
        snprintf(g_last_coords, sizeof(g_last_coords), "41.6698, -72.7271");
        cde_set_label_text(g_gps_coord_lbl, "GPS Fix:  LAT 41.6698 N    LON -72.7271 W   (FN31pr — W1AW HQ)");
        cde_set_label_text(g_gps_det_lbl,   "Altitude: 54.2 m   |   UTC Fix Time: 21:15:00 UTC (3D GNSS Lock)");
        XmListDeleteAllItems(g_sms_list);
        const char *rows[] = {
            "SMS #1   From: +18605550142       [received]",
            "SMS #2   From: +18605550199       [received]",
        };
        for (int i = 0; i < 2; i++) {
            XmString xms = XmStringCreateLocalized((char *)rows[i]);
            XmListAddItemUnselected(g_sms_list, xms, 0);
            XmStringFree(xms);
        }
        XmListSelectPos(g_sms_list, 1, False);
        XmTextFieldSetString(g_sms_body_txt, "Field telemetry link nominal on 14.074 MHz & LTE fallback active.");
        return;
    }

    g_modem_idx = detect_modem_index();
    if (g_modem_idx < 0) {
        cde_set_label_text(g_modem_hdr_lbl, "Modem:  Sierra Wireless EM7305 (USB 1199:9041) — Waiting for ModemManager");
        cde_set_label_text(g_sig_bar_lbl,   "Signal: [....................]   0%  (Offline / Radio Sleeping)");
        cde_set_label_text(g_net_det_lbl,   "Check SIM card tray or click Enable Radio to wake WWAN transceiver.");
        cde_set_label_text(g_gps_coord_lbl, "GPS Fix:  No active GNSS fix");
        cde_set_label_text(g_gps_det_lbl,   "Altitude: --   |   Speed: --   |   UTC: --");
        return;
    }

    char mid[16], mout[16384];
    snprintf(mid, sizeof(mid), "%d", g_modem_idx);
    char *margv[] = {"/usr/bin/mmcli", "-m", mid, "-K", NULL};
    read_cmd_out(margv, mout, sizeof(mout));

    char model[64] = "", state[64] = "", sig_s[32] = "", tech[64] = "", op_name[64] = "", imei[64] = "", fail[64] = "";
    find_kv_line(mout, "modem.generic.model", model, sizeof(model));
    find_kv_line(mout, "modem.generic.state", state, sizeof(state));
    find_kv_line(mout, "modem.generic.signal-quality.value", sig_s, sizeof(sig_s));
    find_kv_line(mout, "modem.generic.access-technologies.value[1]", tech, sizeof(tech));
    find_kv_line(mout, "modem.3gpp.operator-name", op_name, sizeof(op_name));
    find_kv_line(mout, "modem.generic.equipment-identifier", imei, sizeof(imei));
    find_kv_line(mout, "modem.generic.state-failed-reason", fail, sizeof(fail));

    int sig = atoi(sig_s);
    if (sig < 0) sig = 0;
    if (sig > 100) sig = 100;

    char hdr[220];
    snprintf(hdr, sizeof(hdr), "Modem #%d:  %s   —   State: %s%s%s",
             g_modem_idx,
             model[0] ? model : "Sierra Wireless EM7305",
             state[0] ? state : "detected",
             fail[0] ? " (" : "",
             fail[0] ? fail : "");
    if (fail[0]) strncat(hdr, ")", sizeof(hdr) - strlen(hdr) - 1);
    cde_set_label_text(g_modem_hdr_lbl, hdr);

    char bar[96];
    int filled = (sig * 20 + 50) / 100;
    bar[0] = '[';
    for (int i = 0; i < 20; i++) bar[1 + i] = (i < filled) ? '#' : '.';
    snprintf(bar + 21, sizeof(bar) - 21, "]  %3d%%   |   Carrier: %s   |   Tech: %s",
             sig, op_name[0] ? op_name : "Searching/None", tech[0] ? tech : "LTE/HSPA");
    cde_set_label_text(g_sig_bar_lbl, bar);

    char det[200];
    snprintf(det, sizeof(det), "IMEI: %s   |   WWAN Interface: wwan0 (NetworkManager)",
             imei[0] ? imei : "N/A");
    cde_set_label_text(g_net_det_lbl, det);

    /* Query GPS location */
    char lout[8192];
    char *largv[] = {"/usr/bin/mmcli", "-m", mid, "--location-get", "-K", NULL};
    if (read_cmd_out(largv, lout, sizeof(lout)) == 0) {
        char lat[64] = "", lon[64] = "", alt[64] = "", utc[64] = "";
        find_kv_line(lout, "modem.location.gps.latitude", lat, sizeof(lat));
        find_kv_line(lout, "modem.location.gps.longitude", lon, sizeof(lon));
        find_kv_line(lout, "modem.location.gps.altitude", alt, sizeof(alt));
        find_kv_line(lout, "modem.location.gps.utc-time", utc, sizeof(utc));

        if (lat[0] && lon[0]) {
            snprintf(g_last_coords, sizeof(g_last_coords), "%s, %s", lat, lon);
            char gtxt[180];
            snprintf(gtxt, sizeof(gtxt), "GPS Fix:  LAT %s    LON %s", lat, lon);
            cde_set_label_text(g_gps_coord_lbl, gtxt);
            char gdet[180];
            snprintf(gdet, sizeof(gdet), "Altitude: %s m   |   UTC Fix Time: %s",
                     alt[0] ? alt : "--", utc[0] ? utc : "--");
            cde_set_label_text(g_gps_det_lbl, gdet);
        } else {
            cde_set_label_text(g_gps_coord_lbl, "GPS Receiver:  Acquiring satellites / No 3D fix yet");
            cde_set_label_text(g_gps_det_lbl,   "Click 'Enable GPS' with clear sky view to stream NMEA coordinates.");
        }
    }

    refresh_sms_list();
}

static void on_modem_cmd(Widget w, XtPointer client_data, XtPointer call_data) {
    int action = (int)(intptr_t)client_data;
    char out[2048];
    if (g_modem_idx < 0 && action != 4) {
        cde_set_label_text(g_status_lbl, "No ModemManager WWAN device currently indexed.");
        return;
    }
    char mid[16];
    snprintf(mid, sizeof(mid), "%d", g_modem_idx);

    if (action == 0) {
        char *argv[] = {"/usr/bin/mmcli", "-m", mid, "-e", NULL};
        read_cmd_out(argv, out, sizeof(out));
        cde_set_label_text(g_status_lbl, out[0] ? out : "Requested modem radio enable.");
    } else if (action == 1) {
        char *argv[] = {"/usr/bin/mmcli", "-m", mid, "-d", NULL};
        read_cmd_out(argv, out, sizeof(out));
        cde_set_label_text(g_status_lbl, out[0] ? out : "Requested modem radio disable.");
    } else if (action == 2) {
        char *argv[] = {"/usr/bin/nmcli", "radio", "wwan", "on", NULL};
        read_cmd_out(argv, out, sizeof(out));
        cde_set_label_text(g_status_lbl, "Enabled NetworkManager WWAN radio.");
    } else if (action == 3) {
        char *argv[] = {"/usr/bin/nmcli", "radio", "wwan", "off", NULL};
        read_cmd_out(argv, out, sizeof(out));
        cde_set_label_text(g_status_lbl, "Disabled NetworkManager WWAN radio.");
    } else if (action == 5) {
        char *argv[] = {"/usr/bin/mmcli", "-m", mid,
                        "--location-enable-gps-raw", "--location-enable-gps-nmea", NULL};
        read_cmd_out(argv, out, sizeof(out));
        cde_set_label_text(g_status_lbl, out[0] ? out : "Enabled Sierra Wireless GNSS/GPS engine.");
    }
    refresh_wwan_ui();
}

static void on_sms_selected(Widget w, XtPointer client_data, XtPointer call_data) {
    XmListCallbackStruct *cbs = (XmListCallbackStruct *)call_data;
    int pos = cbs->item_position - 1;
    if (pos < 0 || pos >= g_sms_count) return;

    char sid_str[16], out[4096], txt[2048] = "";
    snprintf(sid_str, sizeof(sid_str), "%d", g_sms_ids[pos]);
    char *argv[] = {"/usr/bin/mmcli", "-s", sid_str, "-K", NULL};
    if (read_cmd_out(argv, out, sizeof(out)) == 0) {
        find_kv_line(out, "sms.content.text", txt, sizeof(txt));
    }
    XmTextFieldSetString(g_sms_body_txt, txt[0] ? txt : "(Empty SMS payload)");
}

static void on_close_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    exit(0);
}

static void on_timer(XtPointer client_data, XtIntervalId *id) {
    refresh_wwan_ui();
    XtAppAddTimeOut(g_app, 5000, on_timer, NULL);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) { if (strcmp(argv[i], "--demo") == 0) g_demo_mode = 1; }
    XtSetLanguageProc(NULL, NULL, NULL);

    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdeWwanGps", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE 4G LTE Cellular & GPS Deck",
        XmNiconName, "LTE/GPS",
        XmNwidth, 620,
        NULL
    );

    cde_init_dark_palette(toplevel, "CdeWwanGps", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, toplevel,
        XmNmarginWidth, 12,
        XmNmarginHeight, 12,
        NULL
    );

    /* 1. Cellular Modem Frame */
    Widget cell_frame = XtVaCreateManagedWidget(
        "cellFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget cell_rc = XtVaCreateManagedWidget(
        "cellRc", xmRowColumnWidgetClass, cell_frame,
        XmNorientation, XmVERTICAL,
        XmNmarginWidth, 12,
        XmNmarginHeight, 10,
        XmNspacing, 6,
        NULL
    );

    g_modem_hdr_lbl = XtVaCreateManagedWidget("mHdr", xmLabelWidgetClass, cell_rc,
                                              XmNalignment, XmALIGNMENT_BEGINNING, NULL);
    g_sig_bar_lbl   = XtVaCreateManagedWidget("mSig", xmLabelWidgetClass, cell_rc,
                                              XmNalignment, XmALIGNMENT_BEGINNING, NULL);
    g_net_det_lbl   = XtVaCreateManagedWidget("mDet", xmLabelWidgetClass, cell_rc,
                                              XmNalignment, XmALIGNMENT_BEGINNING, NULL);

    Widget btn_rc = XtVaCreateManagedWidget(
        "btnRc", xmRowColumnWidgetClass, cell_rc,
        XmNorientation, XmHORIZONTAL,
        XmNspacing, 8,
        NULL
    );

    const char *blbls[] = {"Enable Modem", "Disable Modem", "WWAN On", "WWAN Off", "Refresh"};
    for (int i = 0; i < 5; i++) {
        Widget pb = XtVaCreateManagedWidget("mBtn", xmPushButtonWidgetClass, btn_rc,
                                            XmNmarginWidth, 8, XmNmarginHeight, 3, NULL);
        cde_set_label_text(pb, blbls[i]);
        XtAddCallback(pb, XmNactivateCallback, on_modem_cmd, (XtPointer)(intptr_t)i);
    }

    /* 2. GPS Frame */
    Widget gps_frame = XtVaCreateManagedWidget(
        "gpsFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, cell_frame,
        XmNtopOffset, 10,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget gps_form = XtVaCreateManagedWidget(
        "gpsForm", xmFormWidgetClass, gps_frame,
        XmNmarginWidth, 12,
        XmNmarginHeight, 10,
        NULL
    );

    g_gps_coord_lbl = XtVaCreateManagedWidget(
        "gpsCoord", xmLabelWidgetClass, gps_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );

    Widget btn_gps = XtVaCreateManagedWidget(
        "btnGps", xmPushButtonWidgetClass, gps_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginWidth, 10,
        NULL
    );
    cde_set_label_text(btn_gps, "Enable GPS");
    XtAddCallback(btn_gps, XmNactivateCallback, on_modem_cmd, (XtPointer)5);

    g_gps_det_lbl = XtVaCreateManagedWidget(
        "gpsDet", xmLabelWidgetClass, gps_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, g_gps_coord_lbl,
        XmNtopOffset, 6,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );

    /* 3. SMS Inbox Frame */
    Widget sms_frame = XtVaCreateManagedWidget(
        "smsFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, gps_frame,
        XmNtopOffset, 10,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget sms_form = XtVaCreateManagedWidget(
        "smsForm", xmFormWidgetClass, sms_frame,
        XmNmarginWidth, 12,
        XmNmarginHeight, 10,
        NULL
    );

    Widget sms_hdr = XtVaCreateManagedWidget(
        "smsHdr", xmLabelWidgetClass, sms_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(sms_hdr, "SMS Messaging Inbox:");

    Arg largs[6];
    int ln = 0;
    XtSetArg(largs[ln], XmNvisibleItemCount, 4); ln++;
    XtSetArg(largs[ln], XmNselectionPolicy, XmBROWSE_SELECT); ln++;
    g_sms_list = XmCreateScrolledList(sms_form, "smsList", largs, ln);
    XtVaSetValues(XtParent(g_sms_list),
                  XmNtopAttachment, XmATTACH_WIDGET,
                  XmNtopWidget, sms_hdr,
                  XmNtopOffset, 6,
                  XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM,
                  NULL);
    XtManageChild(g_sms_list);
    XtAddCallback(g_sms_list, XmNbrowseSelectionCallback, on_sms_selected, NULL);

    g_sms_body_txt = XtVaCreateManagedWidget(
        "smsBody", xmTextFieldWidgetClass, sms_form,
        XmNeditable, False,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, XtParent(g_sms_list),
        XmNtopOffset, 6,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );
    XmTextFieldSetString(g_sms_body_txt, "Select an SMS message above to view contents.");

    /* 4. Footer */
    Widget bot_form = XtVaCreateManagedWidget(
        "botForm", xmFormWidgetClass, main_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, sms_frame,
        XmNtopOffset, 10,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget btn_close = XtVaCreateManagedWidget(
        "btnClose", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginWidth, 14,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_close, "Close");
    XtAddCallback(btn_close, XmNactivateCallback, on_close_cb, NULL);

    g_status_lbl = XtVaCreateManagedWidget(
        "statusLbl", xmLabelWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, btn_close,
        XmNrightOffset, 10,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(g_status_lbl, "Sierra Wireless EM7305 WWAN/GPS deck ready.");

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XtVaSetValues(g_net_det_lbl, XmNforeground, g_pal.fg_muted, NULL);
    XtVaSetValues(g_gps_det_lbl, XmNforeground, g_pal.fg_muted, NULL);
    XtVaSetValues(g_status_lbl,  XmNforeground, g_pal.fg_muted, NULL);

    XtRealizeWidget(toplevel);
    refresh_wwan_ui();
    XtAppAddTimeOut(g_app, 5000, on_timer, NULL);
    XtAppMainLoop(g_app);
    return 0;
}
