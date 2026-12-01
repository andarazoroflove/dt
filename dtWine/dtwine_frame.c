/*
 * dtwine_frame.c — Native CDE / OSF Motif Windowed & Fullscreen Game Frame Host
 *
 * Wraps Wine virtual-desktop windows (`wine explorer /desktop=<name>,<WxH> ...`)
 * inside an authentic 3D beveled CDE OSF/Motif frame featuring:
 *   - Draggable CDE Motif Top Bar bound dynamically to active CDE ColorPalette
 *   - Left CDE window button + Game icon
 *   - Right-side 4 tactile Motif buttons:
 *       [ _ ] Minimize    (iconifies cleanly onto CDE workspace)
 *       [ □ ] Maximize    (centers / restores frame above CDE Front Panel)
 *       [ ⛶ ] Fullscreen  (switches panel via XRandR to exact game mode at 0,0)
 *       [ ✕ ] Close       (graceful WM_DELETE_WINDOW + prefix cleanup)
 *   - Global `Pause / Break` key hook while in Fullscreen that immediately exits
 *     Fullscreen back to Windowed mode and restores native panel resolution!
 *   - ICCCM Section 4.2.3 synthetic ConfigureNotify forwarding so Wine's
 *     mouse coordinates remain 100% pixel-accurate anywhere on screen.
 */

#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/cursorfont.h>
#include <X11/xpm.h>

#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define BORDER_W   4
#define TITLE_H   26
#define BTN_W     24
#define BTN_H     22

typedef enum {
    BTN_NONE = 0,
    BTN_MENU = 1,
    BTN_MIN  = 2,
    BTN_MAX  = 3,
    BTN_FULL = 4,
    BTN_CLOSE = 5
} BarButton;

typedef struct {
    int w;
    int h;
} ResMode;

typedef struct {
    uint32_t flags;
    uint32_t functions;
    uint32_t decorations;
    int32_t  input_mode;
    uint32_t status;
} MotifWmHints;

#define MWM_HINTS_DECORATIONS (1L << 1)

static Display *g_dpy = NULL;
static int      g_screen = 0;
static Window   g_root = None;
static Window   g_frame = None;
static Window   g_client = None;

static pid_t    g_child_pid = -1;
static volatile sig_atomic_t g_quit_flag = 0;

static char     g_title[256] = "Wine Game";
static char     g_desk_match[128] = "";
static char     g_icon_path[512] = "";
static char     g_prefix_path[512] = "";

static int      g_game_w = 800;
static int      g_game_h = 600;
static int      g_win_x = 100;
static int      g_win_y = 40;
static int      g_saved_x = 100;
static int      g_saved_y = 40;
static bool     g_has_saved_pos = false;
static bool     g_is_maximized_pos = false;
static bool     g_is_fullscreen = false;
static bool     g_is_active = true;
static bool     g_client_mapped = false;
static time_t   g_attach_time = 0;

/* XRandR primary output & modes */
static char     g_output_name[64] = "";
static int      g_native_w = 1366;
static int      g_native_h = 768;
static bool     g_mode_switched = false;
static ResMode  g_modes[64];
static int      g_num_modes = 0;

/* Drag & button state */
static bool      g_dragging = false;
static int       g_drag_start_rx = 0;
static int       g_drag_start_ry = 0;
static int       g_drag_orig_wx = 0;
static int       g_drag_orig_wy = 0;
static BarButton g_pressed_btn = BTN_NONE;
static BarButton g_hover_btn = BTN_NONE;
static Time      g_last_title_click = 0;
static Time      g_last_menu_click = 0;

/* Palette colors */
static unsigned long g_col_act_bg = 0;
static unsigned long g_col_act_top = 0;
static unsigned long g_col_act_bot = 0;
static unsigned long g_col_inact_bg = 0;
static unsigned long g_col_inact_top = 0;
static unsigned long g_col_inact_bot = 0;
static unsigned long g_col_text = 0;
static unsigned long g_col_black = 0;
static unsigned long g_col_gold = 0;

static GC          g_gc = None;
static XFontStruct *g_font = NULL;
static Pixmap      g_icon_pix = None;
static Pixmap      g_icon_mask = None;
static int         g_icon_w = 0;
static int         g_icon_h = 0;

static Atom g_atom_wm_protocols = None;
static Atom g_atom_wm_delete = None;
static Atom g_atom_wm_state = None;
static Atom g_atom_motif_hints = None;
static Atom g_atom_net_wm_state = None;
static Atom g_atom_net_wm_fullscreen = None;

/* Ignore transient X11 errors from destroyed subwindows or key grabs */
static int x_err_ignore(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    return 0;
}

static void on_sig_term(int sig) {
    (void)sig;
    g_quit_flag = 1;
}

static void restore_native_xrandr(void) {
    if (!g_mode_switched || g_output_name[0] == '\0')
        return;
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "xrandr --output '%s' --mode %dx%d >/dev/null 2>&1 || xrandr --output '%s' --preferred >/dev/null 2>&1",
             g_output_name, g_native_w, g_native_h, g_output_name);
    int rc = system(cmd);
    (void)rc;
    g_mode_switched = false;
}

static void recenter_cde_front_panel(void) {
    if (!g_dpy) return;
    Window root_ret, parent_ret, *children = NULL;
    unsigned int nchildren = 0;
    if (!XQueryTree(g_dpy, g_root, &root_ret, &parent_ret, &children, &nchildren))
        return;

    int scr_w = g_native_w;
    int scr_h = g_native_h;

    for (unsigned int i = 0; i < nchildren; i++) {
        XClassHint ch = {0};
        if (XGetClassHint(g_dpy, children[i], &ch)) {
            bool is_fp = (ch.res_name && strcmp(ch.res_name, "FrontPanel") == 0);
            if (ch.res_name) XFree(ch.res_name);
            if (ch.res_class) XFree(ch.res_class);
            if (is_fp) {
                XWindowAttributes wa;
                if (XGetWindowAttributes(g_dpy, children[i], &wa) && wa.map_state == IsViewable && wa.width > 400) {
                    int target_x = (scr_w - wa.width) / 2;
                    int target_y = scr_h - wa.height - 4;
                    if (abs(wa.x - target_x) > 24 || abs(wa.y - target_y) > 24) {
                        XMoveWindow(g_dpy, children[i], target_x, target_y);
                    }
                }
                break;
            }
        }
    }
    if (children) XFree(children);
    XFlush(g_dpy);
}

static void query_xrandr_modes(void) {
    g_native_w = DisplayWidth(g_dpy, g_screen);
    g_native_h = DisplayHeight(g_dpy, g_screen);

    FILE *fp = popen("xrandr --current 2>/dev/null", "r");
    if (!fp) return;

    char line[512];
    bool in_primary = false;
    while (fgets(line, sizeof(line), fp)) {
        if (!isspace((unsigned char)line[0])) {
            if (strstr(line, " connected")) {
                if (g_output_name[0] == '\0' || strstr(line, " primary ")) {
                    char out[64] = "";
                    if (sscanf(line, "%63s", out) == 1) {
                        snprintf(g_output_name, sizeof(g_output_name), "%s", out);
                        in_primary = true;
                        g_num_modes = 0;
                    }
                } else {
                    in_primary = false;
                }
            } else {
                in_primary = false;
            }
        } else if (in_primary) {
            int mw = 0, mh = 0;
            if (sscanf(line, " %dx%d", &mw, &mh) == 2 && mw > 0 && mh > 0) {
                if (g_num_modes < 64) {
                    g_modes[g_num_modes].w = mw;
                    g_modes[g_num_modes].h = mh;
                    g_num_modes++;
                }
                if (strstr(line, "+")) {
                    g_native_w = mw;
                    g_native_h = mh;
                }
            }
        }
    }
    pclose(fp);
}

static bool has_exact_xrandr_mode(int w, int h) {
    for (int i = 0; i < g_num_modes; i++) {
        if (g_modes[i].w == w && g_modes[i].h == h)
            return true;
    }
    return false;
}

static unsigned long alloc_rgb(int r, int g, int b) {
    XColor xc;
    xc.red   = (unsigned short)(r < 0 ? 0 : (r > 255 ? 255 : r)) * 257;
    xc.green = (unsigned short)(g < 0 ? 0 : (g > 255 ? 255 : g)) * 257;
    xc.blue  = (unsigned short)(b < 0 ? 0 : (b > 255 ? 255 : b)) * 257;
    xc.flags = DoRed | DoGreen | DoBlue;
    if (XAllocColor(g_dpy, DefaultColormap(g_dpy, g_screen), &xc))
        return xc.pixel;
    return WhitePixel(g_dpy, g_screen);
}

static bool parse_hex_rgb(const char *s, int *r, int *g, int *b) {
    while (*s && isspace((unsigned char)*s)) s++;
    if (*s != '#') return false;
    s++;
    size_t len = 0;
    while (isxdigit((unsigned char)s[len])) len++;
    if (len == 12) {
        unsigned int rr, gg, bb;
        if (sscanf(s, "%4x%4x%4x", &rr, &gg, &bb) == 3) {
            *r = (int)(rr >> 8);
            *g = (int)(gg >> 8);
            *b = (int)(bb >> 8);
            return true;
        }
    } else if (len == 6) {
        unsigned int rr, gg, bb;
        if (sscanf(s, "%2x%2x%2x", &rr, &gg, &bb) == 3) {
            *r = (int)rr;
            *g = (int)gg;
            *b = (int)bb;
            return true;
        }
    }
    return false;
}

static void init_cde_palette(void) {
    /* Defaults matching CDE Crimson.dp + OSF/Motif 2.3 */
    int ar = 153, ag = 61,  ab = 92;   /* #993d5c active titlebar */
    int ir = 174, ig = 178, ib = 195;  /* #aeb2c3 inactive Motif chrome */

    char pal_name[128] = "Crimson.dp";
    FILE *xr = popen("xrdb -query 2>/dev/null", "r");
    if (xr) {
        char ln[256];
        while (fgets(ln, sizeof(ln), xr)) {
            char *p = strstr(ln, "ColorPalette:");
            if (p) {
                p += strlen("ColorPalette:");
                while (*p && isspace((unsigned char)*p)) p++;
                size_t k = 0;
                while (p[k] && !isspace((unsigned char)p[k]) && k < sizeof(pal_name) - 1) {
                    pal_name[k] = p[k];
                    k++;
                }
                pal_name[k] = '\0';
            }
        }
        pclose(xr);
    }

    const char *home = getenv("HOME");
    char p1[512], p2[512];
    snprintf(p1, sizeof(p1), "%s/.dt/palettes/%s", home ? home : "", pal_name);
    snprintf(p2, sizeof(p2), "/usr/dt/palettes/%s", pal_name);
    FILE *pf = fopen(p1, "r");
    if (!pf) pf = fopen(p2, "r");
    if (pf) {
        char l1[128] = "", l2[128] = "";
        if (fgets(l1, sizeof(l1), pf))
            parse_hex_rgb(l1, &ar, &ag, &ab);
        if (fgets(l2, sizeof(l2), pf))
            parse_hex_rgb(l2, &ir, &ig, &ib);
        fclose(pf);
    }

    g_col_act_bg    = alloc_rgb(ar, ag, ab);
    g_col_act_top   = alloc_rgb(ar + (255 - ar) * 42 / 100, ag + (255 - ag) * 42 / 100, ab + (255 - ab) * 42 / 100);
    g_col_act_bot   = alloc_rgb(ar * 50 / 100, ag * 50 / 100, ab * 50 / 100);

    g_col_inact_bg  = alloc_rgb(ir, ig, ib);
    g_col_inact_top = alloc_rgb(ir + (255 - ir) * 45 / 100, ig + (255 - ig) * 45 / 100, ib + (255 - ib) * 45 / 100);
    g_col_inact_bot = alloc_rgb(ir * 52 / 100, ig * 52 / 100, ib * 52 / 100);

    g_col_text      = alloc_rgb(255, 255, 255);
    g_col_black     = alloc_rgb(12, 12, 16);
    g_col_gold      = alloc_rgb(255, 224, 130);
}

static void set_borderless_motif_hints(Window w) {
    MotifWmHints hints;
    memset(&hints, 0, sizeof(hints));
    hints.flags = MWM_HINTS_DECORATIONS;
    hints.decorations = 0;
    XChangeProperty(g_dpy, w, g_atom_motif_hints, g_atom_motif_hints, 32,
                    PropModeReplace, (unsigned char *)&hints, 5);
}

static void draw_bevel_rect(Window w, int x, int y, int width, int height,
                            unsigned long bg, unsigned long top_sh, unsigned long bot_sh,
                            bool sunken, int thick) {
    unsigned long tl = sunken ? bot_sh : top_sh;
    unsigned long br = sunken ? top_sh : bot_sh;

    XSetForeground(g_dpy, g_gc, bg);
    XFillRectangle(g_dpy, w, g_gc, x, y, (unsigned int)width, (unsigned int)height);

    for (int t = 0; t < thick; t++) {
        XSetForeground(g_dpy, g_gc, tl);
        XDrawLine(g_dpy, w, g_gc, x + t, y + t, x + width - 1 - t, y + t);
        XDrawLine(g_dpy, w, g_gc, x + t, y + t, x + t, y + height - 1 - t);

        XSetForeground(g_dpy, g_gc, br);
        XDrawLine(g_dpy, w, g_gc, x + t, y + height - 1 - t, x + width - 1 - t, y + height - 1 - t);
        XDrawLine(g_dpy, w, g_gc, x + width - 1 - t, y + t, x + width - 1 - t, y + height - 1 - t);
    }
}

static void get_button_rect(int frame_w, BarButton b, int *bx, int *by, int *bw, int *bh) {
    *bw = BTN_W;
    *bh = BTN_H;
    *by = 3;
    switch (b) {
        case BTN_MENU:  *bx = BORDER_W; break;
        case BTN_CLOSE: *bx = frame_w - BORDER_W - BTN_W; break;
        case BTN_FULL:  *bx = frame_w - BORDER_W - BTN_W * 2 - 1; break;
        case BTN_MAX:   *bx = frame_w - BORDER_W - BTN_W * 3 - 2; break;
        case BTN_MIN:   *bx = frame_w - BORDER_W - BTN_W * 4 - 3; break;
        default:        *bx = -100; break;
    }
}

static BarButton hit_test_button(int frame_w, int x, int y) {
    if (g_is_fullscreen || y < 2 || y >= TITLE_H)
        return BTN_NONE;
    BarButton order[] = { BTN_MENU, BTN_MIN, BTN_MAX, BTN_FULL, BTN_CLOSE };
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
        int bx, by, bw, bh;
        get_button_rect(frame_w, order[i], &bx, &by, &bw, &bh);
        if (x >= bx && x < bx + bw && y >= by && y < by + bh)
            return order[i];
    }
    return BTN_NONE;
}

static void draw_frame(void) {
    if (!g_frame) return;

    if (g_is_fullscreen) {
        XSetForeground(g_dpy, g_gc, g_col_black);
        XFillRectangle(g_dpy, g_frame, g_gc, 0, 0,
                       (unsigned int)(g_mode_switched ? g_game_w : g_native_w),
                       (unsigned int)(g_mode_switched ? g_game_h : g_native_h));
        return;
    }

    int fw = g_game_w + BORDER_W * 2;
    int fh = g_game_h + TITLE_H + BORDER_W;

    unsigned long bg  = g_is_active ? g_col_act_bg  : g_col_inact_bg;
    unsigned long top = g_is_active ? g_col_act_top : g_col_inact_top;
    unsigned long bot = g_is_active ? g_col_act_bot : g_col_inact_bot;

    /* Outer 3D Motif Frame + Titlebar fill */
    draw_bevel_rect(g_frame, 0, 0, fw, fh, bg, top, bot, false, 2);

    /* Sunken inner lip around client game viewport */
    draw_bevel_rect(g_frame, BORDER_W - 1, TITLE_H - 1, g_game_w + 2, g_game_h + 2,
                    g_col_black, top, bot, true, 1);

    /* Left CDE Window Menu / Icon Button */
    int bx, by, bw, bh;
    get_button_rect(fw, BTN_MENU, &bx, &by, &bw, &bh);
    draw_bevel_rect(g_frame, bx, by, bw, bh, bg, top, bot, (g_pressed_btn == BTN_MENU), 1);
    if (g_icon_pix != None && g_icon_w <= 20 && g_icon_h <= 20) {
        int ix = bx + (bw - g_icon_w) / 2;
        int iy = by + (bh - g_icon_h) / 2;
        if (g_icon_mask != None) {
            XSetClipMask(g_dpy, g_gc, g_icon_mask);
            XSetClipOrigin(g_dpy, g_gc, ix, iy);
        }
        XCopyArea(g_dpy, g_icon_pix, g_frame, g_gc, 0, 0,
                  (unsigned int)g_icon_w, (unsigned int)g_icon_h, ix, iy);
        if (g_icon_mask != None)
            XSetClipMask(g_dpy, g_gc, None);
    } else {
        /* Authentic CDE horizontal window-menu bar */
        draw_bevel_rect(g_frame, bx + 5, by + 9, bw - 10, 4, bg, top, bot, false, 1);
    }

    /* Title Plaque between Menu button and Right 4 buttons */
    int min_bx = 0, dummy_y, dummy_w, dummy_h;
    get_button_rect(fw, BTN_MIN, &min_bx, &dummy_y, &dummy_w, &dummy_h);
    int tx = bx + bw + 2;
    int tw = min_bx - tx - 2;
    if (tw > 40) {
        draw_bevel_rect(g_frame, tx, 3, tw, BTN_H, bg, top, bot, false, 1);

        char label[360];
        if (g_hover_btn == BTN_FULL)
            snprintf(label, sizeof(label), "%s  —  Fullscreen (Press Pause/Break to Return Windowed)", g_title);
        else if (g_hover_btn == BTN_MIN)
            snprintf(label, sizeof(label), "%s  —  Minimize to CDE Workspace", g_title);
        else if (g_hover_btn == BTN_MAX)
            snprintf(label, sizeof(label), "%s  —  Center / Restore Window", g_title);
        else if (g_hover_btn == BTN_CLOSE)
            snprintf(label, sizeof(label), "%s  —  Close Game", g_title);
        else
            snprintf(label, sizeof(label), "%s  [%dx%d]", g_title, g_game_w, g_game_h);

        if (g_font) {
            XSetFont(g_dpy, g_gc, g_font->fid);
            int text_w = XTextWidth(g_font, label, (int)strlen(label));
            int draw_x = tx + 8;
            if (text_w + 16 < tw)
                draw_x = tx + (tw - text_w) / 2;
            int draw_y = 3 + (BTN_H + g_font->ascent - g_font->descent) / 2;

            XRectangle clip = { (short)(tx + 3), 3, (unsigned short)(tw - 6), BTN_H };
            XSetClipRectangles(g_dpy, g_gc, 0, 0, &clip, 1, Unsorted);
            /* Subtle shadow + crisp white title */
            XSetForeground(g_dpy, g_gc, bot);
            XDrawString(g_dpy, g_frame, g_gc, draw_x + 1, draw_y + 1, label, (int)strlen(label));
            XSetForeground(g_dpy, g_gc, (g_hover_btn != BTN_NONE) ? g_col_gold : g_col_text);
            XDrawString(g_dpy, g_frame, g_gc, draw_x, draw_y, label, (int)strlen(label));
            XSetClipMask(g_dpy, g_gc, None);
        }
    }

    /* 1. Minimize Button [ • ] */
    get_button_rect(fw, BTN_MIN, &bx, &by, &bw, &bh);
    draw_bevel_rect(g_frame, bx, by, bw, bh, bg, top, bot, (g_pressed_btn == BTN_MIN), 1);
    draw_bevel_rect(g_frame, bx + 9, by + 9, 6, 5, bg, top, bot, false, 1);

    /* 2. Maximize Button [ □ ] */
    get_button_rect(fw, BTN_MAX, &bx, &by, &bw, &bh);
    draw_bevel_rect(g_frame, bx, by, bw, bh, bg, top, bot, (g_pressed_btn == BTN_MAX), 1);
    draw_bevel_rect(g_frame, bx + 5, by + 4, 14, 14, bg, top, bot, false, 1);
    XSetForeground(g_dpy, g_gc, g_col_text);
    XDrawLine(g_dpy, g_frame, g_gc, bx + 6, by + 6, bx + 17, by + 6);

    /* 3. Fullscreen Button [ ⛶ ] (4-corner expand arrows) */
    get_button_rect(fw, BTN_FULL, &bx, &by, &bw, &bh);
    draw_bevel_rect(g_frame, bx, by, bw, bh, bg, top, bot, (g_pressed_btn == BTN_FULL), 1);
    XSetForeground(g_dpy, g_gc, (g_hover_btn == BTN_FULL) ? g_col_gold : g_col_text);
    int x0 = bx + 5, y0 = by + 4, x1 = bx + bw - 6, y1 = by + bh - 5;
    /* Top-left corner arrow */
    XDrawLine(g_dpy, g_frame, g_gc, x0, y0, x0 + 5, y0);
    XDrawLine(g_dpy, g_frame, g_gc, x0, y0, x0, y0 + 5);
    XDrawLine(g_dpy, g_frame, g_gc, x0, y0, x0 + 4, y0 + 4);
    /* Top-right corner arrow */
    XDrawLine(g_dpy, g_frame, g_gc, x1, y0, x1 - 5, y0);
    XDrawLine(g_dpy, g_frame, g_gc, x1, y0, x1, y0 + 5);
    XDrawLine(g_dpy, g_frame, g_gc, x1, y0, x1 - 4, y0 + 4);
    /* Bottom-left corner arrow */
    XDrawLine(g_dpy, g_frame, g_gc, x0, y1, x0 + 5, y1);
    XDrawLine(g_dpy, g_frame, g_gc, x0, y1, x0, y1 - 5);
    XDrawLine(g_dpy, g_frame, g_gc, x0, y1, x0 + 4, y1 - 4);
    /* Bottom-right corner arrow */
    XDrawLine(g_dpy, g_frame, g_gc, x1, y1, x1 - 5, y1);
    XDrawLine(g_dpy, g_frame, g_gc, x1, y1, x1, y1 - 5);
    XDrawLine(g_dpy, g_frame, g_gc, x1, y1, x1 - 4, y1 - 4);

    /* 4. Close Button [ ✕ ] */
    get_button_rect(fw, BTN_CLOSE, &bx, &by, &bw, &bh);
    draw_bevel_rect(g_frame, bx, by, bw, bh, bg, top, bot, (g_pressed_btn == BTN_CLOSE), 1);
    XSetForeground(g_dpy, g_gc, (g_hover_btn == BTN_CLOSE) ? g_col_gold : g_col_text);
    for (int d = -1; d <= 1; d++) {
        XDrawLine(g_dpy, g_frame, g_gc, bx + 7 + (d > 0 ? 1 : 0), by + 6, bx + bw - 8 + (d > 0 ? 1 : 0), by + bh - 7);
        XDrawLine(g_dpy, g_frame, g_gc, bx + bw - 8 + (d > 0 ? 1 : 0), by + 6, bx + 7 + (d > 0 ? 1 : 0), by + bh - 7);
    }
    XDrawLine(g_dpy, g_frame, g_gc, bx + 7, by + 6, bx + bw - 8, by + bh - 7);
    XDrawLine(g_dpy, g_frame, g_gc, bx + 8, by + 6, bx + bw - 7, by + bh - 7);
    XDrawLine(g_dpy, g_frame, g_gc, bx + bw - 8, by + 6, bx + 7, by + bh - 7);
    XDrawLine(g_dpy, g_frame, g_gc, bx + bw - 7, by + 6, bx + 8, by + bh - 7);
}

/* ICCCM Section 4.2.3: notify reparented Wine window of its new root coordinates */
static void send_client_configure_notify(int client_rel_x, int client_rel_y) {
    if (g_client == None) return;
    XEvent ce;
    memset(&ce, 0, sizeof(ce));
    ce.type = ConfigureNotify;
    ce.xconfigure.display = g_dpy;
    ce.xconfigure.event = g_client;
    ce.xconfigure.window = g_client;
    ce.xconfigure.x = g_win_x + client_rel_x;
    ce.xconfigure.y = g_win_y + client_rel_y;
    ce.xconfigure.width = g_game_w;
    ce.xconfigure.height = g_game_h;
    ce.xconfigure.border_width = 0;
    ce.xconfigure.above = None;
    ce.xconfigure.override_redirect = False;
    XSendEvent(g_dpy, g_client, False, StructureNotifyMask, &ce);
}

static void focus_client(void) {
    if (g_client != None && g_client_mapped) {
        XSetInputFocus(g_dpy, g_client, RevertToPointerRoot, CurrentTime);
    }
}

static void grab_pause_break_keys(bool enable) {
    KeySym syms[] = { XK_Pause, XK_Break };
    unsigned int mods[] = {
        0, LockMask, Mod2Mask, LockMask | Mod2Mask,
        ControlMask, ControlMask | LockMask, ControlMask | Mod2Mask, ControlMask | LockMask | Mod2Mask,
        ShiftMask, ShiftMask | LockMask, ShiftMask | Mod2Mask, ShiftMask | LockMask | Mod2Mask
    };

    for (size_t s = 0; s < sizeof(syms) / sizeof(syms[0]); s++) {
        KeyCode kc = XKeysymToKeycode(g_dpy, syms[s]);
        if (!kc) continue;
        for (size_t m = 0; m < sizeof(mods) / sizeof(mods[0]); m++) {
            if (enable) {
                XGrabKey(g_dpy, kc, mods[m], g_root, True, GrabModeAsync, GrabModeAsync);
            } else {
                XUngrabKey(g_dpy, kc, mods[m], g_root);
            }
        }
    }
    XFlush(g_dpy);
}

static void enter_fullscreen(void) {
    if (g_is_fullscreen) return;

    g_saved_x = g_win_x;
    g_saved_y = g_win_y;
    g_has_saved_pos = true;
    g_is_fullscreen = true;

    int fs_w = g_native_w;
    int fs_h = g_native_h;

    if (g_output_name[0] != '\0' && has_exact_xrandr_mode(g_game_w, g_game_h) &&
        (g_game_w != g_native_w || g_game_h != g_native_h)) {
        char cmd[320];
        snprintf(cmd, sizeof(cmd),
                 "xrandr --output '%s' --mode %dx%d --set 'scaling mode' 'Full aspect' >/dev/null 2>&1 || "
                 "xrandr --output '%s' --mode %dx%d >/dev/null 2>&1",
                 g_output_name, g_game_w, g_game_h,
                 g_output_name, g_game_w, g_game_h);
        if (system(cmd) == 0) {
            g_mode_switched = true;
            fs_w = g_game_w;
            fs_h = g_game_h;
        }
    }

    g_win_x = 0;
    g_win_y = 0;

    int cx = (fs_w - g_game_w) / 2;
    int cy = (fs_h - g_game_h) / 2;
    if (cx < 0) cx = 0;
    if (cy < 0) cy = 0;

    XChangeProperty(g_dpy, g_frame, g_atom_net_wm_state, XA_ATOM, 32,
                    PropModeReplace, (unsigned char *)&g_atom_net_wm_fullscreen, 1);
    XMoveResizeWindow(g_dpy, g_frame, 0, 0, (unsigned int)fs_w, (unsigned int)fs_h);
    if (g_client != None) {
        XMoveWindow(g_dpy, g_client, cx, cy);
        send_client_configure_notify(cx, cy);
    }
    XRaiseWindow(g_dpy, g_frame);
    draw_frame();
    grab_pause_break_keys(true);
    focus_client();
    XFlush(g_dpy);
}

static void exit_fullscreen(void) {
    if (!g_is_fullscreen) return;

    grab_pause_break_keys(false);
    restore_native_xrandr();
    g_is_fullscreen = false;

    XDeleteProperty(g_dpy, g_frame, g_atom_net_wm_state);
    set_borderless_motif_hints(g_frame);

    int fw = g_game_w + BORDER_W * 2;
    int fh = g_game_h + TITLE_H + BORDER_W;
    int usable_h = g_native_h - 82;
    if (usable_h < fh) usable_h = g_native_h;

    if (g_has_saved_pos) {
        g_win_x = g_saved_x;
        g_win_y = g_saved_y;
    } else {
        g_win_x = (g_native_w - fw) / 2;
        g_win_y = (usable_h - fh) / 2;
    }
    if (g_win_x < 0) g_win_x = 0;
    if (g_win_y < 0) g_win_y = 0;
    if (g_win_x + fw > g_native_w) g_win_x = (g_native_w - fw) / 2;
    if (g_win_y + fh > g_native_h) g_win_y = 4;

    XMoveResizeWindow(g_dpy, g_frame, g_win_x, g_win_y, (unsigned int)fw, (unsigned int)fh);
    if (g_client != None) {
        XMoveWindow(g_dpy, g_client, BORDER_W, TITLE_H);
        send_client_configure_notify(BORDER_W, TITLE_H);
    }
    XRaiseWindow(g_dpy, g_frame);
    draw_frame();
    recenter_cde_front_panel();
    focus_client();
    XFlush(g_dpy);
}

static void toggle_maximize_center(void) {
    if (g_is_fullscreen) {
        exit_fullscreen();
        return;
    }
    int fw = g_game_w + BORDER_W * 2;
    int fh = g_game_h + TITLE_H + BORDER_W;
    int usable_h = g_native_h - 82;

    if (!g_is_maximized_pos) {
        g_saved_x = g_win_x;
        g_saved_y = g_win_y;
        g_has_saved_pos = true;
        g_win_x = (g_native_w - fw) / 2;
        g_win_y = (usable_h > fh) ? (usable_h - fh) / 2 : 2;
        if (g_win_y < 2) g_win_y = 2;
        g_is_maximized_pos = true;
    } else {
        if (g_has_saved_pos) {
            g_win_x = g_saved_x;
            g_win_y = g_saved_y;
        }
        g_is_maximized_pos = false;
    }
    XMoveWindow(g_dpy, g_frame, g_win_x, g_win_y);
    send_client_configure_notify(BORDER_W, TITLE_H);
    XRaiseWindow(g_dpy, g_frame);
    draw_frame();
    focus_client();
}

static void request_close_game(void) {
    if (g_client != None) {
        XEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.xclient.type = ClientMessage;
        ev.xclient.window = g_client;
        ev.xclient.message_type = g_atom_wm_protocols;
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = (long)g_atom_wm_delete;
        ev.xclient.data.l[1] = CurrentTime;
        XSendEvent(g_dpy, g_client, False, NoEventMask, &ev);
        XFlush(g_dpy);
    }

    /* Wait up to 1.2s for Wine window to close cleanly, then stop prefix if still running */
    for (int i = 0; i < 12; i++) {
        int st = 0;
        if (g_child_pid > 0 && waitpid(g_child_pid, &st, WNOHANG) == g_child_pid) {
            g_child_pid = -1;
            g_quit_flag = 1;
            return;
        }
        struct timespec ts = { 0, 100000000L };
        nanosleep(&ts, NULL);
    }

    if (g_prefix_path[0] != '\0') {
        char cmd[700];
        snprintf(cmd, sizeof(cmd), "WINEPREFIX='%s' wineserver -k >/dev/null 2>&1", g_prefix_path);
        int rc = system(cmd);
        (void)rc;
    }
    if (g_child_pid > 0) {
        kill(g_child_pid, SIGTERM);
    }
    g_quit_flag = 1;
}

static Window   g_existing_wins[1024];
static int      g_num_existing = 0;

static bool was_preexisting_window(Window w) {
    for (int i = 0; i < g_num_existing; i++) {
        if (g_existing_wins[i] == w)
            return true;
    }
    return false;
}

static void snapshot_existing_windows_rec(Window parent, int depth) {
    if (depth > 3 || g_num_existing >= 1024) return;
    Window r, p, *ch = NULL;
    unsigned int n = 0;
    if (!XQueryTree(g_dpy, parent, &r, &p, &ch, &n)) return;
    for (unsigned int i = 0; i < n && g_num_existing < 1024; i++) {
        g_existing_wins[g_num_existing++] = ch[i];
        snapshot_existing_windows_rec(ch[i], depth + 1);
    }
    if (ch) XFree(ch);
}

static bool is_matching_wine_window(Window w) {
    if (w == None || w == g_frame || w == g_root || was_preexisting_window(w))
        return false;

    XWindowAttributes wa;
    if (!XGetWindowAttributes(g_dpy, w, &wa))
        return false;
    if (wa.width < 300 || wa.height < 200 || wa.map_state == IsUnmapped)
        return false;

    bool matched = false;
    XClassHint ch = {0};
    if (XGetClassHint(g_dpy, w, &ch)) {
        const char *rn = ch.res_name ? ch.res_name : "";
        const char *rc = ch.res_class ? ch.res_class : "";
        /* Exclude Wine crash debugger so we only frame actual game/desktop windows */
        if (strcasestr(rn, "winedbg") == NULL && strcasestr(rn, "conhost") == NULL) {
            if (strcasecmp(rc, "Wine") == 0 ||
                strcasestr(rn, ".exe") != NULL ||
                strcasestr(rc, ".exe") != NULL ||
                (g_desk_match[0] != '\0' && strcasestr(rn, g_desk_match) != NULL)) {
                matched = true;
            }
        }
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
    }

    if (!matched) {
        char *wname = NULL;
        if (XFetchName(g_dpy, w, &wname) && wname) {
            if (strcasestr(wname, "Wine desktop") != NULL ||
                (g_title[0] != '\0' && strcasestr(wname, g_title) != NULL))
                matched = true;
            XFree(wname);
        }
    }
    return matched;
}

/* Search direct window or immediate WM frame children for Wine virtual desktop */
static Window find_wine_window_tree(void) {
    Window root_ret, parent_ret, *children = NULL;
    unsigned int nchildren = 0;
    if (!XQueryTree(g_dpy, g_root, &root_ret, &parent_ret, &children, &nchildren))
        return None;

    Window found = None;
    for (unsigned int i = 0; i < nchildren && found == None; i++) {
        if (children[i] == g_frame) continue;
        if (is_matching_wine_window(children[i])) {
            found = children[i];
            break;
        }
        /* Also inspect 1..2 levels down in case dtwm briefly framed it */
        Window r2, p2, *sub = NULL;
        unsigned int nsub = 0;
        if (XQueryTree(g_dpy, children[i], &r2, &p2, &sub, &nsub)) {
            for (unsigned int j = 0; j < nsub && found == None; j++) {
                if (is_matching_wine_window(sub[j])) {
                    found = sub[j];
                    break;
                }
                Window r3, p3, *sub2 = NULL;
                unsigned int nsub2 = 0;
                if (XQueryTree(g_dpy, sub[j], &r3, &p3, &sub2, &nsub2)) {
                    for (unsigned int k = 0; k < nsub2; k++) {
                        if (is_matching_wine_window(sub2[k])) {
                            found = sub2[k];
                            break;
                        }
                    }
                    if (sub2) XFree(sub2);
                }
            }
            if (sub) XFree(sub);
        }
    }
    if (children) XFree(children);
    return found;
}

static void set_client_wm_normal_state(Window w) {
    if (w == None || g_atom_wm_state == None) return;
    uint32_t state[2] = { NormalState, None };
    XChangeProperty(g_dpy, w, g_atom_wm_state, g_atom_wm_state, 32,
                    PropModeReplace, (unsigned char *)state, 2);
}

static void ensure_client_mapped(void) {
    if (g_client == None) return;
    XWindowAttributes cwa;
    if (!XGetWindowAttributes(g_dpy, g_client, &cwa)) {
        g_client = None;
        g_quit_flag = 1;
        return;
    }
    if (cwa.map_state == IsUnmapped) {
        int cx = BORDER_W;
        int cy = TITLE_H;
        if (g_is_fullscreen) {
            int fs_w = g_mode_switched ? g_game_w : g_native_w;
            int fs_h = g_mode_switched ? g_game_h : g_native_h;
            cx = (fs_w - g_game_w) / 2;
            cy = (fs_h - g_game_h) / 2;
            if (cx < 0) cx = 0;
            if (cy < 0) cy = 0;
        }
        set_client_wm_normal_state(g_client);
        XReparentWindow(g_dpy, g_client, g_frame, cx, cy);
        XMoveWindow(g_dpy, g_client, cx, cy);
        XMapRaised(g_dpy, g_client);
        send_client_configure_notify(cx, cy);
        focus_client();
        XFlush(g_dpy);
    }
}

static void attach_wine_client(Window w) {
    if (g_client != None || w == None) return;

    XWindowAttributes wa;
    if (XGetWindowAttributes(g_dpy, w, &wa)) {
        if (wa.width >= 320 && wa.height >= 200) {
            g_game_w = wa.width;
            g_game_h = wa.height;
        }
    }

    g_client = w;
    g_attach_time = time(NULL);
    XSelectInput(g_dpy, g_client, StructureNotifyMask | FocusChangeMask | EnterWindowMask | PropertyChangeMask);

    int fw = g_game_w + BORDER_W * 2;
    int fh = g_game_h + TITLE_H + BORDER_W;
    int usable_h = g_native_h - 82;
    g_win_x = (g_native_w - fw) / 2;
    g_win_y = (usable_h > fh) ? (usable_h - fh) / 2 : 4;
    if (g_win_x < 0) g_win_x = 0;
    if (g_win_y < 2) g_win_y = 2;

    XMoveResizeWindow(g_dpy, g_frame, g_win_x, g_win_y, (unsigned int)fw, (unsigned int)fh);
    XMapRaised(g_dpy, g_frame);
    XSync(g_dpy, False);

    XSetWindowBorderWidth(g_dpy, g_client, 0);
    set_client_wm_normal_state(g_client);
    XReparentWindow(g_dpy, g_client, g_frame, BORDER_W, TITLE_H);
    XMoveWindow(g_dpy, g_client, BORDER_W, TITLE_H);
    XMapRaised(g_dpy, g_client);
    g_client_mapped = true;

    send_client_configure_notify(BORDER_W, TITLE_H);
    draw_frame();
    focus_client();
    XFlush(g_dpy);
}

static void load_xpm_icons(void) {
    if (g_icon_path[0] == '\0') return;

    /* Load small icon for top-left button */
    XpmAttributes xa;
    memset(&xa, 0, sizeof(xa));
    if (XpmReadFileToPixmap(g_dpy, g_root, g_icon_path, &g_icon_pix, &g_icon_mask, &xa) == XpmSuccess) {
        g_icon_w = (int)xa.width;
        g_icon_h = (int)xa.height;
    }

    /* Also attach .l.pm (48x48) to WM_HINTS so minimized CDE desktop icon shows game art */
    char large_pm[540];
    snprintf(large_pm, sizeof(large_pm), "%s", g_icon_path);
    char *dot_s = strstr(large_pm, ".t.pm");
    if (!dot_s) dot_s = strstr(large_pm, ".s.pm");
    if (dot_s) strcpy(dot_s, ".l.pm");

    Pixmap wm_pix = None, wm_mask = None;
    XpmAttributes xa2;
    memset(&xa2, 0, sizeof(xa2));
    if (XpmReadFileToPixmap(g_dpy, g_root, large_pm, &wm_pix, &wm_mask, &xa2) == XpmSuccess) {
        XWMHints *wmh = XAllocWMHints();
        if (wmh) {
            wmh->flags = InputHint | StateHint | IconPixmapHint | (wm_mask != None ? IconMaskHint : 0);
            wmh->input = True;
            wmh->initial_state = NormalState;
            wmh->icon_pixmap = wm_pix;
            wmh->icon_mask = wm_mask;
            XSetWMHints(g_dpy, g_frame, wmh);
            XFree(wmh);
        }
    }
}

int main(int argc, char **argv) {
    int cmd_idx = -1;
    bool start_fullscreen = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--") == 0) {
            cmd_idx = i + 1;
            break;
        } else if (strcmp(argv[i], "--title") == 0 && i + 1 < argc) {
            snprintf(g_title, sizeof(g_title), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
            int w = 0, h = 0;
            if (sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w >= 320 && h >= 200) {
                g_game_w = w;
                g_game_h = h;
            }
        } else if (strcmp(argv[i], "--desk") == 0 && i + 1 < argc) {
            snprintf(g_desk_match, sizeof(g_desk_match), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--icon") == 0 && i + 1 < argc) {
            snprintf(g_icon_path, sizeof(g_icon_path), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--prefix") == 0 && i + 1 < argc) {
            snprintf(g_prefix_path, sizeof(g_prefix_path), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--fullscreen") == 0) {
            start_fullscreen = true;
        }
    }

    if (cmd_idx < 0 || cmd_idx >= argc) {
        fprintf(stderr, "Usage: dtwine-frame [--title NAME] [--size WxH] [--desk ID] [--icon XPM] [--prefix DIR] -- <command...>\n");
        return 1;
    }

    atexit(restore_native_xrandr);
    signal(SIGINT, on_sig_term);
    signal(SIGTERM, on_sig_term);
    signal(SIGHUP, on_sig_term);

    g_dpy = XOpenDisplay(NULL);
    if (!g_dpy) {
        fprintf(stderr, "dtwine-frame: cannot open X11 display\n");
        execvp(argv[cmd_idx], &argv[cmd_idx]);
        return 1;
    }
    XSetErrorHandler(x_err_ignore);

    g_screen = DefaultScreen(g_dpy);
    g_root   = RootWindow(g_dpy, g_screen);

    g_atom_wm_protocols      = XInternAtom(g_dpy, "WM_PROTOCOLS", False);
    g_atom_wm_delete         = XInternAtom(g_dpy, "WM_DELETE_WINDOW", False);
    g_atom_wm_state          = XInternAtom(g_dpy, "WM_STATE", False);
    g_atom_motif_hints       = XInternAtom(g_dpy, "_MOTIF_WM_HINTS", False);
    g_atom_net_wm_state      = XInternAtom(g_dpy, "_NET_WM_STATE", False);
    g_atom_net_wm_fullscreen = XInternAtom(g_dpy, "_NET_WM_STATE_FULLSCREEN", False);

    query_xrandr_modes();
    init_cde_palette();

    const char *fonts[] = {
        "-*-dejavu sans-bold-r-normal-*-12-*-*-*-*-*-*-*",
        "-*-liberation sans-bold-r-normal-*-12-*-*-*-*-*-*-*",
        "-*-helvetica-bold-r-normal-*-12-*-*-*-*-*-*-*",
        "9x15bold",
        "fixed"
    };
    for (size_t i = 0; i < sizeof(fonts) / sizeof(fonts[0]); i++) {
        g_font = XLoadQueryFont(g_dpy, fonts[i]);
        if (g_font) break;
    }

    int fw = g_game_w + BORDER_W * 2;
    int fh = g_game_h + TITLE_H + BORDER_W;
    int usable_h = g_native_h - 82;
    g_win_x = (g_native_w - fw) / 2;
    g_win_y = (usable_h > fh) ? (usable_h - fh) / 2 : 4;
    if (g_win_y < 2) g_win_y = 2;

    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.background_pixel = g_col_black;
    swa.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | EnterWindowMask | LeaveWindowMask |
                     FocusChangeMask | StructureNotifyMask | SubstructureNotifyMask;

    g_frame = XCreateWindow(g_dpy, g_root, g_win_x, g_win_y,
                            (unsigned int)fw, (unsigned int)fh, 0,
                            CopyFromParent, InputOutput, CopyFromParent,
                            CWBackPixel | CWEventMask, &swa);

    g_gc = XCreateGC(g_dpy, g_frame, 0, NULL);

    XStoreName(g_dpy, g_frame, g_title);
    XSetIconName(g_dpy, g_frame, g_title);
    XClassHint ch = { (char *)"dtwine-frame", (char *)"DtWineFrame" };
    XSetClassHint(g_dpy, g_frame, &ch);
    XSetWMProtocols(g_dpy, g_frame, &g_atom_wm_delete, 1);

    XSizeHints *sh = XAllocSizeHints();
    if (sh) {
        sh->flags = USPosition | USSize;
        sh->x = g_win_x;
        sh->y = g_win_y;
        sh->width = fw;
        sh->height = fh;
        XSetWMNormalHints(g_dpy, g_frame, sh);
        XFree(sh);
    }

    set_borderless_motif_hints(g_frame);
    load_xpm_icons();

    /* Snapshot existing windows and watch root SubstructureNotify */
    snapshot_existing_windows_rec(g_root, 0);
    XSelectInput(g_dpy, g_root, SubstructureNotifyMask);
    XFlush(g_dpy);

    time_t child_exit_time = 0;

    /* Launch Wine child process */
    g_child_pid = fork();
    if (g_child_pid == 0) {
        close(ConnectionNumber(g_dpy));
        execvp(argv[cmd_idx], &argv[cmd_idx]);
        perror("execvp");
        _exit(127);
    } else if (g_child_pid < 0) {
        perror("fork");
        return 1;
    }

    int xfd = ConnectionNumber(g_dpy);

    while (!g_quit_flag) {
        /* Poll events + child process + periodic scan until client attaches */
        while (XPending(g_dpy) > 0) {
            XEvent ev;
            XNextEvent(g_dpy, &ev);

            if (ev.type == KeyPress) {
                KeySym ks = XLookupKeysym(&ev.xkey, 0);
                KeySym ks1 = XLookupKeysym(&ev.xkey, 1);
                if (g_is_fullscreen && (ks == XK_Pause || ks == XK_Break || ks1 == XK_Pause || ks1 == XK_Break)) {
                    exit_fullscreen();
                }
            } else if (ev.type == MapNotify) {
                if (g_client == None && ev.xmap.window != g_frame) {
                    if (is_matching_wine_window(ev.xmap.window)) {
                        attach_wine_client(ev.xmap.window);
                        if (start_fullscreen) enter_fullscreen();
                    }
                }
            } else if (ev.type == DestroyNotify) {
                if (ev.xdestroywindow.window == g_client && g_client != None) {
                    g_client = None;
                    g_quit_flag = 1;
                }
            } else if (ev.type == UnmapNotify) {
                if (ev.xunmap.window == g_client && g_client != None && !g_quit_flag) {
                    if (g_child_pid > 0) {
                        int st = 0;
                        if (waitpid(g_child_pid, &st, WNOHANG) == g_child_pid) {
                            g_child_pid = -1;
                            child_exit_time = time(NULL);
                        }
                    }
                    if (g_child_pid > 0 || (time(NULL) - g_attach_time) <= 4) {
                        struct timespec ts = { 0, 25000000L };
                        nanosleep(&ts, NULL);
                        if (g_child_pid > 0) {
                            int st = 0;
                            if (waitpid(g_child_pid, &st, WNOHANG) == g_child_pid) {
                                g_child_pid = -1;
                                child_exit_time = time(NULL);
                            }
                        }
                        if (g_child_pid > 0 || (time(NULL) - g_attach_time) <= 4) {
                            ensure_client_mapped();
                        }
                    }
                }
            } else if (ev.type == PropertyNotify) {
                if (ev.xproperty.window == g_client && ev.xproperty.atom == g_atom_wm_state &&
                    g_client != None && !g_quit_flag &&
                    (g_child_pid > 0 || (time(NULL) - g_attach_time) <= 4)) {
                    Atom actual_type = None;
                    int actual_fmt = 0;
                    unsigned long nitems = 0, bytes_after = 0;
                    unsigned char *prop = NULL;
                    if (XGetWindowProperty(g_dpy, g_client, g_atom_wm_state, 0, 2, False,
                                           AnyPropertyType, &actual_type, &actual_fmt,
                                           &nitems, &bytes_after, &prop) == Success) {
                        long st_val = (prop && nitems >= 1 && actual_fmt == 32) ? *(long *)prop : NormalState;
                        if (prop) XFree(prop);
                        if (st_val != NormalState) {
                            set_client_wm_normal_state(g_client);
                            ensure_client_mapped();
                        }
                    }
                }
            } else if (ev.type == ConfigureNotify) {
                if (ev.xconfigure.window == g_frame && !g_is_fullscreen) {
                    g_win_x = ev.xconfigure.x;
                    g_win_y = ev.xconfigure.y;
                    send_client_configure_notify(BORDER_W, TITLE_H);
                } else if (ev.xconfigure.window == g_client && g_client != None && !g_is_fullscreen) {
                    if (ev.xconfigure.width >= 320 && ev.xconfigure.height >= 200 &&
                        (ev.xconfigure.width != g_game_w || ev.xconfigure.height != g_game_h)) {
                        g_game_w = ev.xconfigure.width;
                        g_game_h = ev.xconfigure.height;
                        XResizeWindow(g_dpy, g_frame,
                                      (unsigned int)(g_game_w + BORDER_W * 2),
                                      (unsigned int)(g_game_h + TITLE_H + BORDER_W));
                        draw_frame();
                    }
                }
            } else if (ev.type == Expose) {
                if (ev.xexpose.window == g_frame && ev.xexpose.count == 0) {
                    draw_frame();
                }
            } else if (ev.type == FocusIn) {
                if (ev.xfocus.window == g_frame) {
                    g_is_active = true;
                    draw_frame();
                    focus_client();
                } else if (ev.xfocus.window == g_client) {
                    g_is_active = true;
                    draw_frame();
                }
            } else if (ev.type == FocusOut) {
                if (ev.xfocus.window == g_frame && ev.xfocus.detail != NotifyInferior) {
                    g_is_active = false;
                    draw_frame();
                }
            } else if (ev.type == EnterNotify) {
                if (ev.xcrossing.window == g_frame || ev.xcrossing.window == g_client) {
                    g_is_active = true;
                    draw_frame();
                    focus_client();
                }
            } else if (ev.type == LeaveNotify) {
                if (ev.xcrossing.window == g_frame && g_hover_btn != BTN_NONE) {
                    g_hover_btn = BTN_NONE;
                    draw_frame();
                }
            } else if (ev.type == ButtonPress) {
                if (ev.xbutton.window == g_frame && !g_is_fullscreen && ev.xbutton.button == Button1) {
                    XRaiseWindow(g_dpy, g_frame);
                    focus_client();
                    int cur_fw = g_game_w + BORDER_W * 2;
                    BarButton b = hit_test_button(cur_fw, ev.xbutton.x, ev.xbutton.y);
                    if (b != BTN_NONE) {
                        g_pressed_btn = b;
                        draw_frame();
                    } else if (ev.xbutton.y < TITLE_H) {
                        if (ev.xbutton.time - g_last_title_click < 320) {
                            g_last_title_click = 0;
                            toggle_maximize_center();
                        } else {
                            g_last_title_click = ev.xbutton.time;
                            g_dragging = true;
                            g_drag_start_rx = ev.xbutton.x_root;
                            g_drag_start_ry = ev.xbutton.y_root;
                            g_drag_orig_wx  = g_win_x;
                            g_drag_orig_wy  = g_win_y;
                        }
                    }
                }
            } else if (ev.type == MotionNotify) {
                if (ev.xmotion.window == g_frame && !g_is_fullscreen) {
                    if (g_dragging) {
                        /* Coalesce queued motion events for butter-smooth dragging */
                        while (XCheckTypedWindowEvent(g_dpy, g_frame, MotionNotify, &ev)) {}
                        g_win_x = g_drag_orig_wx + (ev.xmotion.x_root - g_drag_start_rx);
                        g_win_y = g_drag_orig_wy + (ev.xmotion.y_root - g_drag_start_ry);
                        if (g_win_y < 0) g_win_y = 0;
                        XMoveWindow(g_dpy, g_frame, g_win_x, g_win_y);
                        send_client_configure_notify(BORDER_W, TITLE_H);
                        g_is_maximized_pos = false;
                    } else {
                        int cur_fw = g_game_w + BORDER_W * 2;
                        BarButton hb = hit_test_button(cur_fw, ev.xmotion.x, ev.xmotion.y);
                        if (hb != g_hover_btn) {
                            g_hover_btn = hb;
                            draw_frame();
                        }
                    }
                }
            } else if (ev.type == ButtonRelease) {
                if (ev.xbutton.window == g_frame && ev.xbutton.button == Button1) {
                    if (g_dragging) {
                        g_dragging = false;
                        send_client_configure_notify(BORDER_W, TITLE_H);
                    }
                    if (g_pressed_btn != BTN_NONE) {
                        int cur_fw = g_game_w + BORDER_W * 2;
                        BarButton rel = hit_test_button(cur_fw, ev.xbutton.x, ev.xbutton.y);
                        BarButton was = g_pressed_btn;
                        g_pressed_btn = BTN_NONE;
                        draw_frame();

                        if (rel == was) {
                            if (was == BTN_MIN) {
                                XIconifyWindow(g_dpy, g_frame, g_screen);
                            } else if (was == BTN_MAX) {
                                toggle_maximize_center();
                            } else if (was == BTN_FULL) {
                                enter_fullscreen();
                            } else if (was == BTN_CLOSE) {
                                request_close_game();
                            } else if (was == BTN_MENU) {
                                if (ev.xbutton.time - g_last_menu_click < 350) {
                                    request_close_game();
                                } else {
                                    g_last_menu_click = ev.xbutton.time;
                                    toggle_maximize_center();
                                }
                            }
                        }
                    }
                }
            } else if (ev.type == ClientMessage) {
                if (ev.xclient.message_type == g_atom_wm_protocols &&
                    (Atom)ev.xclient.data.l[0] == g_atom_wm_delete) {
                    request_close_game();
                }
            }
        }

        if (g_quit_flag) break;

        /* Fallback scan while waiting for Wine virtual desktop window to appear */
        if (g_client == None) {
            Window cand = find_wine_window_tree();
            if (cand != None) {
                attach_wine_client(cand);
                if (start_fullscreen) enter_fullscreen();
            }
        }

        /* Check if attached client window was destroyed or unmapped by dtwm withdrawal race */
        if (g_client != None) {
            XWindowAttributes cwa;
            if (!XGetWindowAttributes(g_dpy, g_client, &cwa)) {
                g_client = None;
                g_quit_flag = 1;
                break;
            }
            if (cwa.map_state == IsUnmapped && (g_child_pid > 0 || (time(NULL) - g_attach_time) <= 4)) {
                ensure_client_mapped();
            } else if (!g_is_fullscreen && cwa.width >= 320 && cwa.height >= 200 &&
                       (cwa.width != g_game_w || cwa.height != g_game_h)) {
                g_game_w = cwa.width;
                g_game_h = cwa.height;
                int nfw = g_game_w + BORDER_W * 2;
                int nfh = g_game_h + TITLE_H + BORDER_W;
                int usable_h = g_native_h - 82;
                g_win_x = (g_native_w - nfw) / 2;
                g_win_y = (usable_h > nfh) ? (usable_h - nfh) / 2 : 4;
                if (g_win_x < 0) g_win_x = 0;
                if (g_win_y < 2) g_win_y = 2;
                XMoveResizeWindow(g_dpy, g_frame, g_win_x, g_win_y, (unsigned int)nfw, (unsigned int)nfh);
                send_client_configure_notify(BORDER_W, TITLE_H);
                draw_frame();
                XFlush(g_dpy);
            }
        }

        /* Check if child process exited */
        if (g_child_pid > 0) {
            int st = 0;
            pid_t r = waitpid(g_child_pid, &st, WNOHANG);
            if (r == g_child_pid) {
                g_child_pid = -1;
                child_exit_time = time(NULL);
            }
        } else if (child_exit_time > 0) {
            if (g_client == None && (time(NULL) - child_exit_time) >= 6) {
                g_quit_flag = 1;
                break;
            }
            if (g_client != None) {
                XWindowAttributes cwa;
                if (!XGetWindowAttributes(g_dpy, g_client, &cwa) || cwa.map_state == IsUnmapped) {
                    g_quit_flag = 1;
                    break;
                }
            }
        }

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(xfd, &rfds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = (g_client == None) ? 80000 : 250000;
        select(xfd + 1, &rfds, NULL, NULL, &tv);
    }

    grab_pause_break_keys(false);
    restore_native_xrandr();
    recenter_cde_front_panel();

    if (g_font) XFreeFont(g_dpy, g_font);
    if (g_gc != None) XFreeGC(g_dpy, g_gc);
    if (g_frame != None) XDestroyWindow(g_dpy, g_frame);
    XCloseDisplay(g_dpy);
    g_dpy = NULL;
    return 0;
}
