/* launcher/payloads.S — Embeds source-built Layer 1 (kstuff.elf) and Layer 2 (dlc_daemon.elf) */

.section .rodata

.global _binary_kstuff_elf_start
.global _binary_kstuff_elf_end
.align 16
_binary_kstuff_elf_start:
.incbin "../layer1_kstuff/kstuff.elf"
_binary_kstuff_elf_end:

.global _binary_dlc_daemon_elf_start
.global _binary_dlc_daemon_elf_end
.align 16
_binary_dlc_daemon_elf_start:
.incbin "../layer2_dlc_daemon/build/dlc_daemon.elf"
_binary_dlc_daemon_elf_end:
