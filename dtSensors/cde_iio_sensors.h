#ifndef CDE_IIO_SENSORS_H
#define CDE_IIO_SENSORS_H

#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    int auto_rotate;
    int auto_brightness;
    int invert_lr;
} CdeAutoHwConfig;

typedef struct {
    double accel_x;     /* m/s^2 */
    double accel_y;     /* m/s^2 */
    double accel_z;     /* m/s^2 */
    double pitch_deg;   /* degrees */
    double roll_deg;    /* degrees */
    double tilt_z_deg;  /* degrees */
    double heading_deg; /* 0..360 magnetic north */
    double magn_x;
    double magn_y;
    double magn_z;
    double gyro_x;      /* rad/s */
    double gyro_y;
    double gyro_z;
    double lux;         /* ambient illuminance */
    double cpu_temp_c;
    double pch_temp_c;
    double bat_watts;
    int    bat_pct;
    int    ac_online;
    long   timestamp;
} CdeSensorSnapshot;

static inline void cde_autohw_conf_path(char *buf, size_t sz) {
    const char *home = getenv("HOME");
    if (!home || !home[0]) home = "/tmp";
    char dir1[384], dir2[420];
    snprintf(dir1, sizeof(dir1), "%.300s/.config", home);
    mkdir(dir1, 0755);
    snprintf(dir2, sizeof(dir2), "%.300s/.config/cde-applets", home);
    mkdir(dir2, 0755);
    snprintf(buf, sz, "%.420s/autohw.conf", dir2);
}

static inline void cde_sensor_cache_path(char *buf, size_t sz) {
    snprintf(buf, sz, "/tmp/cde-sensors-%u.cache", (unsigned)getuid());
}

static inline void cde_autohw_load(CdeAutoHwConfig *cfg) {
    cfg->auto_rotate = 0;
    cfg->auto_brightness = 0;
    cfg->invert_lr = 0;

    char path[512];
    cde_autohw_conf_path(path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[128];
    while (fgets(line, sizeof(line), fp)) {
        int v = 0;
        if (sscanf(line, "auto_rotate=%d", &v) == 1) cfg->auto_rotate = v ? 1 : 0;
        else if (sscanf(line, "auto_brightness=%d", &v) == 1) cfg->auto_brightness = v ? 1 : 0;
        else if (sscanf(line, "invert_lr=%d", &v) == 1) cfg->invert_lr = v ? 1 : 0;
    }
    fclose(fp);
}

static inline int cde_autohw_save(const CdeAutoHwConfig *cfg) {
    char path[512], tmp[540];
    cde_autohw_conf_path(path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *fp = fopen(tmp, "w");
    if (!fp) return -1;
    fprintf(fp, "auto_rotate=%d\nauto_brightness=%d\ninvert_lr=%d\n",
            cfg->auto_rotate ? 1 : 0,
            cfg->auto_brightness ? 1 : 0,
            cfg->invert_lr ? 1 : 0);
    fclose(fp);
    return rename(tmp, path);
}

static inline void cde_ensure_autohw_daemon(void) {
    char pidpath[128];
    snprintf(pidpath, sizeof(pidpath), "/tmp/cde-autohw-%u.pid", (unsigned)getuid());
    FILE *fp = fopen(pidpath, "r");
    if (fp) {
        int pid = 0;
        if (fscanf(fp, "%d", &pid) == 1 && pid > 1 && kill(pid, 0) == 0) {
            fclose(fp);
            return;
        }
        fclose(fp);
    }
    const char *home = getenv("HOME");
    if (!home) return;
    char bin[512];
    snprintf(bin, sizeof(bin), "%s/.local/bin/cde-autohw-daemon", home);
    if (access(bin, X_OK) != 0) return;
    pid_t p = fork();
    if (p == 0) {
        setsid();
        execl(bin, bin, NULL);
        _exit(127);
    }
}

static inline int cde_read_file_str_fast(const char *path, char *buf, size_t sz) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        if (sz > 0) buf[0] = '\0';
        return -1;
    }
    if (!fgets(buf, (int)sz, fp)) {
        buf[0] = '\0';
        fclose(fp);
        return -1;
    }
    fclose(fp);
    char *nl = strchr(buf, '\n');
    if (nl) *nl = '\0';
    return 0;
}

static inline double cde_read_file_double_fast(const char *path, double fallback) {
    char buf[64];
    if (cde_read_file_str_fast(path, buf, sizeof(buf)) != 0) return fallback;
    char *end = NULL;
    double v = strtod(buf, &end);
    return (end && end != buf) ? v : fallback;
}

static inline int cde_find_iio_dir(const char *target_name, char *out_dir, size_t sz) {
    DIR *d = opendir("/sys/bus/iio/devices");
    if (!d) return -1;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strncmp(e->d_name, "iio:device", 10) != 0) continue;
        char npath[512], nbuf[64];
        snprintf(npath, sizeof(npath), "/sys/bus/iio/devices/%s/name", e->d_name);
        if (cde_read_file_str_fast(npath, nbuf, sizeof(nbuf)) == 0 &&
            strcmp(nbuf, target_name) == 0) {
            snprintf(out_dir, sz, "/sys/bus/iio/devices/%.128s", e->d_name);
            closedir(d);
            return 0;
        }
    }
    closedir(d);
    return -1;
}

static inline int cde_find_hwmon_dir(const char *target_name, char *out_dir, size_t sz) {
    DIR *d = opendir("/sys/class/hwmon");
    if (!d) return -1;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strncmp(e->d_name, "hwmon", 5) != 0) continue;
        char npath[512], nbuf[64];
        snprintf(npath, sizeof(npath), "/sys/class/hwmon/%s/name", e->d_name);
        if (cde_read_file_str_fast(npath, nbuf, sizeof(nbuf)) == 0 &&
            strcmp(nbuf, target_name) == 0) {
            snprintf(out_dir, sz, "/sys/class/hwmon/%.128s", e->d_name);
            closedir(d);
            return 0;
        }
    }
    closedir(d);
    return -1;
}

/* Read instantaneous non-blocking sensors + cached ALS lux */
static inline void cde_read_sensors_fast(CdeSensorSnapshot *snap) {
    if (getenv("CDE_SENSORS_DEMO")) {
        memset(snap, 0, sizeof(*snap));
        snap->accel_x = -1.28;
        snap->accel_y = -9.64;
        snap->accel_z = 0.72;
        snap->pitch_deg = 4.3;
        snap->roll_deg = -7.6;
        snap->tilt_z_deg = 8.7;
        snap->heading_deg = 42.0;
        snap->magn_x = 21.4;
        snap->magn_y = 19.3;
        snap->magn_z = -38.6;
        snap->gyro_x = 0.012;
        snap->gyro_y = -0.008;
        snap->gyro_z = 0.003;
        snap->lux = 348.0;
        snap->cpu_temp_c = 44.0;
        snap->pch_temp_c = 39.5;
        snap->bat_watts = 11.8;
        snap->bat_pct = 94;
        snap->ac_online = 1;
        snap->timestamp = (long)time(NULL);
        return;
    }

    memset(snap, 0, sizeof(*snap));
    snap->lux = -1.0;
    snap->cpu_temp_c = 40.0;
    snap->pch_temp_c = 38.0;
    snap->timestamp = (long)time(NULL);

    /* First check daemon cache for fresh ALS lux so we never block on USB HID */
    char cpath[128];
    cde_sensor_cache_path(cpath, sizeof(cpath));
    FILE *cf = fopen(cpath, "r");
    if (cf) {
        char line[128];
        while (fgets(line, sizeof(line), cf)) {
            double v = 0.0;
            if (sscanf(line, "lux=%lf", &v) == 1) snap->lux = v;
        }
        fclose(cf);
    }

    char dir[256], p[384];
    if (cde_find_iio_dir("accel_3d", dir, sizeof(dir)) == 0) {
        snprintf(p, sizeof(p), "%s/in_accel_scale", dir);
        double sc = cde_read_file_double_fast(p, 0.00980665);
        snprintf(p, sizeof(p), "%s/in_accel_x_raw", dir);
        snap->accel_x = cde_read_file_double_fast(p, 0.0) * sc;
        snprintf(p, sizeof(p), "%s/in_accel_y_raw", dir);
        snap->accel_y = cde_read_file_double_fast(p, -9.8) * sc;
        snprintf(p, sizeof(p), "%s/in_accel_z_raw", dir);
        snap->accel_z = cde_read_file_double_fast(p, 0.0) * sc;
    }

    if (cde_find_iio_dir("incli_3d", dir, sizeof(dir)) == 0) {
        snprintf(p, sizeof(p), "%s/in_incli_scale", dir);
        double sc_rad = cde_read_file_double_fast(p, 0.0001745329);
        double rad2deg = 180.0 / 3.14159265358979323846;
        snprintf(p, sizeof(p), "%s/in_incli_x_raw", dir);
        snap->pitch_deg = cde_read_file_double_fast(p, 0.0) * sc_rad * rad2deg;
        snprintf(p, sizeof(p), "%s/in_incli_y_raw", dir);
        snap->roll_deg = cde_read_file_double_fast(p, 0.0) * sc_rad * rad2deg;
        snprintf(p, sizeof(p), "%s/in_incli_z_raw", dir);
        snap->tilt_z_deg = cde_read_file_double_fast(p, 0.0) * sc_rad * rad2deg;
    } else {
        snap->roll_deg = atan2(snap->accel_x, -snap->accel_y) * (180.0 / 3.14159265358979323846);
        snap->pitch_deg = atan2(snap->accel_z, -snap->accel_y) * (180.0 / 3.14159265358979323846);
    }

    if (cde_find_iio_dir("magn_3d", dir, sizeof(dir)) == 0) {
        snprintf(p, sizeof(p), "%s/in_magn_scale", dir);
        double msc = cde_read_file_double_fast(p, 0.001);
        snprintf(p, sizeof(p), "%s/in_magn_x_raw", dir);
        snap->magn_x = cde_read_file_double_fast(p, 0.0) * msc;
        snprintf(p, sizeof(p), "%s/in_magn_y_raw", dir);
        snap->magn_y = cde_read_file_double_fast(p, 0.0) * msc;
        snprintf(p, sizeof(p), "%s/in_magn_z_raw", dir);
        snap->magn_z = cde_read_file_double_fast(p, 0.0) * msc;

        snprintf(p, sizeof(p), "%s/in_rot_from_north_magnetic_tilt_comp_raw", dir);
        double hdg = cde_read_file_double_fast(p, -1.0);
        if (hdg > 360.0) hdg /= 100.0; /* ROHM HID reports centi-degrees */
        if (hdg < 0.0 || hdg > 360.0) {
            hdg = atan2(snap->magn_y, snap->magn_x) * (180.0 / 3.14159265358979323846);
            if (hdg < 0.0) hdg += 360.0;
        }
        snap->heading_deg = fmod(hdg + 360.0, 360.0);
    }

    if (cde_find_iio_dir("gyro_3d", dir, sizeof(dir)) == 0) {
        snprintf(p, sizeof(p), "%s/in_anglvel_scale", dir);
        double gsc = cde_read_file_double_fast(p, 0.001745329);
        snprintf(p, sizeof(p), "%s/in_anglvel_x_raw", dir);
        snap->gyro_x = cde_read_file_double_fast(p, 0.0) * gsc;
        snprintf(p, sizeof(p), "%s/in_anglvel_y_raw", dir);
        snap->gyro_y = cde_read_file_double_fast(p, 0.0) * gsc;
        snprintf(p, sizeof(p), "%s/in_anglvel_z_raw", dir);
        snap->gyro_z = cde_read_file_double_fast(p, 0.0) * gsc;
    }

    if (cde_find_hwmon_dir("coretemp", dir, sizeof(dir)) == 0) {
        snprintf(p, sizeof(p), "%s/temp1_input", dir);
        snap->cpu_temp_c = cde_read_file_double_fast(p, 42000.0) / 1000.0;
    }
    if (cde_find_hwmon_dir("pch_haswell", dir, sizeof(dir)) == 0) {
        snprintf(p, sizeof(p), "%s/temp1_input", dir);
        snap->pch_temp_c = cde_read_file_double_fast(p, 39000.0) / 1000.0;
    }

    snap->ac_online = (int)cde_read_file_double_fast("/sys/class/power_supply/AC/online", 0.0);
    double e_now = cde_read_file_double_fast("/sys/class/power_supply/BAT1/energy_now", -1.0);
    double e_full = cde_read_file_double_fast("/sys/class/power_supply/BAT1/energy_full", -1.0);
    double p_now = cde_read_file_double_fast("/sys/class/power_supply/BAT1/power_now", 0.0);
    if (e_now >= 0.0 && e_full > 0.0) {
        snap->bat_pct = (int)lround((e_now * 100.0) / e_full);
        if (snap->bat_pct < 0) snap->bat_pct = 0;
        if (snap->bat_pct > 100) snap->bat_pct = 100;
    }
    snap->bat_watts = p_now / 1e6;
}

#endif /* CDE_IIO_SENSORS_H */
