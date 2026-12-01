/*
 * cde-vpn-manager: Compact OSF/Motif WireGuard (wg0 / wg0.conf) Applet for CDE
 * - Lives in the CDE Workspace Right-Click Menu (DtRootMenu)
 * - Controls WireGuard wg0 / wg0.conf (via sudo wg-quick by default)
 * - Features ON / OFF controls + live double-buffered RX/TX traffic strip-chart
 * - Dynamically updates its 48x48 CDE minimized desktop icon:
 *     GREEN = Connected (wg0 tunnel active)
 *     RED   = Disconnected (wg0 tunnel down)
 */

#define _POSIX_C_SOURCE 200809L
#include "cde_motif_theme.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define HIST_LEN      90
#define ICON_SZ       48

static XtAppContext   g_app;
static CdeDarkPalette g_pal;
static Widget         g_toplevel   = NULL;
static Widget         g_state_lbl  = NULL;
static Widget         g_ip_lbl     = NULL;
static Widget         g_msg_lbl    = NULL;
static Widget         g_btn_on     = NULL;
static Widget         g_btn_off    = NULL;
static Widget         g_canvas     = NULL;

static Pixmap         g_buf        = None;
static int            g_bw = 0, g_bh = 0;
static GC             g_gc         = NULL;
static XFontStruct   *g_fn         = NULL;
static XFontStruct   *g_fn_bold    = NULL;

static Pixmap         g_icon_on    = None;
static Pixmap         g_icon_off   = None;
static int            g_last_icon_state = -1;

static Pixel g_col_green, g_col_green_dk, g_col_red, g_col_red_dk;
static Pixel g_col_rx, g_col_tx, g_col_grid, g_col_bevel_hi, g_col_bevel_lo;

static int                g_wg_up          = 0;
static int                g_demo_mode      = 0;
static char               g_wg_ip[96]      = "--";
static unsigned long long g_prev_rx        = 0;
static unsigned long long g_prev_tx        = 0;
static unsigned long long g_total_rx       = 0;
static unsigned long long g_total_tx       = 0;
static int                g_have_prev_bytes = 0;
static double             g_cur_rx_kbs     = 0.0;
static double             g_cur_tx_kbs     = 0.0;
static double             g_rx_hist[HIST_LEN];
static double             g_tx_hist[HIST_LEN];

/* Async command execution state */
static pid_t g_bg_pid  = -1;
static int   g_bg_pipe = -1;
static char  g_bg_desc[128] = "";

static int run_sync_cmd(char *const argv[], char *buf, size_t bufsz) {
    int pfd[2];
    if (buf && bufsz > 0) buf[0] = '\0';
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
    size_t total = 0;
    char discard[256];
    while (1) {
        ssize_t n = (buf && total + 1 < bufsz)
            ? read(pfd[0], buf + total, bufsz - 1 - total)
            : read(pfd[0], discard, sizeof(discard));
        if (n <= 0) break;
        if (buf && total + 1 < bufsz) total += (size_t)n;
    }
    if (buf && bufsz > 0) buf[total] = '\0';
    close(pfd[0]);

    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int nm_has_wg0(void) {
    char out[4096];
    char *argv[] = {"/usr/bin/nmcli", "-t", "-f", "NAME", "connection", "show", NULL};
    if (run_sync_cmd(argv, out, sizeof(out)) != 0) return 0;
    char *save = NULL;
    for (char *ln = strtok_r(out, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
        if (strcmp(ln, "wg0") == 0) return 1;
    }
    return 0;
}

static int is_wg0_interface_up(void) {
    struct stat st;
    return (stat("/sys/class/net/wg0", &st) == 0) ? 1 : 0;
}

static void query_wg0_ip(char *out_ip, size_t sz) {
    char buf[512];
    char *argv[] = {"/usr/bin/ip", "-4", "-br", "addr", "show", "dev", "wg0", NULL};
    if (run_sync_cmd(argv, buf, sizeof(buf)) == 0 && buf[0]) {
        /* Format: wg0   UNKNOWN   10.0.0.2/24 */
        char ifn[32] = "", state[32] = "", addr[64] = "";
        if (sscanf(buf, "%31s %31s %63s", ifn, state, addr) == 3 && addr[0]) {
            snprintf(out_ip, sz, "%s", addr);
            return;
        }
    }
    snprintf(out_ip, sz, "wg0 active");
}

static void push_hist(double *arr, double val) {
    memmove(arr, arr + 1, sizeof(double) * (HIST_LEN - 1));
    arr[HIST_LEN - 1] = val;
}

static void format_bytes(unsigned long long b, char *out, size_t sz) {
    if (b >= 1024ULL * 1024ULL * 1024ULL)
        snprintf(out, sz, "%.2f GiB", (double)b / (1024.0 * 1024.0 * 1024.0));
    else if (b >= 1024ULL * 1024ULL)
        snprintf(out, sz, "%.1f MiB", (double)b / (1024.0 * 1024.0));
    else if (b >= 1024ULL)
        snprintf(out, sz, "%.0f KiB", (double)b / 1024.0);
    else
        snprintf(out, sz, "%llu B", b);
}

static Pixmap build_status_icon_pixmap(Display *dpy, Window win, int connected) {
    int scr = DefaultScreen(dpy);
    Pixmap pm = XCreatePixmap(dpy, win, ICON_SZ, ICON_SZ, DefaultDepth(dpy, scr));
    GC ic_gc = XCreateGC(dpy, pm, 0, NULL);

    /* Outer Motif 3D beveled tile */
    XSetForeground(dpy, ic_gc, g_pal.bg_card);
    XFillRectangle(dpy, pm, ic_gc, 0, 0, ICON_SZ, ICON_SZ);

    XSetForeground(dpy, ic_gc, g_col_bevel_hi);
    XDrawLine(dpy, pm, ic_gc, 0, 0, ICON_SZ - 1, 0);
    XDrawLine(dpy, pm, ic_gc, 0, 0, 0, ICON_SZ - 1);
    XDrawLine(dpy, pm, ic_gc, 1, 1, ICON_SZ - 2, 1);
    XDrawLine(dpy, pm, ic_gc, 1, 1, 1, ICON_SZ - 2);

    XSetForeground(dpy, ic_gc, g_col_bevel_lo);
    XDrawLine(dpy, pm, ic_gc, 0, ICON_SZ - 1, ICON_SZ - 1, ICON_SZ - 1);
    XDrawLine(dpy, pm, ic_gc, ICON_SZ - 1, 0, ICON_SZ - 1, ICON_SZ - 1);
    XDrawLine(dpy, pm, ic_gc, 1, ICON_SZ - 2, ICON_SZ - 2, ICON_SZ - 2);
    XDrawLine(dpy, pm, ic_gc, ICON_SZ - 2, 1, ICON_SZ - 2, ICON_SZ - 2);

    /* Bold Green (Connected) or Red (Disconnected) status plate */
    Pixel fill_c = connected ? g_col_green    : g_col_red;
    Pixel rim_c  = connected ? g_col_green_dk : g_col_red_dk;

    XSetForeground(dpy, ic_gc, rim_c);
    XFillRectangle(dpy, pm, ic_gc, 4, 4, ICON_SZ - 8, ICON_SZ - 8);
    XSetForeground(dpy, ic_gc, fill_c);
    XFillRectangle(dpy, pm, ic_gc, 6, 6, ICON_SZ - 12, ICON_SZ - 12);

    /* Crisp white padlock / VPN emblem */
    Pixel wht = WhitePixel(dpy, scr);
    XSetForeground(dpy, ic_gc, wht);
    XSetLineAttributes(dpy, ic_gc, 2, LineSolid, CapRound, JoinRound);
    if (connected) {
        /* Closed shackle */
        XDrawArc(dpy, pm, ic_gc, 17, 9, 14, 14, 0, 180 * 64);
    } else {
        /* Open shackle shifted up/right */
        XDrawArc(dpy, pm, ic_gc, 20, 7, 14, 14, 0, 180 * 64);
    }
    /* Padlock body */
    XFillRectangle(dpy, pm, ic_gc, 14, 19, 20, 13);
    /* Keyhole */
    XSetForeground(dpy, ic_gc, rim_c);
    XFillRectangle(dpy, pm, ic_gc, 22, 23, 4, 6);

    /* Bottom label "ON" / "OFF" inside icon */
    if (g_fn_bold) XSetFont(dpy, ic_gc, g_fn_bold->fid);
    const char *tag = connected ? "ON" : "OFF";
    int tw = g_fn_bold ? XTextWidth(g_fn_bold, tag, (int)strlen(tag)) : (int)strlen(tag) * 7;
    XSetForeground(dpy, ic_gc, wht);
    XDrawString(dpy, pm, ic_gc, (ICON_SZ - tw) / 2, 43, tag, (int)strlen(tag));

    XFreeGC(dpy, ic_gc);
    return pm;
}

static void sync_minimized_icon(int connected) {
    if (!g_toplevel || !XtIsRealized(g_toplevel)) return;
    if (g_last_icon_state == connected) return;

    Display *dpy = XtDisplay(g_toplevel);
    Window win = XtWindow(g_toplevel);
    if (g_icon_on == None)
        g_icon_on = build_status_icon_pixmap(dpy, win, 1);
    if (g_icon_off == None)
        g_icon_off = build_status_icon_pixmap(dpy, win, 0);

    Pixmap target_pm = connected ? g_icon_on : g_icon_off;
    const char *ic_name = connected ? "VPN: ON" : "VPN: OFF";

    XtVaSetValues(g_toplevel,
                  XmNiconPixmap, target_pm,
                  XmNiconName, ic_name,
                  NULL);

    /* Also update XWMHints directly so dtwm immediately repaints minimized desktop icon */
    XWMHints *wmh = XGetWMHints(dpy, win);
    if (!wmh) wmh = XAllocWMHints();
    if (wmh) {
        wmh->flags |= IconPixmapHint;
        wmh->icon_pixmap = target_pm;
        XSetWMHints(dpy, win, wmh);
        XFree(wmh);
    }
    XSetIconName(dpy, win, ic_name);
    XFlush(dpy);
    g_last_icon_state = connected;
}

static void sample_vpn_metrics(void) {
    if (g_demo_mode) {
        g_wg_up = 1;
        snprintf(g_wg_ip, sizeof(g_wg_ip), "10.8.0.2/24  •  Endpoint: vpn.example.net:51820");
        g_total_rx = 428ULL * 1024ULL * 1024ULL;
        g_total_tx = 96ULL * 1024ULL * 1024ULL;
        for (int i = 0; i < HIST_LEN; i++) {
            g_rx_hist[i] = 48.0 + 34.0 * sin((double)i * 0.22) + 12.0 * cos((double)i * 0.51);
            g_tx_hist[i] = 18.0 + 11.0 * cos((double)i * 0.19);
        }
        g_cur_rx_kbs = g_rx_hist[HIST_LEN - 1];
        g_cur_tx_kbs = g_tx_hist[HIST_LEN - 1];
        return;
    }

    int up = is_wg0_interface_up();
    int was_up = g_wg_up;
    g_wg_up = up;

    if (!up) {
        snprintf(g_wg_ip, sizeof(g_wg_ip), "Tunnel inactive (wg0.conf)");
        g_have_prev_bytes = 0;
        g_cur_rx_kbs = 0.0;
        g_cur_tx_kbs = 0.0;
        g_total_rx = 0;
        g_total_tx = 0;
        push_hist(g_rx_hist, 0.0);
        push_hist(g_tx_hist, 0.0);
        return;
    }

    if (!was_up || strcmp(g_wg_ip, "--") == 0 || strncmp(g_wg_ip, "Tunnel", 6) == 0) {
        query_wg0_ip(g_wg_ip, sizeof(g_wg_ip));
    }

    FILE *fp = fopen("/proc/net/dev", "r");
    if (!fp) return;
    char line[256];
    int found = 0;
    unsigned long long rxb = 0, txb = 0, dummy = 0;
    while (fgets(line, sizeof(line), fp)) {
        char *colon = strchr(line, ':');
        if (!colon) continue;
        *colon = '\0';
        char *ifn = line;
        while (*ifn == ' ') ifn++;
        if (strcmp(ifn, "wg0") == 0) {
            if (sscanf(colon + 1, "%llu %llu %llu %llu %llu %llu %llu %llu %llu",
                       &rxb, &dummy, &dummy, &dummy, &dummy, &dummy, &dummy, &dummy, &txb) >= 9) {
                found = 1;
            }
            break;
        }
    }
    fclose(fp);

    if (found) {
        g_total_rx = rxb;
        g_total_tx = txb;
        if (g_have_prev_bytes) {
            g_cur_rx_kbs = (rxb >= g_prev_rx) ? ((double)(rxb - g_prev_rx) / 1024.0) : 0.0;
            g_cur_tx_kbs = (txb >= g_prev_tx) ? ((double)(txb - g_prev_tx) / 1024.0) : 0.0;
        } else {
            g_cur_rx_kbs = 0.0;
            g_cur_tx_kbs = 0.0;
        }
        g_prev_rx = rxb;
        g_prev_tx = txb;
        g_have_prev_bytes = 1;
        push_hist(g_rx_hist, g_cur_rx_kbs);
        push_hist(g_tx_hist, g_cur_tx_kbs);
    }
}

static void render_graph(void) {
    if (!g_canvas || !XtIsRealized(g_canvas)) return;
    Display *dpy = XtDisplay(g_canvas);
    Window win = XtWindow(g_canvas);

    Dimension cw = 0, ch = 0;
    XtVaGetValues(g_canvas, XmNwidth, &cw, XmNheight, &ch, NULL);
    if (cw < 60 || ch < 40) return;

    if (g_buf == None || g_bw != (int)cw || g_bh != (int)ch) {
        if (g_buf != None) XFreePixmap(dpy, g_buf);
        g_buf = XCreatePixmap(dpy, win, cw, ch, DefaultDepth(dpy, DefaultScreen(dpy)));
        g_bw = (int)cw;
        g_bh = (int)ch;
    }

    XSetForeground(dpy, g_gc, g_pal.bg_card);
    XFillRectangle(dpy, g_buf, g_gc, 0, 0, cw, ch);

    int pad = 8;
    int gx = pad;
    int gy = 20;
    int gw = (int)cw - pad * 2;
    int gh = (int)ch - gy - 22;
    if (gh < 32) gh = 32;

    double peak = 16.0;
    for (int i = 0; i < HIST_LEN; i++) {
        if (g_rx_hist[i] > peak) peak = g_rx_hist[i];
        if (g_tx_hist[i] > peak) peak = g_tx_hist[i];
    }
    double scale = peak * 1.15;

    /* Header rates */
    char hdr_l[64], hdr_r[96];
    snprintf(hdr_l, sizeof(hdr_l), "wg0 TRAFFIC");
    snprintf(hdr_r, sizeof(hdr_r), "RX: %5.1f KB/s   TX: %5.1f KB/s", g_cur_rx_kbs, g_cur_tx_kbs);

    if (g_fn_bold) XSetFont(dpy, g_gc, g_fn_bold->fid);
    XSetForeground(dpy, g_gc, g_wg_up ? g_col_rx : g_pal.fg_muted);
    XDrawString(dpy, g_buf, g_gc, gx, gy - 5, hdr_l, (int)strlen(hdr_l));

    if (g_fn) XSetFont(dpy, g_gc, g_fn->fid);
    int rw = g_fn ? XTextWidth(g_fn, hdr_r, (int)strlen(hdr_r)) : (int)strlen(hdr_r) * 6;
    XSetForeground(dpy, g_gc, g_pal.fg_primary);
    XDrawString(dpy, g_buf, g_buf == None ? 0 : g_gc, gx + gw - rw, gy - 5, hdr_r, (int)strlen(hdr_r));

    /* Oscilloscope well */
    XSetForeground(dpy, g_gc, g_pal.bg_well);
    XFillRectangle(dpy, g_buf, g_gc, gx, gy, (unsigned)gw, (unsigned)gh);

    XSetForeground(dpy, g_gc, g_col_grid);
    for (int r = 1; r < 4; r++) {
        int ly = gy + (gh * r) / 4;
        XDrawLine(dpy, g_buf, g_gc, gx, ly, gx + gw, ly);
    }
    for (int cx = gx + 24; cx < gx + gw; cx += 24) {
        XDrawLine(dpy, g_buf, g_gc, cx, gy, cx, gy + gh);
    }

    /* RX (Green) and TX (Blue) traces */
    for (int i = 1; i < HIST_LEN; i++) {
        int x0 = gx + ((i - 1) * (gw - 2)) / (HIST_LEN - 1) + 1;
        int x1 = gx + (i * (gw - 2)) / (HIST_LEN - 1) + 1;

        double r0 = g_rx_hist[i - 1] / scale; if (r0 > 1.0) r0 = 1.0;
        double r1 = g_rx_hist[i] / scale;     if (r1 > 1.0) r1 = 1.0;
        int ry0 = gy + gh - 2 - (int)lround(r0 * (gh - 4));
        int ry1 = gy + gh - 2 - (int)lround(r1 * (gh - 4));

        XSetLineAttributes(dpy, g_gc, 2, LineSolid, CapRound, JoinRound);
        XSetForeground(dpy, g_gc, g_col_rx);
        XDrawLine(dpy, g_buf, g_gc, x0, ry0, x1, ry1);

        double t0 = g_tx_hist[i - 1] / scale; if (t0 > 1.0) t0 = 1.0;
        double t1 = g_tx_hist[i] / scale;     if (t1 > 1.0) t1 = 1.0;
        int ty0 = gy + gh - 2 - (int)lround(t0 * (gh - 4));
        int ty1 = gy + gh - 2 - (int)lround(t1 * (gh - 4));

        XSetLineAttributes(dpy, g_gc, 1, LineSolid, CapButt, JoinMiter);
        XSetForeground(dpy, g_gc, g_col_tx);
        XDrawLine(dpy, g_buf, g_gc, x0, ty0, x1, ty1);
    }

    XSetLineAttributes(dpy, g_gc, 1, LineSolid, CapButt, JoinMiter);
    XSetForeground(dpy, g_gc, g_pal.fg_muted);
    XDrawRectangle(dpy, g_buf, g_gc, gx, gy, (unsigned)gw, (unsigned)gh);

    /* Bottom totals + legend */
    char rx_s[32], tx_s[32], foot[128];
    format_bytes(g_total_rx, rx_s, sizeof(rx_s));
    format_bytes(g_total_tx, tx_s, sizeof(tx_s));
    snprintf(foot, sizeof(foot), "Total RX (Green): %s   |   Total TX (Blue): %s", rx_s, tx_s);
    if (g_fn) XSetFont(dpy, g_gc, g_fn->fid);
    XSetForeground(dpy, g_gc, g_pal.fg_muted);
    XDrawString(dpy, g_buf, g_gc, gx, gy + gh + 15, foot, (int)strlen(foot));

    XCopyArea(dpy, g_buf, win, g_gc, 0, 0, cw, ch, 0, 0);
}

static void refresh_ui(void) {
    sample_vpn_metrics();
    sync_minimized_icon(g_wg_up);

    if (g_state_lbl) {
        cde_set_label_text(g_state_lbl, g_wg_up ? "● CONNECTED (wg0)" : "● DISCONNECTED (wg0)");
        XtVaSetValues(g_state_lbl, XmNforeground, g_wg_up ? g_col_green : g_col_red, NULL);
    }
    if (g_ip_lbl) {
        cde_set_label_text(g_ip_lbl, g_wg_ip);
    }
    if (g_btn_on && g_btn_off && g_bg_pid <= 0) {
        XmChangeColor(g_btn_on,  g_wg_up ? g_col_green_dk : g_pal.bg_button);
        XmChangeColor(g_btn_off, g_wg_up ? g_pal.bg_button : g_col_red_dk);
    }
    render_graph();
}

static void poll_bg_action(XtPointer client_data, XtIntervalId *id) {
    if (g_bg_pid <= 0) return;

    int st = 0;
    pid_t r = waitpid(g_bg_pid, &st, WNOHANG);
    if (r == 0) {
        XtAppAddTimeOut(g_app, 200, poll_bg_action, NULL);
        return;
    }

    char out[1024] = "";
    if (g_bg_pipe >= 0) {
        ssize_t total = 0;
        while (total + 1 < (ssize_t)sizeof(out)) {
            ssize_t n = read(g_bg_pipe, out + total, sizeof(out) - 1 - (size_t)total);
            if (n <= 0) break;
            total += n;
        }
        out[total] = '\0';
        close(g_bg_pipe);
        g_bg_pipe = -1;
    }
    g_bg_pid = -1;

    /* Pick the last non-empty diagnostic line (skipping wg-quick [#] echo lines) */
    char err_line[200] = "";
    char *save = NULL;
    for (char *ln = strtok_r(out, "\r\n", &save); ln; ln = strtok_r(NULL, "\r\n", &save)) {
        while (*ln == ' ' || *ln == '\t') ln++;
        if (*ln == '\0' || strncmp(ln, "[#]", 3) == 0) continue;
        snprintf(err_line, sizeof(err_line), "%s", ln);
    }

    int rc = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    if (rc == 0) {
        char msg[180];
        snprintf(msg, sizeof(msg), "%s: OK", g_bg_desc);
        cde_set_label_text(g_msg_lbl, msg);
    } else {
        char msg[240];
        snprintf(msg, sizeof(msg), "%s failed%s%s", g_bg_desc, err_line[0] ? ": " : "", err_line);
        cde_set_label_text(g_msg_lbl, msg);
    }
    g_wg_ip[0] = '\0';
    snprintf(g_wg_ip, sizeof(g_wg_ip), "--");
    refresh_ui();
}

static void exec_sudo_wg_quick(const char *subcmd) {
    setsid();

    /* 1. Try passwordless sudo -n first (NOPASSWD sudoers rule for wg-quick) */
    {
        char *test_argv[] = {"/usr/bin/sudo", "-n", "/usr/bin/wg-quick", (char *)subcmd, "wg0", NULL};
        if (run_sync_cmd(test_argv, NULL, 0) == 0) _exit(0);
    }

    /* 2. Optional local 0600 credential helper file (~/.config/cde-applets/vpn.pass) */
    const char *home = getenv("HOME");
    if (home && home[0]) {
        char pass_path[512];
        snprintf(pass_path, sizeof(pass_path), "%s/.config/cde-applets/vpn.pass", home);
        int fd = open(pass_path, O_RDONLY);
        if (fd >= 0) {
            char pass_buf[128];
            ssize_t n = read(fd, pass_buf, sizeof(pass_buf));
            close(fd);
            if (n > 0) {
                int sp[2];
                if (pipe(sp) == 0) {
                    ssize_t wr = write(sp[1], pass_buf, (size_t)n);
                    (void)wr;
                    memset(pass_buf, 0, sizeof(pass_buf));
                    close(sp[1]);
                    dup2(sp[0], STDIN_FILENO);
                    close(sp[0]);
                    char *argv[] = {"/usr/bin/sudo", "-S", "-p", "", "/usr/bin/wg-quick", (char *)subcmd, "wg0", NULL};
                    execv(argv[0], argv);
                }
            }
        }
    }

    /* 3. Fall back to PolicyKit pkexec prompt */
    if (access("/usr/bin/pkexec", X_OK) == 0) {
        char *pk_argv[] = {"/usr/bin/pkexec", "/usr/bin/wg-quick", (char *)subcmd, "wg0", NULL};
        execv(pk_argv[0], pk_argv);
    }

    char *argv[] = {"/usr/bin/sudo", "-n", "/usr/bin/wg-quick", (char *)subcmd, "wg0", NULL};
    execv(argv[0], argv);
    _exit(127);
}

static int run_sudo_wg_quick_sync(const char *subcmd) {
    pid_t pid = fork();
    if (pid == 0) {
        exec_sudo_wg_quick(subcmd);
    } else if (pid < 0) {
        return -1;
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void run_vpn_action_async(int turn_on) {
    if (g_bg_pid > 0) return;

    int pfd[2];
    if (pipe(pfd) != 0) return;

    snprintf(g_bg_desc, sizeof(g_bg_desc), "%s", turn_on ? "Activating wg0" : "Stopping wg0");
    cde_set_label_text(g_msg_lbl, turn_on ? "Bringing up WireGuard wg0 (sudo)..." : "Bringing down WireGuard wg0 (sudo)...");

    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);

        if (turn_on) {
            if (is_wg0_interface_up()) _exit(0);
            if (nm_has_wg0()) {
                char *a1[] = {"/usr/bin/nmcli", "connection", "up", "wg0", NULL};
                if (run_sync_cmd(a1, NULL, 0) == 0 && is_wg0_interface_up()) _exit(0);
            }
            exec_sudo_wg_quick("up");
        } else {
            if (!is_wg0_interface_up()) _exit(0);
            if (nm_has_wg0()) {
                char *a1[] = {"/usr/bin/nmcli", "connection", "down", "wg0", NULL};
                if (run_sync_cmd(a1, NULL, 0) == 0 && !is_wg0_interface_up()) _exit(0);
            }
            exec_sudo_wg_quick("down");
        }
    } else if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return;
    }

    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, O_NONBLOCK);
    g_bg_pid = pid;
    g_bg_pipe = pfd[0];
    XtAppAddTimeOut(g_app, 200, poll_bg_action, NULL);
}

static int run_vpn_cli(int turn_on) {
    if (turn_on) {
        if (is_wg0_interface_up()) return 0;
        if (nm_has_wg0()) {
            char *a1[] = {"/usr/bin/nmcli", "connection", "up", "wg0", NULL};
            if (run_sync_cmd(a1, NULL, 0) == 0 && is_wg0_interface_up()) return 0;
        }
        return run_sudo_wg_quick_sync("up");
    } else {
        if (!is_wg0_interface_up()) return 0;
        if (nm_has_wg0()) {
            char *a1[] = {"/usr/bin/nmcli", "connection", "down", "wg0", NULL};
            if (run_sync_cmd(a1, NULL, 0) == 0 && !is_wg0_interface_up()) return 0;
        }
        return run_sudo_wg_quick_sync("down");
    }
}

static void on_btn_on_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    run_vpn_action_async(1);
}

static void on_btn_off_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    run_vpn_action_async(0);
}

static void on_expose_cb(Widget w, XtPointer client_data, XtPointer call_data) {
    render_graph();
}

static void on_timer_cb(XtPointer client_data, XtIntervalId *id) {
    refresh_ui();
    XtAppAddTimeOut(g_app, 1000, on_timer_cb, NULL);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--demo") == 0) { g_demo_mode = 1; continue; }
        if (strcmp(argv[i], "--on") == 0) {
            return run_vpn_cli(1);
        } else if (strcmp(argv[i], "--off") == 0) {
            return run_vpn_cli(0);
        } else if (strcmp(argv[i], "--toggle") == 0) {
            return run_vpn_cli(!is_wg0_interface_up());
        }
    }

    XtSetLanguageProc(NULL, NULL, NULL);

    g_toplevel = XtVaAppInitialize(
        &g_app, "CdeVpnManager", NULL, 0, &argc, argv, NULL,
        XmNtitle, "WireGuard VPN (wg0)",
        XmNiconName, "VPN",
        XmNwidth, 392,
        NULL
    );

    cde_init_dark_palette(g_toplevel, "CdeVpnManager", &g_pal);

    Display *dpy = XtDisplay(g_toplevel);
    int scr = DefaultScreen(dpy);
    Colormap cmap = DefaultColormap(dpy, scr);
    Pixel blk = BlackPixel(dpy, scr);
    Pixel wht = WhitePixel(dpy, scr);

    g_col_green    = cde_alloc_color(dpy, cmap, "#22C55E", wht);
    g_col_green_dk = cde_alloc_color(dpy, cmap, "#166534", blk);
    g_col_red      = cde_alloc_color(dpy, cmap, "#EF4444", wht);
    g_col_red_dk   = cde_alloc_color(dpy, cmap, "#991B1B", blk);
    g_col_rx       = cde_alloc_color(dpy, cmap, "#68D391", wht);
    g_col_tx       = cde_alloc_color(dpy, cmap, "#63B3ED", wht);
    g_col_grid     = cde_alloc_color(dpy, cmap, "#242B38", blk);
    g_col_bevel_hi = cde_alloc_color(dpy, cmap, "#64748B", wht);
    g_col_bevel_lo = cde_alloc_color(dpy, cmap, "#0F172A", blk);

    g_fn = XLoadQueryFont(dpy, "6x13");
    if (!g_fn) g_fn = XLoadQueryFont(dpy, "fixed");
    g_fn_bold = XLoadQueryFont(dpy, "8x13bold");
    if (!g_fn_bold) g_fn_bold = g_fn;

    Widget main_form = XtVaCreateManagedWidget(
        "mainForm", xmFormWidgetClass, g_toplevel,
        XmNmarginWidth, 10,
        XmNmarginHeight, 10,
        NULL
    );

    /* Top Status Frame */
    Widget st_frame = XtVaCreateManagedWidget(
        "stFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_IN,
        XmNshadowThickness, 2,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    Widget st_form = XtVaCreateManagedWidget(
        "stForm", xmFormWidgetClass, st_frame,
        XmNmarginWidth, 8,
        XmNmarginHeight, 6,
        NULL
    );

    g_state_lbl = XtVaCreateManagedWidget(
        "stateLbl", xmLabelWidgetClass, st_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );

    g_ip_lbl = XtVaCreateManagedWidget(
        "ipLbl", xmLabelWidgetClass, st_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_END,
        NULL
    );

    /* ON / OFF Button Row */
    Widget btn_form = XtVaCreateManagedWidget(
        "btnForm", xmFormWidgetClass, main_form,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, st_frame,
        XmNtopOffset, 8,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNfractionBase, 100,
        NULL
    );

    g_btn_on = XtVaCreateManagedWidget(
        "btnOn", xmPushButtonWidgetClass, btn_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_POSITION,
        XmNrightPosition, 49,
        XmNmarginHeight, 6,
        NULL
    );
    cde_set_label_text(g_btn_on, "VPN ON  (wg0)");
    XtAddCallback(g_btn_on, XmNactivateCallback, on_btn_on_cb, NULL);

    g_btn_off = XtVaCreateManagedWidget(
        "btnOff", xmPushButtonWidgetClass, btn_form,
        XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_POSITION,
        XmNleftPosition, 51,
        XmNrightAttachment, XmATTACH_FORM,
        XmNmarginHeight, 6,
        NULL
    );
    cde_set_label_text(g_btn_off, "VPN OFF");
    XtAddCallback(g_btn_off, XmNactivateCallback, on_btn_off_cb, NULL);

    /* Bottom status / message line */
    g_msg_lbl = XtVaCreateManagedWidget(
        "msgLbl", xmLabelWidgetClass, main_form,
        XmNbottomAttachment, XmATTACH_FORM,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        XmNalignment, XmALIGNMENT_BEGINNING,
        NULL
    );
    cde_set_label_text(g_msg_lbl, "Minimize window for Green/Red desktop icon.");

    /* Traffic Graph Frame */
    Widget gr_frame = XtVaCreateManagedWidget(
        "grFrame", xmFrameWidgetClass, main_form,
        XmNshadowType, XmSHADOW_IN,
        XmNshadowThickness, 2,
        XmNtopAttachment, XmATTACH_WIDGET,
        XmNtopWidget, btn_form,
        XmNtopOffset, 8,
        XmNbottomAttachment, XmATTACH_WIDGET,
        XmNbottomWidget, g_msg_lbl,
        XmNbottomOffset, 6,
        XmNleftAttachment, XmATTACH_FORM,
        XmNrightAttachment, XmATTACH_FORM,
        NULL
    );

    g_canvas = XtVaCreateManagedWidget(
        "vpnGraph", xmDrawingAreaWidgetClass, gr_frame,
        XmNwidth, 368,
        XmNheight, 128,
        NULL
    );
    XtAddCallback(g_canvas, XmNexposeCallback, on_expose_cb, NULL);
    XtAddCallback(g_canvas, XmNresizeCallback, on_expose_cb, NULL);

    cde_theme_widget_tree(main_form, &g_pal, g_pal.bg_window);
    XtVaSetValues(g_ip_lbl, XmNforeground, g_pal.fg_muted, NULL);
    XtVaSetValues(g_msg_lbl, XmNforeground, g_pal.fg_muted, NULL);

    XtRealizeWidget(g_toplevel);
    g_gc = XCreateGC(dpy, XtWindow(g_canvas), 0, NULL);

    refresh_ui();
    XtAppAddTimeOut(g_app, 1000, on_timer_cb, NULL);
    XtAppMainLoop(g_app);
    return 0;
}
