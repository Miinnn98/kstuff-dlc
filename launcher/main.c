// launcher/main.c — Multi-ELF sequential launcher for kstuff-dlc (PS5 14.00-14.42)
// Embeds Layer 1 (kstuff.elf) and Layer 2 (dlc_daemon.elf) into a single ELF
// and spawns each in its own isolated process via local elfldr (127.0.0.1:9021).

#include <arpa/inet.h>
#include <netinet/in.h>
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

#define ELFLDR_HOST "127.0.0.1"
#define ELFLDR_PORT 9021

static int spawn_via_elfldr(const char *tag, const uint8_t *start, const uint8_t *end) {
    size_t sz = (size_t)(end - start);
    if (sz < 64) {
        printf("[kstuff-dlc] %s: invalid embedded ELF (%zu bytes)\n", tag, sz);
        return -1;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        printf("[kstuff-dlc] %s: socket() failed\n", tag);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(ELFLDR_PORT);
    inet_pton(AF_INET, ELFLDR_HOST, &addr.sin_addr);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        printf("[kstuff-dlc] %s: connect(%s:%d) failed\n", tag, ELFLDR_HOST, ELFLDR_PORT);
        close(fd);
        return -1;
    }

    size_t sent = 0;
    while (sent < sz) {
        ssize_t n = send(fd, start + sent, sz - sent, 0);
        if (n <= 0) {
            printf("[kstuff-dlc] %s: send() failed at %zu/%zu\n", tag, sent, sz);
            close(fd);
            return -1;
        }
        sent += (size_t)n;
    }

    close(fd);
    printf("[kstuff-dlc] %s: dispatched (%zu bytes)\n", tag, sz);
    return 0;
}

int main(void) {
    printf("[kstuff-dlc] starting unified 14.00-14.42 payload\n");

    if (spawn_via_elfldr("kstuff", _binary_kstuff_elf_start, _binary_kstuff_elf_end) < 0) {
        return 1;
    }

    /* Allow Layer 1 (kstuff) to initialize IDT/UELF/A53 before Layer 2 starts. */
    usleep(500000);

    if (spawn_via_elfldr("dlc_daemon", _binary_dlc_daemon_elf_start, _binary_dlc_daemon_elf_end) < 0) {
        printf("[kstuff-dlc] warning: Layer 2 failed; Layer 1 native FPKG/DLC remains active\n");
        return 0;
    }

    printf("[kstuff-dlc] both layers active\n");
    return 0;
}
