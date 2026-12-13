#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define CONF_PATH "/etc/g510-perf.conf"
#define LISTEN_PORT 18510

typedef struct {
    char preset[32];
    int gpu_max_khz;
    int cpu_big_max_khz;
    int cpu_little_max_khz;
    int cpu_turbo_big_khz;
    int cpu_turbo_little_khz;
    char governor[32];
    int eem_offset;
    int charge_limit;
    int charging_blocked;
} g510_cfg_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static g510_cfg_t g_cfg = {
    .preset = "balanced",
    .gpu_max_khz = 800000,
    .cpu_big_max_khz = 2301000,
    .cpu_little_max_khz = 1801000,
    .cpu_turbo_big_khz = 0,
    .cpu_turbo_little_khz = 0,
    .governor = "schedutil",
    .eem_offset = -4,
    .charge_limit = 85,
    .charging_blocked = 0,
};

static int read_str(const char *path, char *buf, size_t sz) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    size_t n = fread(buf, 1, sz - 1, f);
    fclose(f);
    buf[n] = '\0';
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' '))
        buf[--n] = '\0';
    return 0;
}

static int read_int(const char *path, int def_val) {
    char buf[64];
    if (read_str(path, buf, sizeof(buf)) != 0) return def_val;
    return atoi(buf);
}

static int write_str(const char *path, const char *val) {
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    int rc = fputs(val, f);
    fclose(f);
    return (rc < 0) ? -1 : 0;
}

static void save_conf_locked(void) {
    FILE *f = fopen(CONF_PATH, "w");
    if (!f) return;
    fprintf(f,
            "preset=%s\n"
            "gpu_max_khz=%d\n"
            "cpu_big_max_khz=%d\n"
            "cpu_little_max_khz=%d\n"
            "cpu_turbo_big_khz=%d\n"
            "cpu_turbo_little_khz=%d\n"
            "governor=%s\n"
            "eem_offset=%d\n"
            "charge_limit=%d\n",
            g_cfg.preset, g_cfg.gpu_max_khz,
            g_cfg.cpu_big_max_khz, g_cfg.cpu_little_max_khz,
            g_cfg.cpu_turbo_big_khz, g_cfg.cpu_turbo_little_khz,
            g_cfg.governor, g_cfg.eem_offset, g_cfg.charge_limit);
    fclose(f);
}

static void load_conf_locked(void) {
    FILE *f = fopen(CONF_PATH, "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *val = eq + 1;
        size_t len = strlen(val);
        while (len > 0 && (val[len - 1] == '\n' || val[len - 1] == '\r')) val[--len] = '\0';
        if (!strcmp(line, "preset")) snprintf(g_cfg.preset, sizeof(g_cfg.preset), "%s", val);
        else if (!strcmp(line, "gpu_max_khz")) g_cfg.gpu_max_khz = atoi(val);
        else if (!strcmp(line, "cpu_big_max_khz")) g_cfg.cpu_big_max_khz = atoi(val);
        else if (!strcmp(line, "cpu_little_max_khz")) g_cfg.cpu_little_max_khz = atoi(val);
        else if (!strcmp(line, "cpu_turbo_big_khz")) g_cfg.cpu_turbo_big_khz = atoi(val);
        else if (!strcmp(line, "cpu_turbo_little_khz")) g_cfg.cpu_turbo_little_khz = atoi(val);
        else if (!strcmp(line, "governor")) snprintf(g_cfg.governor, sizeof(g_cfg.governor), "%s", val);
        else if (!strcmp(line, "eem_offset")) g_cfg.eem_offset = atoi(val);
        else if (!strcmp(line, "charge_limit")) g_cfg.charge_limit = atoi(val);
    }
    fclose(f);
}

static void apply_preset_locked(const char *name) {
    if (!strcmp(name, "battery")) {
        snprintf(g_cfg.preset, sizeof(g_cfg.preset), "battery");
        g_cfg.gpu_max_khz = 400000;
        g_cfg.cpu_big_max_khz = 1500000;
        g_cfg.cpu_little_max_khz = 1300000;
        g_cfg.cpu_turbo_big_khz = 0;
        g_cfg.cpu_turbo_little_khz = 0;
        snprintf(g_cfg.governor, sizeof(g_cfg.governor), "schedutil");
        g_cfg.eem_offset = -4;
    } else if (!strcmp(name, "balanced")) {
        snprintf(g_cfg.preset, sizeof(g_cfg.preset), "balanced");
        g_cfg.gpu_max_khz = 680000;
        g_cfg.cpu_big_max_khz = 2301000;
        g_cfg.cpu_little_max_khz = 1801000;
        g_cfg.cpu_turbo_big_khz = 0;
        g_cfg.cpu_turbo_little_khz = 0;
        snprintf(g_cfg.governor, sizeof(g_cfg.governor), "schedutil");
        g_cfg.eem_offset = -4;
    } else if (!strcmp(name, "performance")) {
        snprintf(g_cfg.preset, sizeof(g_cfg.preset), "performance");
        g_cfg.gpu_max_khz = 800000;
        g_cfg.cpu_big_max_khz = 2301000;
        g_cfg.cpu_little_max_khz = 1801000;
        g_cfg.cpu_turbo_big_khz = 2450000;
        g_cfg.cpu_turbo_little_khz = 1950000;
        snprintf(g_cfg.governor, sizeof(g_cfg.governor), "schedutil");
        g_cfg.eem_offset = -3;
    } else if (!strcmp(name, "extreme")) {
        snprintf(g_cfg.preset, sizeof(g_cfg.preset), "extreme");
        g_cfg.gpu_max_khz = 850000;
        g_cfg.cpu_big_max_khz = 2301000;
        g_cfg.cpu_little_max_khz = 1801000;
        g_cfg.cpu_turbo_big_khz = 2500000;
        g_cfg.cpu_turbo_little_khz = 2000000;
        snprintf(g_cfg.governor, sizeof(g_cfg.governor), "performance");
        g_cfg.eem_offset = -2;
    }
}

static void apply_hw_locked(void) {
    char buf[64];

    if (g_cfg.eem_offset < -6) g_cfg.eem_offset = -6;
    if (g_cfg.eem_offset > 0) g_cfg.eem_offset = 0;
    if (g_cfg.charge_limit < 60) g_cfg.charge_limit = 60;
    if (g_cfg.charge_limit > 100) g_cfg.charge_limit = 100;

    snprintf(buf, sizeof(buf), "%d\n", g_cfg.gpu_max_khz);
    write_str("/proc/gpufreq/gpufreq_max_freq", buf);

    snprintf(buf, sizeof(buf), "%d\n", g_cfg.cpu_big_max_khz);
    write_str("/sys/devices/system/cpu/cpufreq/policy0/scaling_max_freq", buf);

    snprintf(buf, sizeof(buf), "%d\n", g_cfg.cpu_little_max_khz);
    write_str("/sys/devices/system/cpu/cpufreq/policy4/scaling_max_freq", buf);

    snprintf(buf, sizeof(buf), "%s\n", g_cfg.governor);
    write_str("/sys/devices/system/cpu/cpufreq/policy4/scaling_governor", buf);
    write_str("/sys/devices/system/cpu/cpufreq/policy0/scaling_governor", buf);

    snprintf(buf, sizeof(buf), "%d %d\n", g_cfg.cpu_turbo_big_khz, g_cfg.cpu_turbo_little_khz);
    write_str("/proc/cpufreq/cpufreq_turbo_khz", buf);

    snprintf(buf, sizeof(buf), "%d\n", g_cfg.eem_offset);
    write_str("/proc/eem/EEM_DET_L/eem_offset", buf);
    write_str("/proc/eem/EEM_DET_2L/eem_offset", buf);
    write_str("/proc/eem/EEM_DET_CCI/eem_offset", buf);
}

static int get_battery_pct(void) {
    int p = read_int("/sys/class/power_supply/cw-bat/capacity", -1);
    if (p < 0) p = read_int("/sys/class/power_supply/battery/capacity", 50);
    return p;
}

static void enforce_charge_limit_locked(void) {
    int cap = get_battery_pct();
    if (g_cfg.charge_limit < 100 && cap >= g_cfg.charge_limit) {
        if (!g_cfg.charging_blocked) {
            write_str("/proc/mtk_battery_cmd/current_cmd", "0 1\n");
            write_str("/sys/class/power_supply/mtk-master-charger/charging_enabled", "0\n");
            g_cfg.charging_blocked = 1;
        }
    } else if (g_cfg.charge_limit == 100 || cap <= g_cfg.charge_limit - 3) {
        if (g_cfg.charging_blocked) {
            write_str("/proc/mtk_battery_cmd/current_cmd", "0 0\n");
            write_str("/sys/class/power_supply/mtk-master-charger/charging_enabled", "1\n");
            g_cfg.charging_blocked = 0;
        }
    }
}

static int read_gpu_cur_khz(void) {
    char buf[1024];
    if (read_str("/proc/gpufreq/gpufreq_var_dump", buf, sizeof(buf)) == 0) {
        char *p = strstr(buf, "g_cur_opp_freq = ");
        if (p) return atoi(p + 17);
    }
    return read_int("/proc/gpufreq/gpufreq_max_freq", 0);
}

static void read_zram_mb(int *used_mb, int *total_mb) {
    *used_mb = 0;
    *total_mb = 0;
    char buf[256];
    if (read_str("/sys/block/zram0/mm_stat", buf, sizeof(buf)) == 0) {
        unsigned long orig = 0, compr = 0;
        if (sscanf(buf, "%lu %lu", &orig, &compr) >= 1)
            *used_mb = (int)(orig / (1024UL * 1024UL));
    }
    if (read_str("/sys/block/zram0/disksize", buf, sizeof(buf)) == 0) {
        unsigned long dsz = strtoul(buf, NULL, 10);
        *total_mb = (int)(dsz / (1024UL * 1024UL));
    }
}

static void build_status_json_locked(char *out, size_t sz) {
    int gpu_cur = read_gpu_cur_khz();
    int big_cur = read_int("/sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq", 0);
    int lit_cur = read_int("/sys/devices/system/cpu/cpufreq/policy4/scaling_cur_freq", 0);
    int bat_pct = get_battery_pct();
    char bat_stat[32] = "Unknown";
    if (read_str("/sys/class/power_supply/cw-bat/status", bat_stat, sizeof(bat_stat)) != 0)
        read_str("/sys/class/power_supply/battery/status", bat_stat, sizeof(bat_stat));
    int temp_cpu = read_int("/sys/class/thermal/thermal_zone0/temp", 0) / 1000;
    int temp_bat = read_int("/sys/class/power_supply/cw-bat/temp", 300) / 10;
    int z_used = 0, z_tot = 0;
    read_zram_mb(&z_used, &z_tot);

    snprintf(out, sz,
             "{\"preset\":\"%s\",\"gpu_max_khz\":%d,\"gpu_cur_khz\":%d,"
             "\"cpu_big_max_khz\":%d,\"cpu_little_max_khz\":%d,"
             "\"cpu_big_cur_khz\":%d,\"cpu_little_cur_khz\":%d,"
             "\"cpu_turbo_big_khz\":%d,\"cpu_turbo_little_khz\":%d,"
             "\"governor\":\"%s\",\"eem_offset\":%d,\"charge_limit\":%d,"
             "\"battery_pct\":%d,\"battery_status\":\"%s\",\"charging_blocked\":%d,"
             "\"temp_cpu_c\":%d,\"temp_bat_c\":%d,"
             "\"zram_used_mb\":%d,\"zram_total_mb\":%d}",
             g_cfg.preset, g_cfg.gpu_max_khz, gpu_cur,
             g_cfg.cpu_big_max_khz, g_cfg.cpu_little_max_khz,
             big_cur, lit_cur,
             g_cfg.cpu_turbo_big_khz, g_cfg.cpu_turbo_little_khz,
             g_cfg.governor, g_cfg.eem_offset, g_cfg.charge_limit,
             bat_pct, bat_stat, g_cfg.charging_blocked,
             temp_cpu, temp_bat, z_used, z_tot);
}

static int json_get_int(const char *body, const char *key, int *out) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(body, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p) return 0;
    *out = atoi(p + 1);
    return 1;
}

static int json_get_str(const char *body, const char *key, char *out, size_t sz) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(body, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p) return 0;
    const char *q1 = strchr(p, '"');
    if (!q1) return 0;
    const char *q2 = strchr(q1 + 1, '"');
    if (!q2) return 0;
    size_t n = (size_t)(q2 - (q1 + 1));
    if (n >= sz) n = sz - 1;
    memcpy(out, q1 + 1, n);
    out[n] = '\0';
    return 1;
}

static void *charge_thread(void *arg) {
    (void)arg;
    while (1) {
        sleep(15);
        pthread_mutex_lock(&g_lock);
        enforce_charge_limit_locked();
        pthread_mutex_unlock(&g_lock);
    }
    return NULL;
}

static void handle_client(int fd) {
    char req[4096];
    ssize_t total = 0;
    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    while (total < (ssize_t)sizeof(req) - 1) {
        ssize_t n = recv(fd, req + total, sizeof(req) - 1 - (size_t)total, 0);
        if (n <= 0) break;
        total += n;
        req[total] = '\0';
        char *hdr_end = strstr(req, "\r\n\r\n");
        if (hdr_end) {
            int content_len = 0;
            char *cl = strcasestr(req, "Content-Length:");
            if (cl && cl < hdr_end) content_len = atoi(cl + 15);
            ssize_t body_got = total - (hdr_end + 4 - req);
            if (body_got >= content_len) break;
        }
    }
    if (total <= 0) { close(fd); return; }
    req[total] = '\0';

    char resp_body[2048] = "";
    int code = 200;
    const char *status_txt = "OK";

    if (strncmp(req, "OPTIONS ", 8) == 0) {
        code = 204;
        status_txt = "No Content";
    } else if (strncmp(req, "GET /status", 11) == 0) {
        pthread_mutex_lock(&g_lock);
        build_status_json_locked(resp_body, sizeof(resp_body));
        pthread_mutex_unlock(&g_lock);
    } else if (strncmp(req, "POST /apply", 11) == 0) {
        const char *body = strstr(req, "\r\n\r\n");
        body = body ? body + 4 : "";
        char str_val[64];
        int iv = 0;

        pthread_mutex_lock(&g_lock);
        int custom = 0;
        if (json_get_str(body, "preset", str_val, sizeof(str_val))) {
            if (strcmp(str_val, "custom") != 0)
                apply_preset_locked(str_val);
            else
                snprintf(g_cfg.preset, sizeof(g_cfg.preset), "custom");
        }
        if (json_get_int(body, "gpu_max_khz", &iv)) { g_cfg.gpu_max_khz = iv; custom = 1; }
        if (json_get_int(body, "cpu_big_max_khz", &iv)) { g_cfg.cpu_big_max_khz = iv; custom = 1; }
        if (json_get_int(body, "cpu_little_max_khz", &iv)) { g_cfg.cpu_little_max_khz = iv; custom = 1; }
        if (json_get_int(body, "cpu_turbo_big_khz", &iv)) { g_cfg.cpu_turbo_big_khz = iv; custom = 1; }
        if (json_get_int(body, "cpu_turbo_little_khz", &iv)) { g_cfg.cpu_turbo_little_khz = iv; custom = 1; }
        if (json_get_str(body, "governor", str_val, sizeof(str_val))) {
            snprintf(g_cfg.governor, sizeof(g_cfg.governor), "%s", str_val);
            custom = 1;
        }
        if (json_get_int(body, "eem_offset", &iv)) { g_cfg.eem_offset = iv; custom = 1; }
        if (json_get_int(body, "charge_limit", &iv)) { g_cfg.charge_limit = iv; }
        if (custom && !json_get_str(body, "preset", str_val, sizeof(str_val)))
            snprintf(g_cfg.preset, sizeof(g_cfg.preset), "custom");

        apply_hw_locked();
        enforce_charge_limit_locked();
        save_conf_locked();
        build_status_json_locked(resp_body, sizeof(resp_body));
        pthread_mutex_unlock(&g_lock);
    } else {
        code = 404;
        status_txt = "Not Found";
        snprintf(resp_body, sizeof(resp_body), "{\"error\":\"not_found\"}");
    }

    char hdr[512];
    int hlen = snprintf(hdr, sizeof(hdr),
                        "HTTP/1.1 %d %s\r\n"
                        "Content-Type: application/json\r\n"
                        "Access-Control-Allow-Origin: *\r\n"
                        "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                        "Access-Control-Allow-Headers: Content-Type\r\n"
                        "Content-Length: %zu\r\n"
                        "Connection: close\r\n\r\n",
                        code, status_txt, strlen(resp_body));
    send(fd, hdr, (size_t)hlen, 0);
    if (resp_body[0]) send(fd, resp_body, strlen(resp_body), 0);
    close(fd);
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);

    pthread_mutex_lock(&g_lock);
    load_conf_locked();
    apply_hw_locked();
    enforce_charge_limit_locked();
    pthread_mutex_unlock(&g_lock);

    pthread_t th;
    pthread_create(&th, NULL, charge_thread, NULL);
    pthread_detach(th);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) return 1;
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    addr.sin_port = htons(LISTEN_PORT);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }
    if (listen(srv, 16) < 0) return 1;

    while (1) {
        int cli = accept(srv, NULL, NULL);
        if (cli >= 0) handle_client(cli);
    }
    return 0;
}
