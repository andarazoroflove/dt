/*
 * cde-hamclock-saver: Native CDE Full-Screen HamClock Saver & Interactive Viewer
 *
 * Streams frames from the boot-persistent headless `hamclock-daemon` via
 * /dev/shm/cde_hamclock_<uid> and forwards interactive mouse/keyboard input
 * via /dev/shm/cde_hamclock_input_<uid>.sock — completely decoupled from X11
 * session restarts so logging out/in never interrupts the background daemon.
 */

#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/Xrender.h>

#include <Dt/Saver.h>

#include "cde_hamclock_ipc.h"

static volatile sig_atomic_t g_running = 1;
static volatile int g_xerr = 0;

static int x_err_handler(Display *dpy, XErrorEvent *ev) {
    (void)dpy; (void)ev;
    g_xerr = 1;
    return 0;
}

static void on_sig(int sig) {
    (void)sig;
    g_running = 0;
}

static void run_bg_cmd(char *const argv[]) {
    pid_t p = fork();
    if (p == 0) {
        if (fork() == 0) {
            setsid();
            int devnull = open("/dev/null", O_RDWR);
            if (devnull >= 0) {
                dup2(devnull, STDOUT_FILENO);
                dup2(devnull, STDERR_FILENO);
                if (devnull > 2) close(devnull);
            }
            execvp(argv[0], argv);
            _exit(127);
        }
        _exit(0);
    } else if (p > 0) {
        int st = 0;
        waitpid(p, &st, 0);
    }
}

static void ensure_hamclock_services_running(int daemon_alive) {
    const char *home = getenv("HOME");
    if (!home) home = "/tmp";

    if (!daemon_alive) {
        char *sc_argv[] = {"/usr/bin/systemctl", "--user", "start", "hamclock-daemon.service", NULL};
        run_bg_cmd(sc_argv);
    }

    char mgr[512];
    snprintf(mgr, sizeof(mgr), "%.440s/.local/bin/cde-hamclock-mgr", home);
    if (access(mgr, X_OK) == 0) {
        char *m_argv[] = {mgr, "--daemon", NULL};
        run_bg_cmd(m_argv);
    }
}

static int raise_existing_viewer(Display *dpy) {
    Window root = DefaultRootWindow(dpy);
    Window rr, pr, *tops = NULL;
    unsigned int ntops = 0;
    if (!XQueryTree(dpy, root, &rr, &pr, &tops, &ntops) || !tops) return 0;

    for (unsigned int i = 0; i < ntops; i++) {
        Window sr, sp, *subs = NULL;
        unsigned int nsub = 0;
        XClassHint ch = {NULL, NULL};
        if (XGetClassHint(dpy, tops[i], &ch)) {
            int match = (ch.res_class && strcmp(ch.res_class, "HamClockViewer") == 0);
            if (ch.res_name) XFree(ch.res_name);
            if (ch.res_class) XFree(ch.res_class);
            if (match) {
                XMapRaised(dpy, tops[i]);
                XFlush(dpy);
                XFree(tops);
                return 1;
            }
        }
        if (XQueryTree(dpy, tops[i], &sr, &sp, &subs, &nsub) && subs) {
            for (unsigned int j = 0; j < nsub; j++) {
                XClassHint sch = {NULL, NULL};
                if (XGetClassHint(dpy, subs[j], &sch)) {
                    int match = (sch.res_class && strcmp(sch.res_class, "HamClockViewer") == 0);
                    if (sch.res_name) XFree(sch.res_name);
                    if (sch.res_class) XFree(sch.res_class);
                    if (match) {
                        XMapRaised(dpy, tops[i]);
                        XMapRaised(dpy, subs[j]);
                        XFlush(dpy);
                        XFree(subs);
                        XFree(tops);
                        return 1;
                    }
                }
            }
            XFree(subs);
        }
    }
    XFree(tops);
    return 0;
}

static const CdeHamClockShm *attach_hamclock_shm(void) {
    char shm_path[128];
    snprintf(shm_path, sizeof(shm_path), "/dev/shm/cde_hamclock_%u", (unsigned)getuid());
    int fd = open(shm_path, O_RDONLY);
    if (fd < 0) return NULL;
    void *mp = mmap(NULL, sizeof(CdeHamClockShm), PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (mp == MAP_FAILED) return NULL;
    const CdeHamClockShm *shm = (const CdeHamClockShm *)mp;
    if (__atomic_load_n(&shm->magic, __ATOMIC_ACQUIRE) != CDE_HC_SHM_MAGIC ||
        shm->width != CDE_HC_WIDTH || shm->height != CDE_HC_HEIGHT) {
        munmap(mp, sizeof(CdeHamClockShm));
        return NULL;
    }
    return shm;
}

static int is_shm_live(const CdeHamClockShm *shm) {
    if (!shm) return 0;
    if (__atomic_load_n(&shm->magic, __ATOMIC_ACQUIRE) != CDE_HC_SHM_MAGIC) return 0;
    if (__atomic_load_n(&shm->frame_seq, __ATOMIC_ACQUIRE) == 0) return 0;
    int64_t hb = __atomic_load_n(&shm->heartbeat, __ATOMIC_ACQUIRE);
    int64_t now = (int64_t)time(NULL);
    int64_t diff = (now >= hb) ? (now - hb) : (hb - now);
    if (diff > 12 && (shm->pid <= 1 || kill((pid_t)shm->pid, 0) != 0)) {
        return 0;
    }
    return 1;
}

static void send_input_pkt(int sock_fd, const struct sockaddr_un *addr, const CdeHamClockInputMsg *pkt) {
    if (sock_fd < 0) return;
    (void)sendto(sock_fd, pkt, sizeof(*pkt), MSG_DONTWAIT,
                 (const struct sockaddr *)addr, (socklen_t)sizeof(*addr));
}

static int encode_xkey(XKeyEvent *kev, uint32_t *out_ctrl, uint32_t *out_shift) {
    *out_ctrl  = (kev->state & (ControlMask | Mod1Mask)) ? 1U : 0U;
    *out_shift = (kev->state & ShiftMask) ? 1U : 0U;

    KeySym ks = XLookupKeysym(kev, 0);
    switch (ks) {
        case XK_Left:      return (int)(signed char)(-1);
        case XK_Down:      return (int)(signed char)(-2);
        case XK_Up:        return (int)(signed char)(-3);
        case XK_Right:     return (int)(signed char)(-4);
        case XK_BackSpace: return (int)'\b';
        case XK_Tab:       return (int)'\t';
        case XK_Return:
        case XK_KP_Enter:  return (int)'\n';
        case XK_Escape:    return 27;
        case XK_Delete:    return 127;
        default: break;
    }

    char buf[16];
    int n = XLookupString(kev, buf, sizeof(buf), NULL, NULL);
    if (n > 0 && buf[0] != 0) {
        return (int)(unsigned char)buf[0];
    }
    return 0;
}

static void render_scaled_hamclock(Display *dpy, GC gc, XFontStruct *fn,
                                   Pixmap src_pix, int has_frame, int src_w, int src_h,
                                   Window dst_win, int dst_w, int dst_h,
                                   Pixmap *io_backbuf, Picture *io_dst_pic,
                                   int *io_bw, int *io_bh) {
    int scr = DefaultScreen(dpy);
    Visual *vis = DefaultVisual(dpy, scr);
    int depth = DefaultDepth(dpy, scr);
    XRenderPictFormat *fmt = XRenderFindVisualFormat(dpy, vis);

    if (*io_backbuf == None || *io_bw != dst_w || *io_bh != dst_h) {
        if (*io_dst_pic != None) { XRenderFreePicture(dpy, *io_dst_pic); *io_dst_pic = None; }
        if (*io_backbuf != None) { XFreePixmap(dpy, *io_backbuf); *io_backbuf = None; }
        *io_backbuf = XCreatePixmap(dpy, dst_win, (unsigned)dst_w, (unsigned)dst_h, (unsigned)depth);
        if (fmt) {
            *io_dst_pic = XRenderCreatePicture(dpy, *io_backbuf, fmt, 0, NULL);
        }
        *io_bw = dst_w;
        *io_bh = dst_h;
    }

    if (!has_frame || src_pix == None || !fmt || *io_dst_pic == None) {
        XSetForeground(dpy, gc, BlackPixel(dpy, scr));
        XFillRectangle(dpy, *io_backbuf, gc, 0, 0, (unsigned)dst_w, (unsigned)dst_h);
        const char *msg = "Starting ESPHamClock Background Daemon...";
        if (fn) XSetFont(dpy, gc, fn->fid);
        XSetForeground(dpy, gc, WhitePixel(dpy, scr));
        int tw = fn ? XTextWidth(fn, msg, (int)strlen(msg)) : 240;
        XDrawString(dpy, *io_backbuf, gc, (dst_w - tw) / 2, dst_h / 2, msg, (int)strlen(msg));
        XCopyArea(dpy, *io_backbuf, dst_win, gc, 0, 0, (unsigned)dst_w, (unsigned)dst_h, 0, 0);
        return;
    }

    g_xerr = 0;
    Picture src_pic = XRenderCreatePicture(dpy, src_pix, fmt, 0, NULL);
    if (!g_xerr && src_pic != None) {
        XTransform xform;
        memset(&xform, 0, sizeof(xform));
        xform.matrix[0][0] = XDoubleToFixed((double)src_w / (double)dst_w);
        xform.matrix[1][1] = XDoubleToFixed((double)src_h / (double)dst_h);
        xform.matrix[2][2] = XDoubleToFixed(1.0);

        XRenderSetPictureTransform(dpy, src_pic, &xform);
        XRenderSetPictureFilter(dpy, src_pic, FilterBilinear, NULL, 0);
        XRenderComposite(dpy, PictOpSrc, src_pic, None, *io_dst_pic,
                         0, 0, 0, 0, 0, 0, (unsigned)dst_w, (unsigned)dst_h);
        XRenderFreePicture(dpy, src_pic);
    }

    if (!g_xerr) {
        XCopyArea(dpy, *io_backbuf, dst_win, gc, 0, 0, (unsigned)dst_w, (unsigned)dst_h, 0, 0);
    }
}

int main(int argc, char **argv) {
    int interactive = 0;
    int preview_win = 0;
    int unlocked_saver = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--interactive") == 0 || strcmp(argv[i], "--viewer") == 0) {
            interactive = 1;
        } else if (strcmp(argv[i], "--window") == 0) {
            preview_win = 1;
        } else if (strcmp(argv[i], "--screensaver") == 0) {
            unlocked_saver = 1;
        }
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    XSetErrorHandler(x_err_handler);

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) return 1;
    int scr = DefaultScreen(dpy);
    int depth = DefaultDepth(dpy, scr);
    Visual *vis = DefaultVisual(dpy, scr);

    const CdeHamClockShm *shm = attach_hamclock_shm();
    int initially_live = is_shm_live(shm);

    if (interactive) {
        ensure_hamclock_services_running(initially_live);
        if (raise_existing_viewer(dpy)) {
            if (shm) munmap((void *)shm, sizeof(CdeHamClockShm));
            XCloseDisplay(dpy);
            return 0;
        }
    } else if (!initially_live) {
        ensure_hamclock_services_running(0);
    }

    Window *saver_wins = NULL;
    int num_wins = 0;
    Window own_win = None;
    Cursor blank_cursor = None;
    int grabbed_input = 0;
    Atom wm_del = XInternAtom(dpy, "WM_DELETE_WINDOW", False);

    if (!interactive && !preview_win && !unlocked_saver) {
        if (!DtSaverGetWindows(dpy, &saver_wins, &num_wins) || num_wins <= 0 || !saver_wins) {
            num_wins = 0;
        }
    }

    if (num_wins == 0) {
        int sw = DisplayWidth(dpy, scr);
        int sh = DisplayHeight(dpy, scr);
        if (unlocked_saver) {
            XSetWindowAttributes swa;
            memset(&swa, 0, sizeof(swa));
            swa.override_redirect = True;
            swa.background_pixel = BlackPixel(dpy, scr);
            swa.event_mask = ExposureMask | StructureNotifyMask | KeyPressMask |
                             ButtonPressMask | PointerMotionMask;
            own_win = XCreateWindow(dpy, RootWindow(dpy, scr),
                                    0, 0, (unsigned)sw, (unsigned)sh, 0,
                                    CopyFromParent, InputOutput, CopyFromParent,
                                    CWOverrideRedirect | CWBackPixel | CWEventMask, &swa);

            /* Hide pointer cursor over fullscreen unlocked screensaver */
            static char zero_bits[8] = {0};
            XColor blk_col;
            memset(&blk_col, 0, sizeof(blk_col));
            Pixmap bm = XCreateBitmapFromData(dpy, own_win, zero_bits, 8, 8);
            if (bm != None) {
                blank_cursor = XCreatePixmapCursor(dpy, bm, bm, &blk_col, &blk_col, 0, 0);
                XDefineCursor(dpy, own_win, blank_cursor);
                XFreePixmap(dpy, bm);
            }

            XMapRaised(dpy, own_win);
            XFlush(dpy);

            if (XGrabPointer(dpy, own_win, False, ButtonPressMask | PointerMotionMask,
                             GrabModeAsync, GrabModeAsync, None, blank_cursor, CurrentTime) == GrabSuccess) {
                grabbed_input |= 1;
            }
            if (XGrabKeyboard(dpy, own_win, False, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess) {
                grabbed_input |= 2;
            }
        } else {
            int init_w = interactive ? 1196 : 960;
            int init_h = interactive ? 672  : 540;
            if (init_w > sw - 40) init_w = sw - 40;
            if (init_h > sh - 90) init_h = sh - 90;
            int init_x = (sw - init_w) / 2;
            int init_y = (sh - init_h - 60) / 2;
            if (init_y < 10) init_y = 10;

            own_win = XCreateSimpleWindow(dpy, RootWindow(dpy, scr),
                                          init_x, init_y, (unsigned)init_w, (unsigned)init_h,
                                          0, BlackPixel(dpy, scr), BlackPixel(dpy, scr));

            XStoreName(dpy, own_win,
                       interactive
                           ? "ESPHamClock — Live Layout & Setup (Closing keeps daemon running)"
                           : "ESPHamClock Screensaver Preview");
            XSetIconName(dpy, own_win, "HamClock");

            XClassHint ch;
            ch.res_name  = (char *)(interactive ? "hamclockViewer" : "hamclockPreview");
            ch.res_class = (char *)(interactive ? "HamClockViewer" : "HamClockPreview");
            XSetClassHint(dpy, own_win, &ch);

            XSizeHints *shints = XAllocSizeHints();
            if (shints) {
                shints->flags = PPosition | PSize | PMinSize;
                shints->min_width = 640;
                shints->min_height = 360;
                XSetWMNormalHints(dpy, own_win, shints);
                XFree(shints);
            }

            long mask = ExposureMask | StructureNotifyMask | KeyPressMask | KeyReleaseMask |
                        ButtonPressMask | ButtonReleaseMask | PointerMotionMask;
            XSelectInput(dpy, own_win, mask);
            XSetWMProtocols(dpy, own_win, &wm_del, 1);
            XMapRaised(dpy, own_win);
        }

        saver_wins = &own_win;
        num_wins = 1;
    }

    GC gc = XCreateGC(dpy, saver_wins[0], 0, NULL);
    XFontStruct *fn = XLoadQueryFont(dpy, "8x13bold");
    if (!fn) fn = XLoadQueryFont(dpy, "fixed");

    Pixmap src_pix = XCreatePixmap(dpy, saver_wins[0], CDE_HC_WIDTH, CDE_HC_HEIGHT, (unsigned)depth);
    char *stage_buf = (char *)malloc((size_t)CDE_HC_WIDTH * (size_t)CDE_HC_HEIGHT * 4U);
    XImage *src_img = NULL;
    if (stage_buf) {
        src_img = XCreateImage(dpy, vis, (unsigned)depth, ZPixmap, 0, stage_buf,
                               CDE_HC_WIDTH, CDE_HC_HEIGHT, 32, CDE_HC_WIDTH * 4);
    }

    int in_sock = -1;
    struct sockaddr_un in_addr;
    memset(&in_addr, 0, sizeof(in_addr));
    if (interactive) {
        in_sock = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        in_addr.sun_family = AF_UNIX;
        snprintf(in_addr.sun_path, sizeof(in_addr.sun_path),
                 "/dev/shm/cde_hamclock_input_%u.sock", (unsigned)getuid());
    }

    uint64_t last_seq = 0;
    int has_valid_frame = 0;
    time_t last_attach_try = 0;

    Pixmap backbuf = None;
    Picture dst_pic = None;
    int bw = 0, bh = 0;
    int cur_win_w = 1196, cur_win_h = 672;
    struct timespec start_mono = {0, 0};
    clock_gettime(CLOCK_MONOTONIC, &start_mono);
    int init_ptr_set = 0, init_px = 0, init_py = 0;

    while (g_running) {
        while (XPending(dpy)) {
            XEvent ev;
            XNextEvent(dpy, &ev);

            if (ev.type == ClientMessage && (Atom)ev.xclient.data.l[0] == wm_del) {
                g_running = 0;
                break;
            }
            if (ev.type == ConfigureNotify && own_win != None && ev.xconfigure.window == own_win) {
                cur_win_w = ev.xconfigure.width;
                cur_win_h = ev.xconfigure.height;
            }

            if (unlocked_saver) {
                struct timespec cur_mono = {0, 0};
                clock_gettime(CLOCK_MONOTONIC, &cur_mono);
                long elapsed_ms = (cur_mono.tv_sec - start_mono.tv_sec) * 1000L +
                                  (cur_mono.tv_nsec - start_mono.tv_nsec) / 1000000L;
                if ((ev.type == KeyPress || ev.type == ButtonPress) && elapsed_ms >= 200) {
                    g_running = 0;
                    break;
                } else if (ev.type == MotionNotify) {
                    if (!init_ptr_set) {
                        init_ptr_set = 1;
                        init_px = ev.xmotion.x_root;
                        init_py = ev.xmotion.y_root;
                    } else if (elapsed_ms >= 350) {
                        int dx = abs(ev.xmotion.x_root - init_px);
                        int dy = abs(ev.xmotion.y_root - init_py);
                        if (dx + dy >= 6) {
                            g_running = 0;
                            break;
                        }
                    }
                }
            } else if (interactive && cur_win_w > 10 && cur_win_h > 10) {
                if (ev.type == ButtonPress || ev.type == ButtonRelease) {
                    CdeHamClockInputMsg pkt;
                    memset(&pkt, 0, sizeof(pkt));
                    pkt.magic  = CDE_HC_IN_MAGIC;
                    pkt.type   = (ev.type == ButtonPress) ? CDE_HC_EV_BTN_DOWN : CDE_HC_EV_BTN_UP;
                    pkt.x      = (ev.xbutton.x * CDE_HC_WIDTH) / cur_win_w;
                    pkt.y      = (ev.xbutton.y * CDE_HC_HEIGHT) / cur_win_h;
                    int alt_mod = (ev.xbutton.state & (Mod1Mask | ControlMask)) != 0;
                    pkt.button = ((ev.xbutton.button == Button1 && alt_mod) ||
                                  ev.xbutton.button == Button2 ||
                                  ev.xbutton.button == Button3) ? 2 : 1;
                    send_input_pkt(in_sock, &in_addr, &pkt);
                } else if (ev.type == MotionNotify) {
                    CdeHamClockInputMsg pkt;
                    memset(&pkt, 0, sizeof(pkt));
                    pkt.magic = CDE_HC_IN_MAGIC;
                    pkt.type  = CDE_HC_EV_MOTION;
                    pkt.x     = (ev.xmotion.x * CDE_HC_WIDTH) / cur_win_w;
                    pkt.y     = (ev.xmotion.y * CDE_HC_HEIGHT) / cur_win_h;
                    send_input_pkt(in_sock, &in_addr, &pkt);
                } else if (ev.type == KeyPress) {
                    uint32_t ctrl = 0, shift = 0;
                    int k = encode_xkey(&ev.xkey, &ctrl, &shift);
                    if (k != 0) {
                        CdeHamClockInputMsg pkt;
                        memset(&pkt, 0, sizeof(pkt));
                        pkt.magic = CDE_HC_IN_MAGIC;
                        pkt.type  = CDE_HC_EV_KEY;
                        pkt.key   = k;
                        pkt.ctrl  = ctrl;
                        pkt.shift = shift;
                        send_input_pkt(in_sock, &in_addr, &pkt);
                    }
                }
            } else if (preview_win && !interactive &&
                       (ev.type == KeyPress || ev.type == ButtonPress)) {
                g_running = 0;
                break;
            }
        }
        if (!g_running) break;

        time_t now = time(NULL);
        if (!shm && now != last_attach_try) {
            last_attach_try = now;
            shm = attach_hamclock_shm();
        }

        if (shm && is_shm_live(shm) && src_img && src_pix != None) {
            uint64_t seq = __atomic_load_n(&shm->frame_seq, __ATOMIC_ACQUIRE);
            if (seq != 0 && seq != last_seq) {
                memcpy(stage_buf, shm->pixels, (size_t)CDE_HC_WIDTH * (size_t)CDE_HC_HEIGHT * 4U);
                XPutImage(dpy, src_pix, gc, src_img, 0, 0, 0, 0, CDE_HC_WIDTH, CDE_HC_HEIGHT);
                last_seq = seq;
                has_valid_frame = 1;
            }
        } else if (shm && !is_shm_live(shm) && now - last_attach_try >= 2) {
            last_attach_try = now;
            munmap((void *)shm, sizeof(CdeHamClockShm));
            shm = attach_hamclock_shm();
            if (!is_shm_live(shm)) {
                has_valid_frame = 0;
                ensure_hamclock_services_running(0);
            }
        }

        for (int i = 0; i < num_wins; i++) {
            XWindowAttributes wa;
            g_xerr = 0;
            if (!XGetWindowAttributes(dpy, saver_wins[i], &wa) || g_xerr ||
                wa.width < 16 || wa.height < 16) {
                continue;
            }
            cur_win_w = wa.width;
            cur_win_h = wa.height;
            render_scaled_hamclock(dpy, gc, fn, src_pix, has_valid_frame, CDE_HC_WIDTH, CDE_HC_HEIGHT,
                                   saver_wins[i], wa.width, wa.height,
                                   &backbuf, &dst_pic, &bw, &bh);
        }

        XFlush(dpy);
        struct timespec ts = {0, interactive ? 50000000L : 66000000L};
        nanosleep(&ts, NULL);
    }

    if (grabbed_input & 1) XUngrabPointer(dpy, CurrentTime);
    if (grabbed_input & 2) XUngrabKeyboard(dpy, CurrentTime);
    if (blank_cursor != None) XFreeCursor(dpy, blank_cursor);
    if (own_win != None) XDestroyWindow(dpy, own_win);
    if (in_sock >= 0) close(in_sock);
    if (shm) munmap((void *)shm, sizeof(CdeHamClockShm));
    if (src_img) XDestroyImage(src_img); /* also frees stage_buf */
    else if (stage_buf) free(stage_buf);
    if (src_pix != None) XFreePixmap(dpy, src_pix);
    if (dst_pic != None) XRenderFreePicture(dpy, dst_pic);
    if (backbuf != None) XFreePixmap(dpy, backbuf);
    XFreeGC(dpy, gc);
    XCloseDisplay(dpy);
    return 0;
}
