/*
 * cde-drives: Dark OSF/Motif Removable Media & Partition Mounter for CDE
 * Manages SD/MMC cards (O2 Micro reader), USB drives, and partitions via udisksctl & dtfile.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <ctype.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_VOLS 64

typedef struct {
    char name[64];
    char devpath[96];
    char size[32];
    char fstype[32];
    char label[64];
    char mountpoint[256];
    char tran[32];
    int  removable;
} BlockVol;

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_list = NULL;
static Widget g_automount_tb = NULL;
static Widget g_show_all_tb = NULL;
static Widget g_status_lbl = NULL;
static uint64_t g_last_sig = 0;

static int load_automount_pref(void) {
    const char *home = getenv("HOME");
    if (!home || !home[0]) home = "/tmp";
    char path[512];
    snprintf(path, sizeof(path), "%s/.config/cde-applets/automount.conf", home);
    FILE *fp = fopen(path, "r");
    if (!fp) return 1;
    int enabled = 1;
    char line[128];
    while (fgets(line, sizeof(line), fp)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = line, *v = eq + 1;
        while (*k && isspace((unsigned char)*k)) k++;
        while (*v && isspace((unsigned char)*v)) v++;
        if (strncmp(k, "automount", 9) == 0) enabled = (atoi(v) != 0);
    }
    fclose(fp);
    return enabled;
}

static void save_automount_pref(int enabled) {
    const char *home = getenv("HOME");
    if (!home || !home[0]) home = "/tmp";
    char dir[480], path[512];
    snprintf(dir, sizeof(dir), "%s/.config/cde-applets", home);
    mkdir(dir, 0755);
    snprintf(path, sizeof(path), "%s/automount.conf", dir);
    FILE *fp = fopen(path, "w");
    if (fp) {
        fprintf(fp, "automount=%d\n", enabled ? 1 : 0);
        fclose(fp);
    }
}

static BlockVol g_vols[MAX_VOLS];
static int g_vol_count = 0;
static int g_selected = -1;
static int g_demo_mode = 0;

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

static void extract_pair(const char *line, const char *key, char *out, size_t sz) {
    out[0] = '\0';
    char pat[64];
    snprintf(pat, sizeof(pat), "%s=\"", key);
    const char *p = strstr(line, pat);
    if (!p) return;
    p += strlen(pat);
    size_t i = 0;
    while (p[i] && p[i] != '"' && i + 1 < sz) {
        out[i] = p[i];
        i++;
    }
    out[i] = '\0';
}

static uint64_t fnv1a_str(const char *s) {
    uint64_t h = 1469598103934665603ULL;
    while (*s) {
        h ^= (unsigned char)*s++;
        h *= 1099511628211ULL;
    }
    return h;
}

static void refresh_volumes(void) {
    if (g_demo_mode) {
        XmListDeleteAllItems(g_list);
        static const char *drows[] = {
            "/dev/mmcblk0p1  128G     exfat    FIELD_SDXC          /media/user/FIELD_SDXC",
            "/dev/sdb1        64G     vfat     CDE_INSTALL_USB     /media/user/CDE_INSTALL_USB",
            "/dev/sdc1       1.8T     ext4     WORKSTATION_ARCHIVE (unmounted)",
        };
        g_vol_count = 3;
        for (int i = 0; i < 3; i++) {
            XmString xms = XmStringCreateLocalized((char *)drows[i]);
            XmListAddItemUnselected(g_list, xms, 0);
            XmStringFree(xms);
        }
        XmListSelectPos(g_list, 1, False);
        g_selected = 0;
        return;
    }

    char prev_dev[96] = "";
    if (g_selected >= 0 && g_selected < g_vol_count) {
        snprintf(prev_dev, sizeof(prev_dev), "%s", g_vols[g_selected].devpath);
    }

    XmListDeleteAllItems(g_list);
    g_vol_count = 0;
    g_selected = -1;

    int show_all = g_show_all_tb ? XmToggleButtonGetState(g_show_all_tb) : 0;
    char out[16384];
    char *argv[] = {
        "/usr/bin/lsblk", "-P", "-o",
        "NAME,RM,HOTPLUG,SIZE,TYPE,FSTYPE,LABEL,MOUNTPOINT,TRAN", NULL
    };
    if (read_cmd_out(argv, out, sizeof(out)) != 0) return;
    g_last_sig = fnv1a_str(out);

    int restore_idx = 0;
    char *save = NULL;
    for (char *line = strtok_r(out, "\n", &save); line && g_vol_count < MAX_VOLS; line = strtok_r(NULL, "\n", &save)) {
        char name[64], rm[8], hot[8], size[32], type[32], fs[32], lbl[64], mp[256], tran[32];
        extract_pair(line, "NAME", name, sizeof(name));
        extract_pair(line, "RM", rm, sizeof(rm));
        extract_pair(line, "HOTPLUG", hot, sizeof(hot));
        extract_pair(line, "SIZE", size, sizeof(size));
        extract_pair(line, "TYPE", type, sizeof(type));
        extract_pair(line, "FSTYPE", fs, sizeof(fs));
        extract_pair(line, "LABEL", lbl, sizeof(lbl));
        extract_pair(line, "MOUNTPOINT", mp, sizeof(mp));
        extract_pair(line, "TRAN", tran, sizeof(tran));

        if (strcmp(type, "loop") == 0) continue;
        if (strcmp(mp, "[SWAP]") == 0) continue;

        int is_rem = (strcmp(rm, "1") == 0 || strcmp(hot, "1") == 0 ||
                      strcmp(tran, "usb") == 0 || strcmp(tran, "mmc") == 0 ||
                      strncmp(name, "mmcblk", 6) == 0);

        /* Show partitions with filesystems or removable disks */
        if (!show_all && !is_rem) continue;
        if (strcmp(type, "disk") == 0 && !is_rem) continue;
        /* Hide parent disk row when removable partition exists unless Show Internal Volumes is checked */
        if (!show_all && strcmp(type, "disk") == 0 && fs[0] == '\0') continue;

        BlockVol *v = &g_vols[g_vol_count++];
        snprintf(v->name, sizeof(v->name), "%s", name);
        snprintf(v->devpath, sizeof(v->devpath), "/dev/%s", name);
        snprintf(v->size, sizeof(v->size), "%s", size[0] ? size : "--");
        snprintf(v->fstype, sizeof(v->fstype), "%s", fs[0] ? fs : type);
        snprintf(v->label, sizeof(v->label), "%s", lbl[0] ? lbl : (is_rem ? "Removable Media" : "Volume"));
        snprintf(v->mountpoint, sizeof(v->mountpoint), "%s", mp);
        snprintf(v->tran, sizeof(v->tran), "%s", tran);
        v->removable = is_rem;

        if (prev_dev[0] && strcmp(v->devpath, prev_dev) == 0) {
            restore_idx = g_vol_count;
        }

        char row[384];
        snprintf(row, sizeof(row), "%-11s  %-7s  %-7s  %-18s  %s",
                 v->devpath, v->size, v->fstype, v->label,
                 v->mountpoint[0] ? v->mountpoint : "(unmounted)");
        XmString xms = XmStringCreateLocalized(row);
        XmListAddItemUnselected(g_list, xms, 0);
        XmStringFree(xms);
    }

    if (g_vol_count == 0) {
        XmString xms = XmStringCreateLocalized(
            "No removable SD/MMC or USB media inserted. (Check 'Show Internal' to inspect disk)");
        XmListAddItemUnselected(g_list, xms, 0);
        XmStringFree(xms);
    } else {
        XmListSelectPos(g_list, restore_idx > 0 ? restore_idx : 1, True);
    }
}

static void on_poll_tick(XtPointer client_data, XtIntervalId *id) {
    (void)client_data; (void)id;
    char out[16384];
    char *argv[] = {
        "/usr/bin/lsblk", "-P", "-o",
        "NAME,RM,HOTPLUG,SIZE,TYPE,FSTYPE,LABEL,MOUNTPOINT,TRAN", NULL
    };
    if (read_cmd_out(argv, out, sizeof(out)) == 0) {
        uint64_t sig = fnv1a_str(out);
        if (sig != g_last_sig) {
            refresh_volumes();
        }
    }
    XtAppAddTimeOut(g_app, 1500, on_poll_tick, NULL);
}

static void on_sel_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    XmListCallbackStruct *cbs = (XmListCallbackStruct *)call_data;
    int idx = cbs->item_position - 1;
    if (idx >= 0 && idx < g_vol_count) g_selected = idx;
}

static void on_action_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    int act = (int)(intptr_t)client_data;
    if (act == 4) {
        refresh_volumes();
        cde_set_label_text(g_status_lbl, "Rescanned block storage devices.");
        return;
    }
    if (g_selected < 0 || g_selected >= g_vol_count) {
        cde_set_label_text(g_status_lbl, "Select a storage volume from the list first.");
        return;
    }

    BlockVol *v = &g_vols[g_selected];
    char out[2048];
    if (act == 0) {
        char *argv[] = {"/usr/bin/udisksctl", "mount", "-b", v->devpath, NULL};
        read_cmd_out(argv, out, sizeof(out));
        cde_set_label_text(g_status_lbl, out[0] ? out : "Mount command completed.");
        refresh_volumes();
    } else if (act == 1) {
        char *argv[] = {"/usr/bin/udisksctl", "unmount", "-b", v->devpath, NULL};
        read_cmd_out(argv, out, sizeof(out));
        cde_set_label_text(g_status_lbl, out[0] ? out : "Volume unmounted cleanly.");
        refresh_volumes();
    } else if (act == 2) {
        if (!v->mountpoint[0]) {
            cde_set_label_text(g_status_lbl, "Volume is not mounted yet — click Mount first.");
            return;
        }
        pid_t p = fork();
        if (p == 0) {
            setsid();
            execl("/usr/dt/bin/dtfile", "dtfile", "-folder", v->mountpoint, NULL);
            _exit(127);
        }
        char msg[320];
        snprintf(msg, sizeof(msg), "Opened %s in CDE File Manager (dtfile).", v->mountpoint);
        cde_set_label_text(g_status_lbl, msg);
    } else if (act == 3) {
        if (v->mountpoint[0]) {
            char *uargv[] = {"/usr/bin/udisksctl", "unmount", "-b", v->devpath, NULL};
            read_cmd_out(uargv, out, sizeof(out));
        }
        char *pargv[] = {"/usr/bin/udisksctl", "power-off", "-b", v->devpath, NULL};
        read_cmd_out(pargv, out, sizeof(out));
        cde_set_label_text(g_status_lbl, out[0] ? out : "Safely powered off media for removal.");
        refresh_volumes();
    }
}

static void on_toggle_all(Widget w, XtPointer client_data, XtPointer call_data) {
    refresh_volumes();
}

static void on_toggle_automount(Widget w, XtPointer client_data, XtPointer call_data) {
    int st = XmToggleButtonGetState(w) ? 1 : 0;
    save_automount_pref(st);
    cde_set_label_text(g_status_lbl, st
        ? "Automount enabled: USB & SD media will mount automatically under /media/$USER/."
        : "Automount paused: newly inserted drives will wait for manual Mount.");
}

static void on_close_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    exit(0);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) { if (strcmp(argv[i], "--demo") == 0) g_demo_mode = 1; }
    XtSetLanguageProc(NULL, NULL, NULL);

    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdeDrives", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Removable Media & Drive Mounter",
        XmNiconName, "Drives",
        XmNwidth, 650,
        NULL
    );

    cde_init_dark_palette(toplevel, "CdeDrives", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, toplevel,
        XmNmarginWidth, 12,
        XmNmarginHeight, 12,
        NULL
    );

    Widget hdr = XtVaCreateManagedWidget(
        "hdrLbl", xmLabelWidgetClass, main_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(hdr, "O2 Micro SD/MMC Slot & USB Storage Volumes:");

    g_show_all_tb = XtVaCreateManagedWidget(
        "showAllTb", xmToggleButtonWidgetClass, main_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(g_show_all_tb, "Show Internal");
    XtAddCallback(g_show_all_tb, XmNvalueChangedCallback, on_toggle_all, NULL);

    g_automount_tb = XtVaCreateManagedWidget(
        "autoMountTb", xmToggleButtonWidgetClass, main_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, g_show_all_tb,
        XmNrightOffset, 10,
        XmNset, load_automount_pref() ? True : False,
        NULL
    );
    cde_set_label_text(g_automount_tb, "Automount USB/SD");
    XtAddCallback(g_automount_tb, XmNvalueChangedCallback, on_toggle_automount, NULL);

    Widget lframe = XtVaCreateManagedWidget(
        "listFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, hdr,
        XmNtopOffset, 8,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Arg largs[6];
    int ln = 0;
    XtSetArg(largs[ln], XmNvisibleItemCount, 8); ln++;
    XtSetArg(largs[ln], XmNselectionPolicy, XmBROWSE_SELECT); ln++;
    g_list = XmCreateScrolledList(lframe, "volList", largs, ln);
    XtManageChild(g_list);
    XtAddCallback(g_list, XmNbrowseSelectionCallback, on_sel_cb, NULL);

    Widget bframe = XtVaCreateManagedWidget(
        "btnFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, lframe,
        XmNtopOffset, 10,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget bform = XtVaCreateManagedWidget(
        "btnForm", xmFormWidgetClass, bframe,
        XmNmarginWidth, 10,
        XmNmarginHeight, 8,
        NULL
    );

    Widget brc = XtVaCreateManagedWidget(
        "btnRc", xmRowColumnWidgetClass, bform,
        XmNorientation, XmHORIZONTAL,
        XmNspacing, 8,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        NULL
    );

    const char *acts[] = {"Mount", "Unmount", "Open in dtfile", "Safe Eject", "Refresh"};
    for (int i = 0; i < 5; i++) {
        Widget pb = XtVaCreateManagedWidget("actBtn", xmPushButtonWidgetClass, brc,
                                            XmNmarginWidth, 10, XmNmarginHeight, 4, NULL);
        cde_set_label_text(pb, acts[i]);
        XtAddCallback(pb, XmNactivateCallback, on_action_cb, (XtPointer)(intptr_t)i);
    }

    Widget btn_close = XtVaCreateManagedWidget(
        "btnClose", xmPushButtonWidgetClass, bform,
        XmNtopAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginWidth, 14,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(btn_close, "Close");
    XtAddCallback(btn_close, XmNactivateCallback, on_close_cb, NULL);

    g_status_lbl = XtVaCreateManagedWidget(
        "statusLbl", xmLabelWidgetClass, bform,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, brc,
        XmNtopOffset, 8,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    {
        const char *u = getenv("USER");
        char smsg[256];
        snprintf(smsg, sizeof(smsg), "USB & SD/MMC media automounts under /media/%s/. Select a volume to Open or Safe Eject.", (u && u[0]) ? u : "user");
        cde_set_label_text(g_status_lbl, smsg);
    }

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XtVaSetValues(g_show_all_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_automount_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_status_lbl, XmNforeground, g_pal.fg_muted, NULL);

    XtRealizeWidget(toplevel);
    refresh_volumes();
    XtAppAddTimeOut(g_app, 1500, on_poll_tick, NULL);
    XtAppMainLoop(g_app);
    return 0;
}
