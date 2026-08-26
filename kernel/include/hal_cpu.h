/* TRINITY-X — kernel/include/hal_cpu.h
 * HAL CPU: bungkus operasi CPU arch-specific (x86_64 sekarang) di balik
 * API netral-arsitektur. Kode lapisan atas (scheduler, kernel_main) panggil
 * hal_cpu_*, TIDAK PERNAH "cli"/"hlt"/"sti" langsung — supaya port ke
 * arsitektur lain (ARM64 dst) nanti cuma ganti isi kernel/hal/cpu/, bukan
 * ubah pemanggilnya. JUJUR: implementasi saat ini 1:1 x86_64 (inline asm),
 * belum benar-benar diuji di arsitektur lain (belum ada backend kedua).
 */
#ifndef TRINITYX_HAL_CPU_H
#define TRINITYX_HAL_CPU_H

void hal_cpu_enable_interrupts(void);
void hal_cpu_disable_interrupts(void);
void hal_cpu_halt(void);              /* satu instruksi "tunggu interrupt" (hlt) */
void hal_cpu_halt_forever(void);      /* cli; loop hlt selamanya — dipakai panic() */

#endif
