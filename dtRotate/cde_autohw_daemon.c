/*
 * cde-autohw-daemon: Background IIO Accelerometer Auto-Rotation & ALS Auto-Brightness
 * Designed for Panasonic Toughbook CF-C2 on CDE / Debian 13.
 *
 * - Polls ROHM HID ALS illuminance on a dedicated background pthread so slow USB HID
 *   reports never stall accelerometer orientation tracking or Motif GUIs.
 * - Publishes cached lux & telemetry to /tmp/cde-sensors-<uid>.cache.
 * - Smoothly drives cde-rotate-screen and cde-power-manager when enabled in
 *   ~/.config/cde-applets/autohw.conf.
 */

#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include "cde_iio_sensors.h"

static volatile sig_atomic_t g_running = 1;
static pthread_mutex_t g_lux_mtx = PTHREAD_MUTEX_INITIALIZER;
static double g_latest_lux = -1.0;

static void on_sig(int sig) {
    (void)sig;
    g_running = 0;
}

static int run_helper(char *const argv[]) {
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

static void *als_reader_thread(void *arg) {
    (void)arg;
    char als_dir[256] = "";
    if (cde_find_iio_dir("als", als_dir, sizeof(als_dir)) != 0) {
        return NULL;
    }

    char raw_path[384], scale_path[384], both_path[384];
    snprintf(raw_path, sizeof(raw_path), "%s/in_illuminance_raw", als_dir);
    snprintf(scale_path, sizeof(scale_path), "%s/in_illuminance_scale", als_dir);
    snprintf(both_path, sizeof(both_path), "%s/in_intensity_both_raw", als_dir);

    while (g_running) {
        double sc = cde_read_file_double_fast(scale_path, 1.0);
        double raw = cde_read_file_double_fast(raw_path, -1.0);
        if (raw < 0.0) {
            raw = cde_read_file_double_fast(both_path, -1.0);
        }
        if (raw >= 0.0) {
            pthread_mutex_lock(&g_lux_mtx);
            g_latest_lux = raw * sc;
            pthread_mutex_unlock(&g_lux_mtx);
        }
        struct timespec ts = {2, 0};
        nanosleep(&ts, NULL);
    }
    return NULL;
}

/* Map ambient lux to human-comfortable display brightness % */
static int lux_to_brightness_pct(double lux) {
    if (lux < 0.0) return -1;
    if (lux <= 3.0) return 20;
    if (lux >= 1200.0) return 100;
    /* Logarithmic curve between 3 lux (20%) and 1200 lux (100%) */
    double norm = (log10(lux + 1.0) - log10(4.0)) / (log10(1201.0) - log10(4.0));
    if (norm < 0.0) norm = 0.0;
    if (norm > 1.0) norm = 1.0;
    int pct = (int)lround(20.0 + norm * 80.0);
    if (pct < 15) pct = 15;
    if (pct > 100) pct = 100;
    return pct;
}

static int get_current_backlight_pct(void) {
    double max_b = cde_read_file_double_fast("/sys/class/backlight/intel_backlight/max_brightness", 892.0);
    double cur_b = cde_read_file_double_fast("/sys/class/backlight/intel_backlight/brightness", max_b);
    if (max_b <= 1.0) max_b = 100.0;
    return (int)lround((cur_b * 100.0) / max_b);
}

/* 0=normal, 1=left, 2=inverted, 3=right, -1=indeterminate (flat on table) */
static int classify_accel_orientation(double ax, double ay, int invert_lr) {
    double mag_xy = hypot(ax, ay);
    if (mag_xy < 4.5) {
        return -1; /* Device is nearly flat horizontally; keep current orientation */
    }
    if (fabs(ay) > fabs(ax) * 1.30) {
        return (ay < 0.0) ? 0 : 2; /* -Y = Normal Landscape, +Y = Inverted */
    }
    if (fabs(ax) > fabs(ay) * 1.30) {
        int r = (ax > 0.0) ? 1 : 3; /* +X = Left (CCW), -X = Right (CW) */
        if (invert_lr) r = (r == 1) ? 3 : 1;
        return r;
    }
    return -1;
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--daemon") == 0) {
            pid_t p = fork();
            if (p < 0) return 1;
            if (p > 0) return 0;
            setsid();
        }
    }

    char pidpath[128];
    snprintf(pidpath, sizeof(pidpath), "/tmp/cde-autohw-%u.pid", (unsigned)getuid());
    FILE *pf = fopen(pidpath, "r");
    if (pf) {
        int old_pid = 0;
        if (fscanf(pf, "%d", &old_pid) == 1 && old_pid > 1 && old_pid != (int)getpid()) {
            if (kill(old_pid, 0) == 0) {
                fclose(pf);
                return 0; /* Already running */
            }
        }
        fclose(pf);
    }
    pf = fopen(pidpath, "w");
    if (pf) {
        fprintf(pf, "%d\n", (int)getpid());
        fclose(pf);
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    pthread_t als_tid;
    int has_als_thread = (pthread_create(&als_tid, NULL, als_reader_thread, NULL) == 0);

    const char *home = getenv("HOME");
    if (!home) home = "/tmp";
    char rot_bin[512], pwr_bin[512];
    snprintf(rot_bin, sizeof(rot_bin), "%s/.local/bin/cde-rotate-screen", home);
    snprintf(pwr_bin, sizeof(pwr_bin), "%s/.local/bin/cde-power-manager", home);

    int applied_rot = -1;
    int candidate_rot = -1;
    int candidate_hits = 0;
    long last_bl_adjust_sec = 0;

    static const char *k_rot_flags[] = {"--normal", "--left", "--inverted", "--right"};

    while (g_running) {
        CdeAutoHwConfig cfg;
        cde_autohw_load(&cfg);

        CdeSensorSnapshot snap;
        cde_read_sensors_fast(&snap);

        pthread_mutex_lock(&g_lux_mtx);
        double lux = g_latest_lux;
        pthread_mutex_unlock(&g_lux_mtx);

        /* Update non-blocking sensor cache for GUIs */
        char cpath[128], ctmp[160];
        cde_sensor_cache_path(cpath, sizeof(cpath));
        snprintf(ctmp, sizeof(ctmp), "%s.tmp", cpath);
        FILE *cf = fopen(ctmp, "w");
        if (cf) {
            fprintf(cf, "lux=%.2f\nax=%.3f\nay=%.3f\naz=%.3f\nheading=%.1f\ntimestamp=%ld\n",
                    lux, snap.accel_x, snap.accel_y, snap.accel_z, snap.heading_deg, (long)time(NULL));
            fclose(cf);
            rename(ctmp, cpath);
        }

        /* 1. Auto-Rotation with 3-sample (~1.5s) debounce */
        if (cfg.auto_rotate) {
            int orient = classify_accel_orientation(snap.accel_x, snap.accel_y, cfg.invert_lr);
            if (orient >= 0) {
                if (orient == candidate_rot) {
                    candidate_hits++;
                } else {
                    candidate_rot = orient;
                    candidate_hits = 1;
                }
                if (candidate_hits >= 3 && orient != applied_rot) {
                    char *rargv[] = {rot_bin, (char *)k_rot_flags[orient], NULL};
                    if (run_helper(rargv) == 0) {
                        applied_rot = orient;
                    }
                }
            } else {
                candidate_hits = 0;
            }
        } else {
            applied_rot = -1;
            candidate_hits = 0;
        }

        /* 2. Ambient Light Auto-Brightness with hysteresis (paused while idle-dimmed) */
        char dim_flag[128];
        snprintf(dim_flag, sizeof(dim_flag), "/tmp/cde-idle-dimmed-%u.flag", (unsigned)getuid());
        long now_s = (long)time(NULL);
        if (cfg.auto_brightness && access(dim_flag, F_OK) != 0 && lux >= 0.0 && (now_s - last_bl_adjust_sec) >= 3) {
            int target_pct = lux_to_brightness_pct(lux);
            int cur_pct = get_current_backlight_pct();
            if (target_pct > 0 && abs(target_pct - cur_pct) >= 6) {
                /* Step smoothly partway toward target for gentle eye adaptation */
                int step = cur_pct + (target_pct - cur_pct) / 2;
                if (abs(target_pct - step) <= 4) step = target_pct;
                char pct_str[16];
                snprintf(pct_str, sizeof(pct_str), "%d", step);
                char *bargv[] = {pwr_bin, "--set-brightness", pct_str, NULL};
                run_helper(bargv);
                last_bl_adjust_sec = now_s;
            }
        }

        struct timespec ts = {0, 500000000L}; /* 500 ms */
        nanosleep(&ts, NULL);
    }

    if (has_als_thread) {
        pthread_cancel(als_tid);
        pthread_join(als_tid, NULL);
    }
    unlink(pidpath);
    return 0;
}
