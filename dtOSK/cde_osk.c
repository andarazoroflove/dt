/*
 * cde-osk: Focus-Safe Dark OSF/Motif On-Screen Keyboard for CDE Tablet Mode
 * Uses XWMHints(input=False) so dtwm never steals focus from active X11 clients,
 * and injects keystrokes via libXtst.so.6 (XTestFakeKeyEvent).
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <dlfcn.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <unistd.h>

typedef int (*fn_XTestFakeKeyEvent)(Display *, unsigned int, Bool, unsigned long);

typedef struct {
    const char *norm_lbl;
    const char *shift_lbl;
    KeySym      norm_sym;
    KeySym      shift_sym;
    int         need_shift_for_sym;
    int         width_units; /* 10 = standard key */
    int         mod_kind;    /* 0=normal, 1=shift, 2=ctrl, 3=alt, 4=super, 5=caps, 6=quit */
} KeySpec;

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Display *g_dpy = NULL;
static void *g_xtst_lib = NULL;
static fn_XTestFakeKeyEvent g_fake_key = NULL;

static int g_shift_latched = 0;
static int g_ctrl_latched  = 0;
static int g_alt_latched   = 0;
static int g_super_latched = 0;
static int g_caps_locked   = 0;

#define MAX_KEYS 96
static Widget g_key_widgets[MAX_KEYS];
static const KeySpec *g_key_specs[MAX_KEYS];
static int g_num_keys = 0;

static const KeySpec k_row0[] = {
    {"Esc", "Esc", XK_Escape, XK_Escape, 0, 11, 0},
    {"`",   "~",   XK_grave, XK_asciitilde, 1, 10, 0},
    {"1",   "!",   XK_1, XK_1, 1, 10, 0},
    {"2",   "@",   XK_2, XK_2, 1, 10, 0},
    {"3",   "#",   XK_3, XK_3, 1, 10, 0},
    {"4",   "$",   XK_4, XK_4, 1, 10, 0},
    {"5",   "%",   XK_5, XK_5, 1, 10, 0},
    {"6",   "^",   XK_6, XK_6, 1, 10, 0},
    {"7",   "&",   XK_7, XK_7, 1, 10, 0},
    {"8",   "*",   XK_8, XK_8, 1, 10, 0},
    {"9",   "(",   XK_9, XK_9, 1, 10, 0},
    {"0",   ")",   XK_0, XK_0, 1, 10, 0},
    {"-",   "_",   XK_minus, XK_minus, 1, 10, 0},
    {"=",   "+",   XK_equal, XK_equal, 1, 10, 0},
    {"Bksp","Bksp",XK_BackSpace, XK_BackSpace, 0, 16, 0},
    {NULL, NULL, 0, 0, 0, 0, 0}
};

static const KeySpec k_row1[] = {
    {"Tab", "Tab", XK_Tab, XK_Tab, 0, 14, 0},
    {"q",   "Q",   XK_q, XK_Q, 1, 10, 0},
    {"w",   "W",   XK_w, XK_W, 1, 10, 0},
    {"e",   "E",   XK_e, XK_E, 1, 10, 0},
    {"r",   "R",   XK_r, XK_R, 1, 10, 0},
    {"t",   "T",   XK_t, XK_T, 1, 10, 0},
    {"y",   "Y",   XK_y, XK_Y, 1, 10, 0},
    {"u",   "U",   XK_u, XK_U, 1, 10, 0},
    {"i",   "I",   XK_i, XK_I, 1, 10, 0},
    {"o",   "O",   XK_o, XK_O, 1, 10, 0},
    {"p",   "P",   XK_p, XK_P, 1, 10, 0},
    {"[",   "{",   XK_bracketleft, XK_bracketleft, 1, 10, 0},
    {"]",   "}",   XK_bracketright, XK_bracketright, 1, 10, 0},
    {"\\",  "|",   XK_backslash, XK_backslash, 1, 13, 0},
    {NULL, NULL, 0, 0, 0, 0, 0}
};

static const KeySpec k_row2[] = {
    {"Caps",  "Caps",  XK_Caps_Lock, XK_Caps_Lock, 0, 17, 5},
    {"a",     "A",     XK_a, XK_A, 1, 10, 0},
    {"s",     "S",     XK_s, XK_S, 1, 10, 0},
    {"d",     "D",     XK_d, XK_D, 1, 10, 0},
    {"f",     "F",     XK_f, XK_F, 1, 10, 0},
    {"g",     "G",     XK_g, XK_G, 1, 10, 0},
    {"h",     "H",     XK_h, XK_H, 1, 10, 0},
    {"j",     "J",     XK_j, XK_J, 1, 10, 0},
    {"k",     "K",     XK_k, XK_K, 1, 10, 0},
    {"l",     "L",     XK_l, XK_L, 1, 10, 0},
    {";",     ":",     XK_semicolon, XK_semicolon, 1, 10, 0},
    {"'",     "\"",    XK_apostrophe, XK_apostrophe, 1, 10, 0},
    {"Enter", "Enter", XK_Return, XK_Return, 0, 20, 0},
    {NULL, NULL, 0, 0, 0, 0, 0}
};

static const KeySpec k_row3[] = {
    {"Shift", "Shift", XK_Shift_L, XK_Shift_L, 0, 21, 1},
    {"z",     "Z",     XK_z, XK_Z, 1, 10, 0},
    {"x",     "X",     XK_x, XK_X, 1, 10, 0},
    {"c",     "C",     XK_c, XK_C, 1, 10, 0},
    {"v",     "V",     XK_v, XK_V, 1, 10, 0},
    {"b",     "B",     XK_b, XK_B, 1, 10, 0},
    {"n",     "N",     XK_n, XK_N, 1, 10, 0},
    {"m",     "M",     XK_m, XK_M, 1, 10, 0},
    {",",     "<",     XK_comma, XK_comma, 1, 10, 0},
    {".",     ">",     XK_period, XK_period, 1, 10, 0},
    {"/",     "?",     XK_slash, XK_slash, 1, 10, 0},
    {"Up",    "Up",    XK_Up, XK_Up, 0, 12, 0},
    {"Del",   "Del",   XK_Delete, XK_Delete, 0, 14, 0},
    {NULL, NULL, 0, 0, 0, 0, 0}
};

static const KeySpec k_row4[] = {
    {"Ctrl",  "Ctrl",  XK_Control_L, XK_Control_L, 0, 15, 2},
    {"Super", "Super", XK_Super_L, XK_Super_L, 0, 15, 4},
    {"Alt",   "Alt",   XK_Alt_L, XK_Alt_L, 0, 14, 3},
    {"Space", "Space", XK_space, XK_space, 0, 55, 0},
    {"Left",  "Left",  XK_Left, XK_Left, 0, 12, 0},
    {"Down",  "Down",  XK_Down, XK_Down, 0, 12, 0},
    {"Right", "Right", XK_Right, XK_Right, 0, 12, 0},
    {"Close", "Close", 0, 0, 0, 12, 6},
    {NULL, NULL, 0, 0, 0, 0, 0}
};

static void send_keysym_tap(KeySym sym, int hold_shift) {
    if (!g_fake_key || !g_dpy || sym == 0) return;
    KeyCode kc = XKeysymToKeycode(g_dpy, sym);
    if (kc == 0) return;

    KeyCode kc_shift = XKeysymToKeycode(g_dpy, XK_Shift_L);
    KeyCode kc_ctrl  = XKeysymToKeycode(g_dpy, XK_Control_L);
    KeyCode kc_alt   = XKeysymToKeycode(g_dpy, XK_Alt_L);
    KeyCode kc_super = XKeysymToKeycode(g_dpy, XK_Super_L);

    if (g_ctrl_latched && kc_ctrl)   g_fake_key(g_dpy, kc_ctrl, True, CurrentTime);
    if (g_alt_latched && kc_alt)     g_fake_key(g_dpy, kc_alt, True, CurrentTime);
    if (g_super_latched && kc_super) g_fake_key(g_dpy, kc_super, True, CurrentTime);
    if (hold_shift && kc_shift)      g_fake_key(g_dpy, kc_shift, True, CurrentTime);

    g_fake_key(g_dpy, kc, True, CurrentTime);
    g_fake_key(g_dpy, kc, False, CurrentTime);

    if (hold_shift && kc_shift)      g_fake_key(g_dpy, kc_shift, False, CurrentTime);
    if (g_super_latched && kc_super) g_fake_key(g_dpy, kc_super, False, CurrentTime);
    if (g_alt_latched && kc_alt)     g_fake_key(g_dpy, kc_alt, False, CurrentTime);
    if (g_ctrl_latched && kc_ctrl)   g_fake_key(g_dpy, kc_ctrl, False, CurrentTime);
    XFlush(g_dpy);
}

static void refresh_keycaps(void) {
    int upper = g_shift_latched ^ g_caps_locked;
    for (int i = 0; i < g_num_keys; i++) {
        const KeySpec *ks = g_key_specs[i];
        Widget w = g_key_widgets[i];
        int is_alpha = (ks->norm_lbl[0] >= 'a' && ks->norm_lbl[0] <= 'z' && ks->norm_lbl[1] == '\0');
        const char *lbl = ks->norm_lbl;
        if (is_alpha) lbl = upper ? ks->shift_lbl : ks->norm_lbl;
        else if (g_shift_latched) lbl = ks->shift_lbl;
        cde_set_label_text(w, lbl);

        int active = 0;
        if (ks->mod_kind == 1 && g_shift_latched) active = 1;
        if (ks->mod_kind == 2 && g_ctrl_latched)  active = 1;
        if (ks->mod_kind == 3 && g_alt_latched)   active = 1;
        if (ks->mod_kind == 4 && g_super_latched) active = 1;
        if (ks->mod_kind == 5 && g_caps_locked)   active = 1;

        XmChangeColor(w, active ? g_pal.accent_on : (ks->mod_kind == 6 ? g_pal.accent_mute : g_pal.bg_button));
        XtVaSetValues(w, XmNforeground, g_pal.fg_primary, NULL);
    }
}

static void on_key_pressed(Widget w, XtPointer client_data, XtPointer call_data) {
    const KeySpec *ks = (const KeySpec *)client_data;
    if (!ks) return;

    if (ks->mod_kind == 6) {
        exit(0);
    } else if (ks->mod_kind == 1) {
        g_shift_latched = !g_shift_latched;
        refresh_keycaps();
        return;
    } else if (ks->mod_kind == 2) {
        g_ctrl_latched = !g_ctrl_latched;
        refresh_keycaps();
        return;
    } else if (ks->mod_kind == 3) {
        g_alt_latched = !g_alt_latched;
        refresh_keycaps();
        return;
    } else if (ks->mod_kind == 4) {
        g_super_latched = !g_super_latched;
        refresh_keycaps();
        return;
    } else if (ks->mod_kind == 5) {
        g_caps_locked = !g_caps_locked;
        refresh_keycaps();
        return;
    }

    int is_alpha = (ks->norm_lbl[0] >= 'a' && ks->norm_lbl[0] <= 'z' && ks->norm_lbl[1] == '\0');
    int want_shift = is_alpha ? (g_shift_latched ^ g_caps_locked) : g_shift_latched;
    send_keysym_tap(ks->norm_sym, want_shift);

    if (g_shift_latched || g_ctrl_latched || g_alt_latched || g_super_latched) {
        g_shift_latched = 0;
        g_ctrl_latched  = 0;
        g_alt_latched   = 0;
        g_super_latched = 0;
        refresh_keycaps();
    }
}

static void build_row(Widget parent, const KeySpec *specs, Widget prev_row) {
    int total_u = 0;
    for (int i = 0; specs[i].norm_lbl; i++) total_u += specs[i].width_units;

    Widget rform = XtVaCreateManagedWidget(
        "keyRow", xmFormWidgetClass, parent,
        XmNfractionBase, total_u,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNtopAttachment, prev_row ? XmATTACH_WIDGET : XmATTACH_FORM,
        XmNtopWidget, prev_row,
        XmNtopOffset, prev_row ? 4 : 0,
        NULL
    );

    int pos = 0;
    for (int i = 0; specs[i].norm_lbl; i++) {
        int next_pos = pos + specs[i].width_units;
        Widget btn = XtVaCreateManagedWidget(
            "keyBtn", xmPushButtonWidgetClass, rform,
            XmNleftAttachment, XmATTACH_POSITION,
            XmNleftPosition, pos,
            XmNleftOffset, (i == 0) ? 0 : 2,
            XmNrightAttachment, XmATTACH_POSITION,
            XmNrightPosition, next_pos,
            XmNrightOffset, 2,
            XmNtopAttachment, XmATTACH_FORM,
            XmNbottomAttachment, XmATTACH_FORM,
            XmNmarginHeight, 9,
            XmNtraversalOn, False,
            NULL
        );
        cde_set_label_text(btn, specs[i].norm_lbl);
        XtAddCallback(btn, XmNactivateCallback, on_key_pressed, (XtPointer)&specs[i]);

        if (g_num_keys < MAX_KEYS) {
            g_key_widgets[g_num_keys] = btn;
            g_key_specs[g_num_keys] = &specs[i];
            g_num_keys++;
        }
        pos = next_pos;
    }
}

int main(int argc, char **argv) {
    XtSetLanguageProc(NULL, NULL, NULL);

    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdeOsk", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Tablet On-Screen Keyboard",
        XmNiconName, "Keyboard",
        XmNinput, False, /* Critical: never steal focus from target window */
        XmNwidth, 790,
        NULL
    );

    g_dpy = XtDisplay(toplevel);
    g_xtst_lib = dlopen("libXtst.so.6", RTLD_LAZY);
    if (g_xtst_lib) {
        g_fake_key = (fn_XTestFakeKeyEvent)dlsym(g_xtst_lib, "XTestFakeKeyEvent");
    }

    cde_init_dark_palette(toplevel, "CdeOsk", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, toplevel,
        XmNmarginWidth, 8,
        XmNmarginHeight, 8,
        NULL
    );

    const KeySpec *rows[] = {k_row0, k_row1, k_row2, k_row3, k_row4};
    Widget prev = NULL;
    for (size_t r = 0; r < 5; r++) {
        build_row(main_form, rows[r], prev);
        WidgetList children = NULL;
        Cardinal nc = 0;
        XtVaGetValues(main_form, XmNchildren, &children, XmNnumChildren, &nc, NULL);
        if (nc > 0) prev = children[nc - 1];
    }
    if (prev) {
        XtVaSetValues(prev, XmNbottomAttachment, XmATTACH_FORM, NULL);
    }

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    refresh_keycaps();

    /* Position near bottom-center above CDE Front Panel */
    int sw = DisplayWidth(g_dpy, DefaultScreen(g_dpy));
    int sh = DisplayHeight(g_dpy, DefaultScreen(g_dpy));
    XtVaSetValues(toplevel,
                  XmNx, (Position)((sw > 800) ? (sw - 790) / 2 : 10),
                  XmNy, (Position)((sh > 420) ? (sh - 340) : 40),
                  NULL);

    XtRealizeWidget(toplevel);

    /* Reinforce ICCCM passive input hint + occupy all CDE workspaces */
    XWMHints wmh;
    memset(&wmh, 0, sizeof(wmh));
    wmh.flags = InputHint | StateHint;
    wmh.input = False;
    wmh.initial_state = NormalState;
    XSetWMHints(g_dpy, XtWindow(toplevel), &wmh);

    void *dtsvc = dlopen("/usr/dt/lib/libDtSvc.so.2", RTLD_LAZY);
    if (dtsvc) {
        typedef void (*fn_OccupyAll)(Display *, Window);
        fn_OccupyAll pOcc = (fn_OccupyAll)dlsym(dtsvc, "DtWsmOccupyAllWorkspaces");
        if (pOcc) pOcc(g_dpy, XtWindow(toplevel));
    }

    XtAppMainLoop(g_app);
    return 0;
}
