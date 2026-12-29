// layer2_dlc_daemon/src/dlc_log.c — Structured debug logger with rotating file sink

#include "dlc_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static char g_tag[32] = "dlc_daemon";
static char g_log_path[256] = DLC_LOG_DEFAULT_PATH;
static bool g_debug_enabled = (DLC_DEBUG != 0);
static size_t g_max_bytes = DLC_LOG_MAX_BYTES;
static struct timespec g_start_ts = {0, 0};
static int g_has_start = 0;

static const char *level_name(dlc_log_level_t lvl) {
    switch (lvl) {
        case DLC_LOG_ERROR: return "ERROR";
        case DLC_LOG_WARN:  return "WARN";
        case DLC_LOG_INFO:  return "INFO";
        case DLC_LOG_DEBUG: return "DEBUG";
        default:            return "INFO";
    }
}

static unsigned long uptime_ms(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 0;
    }
    if (!g_has_start) {
        g_start_ts = now;
        g_has_start = 1;
        return 0;
    }
    long sec = now.tv_sec - g_start_ts.tv_sec;
    long nsec = now.tv_nsec - g_start_ts.tv_nsec;
    if (nsec < 0) {
        sec -= 1;
        nsec += 1000000000L;
    }
    if (sec < 0) {
        return 0;
    }
    return (unsigned long)sec * 1000UL + (unsigned long)(nsec / 1000000L);
}

static void rotate_if_needed(void) {
    struct stat st;
    if (stat(g_log_path, &st) != 0) {
        return;
    }
    if ((size_t)st.st_size < g_max_bytes) {
        return;
    }
    char rotated[280];
    snprintf(rotated, sizeof(rotated), "%s.1", g_log_path);
    (void)rename(g_log_path, rotated);
}

void dlc_log_init(const char *tag, const char *log_path, const char *marker_path) {
    if (tag && tag[0] != '\0') {
        snprintf(g_tag, sizeof(g_tag), "%.31s", tag);
    }
    if (log_path && log_path[0] != '\0') {
        snprintf(g_log_path, sizeof(g_log_path), "%.255s", log_path);
    } else {
        snprintf(g_log_path, sizeof(g_log_path), "%s", DLC_LOG_DEFAULT_PATH);
    }

    const char *marker = (marker_path && marker_path[0] != '\0')
        ? marker_path : DLC_LOG_MARKER_PATH;
    struct stat st;
    g_debug_enabled = (DLC_DEBUG != 0) || (stat(marker, &st) == 0);
    g_has_start = 0;
    (void)uptime_ms();
}

bool dlc_log_is_debug(void) {
    return g_debug_enabled;
}

void dlc_log_set_max_bytes(size_t max_bytes) {
    if (max_bytes >= 256) {
        g_max_bytes = max_bytes;
    }
}

void dlc_log_shutdown(void) {
    /* File is opened/flushed per write so logs survive sudden panics or crashes. */
}

void dlc_logf(dlc_log_level_t level, const char *fmt, ...) {
    if (!fmt) {
        return;
    }
    if (level == DLC_LOG_DEBUG && !g_debug_enabled) {
        return;
    }

    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    char line[1152];
    int len = snprintf(line, sizeof(line), "[+%07lums][%s][%s] %s\n",
                       uptime_ms(), g_tag, level_name(level), msg);
    if (len <= 0) {
        return;
    }
    size_t write_len = (size_t)len < sizeof(line) ? (size_t)len : sizeof(line) - 1;

    fwrite(line, 1, write_len, stdout);
    fflush(stdout);

    if (g_debug_enabled) {
        rotate_if_needed();
        FILE *fp = fopen(g_log_path, "ab");
        if (fp) {
            fwrite(line, 1, write_len, fp);
            fclose(fp);
        }
    }
}
