/*
 * cde-saver-hud: Native CDE (dtscreen) 3D Wireframe Terrain & Toughbook HUD Saver
 * Uses libDtSvc DtSaverGetWindows() so it works both inside CDE Style Manager -> Screen
 * preview boxes, full-screen session lock, and standalone (--window).
 */

#define _POSIX_C_SOURCE 200809L
#include <dlfcn.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include "cde_iio_sensors.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef int (*fn_DtSaverGetWindows)(Display *, Window **, int *);

static volatile sig_atomic_t g_running = 1;
static int g_x_err = 0;

static int x_err_handler(Display *dpy, XErrorEvent *ev) {
    (void)dpy; (void)ev;
    g_x_err = 1;
    return 0;
}

static void on_sig(int s) {
    (void)s;
    g_running = 0;
}

static unsigned long alloc_hex(Display *dpy, Colormap cmap, const char *hex, unsigned long fb) {
    XColor c, ex;
    if (XAllocNamedColor(dpy, cmap, hex, &c, &ex)) return c.pixel;
    return fb;
}

static double terrain_height(double wx, double wz) {
    double valley = 1.0 - exp(-(wx * wx) * 0.08);
    double h = sin(wx * 0.42) * cos(wz * 0.35) * 2.4
             + sin(wx * 0.95 + wz * 0.6) * 0.85;
    return h * valley;
}

int main(int argc, char **argv) {
    int standalone = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--window") == 0 || strcmp(argv[i], "--preview") == 0) {
            standalone = 1;
        }
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    XSetErrorHandler(x_err_handler);

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) return 1;
    int scr = DefaultScreen(dpy);
    Colormap cmap = DefaultColormap(dpy, scr);
    unsigned long blk = BlackPixel(dpy, scr);
    unsigned long wht = WhitePixel(dpy, scr);

    Window *saver_wins = NULL;
    int num_wins = 0;
    Window own_win = None;

    if (!standalone) {
        void *dtsvc = dlopen("/usr/dt/lib/libDtSvc.so.2", RTLD_LAZY);
        if (dtsvc) {
            fn_DtSaverGetWindows pGet = (fn_DtSaverGetWindows)dlsym(dtsvc, "DtSaverGetWindows");
            if (pGet && pGet(dpy, &saver_wins, &num_wins) && num_wins > 0 && saver_wins) {
                /* Attached to dtsession saver / Style Manager preview window */
            } else {
                num_wins = 0;
            }
        }
    }

    if (num_wins == 0) {
        own_win = XCreateSimpleWindow(dpy, RootWindow(dpy, scr), 120, 90, 820, 500, 0, blk, blk);
        XStoreName(dpy, own_win, "dtSaver - 3D Wireframe Terrain & Telemetry HUD");
        XSelectInput(dpy, own_win, ExposureMask | KeyPressMask | ButtonPressMask | StructureNotifyMask);
        Atom wm_del = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(dpy, own_win, &wm_del, 1);
        XMapWindow(dpy, own_win);
        saver_wins = &own_win;
        num_wins = 1;
    }

    unsigned long col_bg      = alloc_hex(dpy, cmap, "#0B0E17", blk);
    unsigned long col_sky_ln  = alloc_hex(dpy, cmap, "#3B1D36", blk);
    unsigned long col_crimson = alloc_hex(dpy, cmap, "#B83256", wht);
    unsigned long col_cyan    = alloc_hex(dpy, cmap, "#38B2AC", wht);
    unsigned long col_bright  = alloc_hex(dpy, cmap, "#81E6D9", wht);
    unsigned long col_hud_bg  = alloc_hex(dpy, cmap, "#151A24", blk);
    unsigned long col_amber   = alloc_hex(dpy, cmap, "#F6AD55", wht);

    GC gc = XCreateGC(dpy, saver_wins[0], 0, NULL);
    XFontStruct *fn_sm = XLoadQueryFont(dpy, "6x13");
    if (!fn_sm) fn_sm = XLoadQueryFont(dpy, "fixed");
    XFontStruct *fn_lg = XLoadQueryFont(dpy, "9x15bold");
    if (!fn_lg) fn_lg = fn_sm;

    Pixmap backbuf = None;
    int bw = 0, bh = 0;
    double z_scroll = 0.0;
    long last_sensor_s = 0;
    CdeSensorSnapshot snap;
    memset(&snap, 0, sizeof(snap));
    double load1 = 0.0;

    while (g_running) {
        while (XPending(dpy)) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (own_win != None && (ev.type == KeyPress || ev.type == ButtonPress || ev.type == ClientMessage)) {
                g_running = 0;
            }
        }
        if (!g_running) break;

        time_t now = time(NULL);
        if (now != last_sensor_s) {
            cde_read_sensors_fast(&snap);
            FILE *lf = fopen("/proc/loadavg", "r");
            if (lf) { fscanf(lf, "%lf", &load1); fclose(lf); }
            last_sensor_s = now;
        }

        for (int wi = 0; wi < num_wins; wi++) {
            Window w = saver_wins[wi];
            XWindowAttributes wa;
            g_x_err = 0;
            if (!XGetWindowAttributes(dpy, w, &wa) || g_x_err || wa.width < 20 || wa.height < 20) {
                continue;
            }

            if (backbuf == None || bw != wa.width || bh != wa.height) {
                if (backbuf != None) XFreePixmap(dpy, backbuf);
                backbuf = XCreatePixmap(dpy, w, (unsigned)wa.width, (unsigned)wa.height, (unsigned)wa.depth);
                bw = wa.width;
                bh = wa.height;
            }

            XSetForeground(dpy, gc, col_bg);
            XFillRectangle(dpy, backbuf, gc, 0, 0, (unsigned)bw, (unsigned)bh);

            int horizon_y = (int)(bh * 0.44);
            double cx = bw * 0.5;
            double fov = bw * 0.58;

            /* Synth/SGI horizon scanlines & sun arc */
            XSetForeground(dpy, gc, col_sky_ln);
            for (int sy = horizon_y - 40; sy < horizon_y; sy += 6) {
                if (sy > 0) XDrawLine(dpy, backbuf, gc, 0, sy, bw, sy);
            }
            int sun_r = (bw < 300) ? 24 : 58;
            XSetForeground(dpy, gc, col_crimson);
            XDrawArc(dpy, backbuf, gc, (int)cx - sun_r, horizon_y - sun_r,
                     (unsigned)(sun_r * 2), (unsigned)(sun_r * 2), 0, 180 * 64);
            XDrawLine(dpy, backbuf, gc, 0, horizon_y, bw, horizon_y);

            /* 3D Perspective Wireframe Terrain Mesh */
            const int NX = 21;
            const int NZ = 18;
            short px[NZ][NX], py[NZ][NX];
            char valid[NZ][NX];

            double z_cell = 1.2;
            double z_frac = fmod(z_scroll, z_cell);

            for (int iz = 0; iz < NZ; iz++) {
                double dz = (iz + 1) * z_cell - z_frac;
                if (dz < 0.35) dz = 0.35;
                double wz = z_scroll + iz * z_cell;

                for (int ix = 0; ix < NX; ix++) {
                    double wx = (ix - NX / 2) * 1.15;
                    double wy = terrain_height(wx, wz) - 2.3;
                    double sx = cx + (wx / dz) * fov;
                    double sy = horizon_y - (wy / dz) * (fov * 0.55);

                    if (sx > -200 && sx < bw + 200 && sy > -100 && sy < bh + 200) {
                        px[iz][ix] = (short)sx;
                        py[iz][ix] = (short)sy;
                        valid[iz][ix] = 1;
                    } else {
                        valid[iz][ix] = 0;
                    }
                }
            }

            for (int iz = NZ - 1; iz >= 0; iz--) {
                XSetForeground(dpy, gc, (iz < 5) ? col_bright : (iz < 11 ? col_cyan : col_crimson));
                for (int ix = 0; ix < NX; ix++) {
                    if (!valid[iz][ix]) continue;
                    if (ix + 1 < NX && valid[iz][ix + 1]) {
                        XDrawLine(dpy, backbuf, gc, px[iz][ix], py[iz][ix], px[iz][ix + 1], py[iz][ix + 1]);
                    }
                    if (iz + 1 < NZ && valid[iz + 1][ix]) {
                        XDrawLine(dpy, backbuf, gc, px[iz][ix], py[iz][ix], px[iz + 1][ix], py[iz + 1][ix]);
                    }
                }
            }

            /* Floating Toughbook Telemetry HUD (scaled out in tiny preview boxes) */
            if (bw >= 360 && bh >= 220) {
                int hw = 330, hh = 92;
                int hx = 22, hy = 20;
                XSetForeground(dpy, gc, col_hud_bg);
                XFillRectangle(dpy, backbuf, gc, hx, hy, (unsigned)hw, (unsigned)hh);
                XSetForeground(dpy, gc, col_cyan);
                XDrawRectangle(dpy, backbuf, gc, hx, hy, (unsigned)hw, (unsigned)hh);
                XDrawRectangle(dpy, backbuf, gc, hx + 2, hy + 2, (unsigned)(hw - 4), (unsigned)(hh - 4));

                struct tm *tmv = localtime(&now);
                char tstr[64], l1[80], l2[80];
                strftime(tstr, sizeof(tstr), "%H:%M:%S   %a %b %d", tmv);
                snprintf(l1, sizeof(l1), "CDE WORKSTATION  |  BAT %d%% (%s)",
                         snap.bat_pct, snap.ac_online ? "AC" : "BAT");
                snprintf(l2, sizeof(l2), "LOAD %.2f  |  CPU %.0fC  |  HDG %03.0f deg",
                         load1, snap.cpu_temp_c, snap.heading_deg);

                if (fn_lg) XSetFont(dpy, gc, fn_lg->fid);
                XSetForeground(dpy, gc, col_bright);
                XDrawString(dpy, backbuf, gc, hx + 14, hy + 26, tstr, (int)strlen(tstr));

                if (fn_sm) XSetFont(dpy, gc, fn_sm->fid);
                XSetForeground(dpy, gc, col_amber);
                XDrawString(dpy, backbuf, gc, hx + 14, hy + 52, l1, (int)strlen(l1));
                XSetForeground(dpy, gc, wht);
                XDrawString(dpy, backbuf, gc, hx + 14, hy + 74, l2, (int)strlen(l2));
            }

            XCopyArea(dpy, backbuf, w, gc, 0, 0, (unsigned)bw, (unsigned)bh, 0, 0);
        }

        XFlush(dpy);
        z_scroll += 0.14;
        struct timespec ts = {0, 33000000L}; /* ~30 FPS */
        nanosleep(&ts, NULL);
    }

    if (backbuf != None) XFreePixmap(dpy, backbuf);
    XFreeGC(dpy, gc);
    XCloseDisplay(dpy);
    return 0;
}
