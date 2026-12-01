/*
 * cde-sensor-deck: Dark OSF/Motif Toughbook CF-C2 Sensor & Telemetry HUD
 * Live Xlib Artificial Horizon (Pitch/Roll), Tilt-Compensated Magnetic Compass,
 * Ambient Light Lux Meter, 3D Gyroscope & CPU/PCH Thermal Instrumentation.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <signal.h>
#include "cde_iio_sensors.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_canvas = NULL;
static Widget g_readout_lbl = NULL;
static Widget g_status_lbl = NULL;
static Widget g_autorot_tb = NULL;
static Widget g_autobl_tb = NULL;

static Pixmap g_backbuf = None;
static int g_buf_w = 0, g_buf_h = 0;
static GC g_gc = NULL;
static XFontStruct *g_font_sm = NULL;
static XFontStruct *g_font_lg = NULL;

static Pixel g_col_sky, g_col_gnd, g_col_cyan, g_col_amber, g_col_red, g_col_green, g_col_grid;
static CdeSensorSnapshot g_snap;
static double g_pitch_zero = 0.0;
static double g_roll_zero = 0.0;
static int g_updating_ui = 0;

static const char *cardinal_from_deg(double deg) {
    static const char *dirs[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    int idx = (int)floor((fmod(deg + 360.0, 360.0) + 22.5) / 45.0) % 8;
    return dirs[idx];
}

static void init_hud_graphics(Widget w) {
    Display *dpy = XtDisplay(w);
    int scr = DefaultScreen(dpy);
    Colormap cmap = DefaultColormap(dpy, scr);
    Pixel blk = BlackPixel(dpy, scr);
    Pixel wht = WhitePixel(dpy, scr);

    g_col_sky   = cde_alloc_color(dpy, cmap, "#1A365D", blk);
    g_col_gnd   = cde_alloc_color(dpy, cmap, "#4A3520", blk);
    g_col_cyan  = cde_alloc_color(dpy, cmap, "#4FD1C5", wht);
    g_col_amber = cde_alloc_color(dpy, cmap, "#F6AD55", wht);
    g_col_red   = cde_alloc_color(dpy, cmap, "#FC8181", wht);
    g_col_green = cde_alloc_color(dpy, cmap, "#68D391", wht);
    g_col_grid  = cde_alloc_color(dpy, cmap, "#2D3748", blk);

    g_gc = XCreateGC(dpy, XtWindow(w), 0, NULL);
    g_font_sm = XLoadQueryFont(dpy, "6x13");
    if (!g_font_sm) g_font_sm = XLoadQueryFont(dpy, "fixed");
    g_font_lg = XLoadQueryFont(dpy, "8x13bold");
    if (!g_font_lg) g_font_lg = g_font_sm;
}

static void draw_centered_str(Display *dpy, Drawable d, XFontStruct *fn, int cx, int y, const char *s) {
    if (!s) return;
    int len = (int)strlen(s);
    int tw = fn ? XTextWidth(fn, s, len) : (len * 6);
    if (fn) XSetFont(dpy, g_gc, fn->fid);
    XDrawString(dpy, d, g_gc, cx - tw / 2, y, s, len);
}

static void draw_bar_gauge(Display *dpy, Drawable d, int x, int y, int w, int h,
                           const char *label, const char *val_txt, double frac, Pixel bar_col) {
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;

    XSetForeground(dpy, g_gc, g_pal.fg_muted);
    if (g_font_sm) XSetFont(dpy, g_gc, g_font_sm->fid);
    XDrawString(dpy, d, g_gc, x, y - 5, label, (int)strlen(label));

    int vlen = (int)strlen(val_txt);
    int vw = g_font_sm ? XTextWidth(g_font_sm, val_txt, vlen) : vlen * 6;
    XSetForeground(dpy, g_gc, g_pal.fg_primary);
    XDrawString(dpy, d, g_gc, x + w - vw, y - 5, val_txt, vlen);

    XSetForeground(dpy, g_gc, g_pal.bg_well);
    XFillRectangle(dpy, d, g_gc, x, y, (unsigned)w, (unsigned)h);
    XSetForeground(dpy, g_gc, g_col_grid);
    XDrawRectangle(dpy, d, g_gc, x, y, (unsigned)w, (unsigned)h);

    int segs = 18;
    int active = (int)lround(frac * segs);
    int sw = (w - 4 - (segs - 1) * 2) / segs;
    if (sw < 2) sw = 2;
    for (int i = 0; i < segs; i++) {
        int sx = x + 2 + i * (sw + 2);
        XSetForeground(dpy, g_gc, (i < active) ? bar_col : g_col_grid);
        XFillRectangle(dpy, d, g_gc, sx, y + 2, (unsigned)sw, (unsigned)(h - 3));
    }
}

static void render_hud(void) {
    if (!g_canvas || !XtIsRealized(g_canvas)) return;
    Display *dpy = XtDisplay(g_canvas);
    Window win = XtWindow(g_canvas);
    if (!g_gc) init_hud_graphics(g_canvas);

    Dimension cw = 0, ch = 0;
    XtVaGetValues(g_canvas, XmNwidth, &cw, XmNheight, &ch, NULL);
    if (cw < 100 || ch < 100) return;

    if (g_backbuf == None || g_buf_w != (int)cw || g_buf_h != (int)ch) {
        if (g_backbuf != None) XFreePixmap(dpy, g_backbuf);
        g_backbuf = XCreatePixmap(dpy, win, cw, ch, DefaultDepth(dpy, DefaultScreen(dpy)));
        g_buf_w = (int)cw;
        g_buf_h = (int)ch;
    }

    /* Clear instrument deck background */
    XSetForeground(dpy, g_gc, g_pal.bg_well);
    XFillRectangle(dpy, g_backbuf, g_gc, 0, 0, cw, ch);

    /* Subtle grid lines */
    XSetForeground(dpy, g_gc, g_col_grid);
    for (int gx = 0; gx < (int)cw; gx += 32) XDrawLine(dpy, g_backbuf, g_gc, gx, 0, gx, ch);
    for (int gy = 0; gy < (int)ch; gy += 32) XDrawLine(dpy, g_backbuf, g_gc, 0, gy, cw, gy);

    /* --- 1. ARTIFICIAL HORIZON (PITCH & ROLL) --- */
    int ah_cx = (int)cw / 6 + 12;
    int ah_cy = (int)ch / 2 - 8;
    int ah_r  = ((int)ch < 280 ? (int)ch / 2 - 36 : 92);
    if (ah_r < 55) ah_r = 55;

    double pitch = g_snap.pitch_deg - g_pitch_zero;
    double roll  = g_snap.roll_deg - g_roll_zero;
    double rrad  = roll * M_PI / 180.0;
    double p_off = (pitch / 45.0) * (ah_r * 0.65);
    if (p_off > ah_r * 0.8) p_off = ah_r * 0.8;
    if (p_off < -ah_r * 0.8) p_off = -ah_r * 0.8;

    /* Base sky circle */
    XSetForeground(dpy, g_gc, g_col_sky);
    XFillArc(dpy, g_backbuf, g_gc, ah_cx - ah_r, ah_cy - ah_r,
             (unsigned)(ah_r * 2), (unsigned)(ah_r * 2), 0, 360 * 64);

    /* Ground polygon clipped inside horizon box, then masked outside circle */
    double nx = -sin(rrad), ny = cos(rrad);
    double tx = cos(rrad),  ty = sin(rrad);
    double hx = ah_cx + nx * p_off;
    double hy = ah_cy + ny * p_off;
    XPoint gpoly[4];
    gpoly[0].x = (short)(hx - tx * ah_r); gpoly[0].y = (short)(hy - ty * ah_r);
    gpoly[1].x = (short)(hx + tx * ah_r); gpoly[1].y = (short)(hy + ty * ah_r);
    gpoly[2].x = (short)(hx + tx * ah_r + nx * ah_r * 2); gpoly[2].y = (short)(hy + ty * ah_r + ny * ah_r * 2);
    gpoly[3].x = (short)(hx - tx * ah_r + nx * ah_r * 2); gpoly[3].y = (short)(hy - ty * ah_r + ny * ah_r * 2);
    XSetForeground(dpy, g_gc, g_col_gnd);
    XFillPolygon(dpy, g_backbuf, g_gc, gpoly, 4, Convex, CoordModeOrigin);

    /* Re-mask outside of artificial horizon ring cleanly using thick ring in bg_well */
    XSetLineAttributes(dpy, g_gc, 48, LineSolid, CapButt, JoinMiter);
    XSetForeground(dpy, g_gc, g_pal.bg_well);
    XDrawArc(dpy, g_backbuf, g_gc, ah_cx - ah_r - 24, ah_cy - ah_r - 24,
             (unsigned)((ah_r + 24) * 2), (unsigned)((ah_r + 24) * 2), 0, 360 * 64);
    XSetLineAttributes(dpy, g_gc, 2, LineSolid, CapRound, JoinRound);

    /* Horizon line & pitch ladder */
    XSetForeground(dpy, g_gc, g_pal.fg_primary);
    XDrawLine(dpy, g_backbuf, g_gc,
              (int)(hx - tx * (ah_r - 6)), (int)(hy - ty * (ah_r - 6)),
              (int)(hx + tx * (ah_r - 6)), (int)(hy + ty * (ah_r - 6)));
    for (int deg = -30; deg <= 30; deg += 15) {
        if (deg == 0) continue;
        double d_off = p_off - (deg / 45.0) * (ah_r * 0.65);
        if (fabs(d_off) > ah_r - 14) continue;
        double lx = ah_cx + nx * d_off;
        double ly = ah_cy + ny * d_off;
        int hw = (abs(deg) == 15) ? 16 : 26;
        XDrawLine(dpy, g_backbuf, g_gc,
                  (int)(lx - tx * hw), (int)(ly - ty * hw),
                  (int)(lx + tx * hw), (int)(ly + ty * hw));
    }

    /* Fixed aircraft/chassis reticle & outer bezel */
    XSetForeground(dpy, g_gc, g_col_amber);
    XDrawLine(dpy, g_backbuf, g_gc, ah_cx - 34, ah_cy, ah_cx - 10, ah_cy);
    XDrawLine(dpy, g_backbuf, g_gc, ah_cx - 10, ah_cy, ah_cx - 10, ah_cy + 6);
    XDrawLine(dpy, g_backbuf, g_gc, ah_cx + 10, ah_cy, ah_cx + 34, ah_cy);
    XDrawLine(dpy, g_backbuf, g_gc, ah_cx + 10, ah_cy, ah_cx + 10, ah_cy + 6);
    XFillArc(dpy, g_backbuf, g_gc, ah_cx - 3, ah_cy - 3, 6, 6, 0, 360 * 64);

    XSetForeground(dpy, g_gc, g_col_cyan);
    XDrawArc(dpy, g_backbuf, g_gc, ah_cx - ah_r, ah_cy - ah_r,
             (unsigned)(ah_r * 2), (unsigned)(ah_r * 2), 0, 360 * 64);
    XSetLineAttributes(dpy, g_gc, 1, LineSolid, CapButt, JoinMiter);

    XSetForeground(dpy, g_gc, g_col_cyan);
    draw_centered_str(dpy, g_backbuf, g_font_lg, ah_cx, ah_cy - ah_r - 12, "ATTITUDE / INCLINOMETER");
    char ah_txt[80];
    snprintf(ah_txt, sizeof(ah_txt), "PITCH %+5.1f deg   ROLL %+5.1f deg", pitch, roll);
    XSetForeground(dpy, g_gc, g_pal.fg_primary);
    draw_centered_str(dpy, g_backbuf, g_font_sm, ah_cx, ah_cy + ah_r + 20, ah_txt);

    /* --- 2. TILT-COMPENSATED MAGNETIC COMPASS --- */
    int cp_cx = (int)cw / 2 - 12;
    int cp_cy = ah_cy;
    int cp_r  = ah_r;

    XSetForeground(dpy, g_gc, g_pal.bg_card);
    XFillArc(dpy, g_backbuf, g_gc, cp_cx - cp_r, cp_cy - cp_r,
             (unsigned)(cp_r * 2), (unsigned)(cp_r * 2), 0, 360 * 64);
    XSetLineAttributes(dpy, g_gc, 2, LineSolid, CapRound, JoinRound);
    XSetForeground(dpy, g_gc, g_col_cyan);
    XDrawArc(dpy, g_backbuf, g_gc, cp_cx - cp_r, cp_cy - cp_r,
             (unsigned)(cp_r * 2), (unsigned)(cp_r * 2), 0, 360 * 64);
    XSetLineAttributes(dpy, g_gc, 1, LineSolid, CapButt, JoinMiter);

    /* Compass ticks & N/E/S/W labels */
    for (int a = 0; a < 360; a += 15) {
        double ar = (a - 90.0) * M_PI / 180.0;
        int inner = (a % 45 == 0) ? (cp_r - 11) : (cp_r - 6);
        XSetForeground(dpy, g_gc, (a % 90 == 0) ? g_pal.fg_primary : g_pal.fg_muted);
        XDrawLine(dpy, g_backbuf, g_gc,
                  cp_cx + (int)(cos(ar) * inner), cp_cy + (int)(sin(ar) * inner),
                  cp_cx + (int)(cos(ar) * (cp_r - 2)), cp_cy + (int)(sin(ar) * (cp_r - 2)));
    }
    XSetForeground(dpy, g_gc, g_col_red);
    draw_centered_str(dpy, g_backbuf, g_font_lg, cp_cx, cp_cy - cp_r + 22, "N");
    XSetForeground(dpy, g_gc, g_pal.fg_primary);
    draw_centered_str(dpy, g_backbuf, g_font_sm, cp_cx, cp_cy + cp_r - 12, "S");
    draw_centered_str(dpy, g_backbuf, g_font_sm, cp_cx + cp_r - 16, cp_cy + 4, "E");
    draw_centered_str(dpy, g_backbuf, g_font_sm, cp_cx - cp_r + 16, cp_cy + 4, "W");

    /* Compass needle */
    double hrad = (g_snap.heading_deg - 90.0) * M_PI / 180.0;
    double prad = hrad + M_PI / 2.0;
    int nr = cp_r - 26;
    XPoint north_tri[3] = {
        {(short)(cp_cx + cos(hrad) * nr),     (short)(cp_cy + sin(hrad) * nr)},
        {(short)(cp_cx + cos(prad) * 7),      (short)(cp_cy + sin(prad) * 7)},
        {(short)(cp_cx - cos(prad) * 7),      (short)(cp_cy - sin(prad) * 7)}
    };
    XPoint south_tri[3] = {
        {(short)(cp_cx - cos(hrad) * (nr - 8)), (short)(cp_cy - sin(hrad) * (nr - 8))},
        {(short)(cp_cx + cos(prad) * 7),        (short)(cp_cy + sin(prad) * 7)},
        {(short)(cp_cx - cos(prad) * 7),        (short)(cp_cy - sin(prad) * 7)}
    };
    XSetForeground(dpy, g_gc, g_pal.fg_muted);
    XFillPolygon(dpy, g_backbuf, g_gc, south_tri, 3, Convex, CoordModeOrigin);
    XSetForeground(dpy, g_gc, g_col_red);
    XFillPolygon(dpy, g_backbuf, g_gc, north_tri, 3, Convex, CoordModeOrigin);
    XSetForeground(dpy, g_gc, g_col_amber);
    XFillArc(dpy, g_backbuf, g_gc, cp_cx - 4, cp_cy - 4, 8, 8, 0, 360 * 64);

    XSetForeground(dpy, g_gc, g_col_cyan);
    draw_centered_str(dpy, g_backbuf, g_font_lg, cp_cx, cp_cy - cp_r - 12, "MAGNETIC COMPASS");
    char cp_txt[64];
    snprintf(cp_txt, sizeof(cp_txt), "HDG %03.0f deg  (%s)",
             g_snap.heading_deg, cardinal_from_deg(g_snap.heading_deg));
    XSetForeground(dpy, g_gc, g_pal.fg_primary);
    draw_centered_str(dpy, g_backbuf, g_font_sm, cp_cx, cp_cy + cp_r + 20, cp_txt);

    /* --- 3. RIGHT ENVIRONMENT & THERMAL BARS --- */
    int bx = (int)cw * 2 / 3 + 6;
    int bw = (int)cw - bx - 18;
    int by = 36;
    if (bw > 60) {
        XSetForeground(dpy, g_gc, g_col_cyan);
        if (g_font_lg) XSetFont(dpy, g_gc, g_font_lg->fid);
        XDrawString(dpy, g_backbuf, g_gc, bx, 20, "ENVIRONMENT & THERMALS", 22);

        char vbuf[64];
        double lux_disp = (g_snap.lux >= 0.0) ? g_snap.lux : 0.0;
        double lux_frac = (lux_disp > 0.0) ? (log10(lux_disp + 1.0) / 3.2) : 0.02;
        if (g_snap.lux >= 0.0) snprintf(vbuf, sizeof(vbuf), "%.0f lux", g_snap.lux);
        else snprintf(vbuf, sizeof(vbuf), "Polling...");
        draw_bar_gauge(dpy, g_backbuf, bx, by + 16, bw, 16, "Ambient Light (ALS)", vbuf, lux_frac, g_col_amber);

        snprintf(vbuf, sizeof(vbuf), "%.1f C", g_snap.cpu_temp_c);
        Pixel ccol = (g_snap.cpu_temp_c > 80.0) ? g_col_red : (g_snap.cpu_temp_c > 65.0) ? g_col_amber : g_col_green;
        draw_bar_gauge(dpy, g_backbuf, bx, by + 62, bw, 16, "CPU Package Temp", vbuf,
                       (g_snap.cpu_temp_c - 25.0) / 75.0, ccol);

        snprintf(vbuf, sizeof(vbuf), "%.1f C", g_snap.pch_temp_c);
        draw_bar_gauge(dpy, g_backbuf, bx, by + 108, bw, 16, "Haswell PCH Temp", vbuf,
                       (g_snap.pch_temp_c - 25.0) / 75.0, g_col_cyan);

        double g_mag = sqrt(g_snap.gyro_x * g_snap.gyro_x +
                            g_snap.gyro_y * g_snap.gyro_y +
                            g_snap.gyro_z * g_snap.gyro_z);
        snprintf(vbuf, sizeof(vbuf), "%.2f rad/s", g_mag);
        draw_bar_gauge(dpy, g_backbuf, bx, by + 154, bw, 16, "3D Gyro Rate", vbuf,
                       g_mag / 3.5, g_col_cyan);

        snprintf(vbuf, sizeof(vbuf), "%d%% (%.1f W)", g_snap.bat_pct, g_snap.bat_watts);
        draw_bar_gauge(dpy, g_backbuf, bx, by + 200, bw, 16,
                       g_snap.ac_online ? "Battery (AC Online)" : "Battery (Discharging)",
                       vbuf, g_snap.bat_pct / 100.0, g_col_green);
    }

    XCopyArea(dpy, g_backbuf, win, g_gc, 0, 0, cw, ch, 0, 0);
}

static void refresh_sensors(void) {
    cde_read_sensors_fast(&g_snap);
    render_hud();

    char line[256];
    snprintf(line, sizeof(line),
             "Accel [m/s2]: X=%+5.2f  Y=%+5.2f  Z=%+5.2f   |   Gyro [rad/s]: X=%+5.2f  Y=%+5.2f  Z=%+5.2f   |   Mag: %+5.2f %+5.2f %+5.2f",
             g_snap.accel_x, g_snap.accel_y, g_snap.accel_z,
             g_snap.gyro_x, g_snap.gyro_y, g_snap.gyro_z,
             g_snap.magn_x, g_snap.magn_y, g_snap.magn_z);
    cde_set_label_text(g_readout_lbl, line);

    CdeAutoHwConfig cfg;
    cde_autohw_load(&cfg);
    g_updating_ui = 1;
    if (g_autorot_tb) XmToggleButtonSetState(g_autorot_tb, cfg.auto_rotate ? True : False, False);
    if (g_autobl_tb)  XmToggleButtonSetState(g_autobl_tb, cfg.auto_brightness ? True : False, False);
    g_updating_ui = 0;
}

static void on_expose_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    render_hud();
}

static void on_zero_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    g_pitch_zero = g_snap.pitch_deg;
    g_roll_zero  = g_snap.roll_deg;
    cde_set_label_text(g_status_lbl, "Calibrated Artificial Horizon zero reference to current chassis angle.");
    render_hud();
}

static void on_reset_zero_clicked(Widget w, XtPointer client_data, XtPointer call_data) {
    g_pitch_zero = 0.0;
    g_roll_zero  = 0.0;
    cde_set_label_text(g_status_lbl, "Reset Artificial Horizon to absolute gravity reference.");
    render_hud();
}

static void on_toggle_hw(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_updating_ui) return;
    int which = (int)(intptr_t)client_data;
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    CdeAutoHwConfig cfg;
    cde_autohw_load(&cfg);
    if (which == 0) cfg.auto_rotate = cbs->set ? 1 : 0;
    else cfg.auto_brightness = cbs->set ? 1 : 0;
    cde_autohw_save(&cfg);
    cde_ensure_autohw_daemon();
}

static void on_close_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    exit(0);
}

static void on_timer(XtPointer client_data, XtIntervalId *id) {
    refresh_sensors();
    XtAppAddTimeOut(g_app, 200, on_timer, NULL);
}

int main(int argc, char **argv) {
    cde_ensure_autohw_daemon();
    XtSetLanguageProc(NULL, NULL, NULL);

    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdeSensorDeck", NULL, 0, &argc, argv, NULL,
        XmNtitle, "Toughbook CF-C2 Sensor & Telemetry Deck",
        XmNiconName, "Sensors",
        XmNwidth, 760,
        NULL
    );

    cde_init_dark_palette(toplevel, "CdeSensorDeck", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, toplevel,
        XmNmarginWidth, 12,
        XmNmarginHeight, 12,
        NULL
    );

    Widget canvas_frame = XtVaCreateManagedWidget(
        "canvasFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_IN,
        XmNshadowThickness, 2,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    g_canvas = XtVaCreateManagedWidget(
        "hudCanvas", xmDrawingAreaWidgetClass, canvas_frame,
        XmNwidth, 730,
        XmNheight, 275,
        NULL
    );
    XtAddCallback(g_canvas, XmNexposeCallback, on_expose_cb, NULL);
    XtAddCallback(g_canvas, XmNresizeCallback, on_expose_cb, NULL);

    Widget read_frame = XtVaCreateManagedWidget(
        "readFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, canvas_frame,
        XmNtopOffset, 8,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    g_readout_lbl = XtVaCreateManagedWidget(
        "readLbl", xmLabelWidgetClass, read_frame,
        XmNalignment, XmALIGNMENT_BEGINNING,
        XmNmarginWidth, 10,
        XmNmarginHeight, 6,
        NULL
    );

    Widget ctrl_frame = XtVaCreateManagedWidget(
        "ctrlFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, read_frame,
        XmNtopOffset, 8,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget ctrl_form = XtVaCreateManagedWidget(
        "ctrlForm", xmFormWidgetClass, ctrl_frame,
        XmNmarginWidth, 10,
        XmNmarginHeight, 8,
        NULL
    );

    g_autorot_tb = XtVaCreateManagedWidget(
        "arTb", xmToggleButtonWidgetClass, ctrl_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        NULL
    );
    cde_set_label_text(g_autorot_tb, "Auto-Rotate (IIO)");
    XtAddCallback(g_autorot_tb, XmNvalueChangedCallback, on_toggle_hw, (XtPointer)0);

    g_autobl_tb = XtVaCreateManagedWidget(
        "abTb", xmToggleButtonWidgetClass, ctrl_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, g_autorot_tb,
        XmNleftOffset, 16,
        NULL
    );
    cde_set_label_text(g_autobl_tb, "Auto-Brightness (ALS)");
    XtAddCallback(g_autobl_tb, XmNvalueChangedCallback, on_toggle_hw, (XtPointer)1);

    Widget btn_zero = XtVaCreateManagedWidget(
        "btnZero", xmPushButtonWidgetClass, ctrl_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, g_autobl_tb,
        XmNleftOffset, 18,
        XmNmarginWidth, 10,
        NULL
    );
    cde_set_label_text(btn_zero, "Zero Horizon");
    XtAddCallback(btn_zero, XmNactivateCallback, on_zero_clicked, NULL);

    Widget btn_abs = XtVaCreateManagedWidget(
        "btnAbs", xmPushButtonWidgetClass, ctrl_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, btn_zero,
        XmNleftOffset, 8,
        XmNmarginWidth, 10,
        NULL
    );
    cde_set_label_text(btn_abs, "Reset Gravity Ref");
    XtAddCallback(btn_abs, XmNactivateCallback, on_reset_zero_clicked, NULL);

    Widget btn_close = XtVaCreateManagedWidget(
        "btnClose", xmPushButtonWidgetClass, ctrl_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginWidth, 14,
        NULL
    );
    cde_set_label_text(btn_close, "Close");
    XtAddCallback(btn_close, XmNactivateCallback, on_close_cb, NULL);

    g_status_lbl = XtVaCreateManagedWidget(
        "statusLbl", xmLabelWidgetClass, ctrl_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, btn_zero,
        XmNtopOffset, 6,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(g_status_lbl, "ROHM HID 9-Axis Sensor Hub + Intel Thermal Subsystem online (5 Hz live telemetry).");

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XtVaSetValues(g_autorot_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_autobl_tb,  XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_status_lbl, XmNforeground, g_pal.fg_muted, NULL);

    XtRealizeWidget(toplevel);
    refresh_sensors();
    XtAppAddTimeOut(g_app, 200, on_timer, NULL);
    XtAppMainLoop(g_app);
    return 0;
}
