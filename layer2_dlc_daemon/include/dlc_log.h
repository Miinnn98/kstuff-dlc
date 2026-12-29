// layer2_dlc_daemon/include/dlc_log.h — Structured debug logger with size-capped file sink
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifndef DLC_DEBUG
#define DLC_DEBUG 0
#endif

#define DLC_LOG_DEFAULT_PATH "/data/kstuff-dlc.log"
#define DLC_LOG_MARKER_PATH  "/data/kstuff-dlc.debug"
#define DLC_LOG_MAX_BYTES    (512U * 1024U)

typedef enum {
    DLC_LOG_ERROR = 0,
    DLC_LOG_WARN  = 1,
    DLC_LOG_INFO  = 2,
    DLC_LOG_DEBUG = 3,
} dlc_log_level_t;

/*
 * Initialize logging for `tag` (e.g. "launcher" or "dlc_daemon").
 * File logging to `log_path` (or DLC_LOG_DEFAULT_PATH if NULL) activates when
 * DLC_DEBUG != 0 or when `marker_path` (or DLC_LOG_MARKER_PATH) exists.
 */
void dlc_log_init(const char *tag, const char *log_path, const char *marker_path);

/* Check whether verbose/file debug logging is currently active. */
bool dlc_log_is_debug(void);

/* Override file logging path and force-enable debug mode (primarily for host tests). */
void dlc_log_set_max_bytes(size_t max_bytes);

/* Close active log file descriptor if open. */
void dlc_log_shutdown(void);

/* Log a formatted message to stdout and (when debug active) to the rotating log file. */
void dlc_logf(dlc_log_level_t level, const char *fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
