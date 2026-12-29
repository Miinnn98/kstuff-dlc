// launcher/main.c — Multi-ELF sequential launcher for kstuff-dlc (PS5 14.00-14.42)
// Embeds Layer 1 (kstuff.elf) and Layer 2 (dlc_daemon.elf) into a single ELF
// and spawns each in its own isolated process via local elfldr (127.0.0.1:9021).

#include "dlc_log.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

extern const uint8_t _binary_kstuff_elf_start[];
extern const uint8_t _binary_kstuff_elf_end[];
extern const uint8_t _binary_dlc_daemon_elf_start[];
extern const uint8_t _binary_dlc_daemon_elf_end[];

#define ELFLDR_HOST       "127.0.0.1"
#define ELFLDR_PORT       9021
#define ELFLDR_MAX_TRIES  5
#define ELFLDR_RETRY_US   200000U

static int connect_with_retry(const char *tag, const struct sockaddr_in *addr) {
    for (int attempt = 1; attempt <= ELFLDR_MAX_TRIES; attempt++) {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) {
            dlc_logf(DLC_LOG_ERROR, "%s: socket() failed (errno=%d: %s)",
                     tag, errno, strerror(errno));
            return -1;
        }
        if (connect(fd, (const struct sockaddr *)addr, sizeof(*addr)) == 0) {
            if (attempt > 1) {
                dlc_logf(DLC_LOG_DEBUG, "%s: connected to %s:%d on attempt %d",
                         tag, ELFLDR_HOST, ELFLDR_PORT, attempt);
            }
            return fd;
        }
        int err = errno;
        close(fd);
        dlc_logf(DLC_LOG_WARN, "%s: connect(%s:%d) attempt %d/%d failed (errno=%d: %s)",
                 tag, ELFLDR_HOST, ELFLDR_PORT, attempt, ELFLDR_MAX_TRIES, err, strerror(err));
        if (attempt < ELFLDR_MAX_TRIES) {
            usleep(ELFLDR_RETRY_US);
        }
    }
    return -1;
}

static int spawn_via_elfldr(const char *tag, const uint8_t *start, const uint8_t *end) {
    size_t sz = (size_t)(end - start);
    if (sz < 64 || start[0] != 0x7f || start[1] != 'E' || start[2] != 'L' || start[3] != 'F') {
        dlc_logf(DLC_LOG_ERROR, "%s: invalid embedded ELF (%zu bytes, magic=%02x%02x%02x%02x)",
                 tag, sz, sz > 0 ? start[0] : 0, sz > 1 ? start[1] : 0,
                 sz > 2 ? start[2] : 0, sz > 3 ? start[3] : 0);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(ELFLDR_PORT);
    inet_pton(AF_INET, ELFLDR_HOST, &addr.sin_addr);

    int fd = connect_with_retry(tag, &addr);
    if (fd < 0) {
        return -1;
    }

    size_t sent = 0;
    while (sent < sz) {
        ssize_t n = send(fd, start + sent, sz - sent, 0);
        if (n <= 0) {
            dlc_logf(DLC_LOG_ERROR, "%s: send() failed at %zu/%zu (errno=%d: %s)",
                     tag, sent, sz, errno, strerror(errno));
            close(fd);
            return -1;
        }
        sent += (size_t)n;
    }

    close(fd);
    dlc_logf(DLC_LOG_INFO, "%s: dispatched (%zu bytes)", tag, sz);
    return 0;
}

int main(void) {
    /* Ignore SIGPIPE so a dropped elfldr socket returns EPIPE instead of killing launcher. */
    signal(SIGPIPE, SIG_IGN);
    dlc_log_init("launcher", DLC_LOG_DEFAULT_PATH, DLC_LOG_MARKER_PATH);
    dlc_logf(DLC_LOG_INFO, "starting unified 14.00-14.42 payload (debug=%d, file_log=%d)",
             DLC_DEBUG, dlc_log_is_debug() ? 1 : 0);

    if (spawn_via_elfldr("kstuff", _binary_kstuff_elf_start, _binary_kstuff_elf_end) < 0) {
        dlc_logf(DLC_LOG_ERROR, "Layer 1 failed to dispatch; aborting");
        dlc_log_shutdown();
        return 1;
    }

    /* Allow Layer 1 (kstuff) to initialize IDT/UELF/A53 before Layer 2 starts. */
    dlc_logf(DLC_LOG_DEBUG, "waiting 500ms for Layer 1 init before launching Layer 2");
    usleep(500000);

    if (spawn_via_elfldr("dlc_daemon", _binary_dlc_daemon_elf_start, _binary_dlc_daemon_elf_end) < 0) {
        dlc_logf(DLC_LOG_WARN, "Layer 2 failed to dispatch; Layer 1 native FPKG/DLC remains active");
        dlc_log_shutdown();
        return 0;
    }

    dlc_logf(DLC_LOG_INFO, "both layers dispatched successfully");
    dlc_log_shutdown();
    return 0;
}
