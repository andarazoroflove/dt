/*
 * cde-audio-mixer: Dark OSF/Motif Audio Mixer for CDE on Toughbook CF-C2
 * Controls PipeWire default sink & Realtek ALC269VC (card PCH) ALSA channels.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <ctype.h>
#include <math.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

typedef enum {
    CH_PIPEWIRE = 0,
    CH_ALSA_PVOL_PSWITCH,
    CH_ALSA_PVOL_ONLY,
    CH_ALSA_CVOL_CSWITCH
} ChannelKind;

typedef struct {
    const char *label;
    const char *alsa_name;
    ChannelKind kind;
    int has_mute;
    Widget scale;
    Widget val_label;
    Widget mute_tb;
    int cur_vol;
    int cur_muted;
    long last_drag_ms;
} MixerStrip;

static MixerStrip g_strips[] = {
    {"Output",    NULL,                 CH_PIPEWIRE,          1, NULL, NULL, NULL, 85,  0, 0},
    {"Master",    "Master",             CH_ALSA_PVOL_PSWITCH, 1, NULL, NULL, NULL, 100, 0, 0},
    {"Speaker",   "Speaker",            CH_ALSA_PVOL_PSWITCH, 1, NULL, NULL, NULL, 100, 0, 0},
    {"Headphone", "Headphone",          CH_ALSA_PVOL_PSWITCH, 1, NULL, NULL, NULL, 100, 0, 0},
    {"PCM",       "PCM",                CH_ALSA_PVOL_ONLY,    0, NULL, NULL, NULL, 100, 0, 0},
    {"Mic In",    "Capture",            CH_ALSA_CVOL_CSWITCH, 1, NULL, NULL, NULL, 100, 0, 0},
    {"Mic Boost", "Internal Mic Boost", CH_ALSA_PVOL_ONLY,    0, NULL, NULL, NULL, 100, 0, 0},
};
#define NUM_STRIPS (sizeof(g_strips) / sizeof(g_strips[0]))

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_automute_tb = NULL;
static Widget g_status_lbl = NULL;
static int g_updating_ui = 0;
static long g_last_user_action_ms = 0;

static long now_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long)tv.tv_sec * 1000L + (long)(tv.tv_usec / 1000);
}

static void run_cmd_sync(char *const argv[]) {
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = -1;
        execvp(argv[0], argv);
        (void)devnull;
        _exit(127);
    } else if (pid > 0) {
        int status = 0;
        waitpid(pid, &status, 0);
    }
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
        int status = 0;
        waitpid(pid, &status, 0);
    }
}

static int read_cmd_output(char *const argv[], char *buf, size_t bufsz) {
    int pipefd[2];
    if (bufsz == 0) return -1;
    buf[0] = '\0';
    if (pipe(pipefd) != 0) return -1;

    pid_t pid = fork();
    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        execvp(argv[0], argv);
        _exit(127);
    } else if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    close(pipefd[1]);
    size_t total = 0;
    while (total + 1 < bufsz) {
        ssize_t n = read(pipefd[0], buf + total, bufsz - 1 - total);
        if (n <= 0) break;
        total += (size_t)n;
    }
    buf[total] = '\0';
    close(pipefd[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void read_pipewire_state(int *vol_out, int *muted_out) {
    char out[512];
    char *argv[] = {"/usr/bin/wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", NULL};
    if (read_cmd_output(argv, out, sizeof(out)) == 0) {
        const char *p = strstr(out, "Volume:");
        if (p) {
            double v = atof(p + 7);
            int pct = (int)lround(v * 100.0);
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            *vol_out = pct;
        }
        *muted_out = (strstr(out, "[MUTED]") != NULL) ? 1 : 0;
    }
}

static void read_alsa_strip_state(MixerStrip *st) {
    char out[2048];
    char *argv[] = {"/usr/bin/amixer", "-c", "PCH", "sget", (char *)st->alsa_name, NULL};
    if (read_cmd_output(argv, out, sizeof(out)) != 0) return;

    /* Find first [NN%] */
    const char *p = out;
    while ((p = strchr(p, '[')) != NULL) {
        if (isdigit((unsigned char)p[1])) {
            int val = atoi(p + 1);
            const char *close_b = strchr(p, ']');
            if (close_b && close_b > p && close_b[-1] == '%') {
                if (val < 0) val = 0;
                if (val > 100) val = 100;
                st->cur_vol = val;
                break;
            }
        }
        p++;
    }

    if (st->has_mute) {
        if (strstr(out, "[off]") != NULL) {
            st->cur_muted = 1;
        } else if (strstr(out, "[on]") != NULL) {
            st->cur_muted = 0;
        }
    }
}

static int read_automute_enabled(void) {
    char out[1024];
    char *argv[] = {"/usr/bin/amixer", "-c", "PCH", "sget", "Auto-Mute Mode", NULL};
    if (read_cmd_output(argv, out, sizeof(out)) == 0) {
        if (strstr(out, "Item0: 'Enabled'") != NULL) return 1;
    }
    return 0;
}

static void update_strip_label(MixerStrip *st) {
    char txt[32];
    if (st->has_mute && st->cur_muted) {
        snprintf(txt, sizeof(txt), "MUTE");
    } else {
        snprintf(txt, sizeof(txt), "%d%%", st->cur_vol);
    }
    cde_set_label_text(st->val_label, txt);
}

static void refresh_all_controls(void) {
    g_updating_ui = 1;
    for (size_t i = 0; i < NUM_STRIPS; i++) {
        MixerStrip *st = &g_strips[i];
        if (st->kind == CH_PIPEWIRE) {
            read_pipewire_state(&st->cur_vol, &st->cur_muted);
        } else {
            read_alsa_strip_state(st);
        }
        if (st->scale) {
            XmScaleSetValue(st->scale, st->cur_vol);
        }
        if (st->mute_tb && st->has_mute) {
            XmToggleButtonSetState(st->mute_tb, st->cur_muted ? True : False, False);
        }
        update_strip_label(st);
    }

    if (g_automute_tb) {
        int am = read_automute_enabled();
        XmToggleButtonSetState(g_automute_tb, am ? True : False, False);
    }

    if (g_status_lbl) {
        char status[160];
        snprintf(status, sizeof(status),
                 "PipeWire Output: %d%%%s   |   ALSA Card: HDA Intel PCH (Realtek ALC269VC)",
                 g_strips[0].cur_vol, g_strips[0].cur_muted ? " [MUTED]" : "");
        cde_set_label_text(g_status_lbl, status);
    }
    g_updating_ui = 0;
}

static void apply_strip_volume(MixerStrip *st, int pct) {
    char arg[32];
    st->cur_vol = pct;
    update_strip_label(st);

    if (st->kind == CH_PIPEWIRE) {
        snprintf(arg, sizeof(arg), "%.2f", (double)pct / 100.0);
        char *argv[] = {"/usr/bin/wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", arg, NULL};
        run_cmd_sync(argv);
    } else {
        snprintf(arg, sizeof(arg), "%d%%", pct);
        char *argv[] = {"/usr/bin/amixer", "-c", "PCH", "-q", "sset", (char *)st->alsa_name, arg, NULL};
        run_cmd_sync(argv);
    }

    if (g_status_lbl) {
        char status[160];
        snprintf(status, sizeof(status),
                 "PipeWire Output: %d%%%s   |   ALSA Card: HDA Intel PCH (Realtek ALC269VC)",
                 g_strips[0].cur_vol, g_strips[0].cur_muted ? " [MUTED]" : "");
        cde_set_label_text(g_status_lbl, status);
    }
}

static void on_scale_changed(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    MixerStrip *st = (MixerStrip *)client_data;
    XmScaleCallbackStruct *cbs = (XmScaleCallbackStruct *)call_data;
    long t = now_ms();
    g_last_user_action_ms = t;

    if (cbs->reason == XmCR_DRAG) {
        st->cur_vol = cbs->value;
        update_strip_label(st);
        if (t - st->last_drag_ms < 70) return;
        st->last_drag_ms = t;
    }
    apply_strip_volume(st, cbs->value);
}

static void on_mute_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    MixerStrip *st = (MixerStrip *)client_data;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    g_last_user_action_ms = now_ms();
    st->cur_muted = cbs->set ? 1 : 0;
    update_strip_label(st);

    if (st->kind == CH_PIPEWIRE) {
        char *argv[] = {"/usr/bin/wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@",
                        st->cur_muted ? "1" : "0", NULL};
        run_cmd_sync(argv);
    } else if (st->kind == CH_ALSA_CVOL_CSWITCH) {
        char *argv[] = {"/usr/bin/amixer", "-c", "PCH", "-q", "sset",
                        (char *)st->alsa_name, st->cur_muted ? "nocap" : "cap", NULL};
        run_cmd_sync(argv);
    } else {
        char *argv[] = {"/usr/bin/amixer", "-c", "PCH", "-q", "sset",
                        (char *)st->alsa_name, st->cur_muted ? "mute" : "unmute", NULL};
        run_cmd_sync(argv);
    }
}

static void on_automute_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    g_last_user_action_ms = now_ms();
    char *argv[] = {"/usr/bin/amixer", "-c", "PCH", "-q", "sset",
                    "Auto-Mute Mode", cbs->set ? "Enabled" : "Disabled", NULL};
    run_cmd_sync(argv);
}

static void on_test_chime(Widget w, XtPointer client_data, XtPointer call_data) {
    char *argv[] = {"/usr/bin/pw-play", "/usr/share/sounds/freedesktop/stereo/complete.oga", NULL};
    run_cmd_async(argv);
}

static void on_refresh_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    refresh_all_controls();
}

static void on_close_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    exit(0);
}

static void on_poll_timer(XtPointer client_data, XtIntervalId *id) {
    if (now_ms() - g_last_user_action_ms > 1200) {
        refresh_all_controls();
    }
    XtAppAddTimeOut(g_app, 2000, on_poll_timer, NULL);
}

int main(int argc, char **argv) {
    XtSetLanguageProc(NULL, NULL, NULL);

    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdeAudioMixer", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Audio Mixer",
        XmNiconName, "Audio Mixer",
        XmNallowShellResize, True,
        NULL
    );

    cde_init_dark_palette(toplevel, "CdeAudioMixer", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, toplevel,
        XmNmarginWidth, 12,
        XmNmarginHeight, 12,
        XmNhorizontalSpacing, 10,
        XmNverticalSpacing, 10,
        NULL
    );

    /* Header frame */
    Widget hdr_frame = XtVaCreateManagedWidget(
        "hdrFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    g_status_lbl = XtVaCreateManagedWidget(
        "statusLabel", xmLabelWidgetClass, hdr_frame,
        XmNalignment, XmALIGNMENT_BEGINNING,
        XmNmarginWidth, 10,
        XmNmarginHeight, 6,
        NULL
    );

    /* Bottom toolbar frame */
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

    g_automute_tb = XtVaCreateManagedWidget(
        "autoMuteToggle", xmToggleButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(g_automute_tb, "Hardware Auto-Mute");
    XtAddCallback(g_automute_tb, XmNvalueChangedCallback, on_automute_toggled, NULL);

    Widget test_btn = XtVaCreateManagedWidget(
        "testBtn", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, g_automute_tb,
        XmNleftOffset, 16,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(test_btn, "Test Sound");
    XtAddCallback(test_btn, XmNactivateCallback, on_test_chime, NULL);

    Widget close_btn = XtVaCreateManagedWidget(
        "closeBtn", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginWidth, 14,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(close_btn, "Close");
    XtAddCallback(close_btn, XmNactivateCallback, on_close_clicked, NULL);

    Widget refresh_btn = XtVaCreateManagedWidget(
        "refreshBtn", xmPushButtonWidgetClass, bot_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, close_btn,
        XmNrightOffset, 10,
        XmNmarginWidth, 10,
        XmNmarginHeight, 4,
        NULL
    );
    cde_set_label_text(refresh_btn, "Refresh");
    XtAddCallback(refresh_btn, XmNactivateCallback, on_refresh_clicked, NULL);

    /* Center mixer bank */
    Widget strips_form = XtVaCreateManagedWidget(
        "stripsForm", xmFormWidgetClass, main_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, hdr_frame,
        XmNtopOffset, 10,
        XmNbottomAttachment, XmATTACH_WIDGET,
        XmNbottomWidget, bot_frame,
        XmNbottomOffset, 10,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNfractionBase, (int)(NUM_STRIPS * 100),
        NULL
    );

    for (size_t i = 0; i < NUM_STRIPS; i++) {
        MixerStrip *st = &g_strips[i];
        int left_pos = (int)(i * 100);
        int right_pos = (int)((i + 1) * 100);

        Widget strip_frame = XtVaCreateManagedWidget(
            "stripFrame", xmFrameWidgetClass, strips_form,
            XmNshadowType, XmSHADOW_ETCHED_IN,
            XmNtopAttachment, XmATTACH_FORM,
            XmNbottomAttachment, XmATTACH_FORM,
            XmNleftAttachment, XmATTACH_POSITION,
            XmNleftPosition, left_pos,
            XmNleftOffset, (i == 0) ? 0 : 4,
            XmNrightAttachment, XmATTACH_POSITION,
            XmNrightPosition, right_pos,
            XmNrightOffset, (i + 1 == NUM_STRIPS) ? 0 : 4,
            NULL
        );

        Widget sf = XtVaCreateManagedWidget(
            "stripInner", xmFormWidgetClass, strip_frame,
            XmNmarginWidth, 8,
            XmNmarginHeight, 8,
            NULL
        );

        Widget title_lbl = XtVaCreateManagedWidget(
            "chanTitle", xmLabelWidgetClass, sf,
            XmNtopAttachment, XmATTACH_FORM,
            XmNleftAttachment, XmATTACH_FORM,
            XmNrightAttachment, XmATTACH_FORM,
            XmNalignment, XmALIGNMENT_CENTER,
            NULL
        );
        cde_set_label_text(title_lbl, st->label);

        st->val_label = XtVaCreateManagedWidget(
            "chanVal", xmLabelWidgetClass, sf,
            XmNtopAttachment, XmATTACH_WIDGET,
            XmNtopWidget, title_lbl,
            XmNtopOffset, 4,
            XmNleftAttachment, XmATTACH_FORM,
            XmNrightAttachment, XmATTACH_FORM,
            XmNalignment, XmALIGNMENT_CENTER,
            NULL
        );
        cde_set_label_text(st->val_label, "100%");

        Widget sep = XtVaCreateManagedWidget(
            "sep", xmSeparatorWidgetClass, sf,
            XmNtopAttachment, XmATTACH_WIDGET,
            XmNtopWidget, st->val_label,
            XmNtopOffset, 4,
            XmNleftAttachment, XmATTACH_FORM,
            XmNrightAttachment, XmATTACH_FORM,
            NULL
        );

        Widget bottom_anchor;
        if (st->has_mute) {
            st->mute_tb = XtVaCreateManagedWidget(
                "muteTb", xmToggleButtonWidgetClass, sf,
                XmNbottomAttachment, XmATTACH_FORM,
                XmNleftAttachment, XmATTACH_FORM,
                XmNrightAttachment, XmATTACH_FORM,
                XmNalignment, XmALIGNMENT_CENTER,
                NULL
            );
            cde_set_label_text(st->mute_tb, "Mute");
            XtAddCallback(st->mute_tb, XmNvalueChangedCallback, on_mute_toggled, (XtPointer)st);
            bottom_anchor = st->mute_tb;
        } else {
            Widget spacer_lbl = XtVaCreateManagedWidget(
                "noMuteLbl", xmLabelWidgetClass, sf,
                XmNbottomAttachment, XmATTACH_FORM,
                XmNleftAttachment, XmATTACH_FORM,
                XmNrightAttachment, XmATTACH_FORM,
                XmNalignment, XmALIGNMENT_CENTER,
                XmNmarginHeight, 3,
                NULL
            );
            cde_set_label_text(spacer_lbl, "Gain");
            bottom_anchor = spacer_lbl;
        }

        st->scale = XtVaCreateManagedWidget(
            "fader", xmScaleWidgetClass, sf,
            XmNorientation, XmVERTICAL,
            XmNprocessingDirection, XmMAX_ON_TOP,
            XmNminimum, 0,
            XmNmaximum, 100,
            XmNvalue, 100,
            XmNshowValue, False,
            XmNscaleWidth, 26,
            XmNscaleHeight, 195,
            XmNtopAttachment, XmATTACH_WIDGET,
            XmNtopWidget, sep,
            XmNtopOffset, 8,
            XmNbottomAttachment, XmATTACH_WIDGET,
            XmNbottomWidget, bottom_anchor,
            XmNbottomOffset, 8,
            XmNleftAttachment, XmATTACH_FORM,
            XmNrightAttachment, XmATTACH_FORM,
            NULL
        );
        XtAddCallback(st->scale, XmNvalueChangedCallback, on_scale_changed, (XtPointer)st);
        XtAddCallback(st->scale, XmNdragCallback, on_scale_changed, (XtPointer)st);
    }

    /* Apply dark Motif bevel shading across entire widget tree */
    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);

    /* Set semantic indicator colors on toggles */
    XtVaSetValues(g_automute_tb, XmNselectColor, g_pal.accent_on, NULL);
    for (size_t i = 0; i < NUM_STRIPS; i++) {
        if (g_strips[i].mute_tb) {
            XtVaSetValues(g_strips[i].mute_tb, XmNselectColor, g_pal.accent_mute, NULL);
        }
    }

    refresh_all_controls();
    XtRealizeWidget(toplevel);
    XtAppAddTimeOut(g_app, 2000, on_poll_timer, NULL);
    XtAppMainLoop(g_app);
    return 0;
}
