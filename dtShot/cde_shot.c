/*
 * cde-shot: Fast Xlib Crosshair Screenshot & Vector Markup Utility for CDE
 * Captures Full Screen or Interactive Rubber-Band Region, supports Arrow & Box
 * annotations, and writes 24-bit PNGs to ~/Pictures/Screenshots.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <math.h>
#include <png.h>
#include <X11/cursorfont.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_MARKS 128

typedef struct {
    int kind; /* 0 = arrow, 1 = box */
    int x0, y0, x1, y1;
    int col_idx;
} MarkupItem;

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_toplevel = NULL;
static Widget g_preview = NULL;
static Widget g_status_lbl = NULL;

static XImage *g_cap_img = NULL;
static int g_cap_w = 0, g_cap_h = 0;

static Pixmap g_view_pix = None;
static int g_vw = 0, g_vh = 0;
static double g_scale = 1.0;
static int g_off_x = 0, g_off_y = 0;
static GC g_gc = NULL;

static Pixel g_mark_cols[3];
static const char *k_mark_hex[3] = {"#FC8181", "#4FD1C5", "#F6AD55"};
static MarkupItem g_marks[MAX_MARKS];
static int g_mark_count = 0;
static int g_cur_tool = 0; /* 0=arrow, 1=box */
static int g_cur_col  = 0;
static int g_dragging = 0;
static int g_drag_x0 = 0, g_drag_y0 = 0, g_drag_x1 = 0, g_drag_y1 = 0;

static void free_capture(void) {
    if (g_cap_img) {
        XDestroyImage(g_cap_img);
        g_cap_img = NULL;
    }
    g_cap_w = g_cap_h = 0;
    g_mark_count = 0;
}

static int select_root_region(Display *dpy, int *rx, int *ry, int *rw, int *rh) {
    int scr = DefaultScreen(dpy);
    Window root = RootWindow(dpy, scr);
    Cursor cur = XCreateFontCursor(dpy, XC_crosshair);

    if (XGrabPointer(dpy, root, False,
                     ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                     GrabModeAsync, GrabModeAsync, root, cur, CurrentTime) != GrabSuccess) {
        XFreeCursor(dpy, cur);
        return -1;
    }

    XGCValues gcv;
    gcv.function = GXinvert;
    gcv.subwindow_mode = IncludeInferiors;
    gcv.line_width = 2;
    GC xgc = XCreateGC(dpy, root, GCFunction | GCSubwindowMode | GCLineWidth, &gcv);

    int pressed = 0, done = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int drawn = 0;

    while (!done) {
        XEvent ev;
        XNextEvent(dpy, &ev);
        if (ev.type == ButtonPress && ev.xbutton.button == Button1) {
            pressed = 1;
            x0 = x1 = ev.xbutton.x_root;
            y0 = y1 = ev.xbutton.y_root;
        } else if (ev.type == MotionNotify && pressed) {
            if (drawn) {
                int bx = (x0 < x1) ? x0 : x1;
                int by = (y0 < y1) ? y0 : y1;
                XDrawRectangle(dpy, root, xgc, bx, by, (unsigned)abs(x1 - x0), (unsigned)abs(y1 - y0));
            }
            x1 = ev.xmotion.x_root;
            y1 = ev.xmotion.y_root;
            int bx = (x0 < x1) ? x0 : x1;
            int by = (y0 < y1) ? y0 : y1;
            XDrawRectangle(dpy, root, xgc, bx, by, (unsigned)abs(x1 - x0), (unsigned)abs(y1 - y0));
            drawn = 1;
        } else if (ev.type == ButtonRelease) {
            if (drawn) {
                int bx = (x0 < x1) ? x0 : x1;
                int by = (y0 < y1) ? y0 : y1;
                XDrawRectangle(dpy, root, xgc, bx, by, (unsigned)abs(x1 - x0), (unsigned)abs(y1 - y0));
            }
            done = 1;
        }
    }

    XFreeGC(dpy, xgc);
    XUngrabPointer(dpy, CurrentTime);
    XFreeCursor(dpy, cur);
    XSync(dpy, False);

    *rx = (x0 < x1) ? x0 : x1;
    *ry = (y0 < y1) ? y0 : y1;
    *rw = abs(x1 - x0);
    *rh = abs(y1 - y0);
    if (*rw < 8 || *rh < 8) return -1;
    return 0;
}

static int capture_rect(Display *dpy, int x, int y, int w, int h) {
    int scr = DefaultScreen(dpy);
    int sw = DisplayWidth(dpy, scr);
    int sh = DisplayHeight(dpy, scr);
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > sw) w = sw - x;
    if (y + h > sh) h = sh - y;
    if (w <= 0 || h <= 0) return -1;

    XImage *img = XGetImage(dpy, RootWindow(dpy, scr), x, y, (unsigned)w, (unsigned)h, AllPlanes, ZPixmap);
    if (!img) return -1;
    free_capture();
    g_cap_img = img;
    g_cap_w = w;
    g_cap_h = h;
    return 0;
}

static void draw_arrow_item(Display *dpy, Drawable d, GC gc, int x0, int y0, int x1, int y1, int thick) {
    XSetLineAttributes(dpy, gc, (unsigned)thick, LineSolid, CapRound, JoinRound);
    XDrawLine(dpy, d, gc, x0, y0, x1, y1);
    double ang = atan2((double)(y1 - y0), (double)(x1 - x0));
    double head = 13.0 + thick * 1.5;
    int ax = x1 - (int)lround(head * cos(ang - 0.45));
    int ay = y1 - (int)lround(head * sin(ang - 0.45));
    int bx = x1 - (int)lround(head * cos(ang + 0.45));
    int by = y1 - (int)lround(head * sin(ang + 0.45));
    XDrawLine(dpy, d, gc, x1, y1, ax, ay);
    XDrawLine(dpy, d, gc, x1, y1, bx, by);
}

static void render_marks_onto(Display *dpy, Drawable d, double sc, int ox, int oy, int thick) {
    for (int i = 0; i < g_mark_count; i++) {
        MarkupItem *m = &g_marks[i];
        XSetForeground(dpy, g_gc, g_mark_cols[m->col_idx]);
        int x0 = ox + (int)lround(m->x0 * sc);
        int y0 = oy + (int)lround(m->y0 * sc);
        int x1 = ox + (int)lround(m->x1 * sc);
        int y1 = oy + (int)lround(m->y1 * sc);
        if (m->kind == 0) {
            draw_arrow_item(dpy, d, g_gc, x0, y0, x1, y1, thick);
        } else {
            int rx = (x0 < x1) ? x0 : x1;
            int ry = (y0 < y1) ? y0 : y1;
            XSetLineAttributes(dpy, g_gc, (unsigned)thick, LineSolid, CapButt, JoinMiter);
            XDrawRectangle(dpy, d, g_gc, rx, ry, (unsigned)abs(x1 - x0), (unsigned)abs(y1 - y0));
        }
    }
}

static void render_preview(void) {
    if (!g_preview || !XtIsRealized(g_preview)) return;
    Display *dpy = XtDisplay(g_preview);
    Window win = XtWindow(g_preview);
    int scr = DefaultScreen(dpy);

    if (!g_gc) {
        Colormap cmap = DefaultColormap(dpy, scr);
        for (int i = 0; i < 3; i++) {
            g_mark_cols[i] = cde_alloc_color(dpy, cmap, k_mark_hex[i], WhitePixel(dpy, scr));
        }
        g_gc = XCreateGC(dpy, win, 0, NULL);
    }

    Dimension cw = 0, ch = 0;
    XtVaGetValues(g_preview, XmNwidth, &cw, XmNheight, &ch, NULL);
    if (cw < 40 || ch < 40) return;

    if (g_view_pix == None || g_vw != (int)cw || g_vh != (int)ch) {
        if (g_view_pix != None) XFreePixmap(dpy, g_view_pix);
        g_view_pix = XCreatePixmap(dpy, win, cw, ch, DefaultDepth(dpy, scr));
        g_vw = (int)cw;
        g_vh = (int)ch;
    }

    XSetForeground(dpy, g_gc, g_pal.bg_well);
    XFillRectangle(dpy, g_view_pix, g_gc, 0, 0, cw, ch);

    if (g_cap_img && g_cap_w > 0 && g_cap_h > 0) {
        double sx = (double)(cw - 16) / (double)g_cap_w;
        double sy = (double)(ch - 16) / (double)g_cap_h;
        g_scale = (sx < sy) ? sx : sy;
        if (g_scale > 1.0) g_scale = 1.0;

        int dw = (int)lround(g_cap_w * g_scale);
        int dh = (int)lround(g_cap_h * g_scale);
        g_off_x = ((int)cw - dw) / 2;
        g_off_y = ((int)ch - dh) / 2;

        Visual *vis = DefaultVisual(dpy, scr);
        int depth = DefaultDepth(dpy, scr);
        char *sdata = malloc((size_t)dw * (size_t)dh * 4);
        if (sdata) {
            XImage *simg = XCreateImage(dpy, vis, (unsigned)depth, ZPixmap, 0,
                                        sdata, (unsigned)dw, (unsigned)dh, 32, 0);
            if (simg) {
                for (int y = 0; y < dh; y++) {
                    int sy_i = (int)(y / g_scale);
                    if (sy_i >= g_cap_h) sy_i = g_cap_h - 1;
                    for (int x = 0; x < dw; x++) {
                        int sx_i = (int)(x / g_scale);
                        if (sx_i >= g_cap_w) sx_i = g_cap_w - 1;
                        XPutPixel(simg, x, y, XGetPixel(g_cap_img, sx_i, sy_i));
                    }
                }
                XPutImage(dpy, g_view_pix, g_gc, simg, 0, 0, g_off_x, g_off_y, (unsigned)dw, (unsigned)dh);
                XDestroyImage(simg); /* also frees sdata */
            } else {
                free(sdata);
            }
        }

        render_marks_onto(dpy, g_view_pix, g_scale, g_off_x, g_off_y, 2);

        if (g_dragging) {
            XSetForeground(dpy, g_gc, g_mark_cols[g_cur_col]);
            if (g_cur_tool == 0) {
                draw_arrow_item(dpy, g_view_pix, g_gc, g_drag_x0, g_drag_y0, g_drag_x1, g_drag_y1, 2);
            } else {
                int rx = (g_drag_x0 < g_drag_x1) ? g_drag_x0 : g_drag_x1;
                int ry = (g_drag_y0 < g_drag_y1) ? g_drag_y0 : g_drag_y1;
                XDrawRectangle(dpy, g_view_pix, g_gc, rx, ry,
                               (unsigned)abs(g_drag_x1 - g_drag_x0), (unsigned)abs(g_drag_y1 - g_drag_y0));
            }
        }
    }

    XCopyArea(dpy, g_view_pix, win, g_gc, 0, 0, cw, ch, 0, 0);
}

static int export_full_png(char *saved_path, size_t path_sz) {
    if (!g_cap_img) return -1;
    Display *dpy = XtDisplay(g_preview);
    int scr = DefaultScreen(dpy);
    Pixmap full_pix = XCreatePixmap(dpy, XtWindow(g_preview),
                                    (unsigned)g_cap_w, (unsigned)g_cap_h, DefaultDepth(dpy, scr));
    XPutImage(dpy, full_pix, g_gc, g_cap_img, 0, 0, 0, 0, (unsigned)g_cap_w, (unsigned)g_cap_h);
    render_marks_onto(dpy, full_pix, 1.0, 0, 0, 4);

    XImage *out_img = XGetImage(dpy, full_pix, 0, 0, (unsigned)g_cap_w, (unsigned)g_cap_h, AllPlanes, ZPixmap);
    XFreePixmap(dpy, full_pix);
    if (!out_img) return -1;

    const char *home = getenv("HOME");
    if (!home) home = "/tmp";
    char d1[512], d2[540];
    snprintf(d1, sizeof(d1), "%s/Pictures", home); mkdir(d1, 0755);
    snprintf(d2, sizeof(d2), "%s/Pictures/Screenshots", home); mkdir(d2, 0755);

    time_t now = time(NULL);
    struct tm *tmv = localtime(&now);
    char ts[32];
    strftime(ts, sizeof(ts), "%Y%m%d_%H%M%S", tmv);
    snprintf(saved_path, path_sz, "%s/Screenshot_%s.png", d2, ts);

    FILE *fp = fopen(saved_path, "wb");
    if (!fp) { XDestroyImage(out_img); return -1; }

    png_structp png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info_ptr = png_ptr ? png_create_info_struct(png_ptr) : NULL;
    if (!png_ptr || !info_ptr || setjmp(png_jmpbuf(png_ptr))) {
        if (png_ptr) png_destroy_write_struct(&png_ptr, &info_ptr);
        fclose(fp);
        XDestroyImage(out_img);
        return -1;
    }

    png_init_io(png_ptr, fp);
    png_set_IHDR(png_ptr, info_ptr, (png_uint_32)g_cap_w, (png_uint_32)g_cap_h, 8,
                 PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png_ptr, info_ptr);

    unsigned char *row = malloc((size_t)g_cap_w * 3);
    for (int y = 0; y < g_cap_h; y++) {
        for (int x = 0; x < g_cap_w; x++) {
            unsigned long px = XGetPixel(out_img, x, y);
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
    XDestroyImage(out_img);
    return 0;
}

static void on_preview_mouse(Widget w, XtPointer client_data, XEvent *ev, Boolean *cont) {
    if (!g_cap_img || g_scale <= 0.01) return;
    if (ev->type == ButtonPress && ev->xbutton.button == Button1) {
        g_dragging = 1;
        g_drag_x0 = g_drag_x1 = ev->xbutton.x;
        g_drag_y0 = g_drag_y1 = ev->xbutton.y;
    } else if (ev->type == MotionNotify && g_dragging) {
        g_drag_x1 = ev->xmotion.x;
        g_drag_y1 = ev->xmotion.y;
        render_preview();
    } else if (ev->type == ButtonRelease && ev->xbutton.button == Button1 && g_dragging) {
        g_dragging = 0;
        if (g_mark_count < MAX_MARKS &&
            (abs(g_drag_x1 - g_drag_x0) > 5 || abs(g_drag_y1 - g_drag_y0) > 5)) {
            MarkupItem *m = &g_marks[g_mark_count++];
            m->kind = g_cur_tool;
            m->col_idx = g_cur_col;
            m->x0 = (int)lround((g_drag_x0 - g_off_x) / g_scale);
            m->y0 = (int)lround((g_drag_y0 - g_off_y) / g_scale);
            m->x1 = (int)lround((g_drag_x1 - g_off_x) / g_scale);
            m->y1 = (int)lround((g_drag_y1 - g_off_y) / g_scale);
        }
        render_preview();
    }
}

static void do_capture_mode(int region_mode) {
    Display *dpy = XtDisplay(g_toplevel);
    int scr = DefaultScreen(dpy);
    XtUnmapWidget(g_toplevel);
    XSync(dpy, False);
    struct timespec ts = {0, 220000000L};
    nanosleep(&ts, NULL);

    int rx = 0, ry = 0, rw = DisplayWidth(dpy, scr), rh = DisplayHeight(dpy, scr);
    int ok = 0;
    if (region_mode) {
        if (select_root_region(dpy, &rx, &ry, &rw, &rh) == 0) {
            ok = (capture_rect(dpy, rx, ry, rw, rh) == 0);
        }
    } else {
        ok = (capture_rect(dpy, 0, 0, rw, rh) == 0);
    }

    XtMapWidget(g_toplevel);
    XRaiseWindow(dpy, XtWindow(g_toplevel));
    render_preview();

    if (ok) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Captured %dx%d region. Drag on preview to add Arrow/Box markup, then click Save PNG.",
                 g_cap_w, g_cap_h);
        cde_set_label_text(g_status_lbl, msg);
    } else {
        cde_set_label_text(g_status_lbl, "Region selection cancelled.");
    }
}

static void on_btn_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    int id = (int)(intptr_t)client_data;
    if (id == 0) do_capture_mode(0);
    else if (id == 1) do_capture_mode(1);
    else if (id == 2) { g_cur_tool = 0; cde_set_label_text(g_status_lbl, "Markup Tool: Arrow"); }
    else if (id == 3) { g_cur_tool = 1; cde_set_label_text(g_status_lbl, "Markup Tool: Box"); }
    else if (id == 4) { g_cur_col = 0;  cde_set_label_text(g_status_lbl, "Markup Color: Red"); }
    else if (id == 5) { g_cur_col = 1;  cde_set_label_text(g_status_lbl, "Markup Color: Cyan"); }
    else if (id == 6) { g_cur_col = 2;  cde_set_label_text(g_status_lbl, "Markup Color: Amber"); }
    else if (id == 7) { if (g_mark_count > 0) g_mark_count--; render_preview(); }
    else if (id == 8) {
        char path[600];
        if (export_full_png(path, sizeof(path)) == 0) {
            char msg[640];
            snprintf(msg, sizeof(msg), "Saved PNG screenshot: %s", path);
            cde_set_label_text(g_status_lbl, msg);
        } else {
            cde_set_label_text(g_status_lbl, "Failed to save screenshot PNG.");
        }
    } else if (id == 9) {
        char path[600];
        if (export_full_png(path, sizeof(path)) == 0) {
            pid_t pid = fork();
            if (pid == 0) {
                if (fork() == 0) {
                    setsid();
                    const char *home = getenv("HOME");
                    char dtpics_bin[512];
                    snprintf(dtpics_bin, sizeof(dtpics_bin), "%s/.local/bin/dtpics",
                             home ? home : "/tmp");
                    execl(dtpics_bin, "dtpics", path, (char *)NULL);
                    execlp("dtpics", "dtpics", path, (char *)NULL);
                    _exit(127);
                }
                _exit(0);
            } else if (pid > 0) {
                waitpid(pid, NULL, 0);
            }
            char msg[640];
            snprintf(msg, sizeof(msg), "Opened screenshot in dtPics: %s", path);
            cde_set_label_text(g_status_lbl, msg);
        } else {
            cde_set_label_text(g_status_lbl, "Failed to export screenshot for dtPics.");
        }
    } else if (id == 10) {
        char path[600];
        if (export_full_png(path, sizeof(path)) == 0) {
            pid_t pid = fork();
            if (pid == 0) {
                if (fork() == 0) {
                    setsid();
                    const char *home = getenv("HOME");
                    char dtpaint_bin[512];
                    snprintf(dtpaint_bin, sizeof(dtpaint_bin), "%s/.local/bin/dtpaint",
                             home ? home : "/tmp");
                    execl(dtpaint_bin, "dtpaint", path, (char *)NULL);
                    execlp("dtpaint", "dtpaint", path, (char *)NULL);
                    _exit(127);
                }
                _exit(0);
            } else if (pid > 0) {
                waitpid(pid, NULL, 0);
            }
            char msg[640];
            snprintf(msg, sizeof(msg), "Opened screenshot in dtPaint: %s", path);
            cde_set_label_text(g_status_lbl, msg);
        } else {
            cde_set_label_text(g_status_lbl, "Failed to export screenshot for dtPaint.");
        }
    } else if (id == 11) {
        exit(0);
    }
}

static void on_expose_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    render_preview();
}

int main(int argc, char **argv) {
    int start_region = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--region") == 0) start_region = 1;
    }

    XtSetLanguageProc(NULL, NULL, NULL);
    Display *early_dpy = XOpenDisplay(NULL);
    if (early_dpy) {
        int scr = DefaultScreen(early_dpy);
        int rx = 0, ry = 0, rw = DisplayWidth(early_dpy, scr), rh = DisplayHeight(early_dpy, scr);
        if (!start_region || select_root_region(early_dpy, &rx, &ry, &rw, &rh) == 0) {
            capture_rect(early_dpy, rx, ry, rw, rh);
        }
        /* Keep early_dpy open while cap_img lives or copy after init */
    }

    g_toplevel = XtVaAppInitialize(
        &g_app, "CdeShot", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Screenshot & Markup Tool",
        XmNiconName, "Screenshot",
        XmNwidth, 980,
        NULL
    );

    cde_init_dark_palette(g_toplevel, "CdeShot", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, g_toplevel,
        XmNmarginWidth, 10,
        XmNmarginHeight, 10,
        NULL
    );

    Widget tframe = XtVaCreateManagedWidget(
        "toolFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_ETCHED_IN,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget trc = XtVaCreateManagedWidget(
        "toolRc", xmRowColumnWidgetClass, tframe,
        XmNorientation, XmHORIZONTAL,
        XmNspacing, 6,
        XmNmarginWidth, 8,
        XmNmarginHeight, 6,
        NULL
    );

    const char *btns[] = {
        "Full Screen", "Select Region", "Arrow", "Box",
        "Red", "Cyan", "Amber", "Undo", "Save PNG", "Open in dtPics", "Open with dtPaint", "Close"
    };
    for (int i = 0; i < 12; i++) {
        Widget pb = XtVaCreateManagedWidget("sBtn", xmPushButtonWidgetClass, trc,
                                            XmNmarginWidth, 7, NULL);
        cde_set_label_text(pb, btns[i]);
        XtAddCallback(pb, XmNactivateCallback, on_btn_cb, (XtPointer)(intptr_t)i);
    }

    g_status_lbl = XtVaCreateManagedWidget(
        "statusLbl", xmLabelWidgetClass, main_form,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(g_status_lbl,
                       "Drag on preview to draw Arrow/Box callouts; click Save PNG to write to ~/Pictures/Screenshots.");

    Widget pframe = XtVaCreateManagedWidget(
        "prevFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_IN,
        XmNshadowThickness, 2,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, tframe,
        XmNtopOffset, 8,
        XmNbottomAttachment, XmATTACH_WIDGET,
        XmNbottomWidget, g_status_lbl,
        XmNbottomOffset, 6,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    g_preview = XtVaCreateManagedWidget(
        "prevCanvas", xmDrawingAreaWidgetClass, pframe,
        XmNwidth, 736,
        XmNheight, 400,
        NULL
    );
    XtAddCallback(g_preview, XmNexposeCallback, on_expose_cb, NULL);
    XtAddCallback(g_preview, XmNresizeCallback, on_expose_cb, NULL);
    XtAddEventHandler(g_preview, ButtonPressMask | ButtonReleaseMask | Button1MotionMask,
                      False, on_preview_mouse, NULL);

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XtVaSetValues(g_status_lbl, XmNforeground, g_pal.fg_muted, NULL);

    XtRealizeWidget(g_toplevel);
    render_preview();
    XtAppMainLoop(g_app);
    return 0;
}
