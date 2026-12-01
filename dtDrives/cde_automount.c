/*
 * cde-automount: Event-Driven USB & SD/MMC Removable Media Automounter for CDE
 *
 * - Listens to kernel block uevents via AF_NETLINK (NETLINK_KOBJECT_UEVENT) with
 *   zero idle CPU polling.
 * - Mounts newly inserted USB sticks, external USB drives, and SD/MMC cards
 *   via `udisksctl mount --no-user-interaction` under /media/$USER/<label>.
 * - Tracks per-device kernel diskseq so manually unmounting a drive in
 *   `cde-drives` or `udisksctl unmount` never triggers a spurious re-mount.
 * - Sends native dark OSF/Motif desktop notifications via org.freedesktop.Notifications.
 * - Respects ~/.config/cde-applets/automount.conf (`automount=1` by default).
 */

#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/netlink.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_SEEN    128
#define MAX_PENDING  32

typedef struct {
    char               name[64];
    unsigned long long diskseq;
    int                used;
} SeenDev;

typedef struct {
    char               name[64];
    long long          next_ms;
    int                tries_left;
    int                used;
} PendingDev;

static volatile sig_atomic_t g_running = 1;
static SeenDev    g_seen[MAX_SEEN];
static PendingDev g_pending[MAX_PENDING];

static void on_sig(int sig) {
    (void)sig;
    g_running = 0;
}

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
}

static int is_ignored_prefix(const char *name) {
    return (strncmp(name, "loop", 4) == 0 ||
            strncmp(name, "ram", 3) == 0 ||
            strncmp(name, "zram", 4) == 0 ||
            strncmp(name, "dm-", 3) == 0 ||
            strncmp(name, "md", 2) == 0);
}

static int is_automount_enabled(void) {
    const char *home = getenv("HOME");
    if (!home || !home[0]) home = "/tmp";
    char path[512];
    snprintf(path, sizeof(path), "%s/.config/cde-applets/automount.conf", home);
    FILE *fp = fopen(path, "r");
    if (!fp) return 1; /* Enabled by default */
    int enabled = 1;
    char line[128];
    while (fgets(line, sizeof(line), fp)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = line;
        char *v = eq + 1;
        while (*k && isspace((unsigned char)*k)) k++;
        while (*v && isspace((unsigned char)*v)) v++;
        if (strncmp(k, "automount", 9) == 0) {
            enabled = (atoi(v) != 0);
        }
    }
    fclose(fp);
    return enabled;
}

static unsigned long long read_ull_file(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    unsigned long long val = 0;
    if (fscanf(fp, "%llu", &val) != 1) val = 0;
    fclose(fp);
    return val;
}

static unsigned long long get_sysfs_diskseq(const char *name) {
    char sys_p[256], rp[PATH_MAX];
    snprintf(sys_p, sizeof(sys_p), "/sys/class/block/%s/diskseq", name);
    unsigned long long seq = read_ull_file(sys_p);
    if (seq > 0) return seq;

    snprintf(sys_p, sizeof(sys_p), "/sys/class/block/%s", name);
    if (realpath(sys_p, rp)) {
        char *slash = strrchr(rp, '/');
        if (slash) {
            *slash = '\0';
            char parent_seq[PATH_MAX + 32];
            snprintf(parent_seq, sizeof(parent_seq), "%s/diskseq", rp);
            seq = read_ull_file(parent_seq);
        }
    }
    return seq;
}

static int has_child_partitions(const char *name) {
    char sys_p[256];
    snprintf(sys_p, sizeof(sys_p), "/sys/class/block/%s", name);
    DIR *d = opendir(sys_p);
    if (!d) return 0;
    size_t nlen = strlen(name);
    struct dirent *de;
    int found = 0;
    while ((de = readdir(d)) != NULL) {
        if (strncmp(de->d_name, name, nlen) == 0 && de->d_name[nlen] != '\0') {
            found = 1;
            break;
        }
    }
    closedir(d);
    return found;
}

static int is_removable_or_hotplug_sysfs(const char *name) {
    if (is_ignored_prefix(name)) return 0;
    char sys_p[256], rp[PATH_MAX];
    snprintf(sys_p, sizeof(sys_p), "/sys/class/block/%s", name);
    if (!realpath(sys_p, rp)) return 0;

    if (strstr(rp, "/usb") != NULL || strstr(rp, "/mmc") != NULL) {
        return 1;
    }

    char rem_p[PATH_MAX + 32];
    snprintf(rem_p, sizeof(rem_p), "%s/removable", rp);
    if (read_ull_file(rem_p) == 1) return 1;

    char *slash = strrchr(rp, '/');
    if (slash) {
        *slash = '\0';
        snprintf(rem_p, sizeof(rem_p), "%s/removable", rp);
        if (read_ull_file(rem_p) == 1) return 1;
    }
    return 0;
}

static int seen_find(const char *name) {
    for (int i = 0; i < MAX_SEEN; i++) {
        if (g_seen[i].used && strcmp(g_seen[i].name, name) == 0) return i;
    }
    return -1;
}

static void seen_set(const char *name, unsigned long long seq) {
    int idx = seen_find(name);
    if (idx >= 0) {
        if (seq > 0) g_seen[idx].diskseq = seq;
        return;
    }
    for (int i = 0; i < MAX_SEEN; i++) {
        if (!g_seen[i].used) {
            snprintf(g_seen[i].name, sizeof(g_seen[i].name), "%s", name);
            g_seen[i].diskseq = seq;
            g_seen[i].used = 1;
            return;
        }
    }
}

static void seen_remove(const char *name) {
    int idx = seen_find(name);
    if (idx >= 0) g_seen[idx].used = 0;
}

static void pending_remove(const char *name) {
    for (int i = 0; i < MAX_PENDING; i++) {
        if (g_pending[i].used && strcmp(g_pending[i].name, name) == 0) {
            g_pending[i].used = 0;
        }
    }
}

static void pending_schedule(const char *name, int delay_ms, int tries) {
    if (is_ignored_prefix(name)) return;
    for (int i = 0; i < MAX_PENDING; i++) {
        if (g_pending[i].used && strcmp(g_pending[i].name, name) == 0) {
            if (tries > g_pending[i].tries_left) g_pending[i].tries_left = tries;
            return;
        }
    }
    for (int i = 0; i < MAX_PENDING; i++) {
        if (!g_pending[i].used) {
            snprintf(g_pending[i].name, sizeof(g_pending[i].name), "%s", name);
            g_pending[i].next_ms = now_ms() + delay_ms;
            g_pending[i].tries_left = tries;
            g_pending[i].used = 1;
            return;
        }
    }
}

static int read_cmd_out(char *const argv[], char *buf, size_t bufsz) {
    int pfd[2];
    if (bufsz == 0) return -1;
    buf[0] = '\0';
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

static void send_toast(const char *title, const char *body) {
    pid_t p = fork();
    if (p == 0) {
        const char *dbus_addr = getenv("DBUS_SESSION_BUS_ADDRESS");
        char bus_buf[160];
        if (!dbus_addr || !dbus_addr[0]) {
            snprintf(bus_buf, sizeof(bus_buf), "unix:path=/run/user/%u/bus", (unsigned)getuid());
            setenv("DBUS_SESSION_BUS_ADDRESS", bus_buf, 1);
        }
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        char *argv[] = {
            "/usr/bin/gdbus", "call", "--session",
            "--dest", "org.freedesktop.Notifications",
            "--object-path", "/org/freedesktop/Notifications",
            "--method", "org.freedesktop.Notifications.Notify",
            "CDE Drives", "0", "", (char *)title, (char *)body,
            "[]", "{}", "5000", NULL
        };
        execvp(argv[0], argv);
        _exit(127);
    } else if (p > 0) {
        int st = 0;
        waitpid(p, &st, 0);
    }
}

static void parse_udisks_field(const char *text, const char *key, char *out, size_t outsz) {
    out[0] = '\0';
    const char *p = text;
    size_t klen = strlen(key);
    while ((p = strstr(p, key)) != NULL) {
        if (p == text || p[-1] == '\n' || isspace((unsigned char)p[-1])) {
            const char *v = p + klen;
            while (*v == ' ' || *v == '\t') v++;
            size_t i = 0;
            while (v[i] && v[i] != '\n' && v[i] != '\r' && i + 1 < outsz) {
                out[i] = v[i];
                i++;
            }
            while (i > 0 && isspace((unsigned char)out[i - 1])) i--;
            out[i] = '\0';
            return;
        }
        p += klen;
    }
}

static int try_mount_device(const char *name, int *out_retry) {
    *out_retry = 0;
    if (is_ignored_prefix(name)) return 0;

    char devpath[128];
    snprintf(devpath, sizeof(devpath), "/dev/%s", name);
    if (access(devpath, F_OK) != 0) return 0;
    if (has_child_partitions(name)) return 0;
    if (!is_removable_or_hotplug_sysfs(name)) return 0;
    if (!is_automount_enabled()) return 0;

    char info[16384];
    char *iargv[] = {"/usr/bin/udisksctl", "info", "-b", devpath, NULL};
    if (read_cmd_out(iargv, info, sizeof(info)) != 0 ||
        strstr(info, "org.freedesktop.UDisks2.Block:") == NULL) {
        *out_retry = 1;
        return 0;
    }

    int has_fs_iface = (strstr(info, "org.freedesktop.UDisks2.Filesystem:") != NULL);
    char id_usage[64], id_label[128], id_type[64];
    char hint_auto[32], hint_ignore[32], hint_system[32], mount_pts[512];

    parse_udisks_field(info, "IdUsage:", id_usage, sizeof(id_usage));
    parse_udisks_field(info, "IdLabel:", id_label, sizeof(id_label));
    parse_udisks_field(info, "IdType:", id_type, sizeof(id_type));
    parse_udisks_field(info, "HintAuto:", hint_auto, sizeof(hint_auto));
    parse_udisks_field(info, "HintIgnore:", hint_ignore, sizeof(hint_ignore));
    parse_udisks_field(info, "HintSystem:", hint_system, sizeof(hint_system));
    parse_udisks_field(info, "MountPoints:", mount_pts, sizeof(mount_pts));

    if (!has_fs_iface) {
        if (id_usage[0] == '\0' || strcmp(id_usage, "filesystem") == 0) {
            *out_retry = 1;
        }
        return 0;
    }

    if (strcmp(hint_ignore, "true") == 0 || strcmp(hint_system, "true") == 0) return 0;
    if (strcmp(id_usage, "filesystem") != 0) return 0;
    if (mount_pts[0] != '\0') return 0; /* Already mounted */

    /* Require either HintAuto=true or USB/MMC bus attachment */
    if (strcmp(hint_auto, "true") != 0 && !is_removable_or_hotplug_sysfs(name)) {
        return 0;
    }

    char mout[2048];
    char *margv[] = {"/usr/bin/udisksctl", "mount", "--no-user-interaction", "-b", devpath, NULL};
    int rc = read_cmd_out(margv, mout, sizeof(mout));
    if (rc != 0) {
        if (strstr(mout, "AlreadyMounted") != NULL) return 0;
        *out_retry = 1;
        return 0;
    }

    char mp[512] = "";
    const char *at = strstr(mout, " at ");
    if (at) {
        at += 4;
        size_t i = 0;
        while (at[i] && at[i] != '\n' && at[i] != '\r' && i + 1 < sizeof(mp)) {
            mp[i] = at[i];
            i++;
        }
        mp[i] = '\0';
        /* Strip trailing period only if directory without period exists */
        size_t len = strlen(mp);
        if (len > 1 && mp[len - 1] == '.') {
            struct stat st;
            if (stat(mp, &st) != 0) {
                mp[len - 1] = '\0';
            }
        }
    }

    char body[768];
    const char *disp_lbl = id_label[0] ? id_label : name;
    if (mp[0]) {
        snprintf(body, sizeof(body), "%s (%s, %s)\nMounted at %s",
                 disp_lbl, id_type[0] ? id_type : "vol", devpath, mp);
    } else {
        snprintf(body, sizeof(body), "%s (%s) mounted.", disp_lbl, devpath);
    }
    send_toast("Removable Media Mounted", body);
    return 1;
}

static void initial_scan(int immediate) {
    DIR *d = opendir("/sys/class/block");
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        if (is_ignored_prefix(de->d_name)) continue;
        unsigned long long seq = get_sysfs_diskseq(de->d_name);
        seen_set(de->d_name, seq);
        if (immediate) {
            int retry = 0;
            try_mount_device(de->d_name, &retry);
        } else {
            pending_schedule(de->d_name, 0, 4);
        }
    }
    closedir(d);
}

static void handle_uevent_packet(const char *buf, ssize_t len) {
    char action[32] = "";
    char subsys[32] = "";
    char devname[128] = "";
    char media_chg[16] = "";
    unsigned long long diskseq = 0;

    ssize_t pos = 0;
    while (pos < len) {
        const char *s = buf + pos;
        size_t slen = strnlen(s, (size_t)(len - pos));
        if (strncmp(s, "ACTION=", 7) == 0) {
            snprintf(action, sizeof(action), "%s", s + 7);
        } else if (strncmp(s, "SUBSYSTEM=", 10) == 0) {
            snprintf(subsys, sizeof(subsys), "%s", s + 10);
        } else if (strncmp(s, "DEVNAME=", 8) == 0) {
            snprintf(devname, sizeof(devname), "%s", s + 8);
        } else if (strncmp(s, "DISK_MEDIA_CHANGE=", 18) == 0) {
            snprintf(media_chg, sizeof(media_chg), "%s", s + 18);
        } else if (strncmp(s, "DISKSEQ=", 8) == 0) {
            diskseq = strtoull(s + 8, NULL, 10);
        }
        pos += (ssize_t)slen + 1;
    }

    if (strcmp(subsys, "block") != 0 || devname[0] == '\0') return;
    const char *base = strrchr(devname, '/');
    base = base ? (base + 1) : devname;
    if (!base[0] || is_ignored_prefix(base)) return;

    if (strcmp(action, "remove") == 0) {
        seen_remove(base);
        pending_remove(base);
        return;
    }

    if (diskseq == 0) diskseq = get_sysfs_diskseq(base);

    if (strcmp(action, "add") == 0) {
        seen_set(base, diskseq);
        pending_schedule(base, 250, 14);
    } else if (strcmp(action, "change") == 0) {
        int idx = seen_find(base);
        int is_new_media = (strcmp(media_chg, "1") == 0);
        if (idx < 0) {
            is_new_media = 1;
        } else if (diskseq > 0 && g_seen[idx].diskseq != diskseq) {
            is_new_media = 1;
        }
        seen_set(base, diskseq);
        if (is_new_media) {
            pending_schedule(base, 250, 14);
        }
    }
}

static int step_pending_queue(void) {
    long long t = now_ms();
    long long earliest = -1;

    for (int i = 0; i < MAX_PENDING; i++) {
        if (!g_pending[i].used) continue;
        if (t >= g_pending[i].next_ms) {
            int retry = 0;
            try_mount_device(g_pending[i].name, &retry);
            g_pending[i].tries_left--;
            if (retry && g_pending[i].tries_left > 0) {
                g_pending[i].next_ms = now_ms() + 300;
            } else {
                g_pending[i].used = 0;
                continue;
            }
        }
        if (g_pending[i].used) {
            if (earliest < 0 || g_pending[i].next_ms < earliest) {
                earliest = g_pending[i].next_ms;
            }
        }
    }

    if (earliest < 0) return -1;
    long long diff = earliest - now_ms();
    if (diff < 10) diff = 10;
    if (diff > 5000) diff = 5000;
    return (int)diff;
}

int main(int argc, char **argv) {
    int daemonize = 0;
    int once_only = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--daemon") == 0) daemonize = 1;
        else if (strcmp(argv[i], "--once") == 0) once_only = 1;
    }

    if (once_only) {
        initial_scan(1);
        return 0;
    }

    if (daemonize) {
        pid_t p = fork();
        if (p < 0) return 1;
        if (p > 0) return 0;
        setsid();
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) {
            dup2(dn, STDIN_FILENO);
            dup2(dn, STDOUT_FILENO);
            dup2(dn, STDERR_FILENO);
            if (dn > 2) close(dn);
        }
    }

    char lockpath[128];
    snprintf(lockpath, sizeof(lockpath), "/tmp/cde-automount-%u.lock", (unsigned)getuid());
    int lockfd = open(lockpath, O_CREAT | O_RDWR, 0600);
    if (lockfd < 0) return 1;
    if (flock(lockfd, LOCK_EX | LOCK_NB) != 0) {
        close(lockfd);
        return 0; /* Another instance is already active */
    }
    char pidbuf[32];
    int plen = snprintf(pidbuf, sizeof(pidbuf), "%d\n", (int)getpid());
    if (ftruncate(lockfd, 0) == 0 && plen > 0) {
        ssize_t wr = write(lockfd, pidbuf, (size_t)plen);
        (void)wr;
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    int nl_fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
    if (nl_fd < 0) {
        close(lockfd);
        return 1;
    }

    int rcvbuf = 2 * 1024 * 1024;
    setsockopt(nl_fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    struct sockaddr_nl addr;
    memset(&addr, 0, sizeof(addr));
    addr.nl_family = AF_NETLINK;
    addr.nl_pid = 0;
    addr.nl_groups = 1; /* Kernel multicast uevents */

    if (bind(nl_fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(nl_fd);
        close(lockfd);
        return 1;
    }

    initial_scan(0);

    while (g_running) {
        int timeout_ms = step_pending_queue();
        struct pollfd pfd;
        pfd.fd = nl_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        int pr = poll(&pfd, 1, timeout_ms);
        if (pr > 0 && (pfd.revents & POLLIN)) {
            char buf[8192];
            ssize_t n = recv(nl_fd, buf, sizeof(buf) - 1, MSG_DONTWAIT);
            if (n > 0) {
                buf[n] = '\0';
                handle_uevent_packet(buf, n);
            }
        }
    }

    close(nl_fd);
    close(lockfd);
    return 0;
}
