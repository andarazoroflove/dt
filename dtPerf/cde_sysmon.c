/*
 * cde-sysmon: SGI gr_osview / Sun CDE perfmeter Style Workstation Monitor
 * Double-buffered Xlib scrolling strip-charts & per-core bar meters in dark OSF/Motif.
 * Launched standalone or by clicking the live Perfmeter graph in the CDE Front Panel.
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <signal.h>
#include "cde_iio_sensors.h"

#define HIST_LEN  140
#define MAX_CORES 16

typedef struct {
    unsigned long long user, nice, sys, idle, iowait, irq, softirq, steal;
} CpuJiffies;

static XtAppContext g_app;
static CdeDarkPalette g_pal;
static Widget g_canvas = NULL;
static Widget g_summary_lbl = NULL;

static Pixmap g_buf = None;
static int g_bw = 0, g_bh = 0;
static GC g_gc = NULL;
static XFontStruct *g_fn = NULL;
static XFontStruct *g_fn_bold = NULL;

static Pixel g_col_cpu, g_col_sys, g_col_mem, g_col_swap, g_col_rx, g_col_tx, g_col_grid;

static CpuJiffies g_prev_total;
static CpuJiffies g_prev_core[MAX_CORES];
static int g_num_cores = 0;
static int g_have_prev_cpu = 0;
static int g_demo_mode = 0;

static double g_cpu_hist[HIST_LEN];
static double g_sys_hist[HIST_LEN];
static double g_mem_hist[HIST_LEN];
static double g_rx_hist[HIST_LEN];  /* KB/s */
static double g_tx_hist[HIST_LEN];  /* KB/s */
static double g_core_pct[MAX_CORES];

static double g_mem_used_gb = 0.0, g_mem_tot_gb = 1.0;
static double g_swap_used_gb = 0.0, g_swap_tot_gb = 0.0;
static unsigned long long g_prev_rx_bytes = 0, g_prev_tx_bytes = 0;
static int g_have_prev_net = 0;
static double g_cur_rx_kbs = 0.0, g_cur_tx_kbs = 0.0;
static int g_interval_ms = 1000;

static double calc_cpu_delta(const CpuJiffies * prev, const CpuJiffies * cur, double *sys_out) {
    unsigned long long p_idle = prev->idle + prev->iowait;
    unsigned long long c_idle = cur->idle + cur->iowait;
    unsigned long long p_tot = p_idle + prev->user + prev->nice + prev->sys + prev->irq + prev->softirq + prev->steal;
    unsigned long long c_tot = c_idle + cur->user + cur->nice + cur->sys + cur->irq + cur->softirq + cur->steal;
    if (c_tot <= p_tot) {
        if (sys_out) *sys_out = 0.0;
        return 0.0;
    }
    unsigned long long dt = c_tot - p_tot;
    unsigned long long didle = (c_idle >= p_idle) ? (c_idle - p_idle) : 0;
    unsigned long long dsys = (cur->sys + cur->irq + cur->softirq) - (prev->sys + prev->irq + prev->softirq);
    if (sys_out) *sys_out = ((double)dsys * 100.0) / (double)dt;
    double pct = ((double)(dt - didle) * 100.0) / (double)dt;
    if (pct < 0.0) pct = 0.0;
    if (pct > 100.0) pct = 100.0;
    return pct;
}

static void push_hist(double *arr, double val) {
    memmove(arr, arr + 1, sizeof(double) * (HIST_LEN - 1));
    arr[HIST_LEN - 1] = val;
}

static void sample_metrics(void) {
    if (g_demo_mode) {
        g_num_cores = 4;
        g_core_pct[0] = 34.0; g_core_pct[1] = 22.0; g_core_pct[2] = 48.0; g_core_pct[3] = 19.0;
        g_mem_used_gb = 2.64; g_mem_tot_gb = 7.68; g_swap_used_gb = 0.0;
        for (int i = 0; i < HIST_LEN; i++) {
            g_cpu_hist[i] = 28.0 + 18.0 * sin((double)i * 0.14) + 7.0 * cos((double)i * 0.37);
            g_sys_hist[i] = 6.5 + 3.5 * sin((double)i * 0.21);
            g_mem_hist[i] = 33.5 + 1.8 * sin((double)i * 0.06);
            g_rx_hist[i]  = 92.0 + 64.0 * sin((double)i * 0.19) + 22.0 * cos((double)i * 0.43);
            g_tx_hist[i]  = 28.0 + 16.0 * cos((double)i * 0.17);
        }
        g_cur_rx_kbs = g_rx_hist[HIST_LEN - 1];
        g_cur_tx_kbs = g_tx_hist[HIST_LEN - 1];
        return;
    }

    /* 1. CPU */
    FILE *fp = fopen("/proc/stat", "r");
    if (fp) {
        char line[256];
        CpuJiffies cur_tot = {0};
        CpuJiffies cur_cores[MAX_CORES];
        memset(cur_cores, 0, sizeof(cur_cores));
        int cores = 0;

        while (fgets(line, sizeof(line), fp)) {
            if (strncmp(line, "cpu ", 4) == 0) {
                sscanf(line + 4, "%llu %llu %llu %llu %llu %llu %llu %llu",
                       &cur_tot.user, &cur_tot.nice, &cur_tot.sys, &cur_tot.idle,
                       &cur_tot.iowait, &cur_tot.irq, &cur_tot.softirq, &cur_tot.steal);
            } else if (strncmp(line, "cpu", 3) == 0 && line[3] >= '0' && line[3] <= '9') {
                int cid = atoi(line + 3);
                if (cid >= 0 && cid < MAX_CORES) {
                    char *sp = strchr(line, ' ');
                    if (sp) {
                        sscanf(sp + 1, "%llu %llu %llu %llu %llu %llu %llu %llu",
                               &cur_cores[cid].user, &cur_cores[cid].nice, &cur_cores[cid].sys,
                               &cur_cores[cid].idle, &cur_cores[cid].iowait, &cur_cores[cid].irq,
                               &cur_cores[cid].softirq, &cur_cores[cid].steal);
                        if (cid + 1 > cores) cores = cid + 1;
                    }
                }
            }
        }
        fclose(fp);
        g_num_cores = cores;

        if (g_have_prev_cpu) {
            double sys_p = 0.0;
            double tot_p = calc_cpu_delta(&g_prev_total, &cur_tot, &sys_p);
            push_hist(g_cpu_hist, tot_p);
            push_hist(g_sys_hist, sys_p);
            for (int i = 0; i < cores; i++) {
                g_core_pct[i] = calc_cpu_delta(&g_prev_core[i], &cur_cores[i], NULL);
            }
        }
        g_prev_total = cur_tot;
        memcpy(g_prev_core, cur_cores, sizeof(cur_cores));
        g_have_prev_cpu = 1;
    }

    /* 2. Memory */
    fp = fopen("/proc/meminfo", "r");
    if (fp) {
        char line[128];
        unsigned long long mem_tot = 0, mem_avail = 0, swp_tot = 0, swp_free = 0;
        while (fgets(line, sizeof(line), fp)) {
            sscanf(line, "MemTotal: %llu kB", &mem_tot);
            sscanf(line, "MemAvailable: %llu kB", &mem_avail);
            sscanf(line, "SwapTotal: %llu kB", &swp_tot);
            sscanf(line, "SwapFree: %llu kB", &swp_free);
        }
        fclose(fp);
        if (mem_tot > 0) {
            unsigned long long used = (mem_tot > mem_avail) ? (mem_tot - mem_avail) : 0;
            g_mem_tot_gb  = (double)mem_tot / (1024.0 * 1024.0);
            g_mem_used_gb = (double)used / (1024.0 * 1024.0);
            push_hist(g_mem_hist, ((double)used * 100.0) / (double)mem_tot);
        }
        g_swap_tot_gb  = (double)swp_tot / (1024.0 * 1024.0);
        g_swap_used_gb = (double)((swp_tot > swp_free) ? (swp_tot - swp_free) : 0) / (1024.0 * 1024.0);
    }

    /* 3. Network RX/TX */
    fp = fopen("/proc/net/dev", "r");
    if (fp) {
        char line[256];
        unsigned long long rx_sum = 0, tx_sum = 0;
        int ln = 0;
        while (fgets(line, sizeof(line), fp)) {
            if (++ln <= 2) continue;
            char *colon = strchr(line, ':');
            if (!colon) continue;
            *colon = '\0';
            char *ifn = line;
            while (*ifn == ' ') ifn++;
            if (strcmp(ifn, "lo") == 0) continue;

            unsigned long long rxb = 0, txb = 0, dummy = 0;
            if (sscanf(colon + 1, "%llu %llu %llu %llu %llu %llu %llu %llu %llu",
                       &rxb, &dummy, &dummy, &dummy, &dummy, &dummy, &dummy, &dummy, &txb) >= 9) {
                rx_sum += rxb;
                tx_sum += txb;
            }
        }
        fclose(fp);

        double dt_s = (double)g_interval_ms / 1000.0;
        if (g_have_prev_net && dt_s > 0.05) {
            g_cur_rx_kbs = (rx_sum >= g_prev_rx_bytes) ? ((double)(rx_sum - g_prev_rx_bytes) / 1024.0 / dt_s) : 0.0;
            g_cur_tx_kbs = (tx_sum >= g_prev_tx_bytes) ? ((double)(tx_sum - g_prev_tx_bytes) / 1024.0 / dt_s) : 0.0;
            push_hist(g_rx_hist, g_cur_rx_kbs);
            push_hist(g_tx_hist, g_cur_tx_kbs);
        }
        g_prev_rx_bytes = rx_sum;
        g_prev_tx_bytes = tx_sum;
        g_have_prev_net = 1;
    }
}

static void init_sysmon_gfx(Widget w) {
    Display *dpy = XtDisplay(w);
    int scr = DefaultScreen(dpy);
    Colormap cmap = DefaultColormap(dpy, scr);
    Pixel blk = BlackPixel(dpy, scr);
    Pixel wht = WhitePixel(dpy, scr);

    g_col_cpu  = cde_alloc_color(dpy, cmap, "#4FD1C5", wht);
    g_col_sys  = cde_alloc_color(dpy, cmap, "#FC8181", wht);
    g_col_mem  = cde_alloc_color(dpy, cmap, "#F6AD55", wht);
    g_col_swap = cde_alloc_color(dpy, cmap, "#B794F4", wht);
    g_col_rx   = cde_alloc_color(dpy, cmap, "#68D391", wht);
    g_col_tx   = cde_alloc_color(dpy, cmap, "#63B3ED", wht);
    g_col_grid = cde_alloc_color(dpy, cmap, "#242B38", blk);

    g_gc = XCreateGC(dpy, XtWindow(w), 0, NULL);
    g_fn = XLoadQueryFont(dpy, "6x13");
    if (!g_fn) g_fn = XLoadQueryFont(dpy, "fixed");
    g_fn_bold = XLoadQueryFont(dpy, "8x13bold");
    if (!g_fn_bold) g_fn_bold = g_fn;
}

static void draw_strip_chart(Display *dpy, Drawable d, int x, int y, int w, int h,
                             const char *title, const char *right_txt,
                             const double *s1, Pixel c1, const double *s2, Pixel c2, double max_val) {
    if (max_val < 1.0) max_val = 1.0;

    if (g_fn_bold) XSetFont(dpy, g_gc, g_fn_bold->fid);
    XSetForeground(dpy, g_gc, c1);
    XDrawString(dpy, d, g_gc, x, y - 5, title, (int)strlen(title));

    if (g_fn) XSetFont(dpy, g_gc, g_fn->fid);
    int rlen = (int)strlen(right_txt);
    int rw = g_fn ? XTextWidth(g_fn, right_txt, rlen) : rlen * 6;
    XSetForeground(dpy, g_gc, g_pal.fg_primary);
    XDrawString(dpy, d, g_gc, x + w - rw, y - 5, right_txt, rlen);

    XSetForeground(dpy, g_gc, g_pal.bg_well);
    XFillRectangle(dpy, d, g_gc, x, y, (unsigned)w, (unsigned)h);

    /* Oscilloscope grid */
    XSetForeground(dpy, g_gc, g_col_grid);
    for (int gy = 1; gy < 4; gy++) {
        int ly = y + (h * gy) / 4;
        XDrawLine(dpy, d, g_gc, x, ly, x + w, ly);
    }
    for (int gx = x + 28; gx < x + w; gx += 28) {
        XDrawLine(dpy, d, g_gc, gx, y, gx, y + h);
    }

    /* Filled area under primary trace + crisp top trace */
    for (int i = 1; i < HIST_LEN; i++) {
        int x0 = x + ((i - 1) * (w - 2)) / (HIST_LEN - 1) + 1;
        int x1 = x + (i * (w - 2)) / (HIST_LEN - 1) + 1;
        double v0 = s1[i - 1] / max_val; if (v0 > 1.0) v0 = 1.0; if (v0 < 0.0) v0 = 0.0;
        double v1 = s1[i] / max_val;     if (v1 > 1.0) v1 = 1.0; if (v1 < 0.0) v1 = 0.0;
        int y0 = y + h - 2 - (int)lround(v0 * (h - 4));
        int y1 = y + h - 2 - (int)lround(v1 * (h - 4));

        XSetLineAttributes(dpy, g_gc, 2, LineSolid, CapRound, JoinRound);
        XSetForeground(dpy, g_gc, c1);
        XDrawLine(dpy, d, g_gc, x0, y0, x1, y1);

        if (s2) {
            double u0 = s2[i - 1] / max_val; if (u0 > 1.0) u0 = 1.0; if (u0 < 0.0) u0 = 0.0;
            double u1 = s2[i] / max_val;     if (u1 > 1.0) u1 = 1.0; if (u1 < 0.0) u1 = 0.0;
            int sy0 = y + h - 2 - (int)lround(u0 * (h - 4));
            int sy1 = y + h - 2 - (int)lround(u1 * (h - 4));
            XSetLineAttributes(dpy, g_gc, 1, LineSolid, CapButt, JoinMiter);
            XSetForeground(dpy, g_gc, c2);
            XDrawLine(dpy, d, g_gc, x0, sy0, x1, sy1);
        }
    }
    XSetLineAttributes(dpy, g_gc, 1, LineSolid, CapButt, JoinMiter);
    XSetForeground(dpy, g_gc, g_pal.fg_muted);
    XDrawRectangle(dpy, d, g_gc, x, y, (unsigned)w, (unsigned)h);
}

static void render_sysmon(void) {
    if (!g_canvas || !XtIsRealized(g_canvas)) return;
    Display *dpy = XtDisplay(g_canvas);
    Window win = XtWindow(g_canvas);
    if (!g_gc) init_sysmon_gfx(g_canvas);

    Dimension cw = 0, ch = 0;
    XtVaGetValues(g_canvas, XmNwidth, &cw, XmNheight, &ch, NULL);
    if (cw < 100 || ch < 100) return;

    if (g_buf == None || g_bw != (int)cw || g_bh != (int)ch) {
        if (g_buf != None) XFreePixmap(dpy, g_buf);
        g_buf = XCreatePixmap(dpy, win, cw, ch, DefaultDepth(dpy, DefaultScreen(dpy)));
        g_bw = (int)cw;
        g_bh = (int)ch;
    }

    XSetForeground(dpy, g_gc, g_pal.bg_card);
    XFillRectangle(dpy, g_buf, g_gc, 0, 0, cw, ch);

    int pad = 14;
    int chart_w = (int)cw - pad * 2;
    int top_h = ((int)ch - 135) / 3;
    if (top_h < 56) top_h = 56;

    char rtxt[128];
    snprintf(rtxt, sizeof(rtxt), "Total: %5.1f%%   Kernel: %4.1f%%",
             g_cpu_hist[HIST_LEN - 1], g_sys_hist[HIST_LEN - 1]);
    draw_strip_chart(dpy, g_buf, pad, 22, chart_w, top_h,
                     "CPU UTILIZATION (USER + KERNEL)", rtxt,
                     g_cpu_hist, g_col_cpu, g_sys_hist, g_col_sys, 100.0);

    snprintf(rtxt, sizeof(rtxt), "RAM: %.2f / %.2f GiB (%.0f%%)   Swap: %.2f GiB",
             g_mem_used_gb, g_mem_tot_gb, g_mem_hist[HIST_LEN - 1], g_swap_used_gb);
    draw_strip_chart(dpy, g_buf, pad, 22 + top_h + 26, chart_w, top_h,
                     "PHYSICAL MEMORY & SWAP", rtxt,
                     g_mem_hist, g_col_mem, NULL, 0, 100.0);

    double net_peak = 64.0;
    for (int i = 0; i < HIST_LEN; i++) {
        if (g_rx_hist[i] > net_peak) net_peak = g_rx_hist[i];
        if (g_tx_hist[i] > net_peak) net_peak = g_tx_hist[i];
    }
    snprintf(rtxt, sizeof(rtxt), "RX: %6.1f KB/s   TX: %6.1f KB/s   (Scale: %.0f KB/s)",
             g_cur_rx_kbs, g_cur_tx_kbs, net_peak);
    draw_strip_chart(dpy, g_buf, pad, 22 + (top_h + 26) * 2, chart_w, top_h,
                     "NETWORK THROUGHPUT (GREEN=RX / BLUE=TX)", rtxt,
                     g_rx_hist, g_col_rx, g_tx_hist, g_col_tx, net_peak * 1.15);

    /* Per-Core SGI gr_osview Bar Strip along bottom */
    int cy = 22 + (top_h + 26) * 3 - 4;
    int ncores = (g_num_cores > 0) ? g_num_cores : 4;
    int col_w = (chart_w - (ncores - 1) * 10) / ncores;
    if (col_w > 20) {
        for (int c = 0; c < ncores; c++) {
            int bx = pad + c * (col_w + 10);
            char clbl[48];
            snprintf(clbl, sizeof(clbl), "CPU%d %3.0f%%", c, g_core_pct[c]);
            if (g_fn) XSetFont(dpy, g_gc, g_fn->fid);
            XSetForeground(dpy, g_gc, g_pal.fg_primary);
            XDrawString(dpy, g_buf, g_gc, bx, cy, clbl, (int)strlen(clbl));

            XSetForeground(dpy, g_gc, g_pal.bg_well);
            XFillRectangle(dpy, g_buf, g_gc, bx, cy + 5, (unsigned)col_w, 16);
            int fw = (int)lround((g_core_pct[c] / 100.0) * (col_w - 2));
            if (fw > 0) {
                XSetForeground(dpy, g_gc, (g_core_pct[c] > 80.0) ? g_col_sys : g_col_cpu);
                XFillRectangle(dpy, g_buf, g_gc, bx + 1, cy + 6, (unsigned)fw, 14);
            }
            XSetForeground(dpy, g_gc, g_col_grid);
            XDrawRectangle(dpy, g_buf, g_gc, bx, cy + 5, (unsigned)col_w, 16);
        }
    }

    XCopyArea(dpy, g_buf, win, g_gc, 0, 0, cw, ch, 0, 0);
}

static void update_all(void) {
    sample_metrics();
    render_sysmon();

    CdeSensorSnapshot snap;
    cde_read_sensors_fast(&snap);
    double l1 = 0, l5 = 0, l15 = 0;
    FILE *lf = fopen("/proc/loadavg", "r");
    if (lf) {
        fscanf(lf, "%lf %lf %lf", &l1, &l5, &l15);
        fclose(lf);
    }

    char sum[256];
    snprintf(sum, sizeof(sum),
             "Load Avg: %.2f %.2f %.2f   |   CPU Temp: %.1f C   |   Battery: %d%% (%.1f W, %s)",
             l1, l5, l15, snap.cpu_temp_c, snap.bat_pct, snap.bat_watts,
             snap.ac_online ? "AC Mains" : "Discharging");
    cde_set_label_text(g_summary_lbl, sum);
}

static void on_speed_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    g_interval_ms = (int)(intptr_t)client_data;
}

static void on_expose_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    render_sysmon();
}

static void on_close_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    exit(0);
}

static void on_timer(XtPointer client_data, XtIntervalId *id) {
    update_all();
    XtAppAddTimeOut(g_app, (unsigned long)g_interval_ms, on_timer, NULL);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) { if (strcmp(argv[i], "--demo") == 0) g_demo_mode = 1; }
    XtSetLanguageProc(NULL, NULL, NULL);

    Widget toplevel = XtVaAppInitialize(
        &g_app, "CdeSysmon", NULL, 0, &argc, argv, NULL,
        XmNtitle, "CDE Workstation Performance Monitor (perfmeter)",
        XmNiconName, "PerfMeter",
        XmNwidth, 680,
        NULL
    );

    cde_init_dark_palette(toplevel, "CdeSysmon", &g_pal);

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, toplevel,
        XmNmarginWidth, 10,
        XmNmarginHeight, 10,
        NULL
    );

    Widget bot_form = XtVaCreateManagedWidget(
        "botForm", xmFormWidgetClass, main_form,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget btn_close = XtVaCreateManagedWidget(
        "btnClose", xmPushButtonWidgetClass, bot_form,
        XmNrightAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNmarginWidth, 14,
        NULL
    );
    cde_set_label_text(btn_close, "Close");
    XtAddCallback(btn_close, XmNactivateCallback, on_close_cb, NULL);

    Widget btn_slow = XtVaCreateManagedWidget(
        "btn2s", xmPushButtonWidgetClass, bot_form,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, btn_close,
        XmNrightOffset, 8,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNmarginWidth, 8,
        NULL
    );
    cde_set_label_text(btn_slow, "2.0s");
    XtAddCallback(btn_slow, XmNactivateCallback, on_speed_cb, (XtPointer)2000);

    Widget btn_norm = XtVaCreateManagedWidget(
        "btn1s", xmPushButtonWidgetClass, bot_form,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, btn_slow,
        XmNrightOffset, 4,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNmarginWidth, 8,
        NULL
    );
    cde_set_label_text(btn_norm, "1.0s");
    XtAddCallback(btn_norm, XmNactivateCallback, on_speed_cb, (XtPointer)1000);

    Widget btn_fast = XtVaCreateManagedWidget(
        "btnFast", xmPushButtonWidgetClass, bot_form,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, btn_norm,
        XmNrightOffset, 4,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNmarginWidth, 8,
        NULL
    );
    cde_set_label_text(btn_fast, "0.5s");
    XtAddCallback(btn_fast, XmNactivateCallback, on_speed_cb, (XtPointer)500);

    g_summary_lbl = XtVaCreateManagedWidget(
        "sumLbl", xmLabelWidgetClass, bot_form,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_WIDGET,
        XmNrightWidget, btn_fast,
        XmNrightOffset, 8,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNtopAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );

    Widget cframe = XtVaCreateManagedWidget(
        "cFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_IN,
        XmNshadowThickness, 2,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_WIDGET,
        XmNbottomWidget, bot_form,
        XmNbottomOffset, 8,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    g_canvas = XtVaCreateManagedWidget(
        "perfCanvas", xmDrawingAreaWidgetClass, cframe,
        XmNwidth, 656,
        XmNheight, 365,
        NULL
    );
    XtAddCallback(g_canvas, XmNexposeCallback, on_expose_cb, NULL);
    XtAddCallback(g_canvas, XmNresizeCallback, on_expose_cb, NULL);

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XtVaSetValues(g_summary_lbl, XmNforeground, g_pal.fg_muted, NULL);

    sample_metrics();
    XtRealizeWidget(toplevel);
    update_all();
    XtAppAddTimeOut(g_app, 500, on_timer, NULL);
    XtAppMainLoop(g_app);
    return 0;
}
