/*
 * cde-pen-pad: Dark OSF/Motif Wacom Stylus Tuner & Vector Ink Scratchpad
 * Tunes Wacom stylus pressure curve / palm-rejection touch toggle via xsetwacom,
 * and provides a crisp double-buffered Xlib vector ink pad with PNG export.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <math.h>
#include <png.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_STROKES 512
#define MAX_PTS     2048

typedef struct {
    short x[MAX_PTS];
    short y[MAX_PTS];
    int   npts;
    int   color_idx;
    int   width;
} InkStroke;

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_canvas = NULL;
static Widget g_status_lbl = NULL;
static Widget g_touch_tb = NULL;

static Pixmap g_pix = None;
static int g_pw = 0, g_ph = 0;
static GC g_gc = NULL;

static Pixel g_ink_pixels[5];
static const char *k_ink_hex[5]   = {"#4FD1C5", "#EDF2F7", "#F6AD55", "#FC8181", "#68D391"};
static const char *k_ink_names[5] = {"Cyan", "White", "Amber", "Red", "Green"};
static Pixel g_grid_pixel = 0;

static InkStroke g_strokes[MAX_STROKES];
static int g_stroke_count = 0;
static int g_drawing = 0;
static int g_cur_color = 0;
static int g_cur_width = 3;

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

static void apply_wacom_pressure(const char *p0, const char *p1, const char *p2, const char *p3, const char *label) {
    char out[4096];
    char *argv[] = {"/usr/bin/xsetwacom", "--list", "devices", NULL};
    if (read_cmd_out(argv, out, sizeof(out)) != 0) return;

    int applied = 0;
    char *save = NULL;
    for (char *line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        if (strstr(line, "STYLUS") == NULL && strstr(line, "ERASER") == NULL && strstr(line, "Pen") == NULL) {
            continue;
        }
        const char *idp = strstr(line, "id:");
        if (!idp) continue;
        int id = atoi(idp + 3);
        if (id <= 0) continue;
        char ids[16];
        snprintf(ids, sizeof(ids), "%d", id);
        char *sargv[] = {"/usr/bin/xsetwacom", "--set", ids, "PressureCurve",
                         (char *)p0, (char *)p1, (char *)p2, (char *)p3, NULL};
        if (run_cmd_sync(sargv) == 0) applied++;
    }

    char msg[160];
    if (applied > 0) {
        snprintf(msg, sizeof(msg), "Set Wacom stylus feel to %s (%s %s %s %s).", label, p0, p1, p2, p3);
    } else {
        snprintf(msg, sizeof(msg), "Preset %s staged (bring Wacom stylus into proximity to register).", label);
    }
    cde_set_label_text(g_status_lbl, msg);
}

static void set_wacom_finger_touch(int enable) {
    char out[4096];
    char *argv[] = {"/usr/bin/xsetwacom", "--list", "devices", NULL};
    if (read_cmd_out(argv, out, sizeof(out)) != 0) return;

    char *save = NULL;
    for (char *line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        if (strstr(line, "TOUCH") == NULL && strstr(line, "Finger") == NULL) continue;
        const char *idp = strstr(line, "id:");
        if (!idp) continue;
        int id = atoi(idp + 3);
        if (id <= 0) continue;
        char ids[16];
        snprintf(ids, sizeof(ids), "%d", id);
        char *sargv[] = {"/usr/bin/xsetwacom", "--set", ids, "Touch", enable ? "on" : "off", NULL};
        run_cmd_sync(sargv);
    }
    cde_set_label_text(g_status_lbl,
                       enable ? "Wacom MultiTouch finger input ENABLED."
                              : "Wacom MultiTouch finger input DISABLED (stylus-only palm rejection).");
}

static void init_ink_gfx(Widget w) {
    Display *dpy = XtDisplay(w);
    int scr = DefaultScreen(dpy);
    Colormap cmap = DefaultColormap(dpy, scr);
    Pixel wht = WhitePixel(dpy, scr);
    for (int i = 0; i < 5; i++) {
        g_ink_pixels[i] = cde_alloc_color(dpy, cmap, k_ink_hex[i], wht);
    }
    g_grid_pixel = cde_alloc_color(dpy, cmap, "#1F2633", BlackPixel(dpy, scr));
    g_gc = XCreateGC(dpy, XtWindow(w), 0, NULL);
}

static void redraw_all_strokes(void) {
    if (!g_canvas || !XtIsRealized(g_canvas)) return;
    Display *dpy = XtDisplay(g_canvas);
    Window win = XtWindow(g_canvas);
    if (!g_gc) init_ink_gfx(g_canvas);

    Dimension cw = 0, ch = 0;
    XtVaGetValues(g_canvas, XmNwidth, &cw, XmNheight, &ch, NULL);
    if (cw < 40 || ch < 40) return;

    if (g_pix == None || g_pw != (int)cw || g_ph != (int)ch) {
        if (g_pix != None) XFreePixmap(dpy, g_pix);
        g_pix = XCreatePixmap(dpy, win, cw, ch, DefaultDepth(dpy, DefaultScreen(dpy)));
        g_pw = (int)cw;
        g_ph = (int)ch;
    }

    /* Engineering dark grid paper */
    XSetForeground(dpy, g_gc, g_pal.bg_well);
    XFillRectangle(dpy, g_pix, g_gc, 0, 0, cw, ch);
    XSetLineAttributes(dpy, g_gc, 1, LineSolid, CapButt, JoinMiter);
    XSetForeground(dpy, g_gc, g_grid_pixel);
    for (int x = 24; x < (int)cw; x += 24) XDrawLine(dpy, g_pix, g_gc, x, 0, x, ch);
    for (int y = 24; y < (int)ch; y += 24) XDrawLine(dpy, g_pix, g_gc, 0, y, cw, y);

    for (int s = 0; s < g_stroke_count; s++) {
        InkStroke *st = &g_strokes[s];
        if (st->npts <= 0) continue;
        XSetForeground(dpy, g_gc, g_ink_pixels[st->color_idx]);
        XSetLineAttributes(dpy, g_gc, (unsigned)st->width, LineSolid, CapRound, JoinRound);
        if (st->npts == 1) {
            XFillArc(dpy, g_pix, g_gc, st->x[0] - st->width / 2, st->y[0] - st->width / 2,
                     (unsigned)st->width, (unsigned)st->width, 0, 360 * 64);
        } else {
            XPoint pts[MAX_PTS];
            for (int p = 0; p < st->npts; p++) {
                pts[p].x = st->x[p];
                pts[p].y = st->y[p];
            }
            XDrawLines(dpy, g_pix, g_gc, pts, st->npts, CoordModeOrigin);
        }
    }
    XCopyArea(dpy, g_pix, win, g_gc, 0, 0, cw, ch, 0, 0);
}

static void on_canvas_event(Widget w, XtPointer client_data, XEvent *ev, Boolean *cont) {
    Display *dpy = XtDisplay(w);
    Window win = XtWindow(w);
    if (!g_gc) init_ink_gfx(w);

    if (ev->type == ButtonPress && ev->xbutton.button == Button1) {
        if (g_stroke_count >= MAX_STROKES) return;
        g_drawing = 1;
        InkStroke *st = &g_strokes[g_stroke_count++];
        st->npts = 1;
        st->x[0] = (short)ev->xbutton.x;
        st->y[0] = (short)ev->xbutton.y;
        st->color_idx = g_cur_color;
        st->width = g_cur_width;
        redraw_all_strokes();
    } else if (ev->type == MotionNotify && g_drawing && g_stroke_count > 0) {
        InkStroke *st = &g_strokes[g_stroke_count - 1];
        if (st->npts < MAX_PTS) {
            int px = st->x[st->npts - 1];
            int py = st->y[st->npts - 1];
            int nx = ev->xmotion.x;
            int ny = ev->xmotion.y;
            if ((nx - px) * (nx - px) + (ny - py) * (ny - py) < 2) return;
            st->x[st->npts] = (short)nx;
            st->y[st->npts] = (short)ny;
            st->npts++;

            XSetForeground(dpy, g_gc, g_ink_pixels[st->color_idx]);
            XSetLineAttributes(dpy, g_gc, (unsigned)st->width, LineSolid, CapRound, JoinRound);
            if (g_pix != None) XDrawLine(dpy, g_pix, g_gc, px, py, nx, ny);
            XDrawLine(dpy, win, g_gc, px, py, nx, ny);
        }
    } else if (ev->type == ButtonRelease && ev->xbutton.button == Button1) {
        g_drawing = 0;
    }
}

static int save_pixmap_to_png(Display *dpy, Drawable d, int w, int h, const char *filepath) {
    XImage *img = XGetImage(dpy, d, 0, 0, (unsigned)w, (unsigned)h, AllPlanes, ZPixmap);
    if (!img) return -1;

    FILE *fp = fopen(filepath, "wb");
    if (!fp) {
        XDestroyImage(img);
        return -1;
    }

    png_structp png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info_ptr = png_ptr ? png_create_info_struct(png_ptr) : NULL;
    if (!png_ptr || !info_ptr || setjmp(png_jmpbuf(png_ptr))) {
        if (png_ptr) png_destroy_write_struct(&png_ptr, &info_ptr);
        fclose(fp);
        XDestroyImage(img);
        return -1;
    }

    png_init_io(png_ptr, fp);
    png_set_IHDR(png_ptr, info_ptr, (png_uint_32)w, (png_uint_32)h, 8,
                 PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png_ptr, info_ptr);

    unsigned char *row = malloc((size_t)w * 3);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            unsigned long px = XGetPixel(img, x, y);
            row[x * 3 + 0] = (unsigned char)((px >> 16) & 0xFF);
            row[x * 3 + 1] = (unsigned char)((px >> 8) & 0xFF);
            row[x * 3 + 2] = (unsigned char)(px & 0xFF);
        }
        png_write_row(png_ptr, row);
    }
    free(row);
    png_write_end(png_ptr, NULL);
    png_destroy_write_struct(&png_ptr, &info_ptr);
    fclose(fp);
    XDestroyImage(img);
    return 0;
}

static void on_color_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    g_cur_color = (int)(intptr_t)client_data;
    char msg[96];
    snprintf(msg, sizeof(msg), "Selected %s ink pen.", k_ink_names[g_cur_color]);
    cde_set_label_text(g_status_lbl, msg);
}

static void on_width_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    g_cur_width = (int)(intptr_t)client_data;
    char msg[96];
    snprintf(msg, sizeof(msg), "Set pen stroke width to %d px.", g_cur_width);
    cde_set_label_text(g_status_lbl, msg);
}

static void on_undo_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_stroke_count > 0) g_stroke_count--;
    redraw_all_strokes();
}

static void on_clear_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    g_stroke_count = 0;
    redraw_all_strokes();
    cde_set_label_text(g_status_lbl, "Cleared scratchpad canvas.");
}

static void on_save_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    if (g_pix == None) return;
    const char *home = getenv("HOME");
    if (!home) home = "/tmp";
    char dir[512], path[600];
    snprintf(dir, sizeof(dir), "%s/Pictures", home);
    mkdir(dir, 0755);
    time_t now = time(NULL);
    struct tm *tmv = localtime(&now);
    char ts[32];
    strftime(ts, sizeof(ts), "%Y%m%d_%H%M%S", tmv);
    snprintf(path, sizeof(path), "%s/Toughbook_InkNote_%s.png", dir, ts);

    if (save_pixmap_to_png(XtDisplay(g_canvas), g_pix, g_pw, g_ph, path) == 0) {
        char msg[640];
        snprintf(msg, sizeof(msg), "Saved PNG note to %s", path);
        cde_set_label_text(g_status_lbl, msg);
    } else {
        cde_set_label_text(g_status_lbl, "Failed to write PNG file.");
    }
}

static void on_pressure_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    int mode = (int)(intptr_t)client_data;
    if (mode == 0) apply_wacom_pressure("0", "25", "75", "100", "Soft Tip");
    else if (mode == 1) apply_wacom_pressure("0", "0", "100", "100", "Balanced Linear");
    else apply_wacom_pressure("25", "0", "100", "75", "Firm Precision");
}

static void on_touch_toggled(Widget w, XtPointer client_data, XtPointer call_data) {
    XmToggleButtonCallbackStruct *cbs = (XmToggleButtonCallbackStruct *)call_data;
    set_wacom_finger_touch(cbs->set ? 1 : 0);
}

static void on_expose_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    redraw_all_strokes();
}

static void on_close_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    exit(0);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--demo") == 0) {
            /* Seed 3 clean geometric & waveform ink strokes */
            InkStroke *s0 = &g_strokes[g_stroke_count++];
            s0->color_idx = 0; s0->width = 3; s0->npts = 90;
            for (int k = 0; k < 90; k++) {
                s0->x[k] = (short)(60 + k * 6);
                s0->y[k] = (short)(150 - (int)(68.0 * sin(k * 0.16) * cos(k * 0.04)));
            }
            InkStroke *s1 = &g_strokes[g_stroke_count++];
            s1->color_idx = 2; s1->width = 2; s1->npts = 72;
            for (int k = 0; k < 72; k++) {
                double a = (k / 71.0) * 6.2831853;
                s1->x[k] = (short)(330 + (int)(110.0 * sin(2.0 * a)));
                s1->y[k] = (short)(210 + (int)(65.0 * sin(3.0 * a)));
            }
            InkStroke *s2 = &g_strokes[g_stroke_count++];
            s2->color_idx = 4; s2->width = 3; s2->npts = 50;
            for (int k = 0; k < 50; k++) {
                s2->x[k] = (short)(90 + k * 9);
                s2->y[k] = (short)(285 + (int)(18.0 * cos(k * 0.25)));
            }
        }
    }
    XtSetLanguageProc(NULL, NULL, NULL);

    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdePenPad", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Wacom Stylus & Vector Ink Scratchpad",
        XmNiconName, "Pen Pad",
        XmNwidth, 760,
        NULL
    );

    cde_init_dark_palette(toplevel, "CdePenPad", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, toplevel,
        XmNmarginWidth, 10,
        XmNmarginHeight, 10,
        NULL
    );

    /* Top Wacom Hardware Bar */
    Widget hw_frame = XtVaCreateManagedWidget(
        "hwFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget hw_rc = XtVaCreateManagedWidget(
        "hwRc", xmRowColumnWidgetClass, hw_frame,
        XmNorientation, XmHORIZONTAL,
        XmNspacing, 8,
        XmNmarginWidth, 8,
        XmNmarginHeight, 6,
        NULL
    );

    Widget hw_lbl = XtVaCreateManagedWidget("hwLbl", xmLabelWidgetClass, hw_rc, NULL);
    cde_set_label_text(hw_lbl, "Wacom Stylus Feel:");

    const char *plbls[] = {"Soft", "Balanced", "Firm"};
    for (int i = 0; i < 3; i++) {
        Widget pb = XtVaCreateManagedWidget("pBtn", xmPushButtonWidgetClass, hw_rc,
                                            XmNmarginWidth, 8, NULL);
        cde_set_label_text(pb, plbls[i]);
        XtAddCallback(pb, XmNactivateCallback, on_pressure_cb, (XtPointer)(intptr_t)i);
    }

    g_touch_tb = XtVaCreateManagedWidget("touchTb", xmToggleButtonWidgetClass, hw_rc,
                                         XmNset, True, NULL);
    cde_set_label_text(g_touch_tb, "Finger Touch On (Uncheck for Palm Rejection)");
    XtAddCallback(g_touch_tb, XmNvalueChangedCallback, on_touch_toggled, NULL);

    /* Ink Tool Bar */
    Widget tool_frame = XtVaCreateManagedWidget(
        "toolFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, hw_frame,
        XmNtopOffset, 6,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget tool_rc = XtVaCreateManagedWidget(
        "toolRc", xmRowColumnWidgetClass, tool_frame,
        XmNorientation, XmHORIZONTAL,
        XmNspacing, 6,
        XmNmarginWidth, 8,
        XmNmarginHeight, 6,
        NULL
    );

    for (int i = 0; i < 5; i++) {
        Widget cb = XtVaCreateManagedWidget("colBtn", xmPushButtonWidgetClass, tool_rc,
                                            XmNmarginWidth, 8, NULL);
        cde_set_label_text(cb, k_ink_names[i]);
        XtAddCallback(cb, XmNactivateCallback, on_color_cb, (XtPointer)(intptr_t)i);
    }

    const int widths[] = {2, 4, 8};
    const char *wlbls[] = {"Fine", "Med", "Bold"};
    for (int i = 0; i < 3; i++) {
        Widget wb = XtVaCreateManagedWidget("wBtn", xmPushButtonWidgetClass, tool_rc,
                                            XmNmarginWidth, 6, NULL);
        cde_set_label_text(wb, wlbls[i]);
        XtAddCallback(wb, XmNactivateCallback, on_width_cb, (XtPointer)(intptr_t)widths[i]);
    }

    Widget btn_undo = XtVaCreateManagedWidget("btnUndo", xmPushButtonWidgetClass, tool_rc, XmNmarginWidth, 8, NULL);
    cde_set_label_text(btn_undo, "Undo");
    XtAddCallback(btn_undo, XmNactivateCallback, on_undo_cb, NULL);

    Widget btn_clr = XtVaCreateManagedWidget("btnClr", xmPushButtonWidgetClass, tool_rc, XmNmarginWidth, 8, NULL);
    cde_set_label_text(btn_clr, "Clear");
    XtAddCallback(btn_clr, XmNactivateCallback, on_clear_cb, NULL);

    Widget btn_save = XtVaCreateManagedWidget("btnSave", xmPushButtonWidgetClass, tool_rc, XmNmarginWidth, 10, NULL);
    cde_set_label_text(btn_save, "Save PNG");
    XtAddCallback(btn_save, XmNactivateCallback, on_save_cb, NULL);

    Widget btn_close = XtVaCreateManagedWidget("btnClose", xmPushButtonWidgetClass, tool_rc, XmNmarginWidth, 10, NULL);
    cde_set_label_text(btn_close, "Close");
    XtAddCallback(btn_close, XmNactivateCallback, on_close_cb, NULL);

    /* Status Footer */
    g_status_lbl = XtVaCreateManagedWidget(
        "statusLbl", xmLabelWidgetClass, main_form,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(g_status_lbl, "Sketch directly with Wacom stylus or touch; Save PNG writes to ~/Pictures.");

    /* Drawing Canvas */
    Widget cframe = XtVaCreateManagedWidget(
        "cFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_IN,
        XmNshadowThickness, 2,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, tool_frame,
        XmNtopOffset, 6,
        XmNbottomAttachment, XmATTACH_WIDGET,
        XmNbottomWidget, g_status_lbl,
        XmNbottomOffset, 6,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    g_canvas = XtVaCreateManagedWidget(
        "inkCanvas", xmDrawingAreaWidgetClass, cframe,
        XmNwidth, 730,
        XmNheight, 360,
        NULL
    );
    XtAddCallback(g_canvas, XmNexposeCallback, on_expose_cb, NULL);
    XtAddCallback(g_canvas, XmNresizeCallback, on_expose_cb, NULL);
    XtAddEventHandler(g_canvas, ButtonPressMask | ButtonReleaseMask | Button1MotionMask,
                      False, on_canvas_event, NULL);

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XtVaSetValues(g_touch_tb, XmNselectColor, g_pal.accent_on, NULL);
    XtVaSetValues(g_status_lbl, XmNforeground, g_pal.fg_muted, NULL);

    XtRealizeWidget(toplevel);
    redraw_all_strokes();
    XtAppMainLoop(g_app);
    return 0;
}
