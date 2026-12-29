// launcher/main.c — Multi-ELF sequential launcher for kstuff-dlc (PS5 14.00-14.42)
// Embeds Layer 1 (kstuff.elf) and Layer 2 (dlc_daemon.elf) into a single ELF.

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>

extern const uint8_t _binary_kstuff_elf_start[];
extern const uint8_t _binary_kstuff_elf_end[];
extern const uint8_t _binary_dlc_daemon_elf_start[];
extern const uint8_t _binary_dlc_daemon_elf_end[];

/* Provided by PS5 Payload SDK elfldr / payload runtime */
extern int elfldr_spawn(const char *name, const uint8_t *elf, size_t size);

static int launch_embedded(const char *tag, const uint8_t *start, const uint8_t *end) {
    size_t sz = (size_t)(end - start);
    if (sz < 64) {
        printf("[kstuff-dlc] %s: invalid or empty embedded ELF (%zu bytes)\n", tag, sz);
        return -1;
    }
    int pid = elfldr_spawn(tag, start, sz);
    if (pid < 0) {
        printf("[kstuff-dlc] %s: failed to spawn (err=%d)\n", tag, pid);
        return -1;
    }
    printf("[kstuff-dlc] %s: spawned (pid=%d, %zu bytes)\n", tag, pid, sz);
    return pid;
}

int main(void) {
    printf("[kstuff-dlc] starting unified 14.00-14.42 payload\n");

    int kstuff_pid = launch_embedded("kstuff", _binary_kstuff_elf_start, _binary_kstuff_elf_end);
    if (kstuff_pid < 0) {
        return 1;
    }

    /* Allow Layer 1 (kstuff) to initialize IDT/UELF/A53 before Layer 2 hooks SceShellCore. */
    usleep(500000);

    int dlc_pid = launch_embedded("dlc_daemon", _binary_dlc_daemon_elf_start, _binary_dlc_daemon_elf_end);
    if (dlc_pid < 0) {
        printf("[kstuff-dlc] warning: Layer 2 failed; Layer 1 native FPKG/DLC remains active\n");
        return 0;
    }

    printf("[kstuff-dlc] both layers active\n");
    return 0;
}
