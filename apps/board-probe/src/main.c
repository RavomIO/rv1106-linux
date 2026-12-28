#define _GNU_SOURCE

#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/utsname.h>
#include <unistd.h>

#define PROBE_VERSION "1.0.0"

#define MAX_MODULES 256
#define MAX_ITEMS   128

struct kmod_entry {
    char name[64];
    unsigned long size;
    int refcount;
    char state[32];
};

static struct kmod_entry g_modules[MAX_MODULES];
static size_t g_module_count = 0;

static void trim_trailing(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r' ||
                       s[len - 1] == ' '  || s[len - 1] == '\t')) {
        s[--len] = '\0';
    }
}

static bool read_text_file(const char *path, char *buf, size_t buf_size)
{
    if (buf_size == 0) {
        return false;
    }
    buf[0] = '\0';

    FILE *fp = fopen(path, "r");
    if (!fp) {
        return false;
    }

    size_t n = fread(buf, 1, buf_size - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    trim_trailing(buf);
    return true;
}

static bool read_dt_strings(const char *path, char *out, size_t out_size)
{
    if (out_size == 0) {
        return false;
    }
    out[0] = '\0';

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return false;
    }

    char raw[1024];
    size_t n = fread(raw, 1, sizeof(raw) - 1, fp);
    fclose(fp);
    raw[n] = '\0';

    size_t pos = 0;
    size_t out_pos = 0;
    while (pos < n) {
        while (pos < n && raw[pos] == '\0') {
            pos++;
        }
        if (pos >= n) {
            break;
        }
        const char *seg = &raw[pos];
        size_t seg_len = strlen(seg);
        if (seg_len > 0) {
            int written;
            if (out_pos > 0) {
                written = snprintf(out + out_pos, out_size - out_pos, ", %s", seg);
            } else {
                written = snprintf(out + out_pos, out_size - out_pos, "%s", seg);
            }
            if (written < 0) {
                break;
            }
            if ((size_t)written >= out_size - out_pos) {
                out_pos = out_size - 1;
                break;
            }
            out_pos += (size_t)written;
        }
        pos += seg_len + 1;
    }

    trim_trailing(out);
    return out[0] != '\0';
}

static void load_kernel_modules(void)
{
    FILE *fp = fopen("/proc/modules", "r");
    if (!fp) {
        return;
    }

    char line[512];
    while (g_module_count < MAX_MODULES && fgets(line, sizeof(line), fp)) {
        struct kmod_entry *e = &g_modules[g_module_count];
        char deps[256];
        memset(e, 0, sizeof(*e));
        if (sscanf(line, "%63s %lu %d %255s %31s",
                   e->name, &e->size, &e->refcount, deps, e->state) >= 3) {
            if (e->state[0] == '\0') {
                snprintf(e->state, sizeof(e->state), "Live");
            }
            g_module_count++;
        }
    }
    fclose(fp);
}

static const struct kmod_entry *find_module(const char *name)
{
    for (size_t i = 0; i < g_module_count; i++) {
        if (strcmp(g_modules[i].name, name) == 0) {
            return &g_modules[i];
        }
    }
    return NULL;
}

static int cmp_int(const void *a, const void *b)
{
    int ia = *(const int *)a;
    int ib = *(const int *)b;
    return (ia > ib) - (ia < ib);
}

static int cmp_str_ptr(const void *a, const void *b)
{
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

static void print_section(const char *title)
{
    printf("\n[%s]\n", title);
}

static void probe_device_identity(void)
{
    char model[256];
    char compat[512];

    print_section("Device Identity");
    if (read_text_file("/proc/device-tree/model", model, sizeof(model)) && model[0] != '\0') {
        printf("  Model       : %s\n", model);
    } else {
        printf("  Model       : <unavailable>\n");
    }

    if (read_dt_strings("/proc/device-tree/compatible", compat, sizeof(compat))) {
        printf("  Compatible  : %s\n", compat);
    } else {
        printf("  Compatible  : <unavailable>\n");
    }
}

static void probe_system_info(void)
{
    struct utsname u;
    char uptime_buf[128];

    print_section("System & Kernel");
    if (uname(&u) == 0) {
        printf("  Kernel      : %s %s (%s)\n", u.sysname, u.release, u.machine);
        printf("  Build       : %s\n", u.version);
        printf("  Hostname    : %s\n", u.nodename);
    } else {
        printf("  Kernel      : <uname failed: %s>\n", strerror(errno));
    }

    if (read_text_file("/proc/uptime", uptime_buf, sizeof(uptime_buf))) {
        double up_sec = 0.0;
        double idle_sec = 0.0;
        if (sscanf(uptime_buf, "%lf %lf", &up_sec, &idle_sec) >= 1) {
            unsigned long total = (unsigned long)up_sec;
            unsigned long days = total / 86400UL;
            unsigned long hours = (total % 86400UL) / 3600UL;
            unsigned long mins = (total % 3600UL) / 60UL;
            unsigned long secs = total % 60UL;
            printf("  Uptime      : %.2fs (%lud %02lu:%02lu:%02lu, idle %.2fs)\n",
                   up_sec, days, hours, mins, secs, idle_sec);
        } else {
            printf("  Uptime      : %s\n", uptime_buf);
        }
    } else {
        printf("  Uptime      : <unavailable>\n");
    }
}

static void probe_memory(void)
{
    FILE *fp = fopen("/proc/meminfo", "r");
    unsigned long mem_total = 0;
    unsigned long mem_free = 0;
    unsigned long mem_avail = 0;
    unsigned long buffers = 0;
    unsigned long cached = 0;
    bool has_total = false;
    bool has_free = false;
    bool has_avail = false;
    bool has_buffers = false;
    bool has_cached = false;

    print_section("Memory");
    if (!fp) {
        printf("  /proc/meminfo: <unavailable: %s>\n", strerror(errno));
        return;
    }

    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        unsigned long val = 0;
        if (sscanf(line, "MemTotal: %lu kB", &val) == 1) {
            mem_total = val;
            has_total = true;
        } else if (sscanf(line, "MemFree: %lu kB", &val) == 1) {
            mem_free = val;
            has_free = true;
        } else if (sscanf(line, "MemAvailable: %lu kB", &val) == 1) {
            mem_avail = val;
            has_avail = true;
        } else if (sscanf(line, "Buffers: %lu kB", &val) == 1) {
            buffers = val;
            has_buffers = true;
        } else if (sscanf(line, "Cached: %lu kB", &val) == 1) {
            cached = val;
            has_cached = true;
        }
    }
    fclose(fp);

    if (has_total) {
        printf("  MemTotal     : %lu kB (%.1f MiB)\n", mem_total, (double)mem_total / 1024.0);
    }
    if (has_avail) {
        printf("  MemAvailable : %lu kB (%.1f MiB)\n", mem_avail, (double)mem_avail / 1024.0);
    }
    if (has_free) {
        printf("  MemFree      : %lu kB (%.1f MiB)\n", mem_free, (double)mem_free / 1024.0);
    }
    if (has_buffers || has_cached) {
        printf("  Buffers/Cache: %lu kB / %lu kB\n", buffers, cached);
    }
}

static void probe_storage(void)
{
    bool has_mtd = false;
    bool has_mmc = false;
    char mtd_type[64] = "";

    print_section("Storage & Partitions");

    FILE *fp = fopen("/proc/mtd", "r");
    if (fp) {
        char line[256];
        int count = 0;
        while (fgets(line, sizeof(line), fp)) {
            char dev[32];
            unsigned long size = 0;
            unsigned long erasesize = 0;
            char name[64];
            if (sscanf(line, "%31[^:]: %lx %lx \"%63[^\"]\"",
                       dev, &size, &erasesize, name) == 4) {
                if (count == 0) {
                    char type_path[96];
                    snprintf(type_path, sizeof(type_path), "/sys/class/mtd/%s/type", dev);
                    read_text_file(type_path, mtd_type, sizeof(mtd_type));
                    printf("  MTD Devices (%s):\n",
                           mtd_type[0] ? mtd_type : "unknown");
                    has_mtd = true;
                }
                printf("    %-6s  size=%7.2f MiB (0x%08lx)  erase=%4lu KiB  name=%s\n",
                       dev,
                       (double)size / (1024.0 * 1024.0),
                       size,
                       erasesize / 1024UL,
                       name);
                count++;
            }
        }
        fclose(fp);
        if (count == 0) {
            printf("  MTD Devices : none\n");
        }
    } else {
        printf("  MTD Devices : </proc/mtd unavailable>\n");
    }

    fp = fopen("/proc/partitions", "r");
    if (fp) {
        char line[256];
        int count = 0;
        while (fgets(line, sizeof(line), fp)) {
            int major_num = 0;
            int minor_num = 0;
            unsigned long long blocks = 0;
            char name[64];
            if (sscanf(line, " %d %d %llu %63s",
                       &major_num, &minor_num, &blocks, name) == 4) {
                if (count == 0) {
                    printf("  Block Partitions (/proc/partitions):\n");
                }
                if (strncmp(name, "mmcblk", 6) == 0) {
                    has_mmc = true;
                }
                printf("    %-12s  (%3d:%-3d)  %9llu KiB (%7.2f MiB)\n",
                       name, major_num, minor_num, blocks,
                       (double)blocks / 1024.0);
                count++;
            }
        }
        fclose(fp);
        if (count == 0) {
            printf("  Block Partitions: none\n");
        }
    } else {
        printf("  Block Partitions: </proc/partitions unavailable>\n");
    }

    printf("  Detected Media: %s%s%s\n",
           has_mtd ? (mtd_type[0] ? mtd_type : "mtd") : "",
           (has_mtd && has_mmc) ? " + " : "",
           has_mmc ? "mmc/sd" : (has_mtd ? "" : "unknown"));
}

static void probe_npu(void)
{
    struct stat st;
    const struct kmod_entry *mod = find_module("rknpu");

    print_section("NPU Status");

    if (stat("/dev/rknpu", &st) == 0) {
        printf("  %-24s : present (char %u:%u)\n",
               "/dev/rknpu", major(st.st_rdev), minor(st.st_rdev));
    } else {
        printf("  %-24s : absent\n", "/dev/rknpu");
    }

    printf("  %-24s : %s\n",
           "/sys/kernel/debug/rknpu",
           (stat("/sys/kernel/debug/rknpu", &st) == 0) ? "present" : "absent");

    if (stat("/proc/rknpu", &st) == 0) {
        char ver[128] = "";
        char power[64] = "";
        char freq[64] = "";
        char load[128] = "";
        printf("  %-24s : present\n", "/proc/rknpu");
        if (read_text_file("/proc/rknpu/version", ver, sizeof(ver)) && ver[0]) {
            printf("    version : %s\n", ver);
        }
        if (read_text_file("/proc/rknpu/power", power, sizeof(power)) && power[0]) {
            printf("    power   : %s\n", power);
        }
        if (read_text_file("/proc/rknpu/freq", freq, sizeof(freq)) && freq[0]) {
            unsigned long hz = strtoul(freq, NULL, 10);
            if (hz > 0) {
                printf("    freq    : %lu Hz (%.1f MHz)\n", hz, (double)hz / 1e6);
            } else {
                printf("    freq    : %s\n", freq);
            }
        }
        if (read_text_file("/proc/rknpu/load", load, sizeof(load)) && load[0]) {
            printf("    load    : %s\n", load);
        }
    } else {
        printf("  %-24s : absent\n", "/proc/rknpu");
    }

    if (mod) {
        printf("  %-24s : loaded (size=%lu, ref=%d, state=%s)\n",
               "Kernel module rknpu", mod->size, mod->refcount, mod->state);
    } else {
        printf("  %-24s : not loaded\n", "Kernel module rknpu");
    }
}

static void extract_active_trigger(const char *raw, char *out, size_t out_size)
{
    const char *lb = strchr(raw, '[');
    const char *rb = lb ? strchr(lb + 1, ']') : NULL;
    if (lb && rb && rb > lb + 1) {
        size_t len = (size_t)(rb - lb - 1);
        if (len >= out_size) {
            len = out_size - 1;
        }
        memcpy(out, lb + 1, len);
        out[len] = '\0';
    } else {
        snprintf(out, out_size, "unknown");
    }
}

static void probe_camera_buses_leds(void)
{
    DIR *dir;
    struct dirent *ent;

    print_section("Camera, Buses & LEDs");

    /* Scan /dev/video* and /dev/i2c-* */
    int video_ids[MAX_ITEMS];
    size_t video_count = 0;
    size_t video_total = 0;
    int i2c_ids[MAX_ITEMS];
    size_t i2c_count = 0;

    dir = opendir("/dev");
    if (dir) {
        while ((ent = readdir(dir)) != NULL) {
            if (strncmp(ent->d_name, "video", 5) == 0 && isdigit((unsigned char)ent->d_name[5])) {
                char *endp = NULL;
                long id = strtol(ent->d_name + 5, &endp, 10);
                if (endp && *endp == '\0') {
                    video_total++;
                    if (video_count < MAX_ITEMS) {
                        video_ids[video_count++] = (int)id;
                    }
                }
            } else if (strncmp(ent->d_name, "i2c-", 4) == 0 && isdigit((unsigned char)ent->d_name[4])) {
                char *endp = NULL;
                long id = strtol(ent->d_name + 4, &endp, 10);
                if (endp && *endp == '\0' && i2c_count < MAX_ITEMS) {
                    i2c_ids[i2c_count++] = (int)id;
                }
            }
        }
        closedir(dir);
    }

    if (video_total == 0) {
        printf("  Video (/dev/video*)  : 0 devices\n");
    } else {
        qsort(video_ids, video_count, sizeof(int), cmp_int);
        printf("  Video (/dev/video*)  : %zu devices (/dev/video%d .. /dev/video%d)\n",
               video_total, video_ids[0], video_ids[video_count - 1]);
    }

    if (i2c_count == 0) {
        printf("  I2C (/dev/i2c-*)     : none\n");
    } else {
        qsort(i2c_ids, i2c_count, sizeof(int), cmp_int);
        printf("  I2C (/dev/i2c-*)     : %zu buses\n", i2c_count);
        for (size_t i = 0; i < i2c_count; i++) {
            char name_path[128];
            char adapter[128] = "";
            snprintf(name_path, sizeof(name_path), "/sys/bus/i2c/devices/i2c-%d/name", i2c_ids[i]);
            if (read_text_file(name_path, adapter, sizeof(adapter)) && adapter[0]) {
                printf("    /dev/i2c-%-2d  (%s)\n", i2c_ids[i], adapter);
            } else {
                printf("    /dev/i2c-%-2d\n", i2c_ids[i]);
            }
        }
    }

    /* Scan /sys/class/leds entries */
    char led_names[MAX_ITEMS][256];
    const char *led_ptrs[MAX_ITEMS];
    size_t led_count = 0;

    dir = opendir("/sys/class/leds");
    if (dir) {
        while ((ent = readdir(dir)) != NULL && led_count < MAX_ITEMS) {
            if (ent->d_name[0] == '.') {
                continue;
            }
            snprintf(led_names[led_count], sizeof(led_names[led_count]), "%s", ent->d_name);
            led_ptrs[led_count] = led_names[led_count];
            led_count++;
        }
        closedir(dir);
    }

    if (led_count == 0) {
        printf("  LEDs (/sys/class/leds): none\n");
    } else {
        qsort(led_ptrs, led_count, sizeof(led_ptrs[0]), cmp_str_ptr);
        printf("  LEDs (/sys/class/leds): %zu devices\n", led_count);
        for (size_t i = 0; i < led_count; i++) {
            char b_path[320];
            char t_path[320];
            char brightness[32] = "?";
            char trig_raw[256] = "";
            char trigger[64] = "none";

            snprintf(b_path, sizeof(b_path), "/sys/class/leds/%s/brightness", led_ptrs[i]);
            snprintf(t_path, sizeof(t_path), "/sys/class/leds/%s/trigger", led_ptrs[i]);
            read_text_file(b_path, brightness, sizeof(brightness));
            if (read_text_file(t_path, trig_raw, sizeof(trig_raw))) {
                extract_active_trigger(trig_raw, trigger, sizeof(trigger));
            }
            printf("    %-16s  brightness=%-4s  trigger=%s\n",
                   led_ptrs[i], brightness[0] ? brightness : "?", trigger);
        }
    }
}

static void probe_one_iface(int sock, const char *ifname)
{
    char sys_path[128];
    struct stat st;

    snprintf(sys_path, sizeof(sys_path), "/sys/class/net/%s", ifname);
    if (stat(sys_path, &st) != 0) {
        printf("  %-8s : absent\n", ifname);
        return;
    }

    char oper_path[160];
    char mac_path[160];
    char oper[32] = "unknown";
    char mac[32] = "unknown";
    char ip_str[INET_ADDRSTRLEN] = "none";
    char mask_str[INET_ADDRSTRLEN] = "";
    bool is_up = false;
    bool is_running = false;

    snprintf(oper_path, sizeof(oper_path), "/sys/class/net/%s/operstate", ifname);
    snprintf(mac_path, sizeof(mac_path), "/sys/class/net/%s/address", ifname);
    read_text_file(oper_path, oper, sizeof(oper));
    read_text_file(mac_path, mac, sizeof(mac));

    if (sock >= 0) {
        struct ifreq ifr;

        memset(&ifr, 0, sizeof(ifr));
        snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", ifname);
        if (ioctl(sock, SIOCGIFFLAGS, &ifr) == 0) {
            is_up = (ifr.ifr_flags & IFF_UP) != 0;
            is_running = (ifr.ifr_flags & IFF_RUNNING) != 0;
        }

        memset(&ifr, 0, sizeof(ifr));
        snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", ifname);
        if (ioctl(sock, SIOCGIFADDR, &ifr) == 0) {
            const struct sockaddr_in *sin = (const struct sockaddr_in *)&ifr.ifr_addr;
            if (!inet_ntop(AF_INET, &sin->sin_addr, ip_str, sizeof(ip_str))) {
                snprintf(ip_str, sizeof(ip_str), "none");
            }
        }

        memset(&ifr, 0, sizeof(ifr));
        snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", ifname);
        if (ioctl(sock, SIOCGIFNETMASK, &ifr) == 0) {
            const struct sockaddr_in *sin = (const struct sockaddr_in *)&ifr.ifr_netmask;
            inet_ntop(AF_INET, &sin->sin_addr, mask_str, sizeof(mask_str));
        }
    }

    printf("  %-8s : state=%-7s flags=%s%s  ip=%s%s%s  mac=%s\n",
           ifname,
           oper[0] ? oper : "unknown",
           is_up ? "UP" : "DOWN",
           is_running ? ",RUNNING" : "",
           ip_str,
           mask_str[0] ? "/" : "",
           mask_str,
           mac[0] ? mac : "unknown");
}

static void probe_network_and_modules(void)
{
    static const char *const target_ifaces[] = { "eth0", "wlan0", "eth1" };
    static const char *const target_mods[] = {
        "gc2093", "rknpu", "rockit", "plat_soc", "sle_soc", "ble_soc", "wifi_soc"
    };

    print_section("Network & Wireless");
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    for (size_t i = 0; i < sizeof(target_ifaces) / sizeof(target_ifaces[0]); i++) {
        probe_one_iface(sock, target_ifaces[i]);
    }
    if (sock >= 0) {
        close(sock);
    }

    print_section("Key Kernel Modules (/proc/modules)");
    printf("  Total loaded modules: %zu\n", g_module_count);
    for (size_t i = 0; i < sizeof(target_mods) / sizeof(target_mods[0]); i++) {
        const struct kmod_entry *mod = find_module(target_mods[i]);
        if (mod) {
            printf("  %-10s : loaded     (size=%6lu, ref=%d, state=%s)\n",
                   target_mods[i], mod->size, mod->refcount, mod->state);
        } else {
            printf("  %-10s : not loaded\n", target_mods[i]);
        }
    }
}

static void print_usage(const char *prog)
{
    printf("Usage: %s [-h|--help] [-v|--version]\n", prog);
    printf("Print a hardware and runtime self-check report for RV1106 / IDO-EVB1106-V1.\n");
}

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("board-probe %s\n", PROBE_VERSION);
            return 0;
        }
        fprintf(stderr, "Error: unknown option '%s'\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    load_kernel_modules();

    printf("============================================================\n");
    printf(" RV1106 / IDO-EVB1106-V1 Board Probe (v%s)\n", PROBE_VERSION);
    printf("============================================================\n");

    probe_device_identity();
    probe_system_info();
    probe_memory();
    probe_storage();
    probe_npu();
    probe_camera_buses_leds();
    probe_network_and_modules();

    printf("\n============================================================\n");
    return 0;
}
