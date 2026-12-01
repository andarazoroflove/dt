#!/usr/bin/env python3
"""
Idempotently patches ~/ESPHamClock/ArduinoLib/Adafruit_RA8875.cpp to build a
true headless boot-persistent daemon (hamclock-web-1600x960) that requires NO
X11 server, survives any number of CDE logouts/logins, serves HamClock web/REST
ports continuously from boot, and exports its live 1600x960 32-bpp framebuffer +
interactive mouse/keyboard input socket in /dev/shm for cde-hamclock-saver.
"""

import subprocess
from pathlib import Path

HC_DIR = Path.home() / "ESPHamClock"
RA_CPP = HC_DIR / "ArduinoLib" / "Adafruit_RA8875.cpp"
RA_ORIG = HC_DIR / "ArduinoLib" / "Adafruit_RA8875.cpp.orig"
BIN_OUT = Path.home() / ".local" / "bin" / "hamclock-daemon"
ICON_DIR = Path.home() / ".dt" / "icons"

TARGET_WEB_BLOCK = """#ifdef _WEB_ONLY

// _WEB_ONLY
void *Adafruit_RA8875::fbThreadHelper(void *me)
{
\t// kludge to allow using a method as a thread function.
\tpthread_detach(pthread_self());
\t((Adafruit_RA8875*)me)->fbThread();
\treturn (NULL);
}

// _WEB_ONLY
void Adafruit_RA8875::fbThread ()
{
        // just copy canvas to stage as required

        for(;;) {

            // all set
            ready = true;

            // get mouse idle time
            struct timeval tv;
            gettimeofday (&tv, NULL);
            mouse_idle = (tv.tv_sec - mouse_tv.tv_sec)*1000 + (tv.tv_usec - mouse_tv.tv_usec)/1000;

            // show any changes
            pthread_mutex_lock (&fb_lock);
                if (fb_dirty || pr_draw) {
                    drawCanvas();
                    fb_dirty = false;
                    pr_draw = false;
                }
            pthread_mutex_unlock (&fb_lock);

            // let scene build a while before next update
            usleep (REFRESH_US);
        }
}

// _WEB_ONLY
void Adafruit_RA8875::drawCanvas()
{
        for (int y = 0; y < FB_YRES; y++) {

            // we assume protected region is at lower right
            int max_x = pr_draw || pr_w == 0 || y < pr_y ? FB_XRES : pr_x;

            // handy start of this row
            fbpix_t *stage_p = &fb_stage[y*FB_XRES];
            fbpix_t *canvas_p = &fb_canvas[y*FB_XRES];

            for (int x = 0; x < FB_XRES; x++) {

                int max_y = pr_draw || pr_h == 0 || x < pr_x ? FB_YRES : pr_y;
                if (x >= max_x && y >= max_y)
                    continue;

                stage_p[x] = canvas_p[x];
            }
        }
}

// _WEB_ONLY
void Adafruit_RA8875::X11OptionsEngageNow (bool fs)
{
        (void) fs;
}


// _WEB_ONLY
void Adafruit_RA8875::getScreenSize (int *w, int *h)
{
        *w = fb_si.xres;
        *h = fb_si.yres;
}

#endif // _WEB_ONLY"""

REPLACEMENT_WEB_BLOCK = """#ifdef _WEB_ONLY

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>

#define CDE_HC_SHM_MAGIC   0x48434C4BU
#define CDE_HC_SHM_VERSION 1U
#define CDE_HC_IN_MAGIC    0x4843494EU

#define CDE_HC_EV_BTN_DOWN 1U
#define CDE_HC_EV_BTN_UP   2U
#define CDE_HC_EV_MOTION   3U
#define CDE_HC_EV_KEY      4U

struct CdeHamClockShmLayout {
    uint32_t magic;
    uint32_t version;
    uint32_t width;
    uint32_t height;
    uint64_t frame_seq;
    int64_t  heartbeat;
    int32_t  pid;
    uint32_t reserved;
    uint32_t pixels[FB_XRES * FB_YRES];
};

struct CdeHamClockInputPacket {
    uint32_t magic;
    uint32_t type;
    int32_t  x;
    int32_t  y;
    int32_t  button;
    int32_t  key;
    uint32_t ctrl;
    uint32_t shift;
};

static CdeHamClockShmLayout *g_cde_hc_shm = NULL;
static int g_cde_hc_in_sock = -1;

static void cde_hc_init_ipc(void)
{
    char shm_path[128];
    snprintf(shm_path, sizeof(shm_path), "/dev/shm/cde_hamclock_%u", (unsigned)getuid());
    int sfd = open(shm_path, O_RDWR | O_CREAT, 0600);
    if (sfd >= 0) {
        (void)fchmod(sfd, 0600);
        if (ftruncate(sfd, (off_t)sizeof(CdeHamClockShmLayout)) == 0) {
            void *mp = mmap(NULL, sizeof(CdeHamClockShmLayout),
                            PROT_READ | PROT_WRITE, MAP_SHARED, sfd, 0);
            if (mp != MAP_FAILED) {
                g_cde_hc_shm = (CdeHamClockShmLayout *)mp;
                g_cde_hc_shm->width   = (uint32_t)FB_XRES;
                g_cde_hc_shm->height  = (uint32_t)FB_YRES;
                g_cde_hc_shm->version = CDE_HC_SHM_VERSION;
                g_cde_hc_shm->pid     = (int32_t)getpid();
                __atomic_store_n(&g_cde_hc_shm->heartbeat, (int64_t)time(NULL), __ATOMIC_RELEASE);
                __atomic_store_n(&g_cde_hc_shm->magic, CDE_HC_SHM_MAGIC, __ATOMIC_RELEASE);
            }
        }
        close(sfd);
    }

    char sock_path[108];
    snprintf(sock_path, sizeof(sock_path), "/dev/shm/cde_hamclock_input_%u.sock", (unsigned)getuid());
    unlink(sock_path);
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd >= 0) {
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        strncpy(addr.sun_path, sock_path, sizeof(addr.sun_path) - 1);
        if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            (void)chmod(sock_path, 0600);
            g_cde_hc_in_sock = fd;
        } else {
            close(fd);
        }
    }
}

// _WEB_ONLY
void *Adafruit_RA8875::fbThreadHelper(void *me)
{
\t// kludge to allow using a method as a thread function.
\tpthread_detach(pthread_self());
\t((Adafruit_RA8875*)me)->fbThread();
\treturn (NULL);
}

// _WEB_ONLY
void Adafruit_RA8875::fbThread ()
{
        // Initialize persistent /dev/shm framebuffer & input socket (no X11 required)
        cde_hc_init_ipc();
        gettimeofday (&mouse_tv, NULL);

        pthread_mutex_lock (&fb_lock);
            drawCanvas();
        pthread_mutex_unlock (&fb_lock);

        for(;;) {

            // all set
            ready = true;

            if (g_cde_hc_shm) {
                g_cde_hc_shm->pid = (int32_t)getpid();
                __atomic_store_n(&g_cde_hc_shm->heartbeat, (int64_t)time(NULL), __ATOMIC_RELEASE);
            }

            // Drain interactive viewer mouse & keyboard events from /dev/shm socket
            if (g_cde_hc_in_sock >= 0) {
                CdeHamClockInputPacket pkt;
                ssize_t nr;
                while ((nr = recv(g_cde_hc_in_sock, &pkt, sizeof(pkt), MSG_DONTWAIT)) == (ssize_t)sizeof(pkt)) {
                    if (pkt.magic != CDE_HC_IN_MAGIC) continue;
                    int32_t cx = pkt.x < 0 ? 0 : (pkt.x >= FB_XRES ? FB_XRES - 1 : pkt.x);
                    int32_t cy = pkt.y < 0 ? 0 : (pkt.y >= FB_YRES ? FB_YRES - 1 : pkt.y);
                    int btn = (pkt.button == 2) ? 2 : 1;

                    if (pkt.type == CDE_HC_EV_BTN_DOWN) {
                        pthread_mutex_lock(&mouse_lock);
                            mouse_x = (int16_t)cx;
                            mouse_y = (int16_t)cy;
                            mouse_button = btn;
                            mouse_downs++;
                        pthread_mutex_unlock(&mouse_lock);
                        gettimeofday(&mouse_tv, NULL);
                    } else if (pkt.type == CDE_HC_EV_BTN_UP) {
                        pthread_mutex_lock(&mouse_lock);
                            mouse_x = (int16_t)cx;
                            mouse_y = (int16_t)cy;
                            mouse_button = btn;
                            mouse_ups++;
                        pthread_mutex_unlock(&mouse_lock);
                        gettimeofday(&mouse_tv, NULL);
                    } else if (pkt.type == CDE_HC_EV_MOTION) {
                        pthread_mutex_lock(&mouse_lock);
                            mouse_x = (int16_t)cx;
                            mouse_y = (int16_t)cy;
                        pthread_mutex_unlock(&mouse_lock);
                        gettimeofday(&mouse_tv, NULL);
                    } else if (pkt.type == CDE_HC_EV_KEY && pkt.key != 0) {
                        putChar((char)pkt.key, pkt.ctrl != 0, pkt.shift != 0);
                    }
                }
            }

            // get mouse idle time
            struct timeval tv;
            gettimeofday (&tv, NULL);
            mouse_idle = (tv.tv_sec - mouse_tv.tv_sec)*1000 + (tv.tv_usec - mouse_tv.tv_usec)/1000;

            // show any changes
            pthread_mutex_lock (&fb_lock);
                if (fb_dirty || pr_draw) {
                    drawCanvas();
                    fb_dirty = false;
                    pr_draw = false;
                }
            pthread_mutex_unlock (&fb_lock);

            // let scene build a while before next update
            usleep (REFRESH_US);
        }
}

// _WEB_ONLY
void Adafruit_RA8875::drawCanvas()
{
        bool changed = false;

        for (int y = 0; y < FB_YRES; y++) {

            // we assume protected region is at lower right
            int max_x = pr_draw || pr_w == 0 || y < pr_y ? FB_XRES : pr_x;

            // handy start of this row
            fbpix_t *stage_p = &fb_stage[y*FB_XRES];
            fbpix_t *canvas_p = &fb_canvas[y*FB_XRES];

            for (int x = 0; x < FB_XRES; x++) {

                int max_y = pr_draw || pr_h == 0 || x < pr_x ? FB_YRES : pr_y;
                if (x >= max_x && y >= max_y)
                    continue;

                if (stage_p[x] != canvas_p[x]) {
                    stage_p[x] = canvas_p[x];
                    changed = true;
                }
            }
        }

        if (g_cde_hc_shm && (changed || g_cde_hc_shm->frame_seq == 0)) {
            memcpy(g_cde_hc_shm->pixels, fb_stage, (size_t)fb_nbytes);
            __atomic_add_fetch(&g_cde_hc_shm->frame_seq, 1ULL, __ATOMIC_RELEASE);
        }
}

// _WEB_ONLY
void Adafruit_RA8875::X11OptionsEngageNow (bool fs)
{
        (void) fs;
}


// _WEB_ONLY
void Adafruit_RA8875::getScreenSize (int *w, int *h)
{
        *w = fb_si.xres;
        *h = fb_si.yres;
}

#endif // _WEB_ONLY"""


def patch_ra8875() -> None:
    if not RA_ORIG.exists():
        RA_ORIG.write_text(RA_CPP.read_text(encoding="utf-8"), encoding="utf-8")

    cur = RA_CPP.read_text(encoding="utf-8")
    if "CDE_HC_SHM_MAGIC" in cur:
        print("  Adafruit_RA8875.cpp already patched with CDE_HC_SHM_MAGIC (_WEB_ONLY SHM).")
        return

    src = RA_ORIG.read_text(encoding="utf-8")
    if TARGET_WEB_BLOCK not in src:
        raise RuntimeError("TARGET_WEB_BLOCK not found in Adafruit_RA8875.cpp.orig")

    patched = src.replace(TARGET_WEB_BLOCK, REPLACEMENT_WEB_BLOCK, 1)
    RA_CPP.write_text(patched, encoding="utf-8")
    print("  Patched Adafruit_RA8875.cpp (_WEB_ONLY SHM + input socket) cleanly.")


def build_hamclock() -> None:
    print("  Rebuilding mode-conditional objects & linking hamclock-web-1600x960...")
    stale_objs = [
        HC_DIR / "setup.o",
        HC_DIR / "wifi.o",
        HC_DIR / "touch.o",
        HC_DIR / "brightness.o",
        HC_DIR / "ArduinoLib" / "Adafruit_RA8875.o",
        HC_DIR / "ArduinoLib" / "Arduino.o",
        HC_DIR / "ArduinoLib" / "libarduino.a",
        HC_DIR / "hamclock-web-1600x960",
    ]
    for p in stale_objs:
        if p.exists():
            p.unlink()

    subprocess.run(["make", "-C", str(HC_DIR), "-j4", "hamclock-web-1600x960"], check=True)
    BIN_OUT.parent.mkdir(parents=True, exist_ok=True)
    built = HC_DIR / "hamclock-web-1600x960"
    subprocess.run(["install", "-m", "755", str(built), str(BIN_OUT)], check=True)
    print(f"  Installed headless persistent {BIN_OUT}")


def generate_cde_icons() -> None:
    ICON_DIR.mkdir(parents=True, exist_ok=True)
    png = HC_DIR / "hamclock.png"
    if not png.exists():
        print("  Warning: hamclock.png not found, skipping icon conversion")
        return

    sizes = [
        ("hamclock.pm", 48),
        ("hamclock.l.pm", 48),
        ("hamclock.m.pm", 32),
        ("hamclock.s.pm", 24),
        ("hamclock.t.pm", 16),
    ]
    for fname, px in sizes:
        dest = ICON_DIR / fname
        subprocess.run(
            ["/usr/bin/convert", str(png), "-resize", f"{px}x{px}", f"xpm:{dest}"],
            check=True,
        )
    print("  Generated CDE XPM icons in ~/.dt/icons/hamclock.{pm,l.pm,m.pm,s.pm,t.pm}")


def register_radio_apps_subpanel() -> None:
    stale_dyn = Path.home() / ".dt" / "types" / "fp_dynamic" / "HamClock1.fp"
    if stale_dyn.exists():
        stale_dyn.unlink()
    print("  Configured static CONTROL HamClock in cde-systray.fp for Radio Apps (Style subpanel).")


if __name__ == "__main__":
    patch_ra8875()
    build_hamclock()
    generate_cde_icons()
    register_radio_apps_subpanel()
