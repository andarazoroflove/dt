/*
 * cde-power-manager: Dark OSF/Motif Battery, Power Profile & Backlight Manager
 * Designed for Panasonic Toughbook CF-C2 on CDE / Debian 13.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <signal.h>
#include "cde_iio_sensors.h"
#include <dirent.h>
#include <math.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define BACKLIGHT_DIR "/sys/class/backlight/intel_backlight"
#define POWER_SUPPLY_DIR "/sys/class/power_supply"

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_ac_lbl = NULL;
static Widget g_bat_hdr_lbl = NULL;
static Widget g_bat_bar_lbl = NULL;
static Widget g_bat_detail_lbl = NULL;
static Widget g_bl_val_lbl = NULL;
static Widget g_bl_scale = NULL;
static Widget g_autobl_tb = NULL;
static Widget g_prof_saver_tb = NULL;
static Widget g_prof_bal_tb = NULL;
static Widget g_prof_perf_tb = NULL;
static Widget g_status_lbl = NULL;

static int g_updating_ui = 0;
static long g_last_bl_drag_ms = 0;

static long now_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long)tv.tv_sec * 1000L + (long)(tv.tv_usec / 1000);
}

static int read_sysfs_str(const char *path, char *buf, size_t bufsz) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        if (bufsz > 0) buf[0] = '\0';
        return -1;
    }
    if (!fgets(buf, (int)bufsz, fp)) {
        buf[0] = '\0';
        fclose(fp);
        return -1;
    }
    fclose(fp);
    char *nl = strchr(buf, '\n');
    if (nl) *nl = '\0';
    return 0;
}

static long read_sysfs_long(const char *path, long fallback) {
    char buf[64];
    if (read_sysfs_str(path, buf, sizeof(buf)) != 0) return fallback;
    return atol(buf);
}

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

static int get_backlight_pct(long *raw_out, long *max_out) {
    long max_b = read_sysfs_long(BACKLIGHT_DIR "/max_brightness", 892);
    long cur_b = read_sysfs_long(BACKLIGHT_DIR "/brightness", max_b);
    if (max_b <= 0) max_b = 100;
    if (raw_out) *raw_out = cur_b;
    if (max_out) *max_out = max_b;
    int pct = (int)lround(((double)cur_b * 100.0) / (double)max_b);
    if (pct < 1) pct = 1;
    if (pct > 100) pct = 100;
    return pct;
}

static int set_backlight_pct(int pct) {
    if (pct < 5) pct = 5; /* Never allow accidental 0% black screen */
    if (pct > 100) pct = 100;
    long max_b = read_sysfs_long(BACKLIGHT_DIR "/max_brightness", 892);
    if (max_b <= 0) max_b = 892;
    long target = lround(((double)pct / 100.0) * (double)max_b);
    if (target < 1) target = 1;
    if (target > max_b) target = max_b;

    char val_s[32];
    snprintf(val_s, sizeof(val_s), "%ld", target);
    char *argv[] = {
        "/usr/bin/busctl", "call",
        "org.freedesktop.login1",
        "/org/freedesktop/login1/session/auto",
        "org.freedesktop.login1.Session",
        "SetBrightness", "ssu", "backlight", "intel_backlight", val_s, NULL
    };
    return run_cmd_sync(argv);
}

static void refresh_power_ui(void) {
    g_updating_ui = 1;

    /* 1. AC Status */
    long ac_on = read_sysfs_long(POWER_SUPPLY_DIR "/AC/online", 0);
    cde_set_label_text(g_ac_lbl,
                       ac_on ? "Power Source:  AC Adapter Connected (Mains Online)"
                             : "Power Source:  Running on Battery Power");

    /* 2. Scan BAT* supplies */
    DIR *dir = opendir(POWER_SUPPLY_DIR);
    int found_bat = 0;
    double total_now_wh = 0.0, total_full_wh = 0.0, total_design_wh = 0.0, total_rate_w = 0.0;
    char primary_status[64] = "Unknown";
    char model_summary[128] = "";

    if (dir) {
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL) {
            if (strncmp(ent->d_name, "BAT", 3) != 0) continue;
            char pbuf[512];
            snprintf(pbuf, sizeof(pbuf), "%s/%s/present", POWER_SUPPLY_DIR, ent->d_name);
            if (read_sysfs_long(pbuf, 0) != 1) continue;

            found_bat++;
            char status[64] = "", model[64] = "";
            snprintf(pbuf, sizeof(pbuf), "%s/%s/status", POWER_SUPPLY_DIR, ent->d_name);
            read_sysfs_str(pbuf, status, sizeof(status));
            snprintf(pbuf, sizeof(pbuf), "%s/%s/model_name", POWER_SUPPLY_DIR, ent->d_name);
            read_sysfs_str(pbuf, model, sizeof(model));

            if (found_bat == 1) {
                snprintf(primary_status, sizeof(primary_status), "%s", status[0] ? status : "Present");
                snprintf(model_summary, sizeof(model_summary), "%.32s (%.48s)",
                         ent->d_name, model[0] ? model : "Battery");
            } else {
                size_t cur = strlen(model_summary);
                if (cur + 36 < sizeof(model_summary)) {
                    snprintf(model_summary + cur, sizeof(model_summary) - cur, " + %.32s", ent->d_name);
                }
                if (strcmp(status, "Charging") == 0 || strcmp(status, "Discharging") == 0) {
                    snprintf(primary_status, sizeof(primary_status), "%s", status);
                }
            }

            snprintf(pbuf, sizeof(pbuf), "%s/%s/energy_now", POWER_SUPPLY_DIR, ent->d_name);
            long e_now = read_sysfs_long(pbuf, -1);
            snprintf(pbuf, sizeof(pbuf), "%s/%s/energy_full", POWER_SUPPLY_DIR, ent->d_name);
            long e_full = read_sysfs_long(pbuf, -1);
            snprintf(pbuf, sizeof(pbuf), "%s/%s/energy_full_design", POWER_SUPPLY_DIR, ent->d_name);
            long e_des = read_sysfs_long(pbuf, -1);
            snprintf(pbuf, sizeof(pbuf), "%s/%s/power_now", POWER_SUPPLY_DIR, ent->d_name);
            long p_now = read_sysfs_long(pbuf, 0);

            if (e_now >= 0 && e_full > 0) {
                total_now_wh += (double)e_now / 1e6;
                total_full_wh += (double)e_full / 1e6;
                if (e_des > 0) total_design_wh += (double)e_des / 1e6;
                total_rate_w += (double)p_now / 1e6;
            }
        }
        closedir(dir);
    }

    if (!found_bat || total_full_wh <= 0.01) {
        cde_set_label_text(g_bat_hdr_lbl, "Battery:  No battery detected");
        cde_set_label_text(g_bat_bar_lbl, "[....................]   0%");
        cde_set_label_text(g_bat_detail_lbl, "Running directly from AC power");
    } else {
        int pct = (int)lround((total_now_wh * 100.0) / total_full_wh);
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;

        char hdr[200];
        snprintf(hdr, sizeof(hdr), "Battery:  %s   —   %s (%d%%)",
                 model_summary, primary_status, pct);
        cde_set_label_text(g_bat_hdr_lbl, hdr);

        char bar[64];
        int filled = (pct * 24 + 50) / 100;
        if (filled < 0) filled = 0;
        if (filled > 24) filled = 24;
        bar[0] = '[';
        for (int i = 0; i < 24; i++) bar[1 + i] = (i < filled) ? '#' : '.';
        snprintf(bar + 25, sizeof(bar) - 25, "]  %3d%%", pct);
        cde_set_label_text(g_bat_bar_lbl, bar);

        char est[80] = "";
        if (total_rate_w > 0.25) {
            double hours = 0.0;
            if (strcmp(primary_status, "Discharging") == 0) {
                hours = total_now_wh / total_rate_w;
                int h = (int)hours;
                int m = (int)lround((hours - h) * 60.0);
                if (m == 60) { h++; m = 0; }
                snprintf(est, sizeof(est), "  |  %dh %02dm remaining", h, m);
            } else if (strcmp(primary_status, "Charging") == 0 && total_full_wh > total_now_wh) {
                hours = (total_full_wh - total_now_wh) / total_rate_w;
                int h = (int)hours;
                int m = (int)lround((hours - h) * 60.0);
                if (m == 60) { h++; m = 0; }
                snprintf(est, sizeof(est), "  |  %dh %02dm until full", h, m);
            }
        }

        int health = (total_design_wh > 0.1)
                         ? (int)lround((total_full_wh * 100.0) / total_design_wh)
                         : 100;
        char det[256];
        snprintf(det, sizeof(det),
                 "Energy: %.1f / %.1f Wh   |   Rate: %.1f W   |   Health: %d%%%s",
                 total_now_wh, total_full_wh, total_rate_w, health, est);
        cde_set_label_text(g_bat_detail_lbl, det);
    }

    /* 3. Backlight */
    long raw_bl = 0, max_bl = 0;
    int bl_pct = get_backlight_pct(&raw_bl, &max_bl);
    if (g_bl_scale && now_ms() - g_last_bl_drag_ms > 800) {
        XmScaleSetValue(g_bl_scale, bl_pct);
    }
    if (g_bl_val_lbl) {
        CdeSensorSnapshot snap;
        cde_read_sensors_fast(&snap);
        char bl_txt[128];
        if (snap.lux >= 0.0) {
            snprintf(bl_txt, sizeof(bl_txt),
                     "Display Brightness:  %d%%   (%ld / %ld)   |   Ambient: %.0f lux",
                     bl_pct, raw_bl, max_bl, snap.lux);
        } else {
            snprintf(bl_txt, sizeof(bl_txt), "Display Brightness:  %d%%   (%ld / %ld)",
                     bl_pct, raw_bl, max_bl);
        }
        cde_set_label_text(g_bl_val_lbl, bl_txt);
    }
    if (g_autobl_tb) {
        CdeAutoHwConfig cfg;
        cde_autohw_load(&cfg);
        XmToggleButtonSetState(g_autobl_tb, cfg.auto_brightness ? True : False, False);
    }

    /* 4. Power Profile */
    char prof[64];
    char *pargv[] = {"/usr/bin/powerprofilesctl", "get", NULL};
    if (read_cmd_out(pargv, prof, sizeof(prof)) == 0) {
        char *nl = strchr(prof, '\n');
        if (nl) *nl = '\0';
        XmToggleButtonSetState(g_prof_saver_tb, strcmp(prof, "power-saver") == 0, False);
        XmToggleButtonSetState(g_prof_bal_tb,   strcmp(prof, "balanced") == 0, False);
        XmToggleButtonSetState(g_prof_perf_tb,  strcmp(prof, "performance") == 0, False);
    }

    g_updating_ui = 0;
}

static void on_bl_changed(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    XmScaleCallbackStruct *cbs = (XmScaleCallbackStruct *)call_data;
    long t = now_ms();

    long max_bl = read_sysfs_long(BACKLIGHT_DIR "/max_brightness", 892);
    long est_raw = lround(((double)cbs->value / 100.0) * (double)max_bl);
    char bl_txt[96];
    snprintf(bl_txt, sizeof(bl_txt), "Display Brightness:  %d%%   (%ld / %ld)",
             cbs->value, est_raw, max_bl);
    cde_set_label_text(g_bl_val_lbl, bl_txt);

    if (cbs->reason == XmCR_DRAG) {
        if (t - g_last_bl_drag_ms < 70) return;
    }
    g_last_bl_drag_ms = t;
    set_backlight_pct(cbs->value);
}

static void on_bl_preset(Widget w, XtPointer client_data, XtPointer call_data) {
    int pct = (int)(intptr_t)client_data;
    set_backlight_pct(pct);
    refresh_power_ui();
}

static void on_autobl_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    CdeAutoHwConfig cfg;
    cde_autohw_load(&cfg);
    cfg.auto_brightness = cbs->set ? 1 : 0;
    cde_autohw_save(&cfg);
    if (cfg.auto_brightness) {
        cde_ensure_autohw_daemon();
    }
    cde_set_label_text(g_status_lbl,
                       cfg.auto_brightness
                           ? "Ambient Light Auto-Brightness ENABLED (ROHM ALS sensor)."
                           : "Ambient Light Auto-Brightness disabled (manual slider control).");
    refresh_power_ui();
}

static void on_profile_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    if (!cbs->set) return;
    const char *profile = (const char *)client_data;
    char *argv[] = {"/usr/bin/powerprofilesctl", "set", (char *)profile, NULL};
    if (run_cmd_sync(argv) == 0) {
        char msg[128];
        snprintf(msg, sizeof(msg), "Active CPU power profile set to: %s", profile);
        cde_set_label_text(g_status_lbl, msg);
    }
    refresh_power_ui();
}

static void on_lock_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    char *argv[] = {"/usr/dt/bin/dtaction", "LockDisplay", NULL};
    run_cmd_async(argv);
}

static void on_dpms_off_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    struct timespec ts = {0, 200000000L};
    nanosleep(&ts, NULL); /* brief pause so key/mouse release doesn't immediately wake screen */
    char *argv[] = {"/usr/bin/xset", "dpms", "force", "off", NULL};
    run_cmd_async(argv);
}

static void on_suspend_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    cde_set_label_text(g_status_lbl, "Suspending Toughbook...");
    char *argv[] = {"/usr/bin/systemctl", "suspend", NULL};
    run_cmd_async(argv);
}

static void on_close_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    exit(0);
}

static void on_timer_cb(XtPointer client_data, XtIntervalId *id) {
    refresh_power_ui();
    XtAppAddTimeOut(g_app, 3000, on_timer_cb, NULL);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--brightness-up") == 0) {
            int cur = get_backlight_pct(NULL, NULL);
            return set_backlight_pct(cur + 8) == 0 ? 0 : 1;
        }
        if (strcmp(argv[i], "--brightness-down") == 0) {
            int cur = get_backlight_pct(NULL, NULL);
            return set_backlight_pct(cur - 8) == 0 ? 0 : 1;
        }
        if (strcmp(argv[i], "--brightness-cycle") == 0) {
            int cur = get_backlight_pct(NULL, NULL);
            int next = (cur < 30) ? 50 : (cur < 60) ? 75 : (cur < 90) ? 100 : 25;
            return set_backlight_pct(next) == 0 ? 0 : 1;
        }
        if (strcmp(argv[i], "--set-brightness") == 0 && i + 1 < argc) {
            return set_backlight_pct(atoi(argv[i + 1])) == 0 ? 0 : 1;
        }
        if (strcmp(argv[i], "--auto-brightness-on") == 0 ||
            strcmp(argv[i], "--auto-brightness-off") == 0 ||
            strcmp(argv[i], "--toggle-auto-brightness") == 0) {
            CdeAutoHwConfig cfg;
            cde_autohw_load(&cfg);
            if (strcmp(argv[i], "--auto-brightness-on") == 0) cfg.auto_brightness = 1;
            else if (strcmp(argv[i], "--auto-brightness-off") == 0) cfg.auto_brightness = 0;
            else cfg.auto_brightness = !cfg.auto_brightness;
            cde_autohw_save(&cfg);
            if (cfg.auto_brightness) cde_ensure_autohw_daemon();
            return 0;
        }
    }

    XtSetLanguageProc(NULL, NULL, NULL);

    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdePowerManager", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Power, Battery & Backlight",
        XmNiconName, "Power",
        XmNwidth, 540,
        NULL
    );

    cde_init_dark_palette(toplevel, "CdePowerManager", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, toplevel,
        XmNmarginWidth, 12,
        XmNmarginHeight, 12,
        NULL
    );

    /* 1. Battery & AC Frame */
    Widget bat_frame = XtVaCreateManagedWidget(
        "batFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget bat_rc = XtVaCreateManagedWidget(
        "batRc", xmRowColumnWidgetClass, bat_frame,
        XmNorientation, XmVERTICAL,
        XmNmarginWidth, 12,
        XmNmarginHeight, 10,
        XmNspacing, 6,
        NULL
    );

    g_ac_lbl = XtVaCreateManagedWidget("acLbl", xmLabelWidgetClass, bat_rc,
                                       XmNalignment, XmALIGNMENT_BEGINNING, NULL);
    g_bat_hdr_lbl = XtVaCreateManagedWidget("batHdrLbl", xmLabelWidgetClass, bat_rc,
                                            XmNalignment, XmALIGNMENT_BEGINNING, NULL);
    g_bat_bar_lbl = XtVaCreateManagedWidget("batBarLbl", xmLabelWidgetClass, bat_rc,
                                            XmNalignment, XmALIGNMENT_BEGINNING, NULL);
    g_bat_detail_lbl = XtVaCreateManagedWidget("batDetLbl", xmLabelWidgetClass, bat_rc,
                                               XmNalignment, XmALIGNMENT_BEGINNING, NULL);

    /* 2. Backlight Frame */
    Widget bl_frame = XtVaCreateManagedWidget(
        "blFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, bat_frame,
        XmNtopOffset, 10,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget bl_form = XtVaCreateManagedWidget(
        "blForm", xmFormWidgetClass, bl_frame,
        XmNmarginWidth, 12,
        XmNmarginHeight, 10,
        NULL
    );

    g_bl_val_lbl = XtVaCreateManagedWidget(
        "blValLbl", xmLabelWidgetClass, bl_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );

    g_bl_scale = XtVaCreateManagedWidget(
        "blScale", xmScaleWidgetClass, bl_form,
        XmNorientation, XmHORIZONTAL,
        XmNminimum, 5,
        XmNmaximum, 100,
        XmNvalue, 90,
        XmNshowValue, False,
        XmNscaleHeight, 22,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, g_bl_val_lbl,
        XmNtopOffset, 6,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );
    XtAddCallback(g_bl_scale, XmNvalueChangedCallback, on_bl_changed, NULL);
    XtAddCallback(g_bl_scale, XmNdragCallback, on_bl_changed, NULL);

    Widget preset_rc = XtVaCreateManagedWidget(
        "presetRc", xmRowColumnWidgetClass, bl_form,
        XmNorientation, XmHORIZONTAL,
        XmNspacing, 10,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, g_bl_scale,
        XmNtopOffset, 8,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        NULL
    );

    const int presets[] = {25, 50, 75, 100};
    for (size_t i = 0; i < 4; i++) {
        char lbl[16];
        snprintf(lbl, sizeof(lbl), "%d%%", presets[i]);
        Widget pb = XtVaCreateManagedWidget(
            "presetBtn", xmPushButtonWidgetClass, preset_rc,
            XmNmarginWidth, 10,
            XmNmarginHeight, 3,
            NULL
        );
        cde_set_label_text(pb, lbl);
        XtAddCallback(pb, XmNactivateCallback, on_bl_preset, (XtPointer)(intptr_t)presets[i]);
    }

    g_autobl_tb = XtVaCreateManagedWidget(
        "autoBlTb", xmToggleButtonWidgetClass, preset_rc,
        XmNmarginWidth, 8,
        NULL
    );
    cde_set_label_text(g_autobl_tb, "Auto-Brightness (ALS)");
    XtAddCallback(g_autobl_tb, XmNvalueChangedCallback, on_autobl_toggled, NULL);

    /* 3. CPU Power Profile Frame */
    Widget prof_frame = XtVaCreateManagedWidget(
        "profFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, bl_frame,
        XmNtopOffset, 10,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget prof_form = XtVaCreateManagedWidget(
        "profForm", xmFormWidgetClass, prof_frame,
        XmNmarginWidth, 12,
        XmNmarginHeight, 10,
        NULL
    );

    Widget prof_lbl = XtVaCreateManagedWidget(
        "profLbl", xmLabelWidgetClass, prof_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(prof_lbl, "CPU Power Profile (intel_pstate):");

    Widget radio_box = XmCreateRadioBox(prof_form, "profRadio", NULL, 0);
    XtVaSetValues(radio_box,
                  XmNorientation, XmHORIZONTAL,
                  XmNspacing, 18,
                  XmNtopAttachment, XmATTACH_WIDGET,
                  XmNtopWidget, prof_lbl,
                  XmNtopOffset, 6,
                  XmNbottomAttachment, XmATTACH_FORM,
                  XmNleftAttachment, XmATTACH_FORM,
                  NULL);

    g_prof_saver_tb = XtVaCreateManagedWidget("saverTb", xmToggleButtonWidgetClass, radio_box, NULL);
    cde_set_label_text(g_prof_saver_tb, "Power Saver");
    XtAddCallback(g_prof_saver_tb, XmNvalueChangedCallback, on_profile_toggled, (XtPointer)"power-saver");

    g_prof_bal_tb = XtVaCreateManagedWidget("balTb", xmToggleButtonWidgetClass, radio_box, NULL);
    cde_set_label_text(g_prof_bal_tb, "Balanced");
    XtAddCallback(g_prof_bal_tb, XmNvalueChangedCallback, on_profile_toggled, (XtPointer)"balanced");

    g_prof_perf_tb = XtVaCreateManagedWidget("perfTb", xmToggleButtonWidgetClass, radio_box, NULL);
    cde_set_label_text(g_prof_perf_tb, "Performance");
    XtAddCallback(g_prof_perf_tb, XmNvalueChangedCallback, on_profile_toggled, (XtPointer)"performance");

    XtManageChild(radio_box);

    /* 4. Bottom Action Frame */
    Widget act_frame = XtVaCreateManagedWidget(
        "actFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, prof_frame,
        XmNtopOffset, 10,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget act_form = XtVaCreateManagedWidget(
        "actForm", xmFormWidgetClass, act_frame,
        XmNmarginWidth, 12,
        XmNmarginHeight, 10,
        NULL
    );

    Widget btn_lock = XtVaCreateManagedWidget(
        "btnLock", xmPushButtonWidgetClass, act_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_lock, "Lock Screen");
    XtAddCallback(btn_lock, XmNactivateCallback, on_lock_clicked, NULL);

    Widget btn_dpms = XtVaCreateManagedWidget(
        "btnDpms", xmPushButtonWidgetClass, act_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_lock,
        XmNleftOffset, 8,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_dpms, "Screen Off");
    XtAddCallback(btn_dpms, XmNactivateCallback, on_dpms_off_clicked, NULL);

    Widget btn_susp = XtVaCreateManagedWidget(
        "btnSusp", xmPushButtonWidgetClass, act_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_dpms,
        XmNleftOffset, 8,
        XmNmarginWidth, 12,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_susp, "Suspend");
    XtAddCallback(btn_susp, XmNactivateCallback, on_suspend_clicked, NULL);

    Widget btn_close = XtVaCreateManagedWidget(
        "btnClose", xmPushButtonWidgetClass, act_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginWidth, 14,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_close, "Close");
    XtAddCallback(btn_close, XmNactivateCallback, on_close_clicked, NULL);

    g_status_lbl = XtVaCreateManagedWidget(
        "statusLbl", xmLabelWidgetClass, act_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, btn_lock,
        XmNtopOffset, 8,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(g_status_lbl, "Fn+F1 / Fn+F2 adjusts brightness; Fn+F9 opens Power Manager.");

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    if (g_autobl_tb) XtVaSetValues(g_autobl_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_prof_saver_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_prof_bal_tb,   XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_prof_perf_tb,  XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_bat_detail_lbl, XmNforeground, g_pal.fg_muted, NULL);
    XtVaSetValues(g_status_lbl,     XmNforeground, g_pal.fg_muted, NULL);

    XrmValue from, to;
    const char *mono = "-dt-interface user-medium-r-normal-m*-*-*-*-*-*-*-*-*:";
    from.addr = (char *)mono;
    from.size = (unsigned int)strlen(mono) + 1;
    to.addr = NULL;
    to.size = 0;
    if (XtConvertAndStore(g_bat_bar_lbl, XmRString, &from, XmRFontList, &to) && to.addr) {
        XtVaSetValues(g_bat_bar_lbl, XmNfontList, *(XmFontList *)to.addr, NULL);
    }

    refresh_power_ui();
    XtRealizeWidget(toplevel);
    XtAppAddTimeOut(g_app, 3000, on_timer_cb, NULL);
    XtAppMainLoop(g_app);
    return 0;
}
