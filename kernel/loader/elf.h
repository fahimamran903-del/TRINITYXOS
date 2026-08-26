#ifndef TRINITYX_ELF_H
#define TRINITYX_ELF_H
#include <stdint.h>
#include <stdbool.h>
#include "../process/process.h"

/* Muat ELF64 statis (dari buffer di memori, sudah dibaca lewat VFS) ke
 * address space 'pcb'. Return true kalau sukses, entry_out diisi alamat
 * virtual entry point (dari e_entry, dipakai process_prime_stack_user). */
bool elf_load(pcb_t *pcb, const uint8_t *data, uint64_t size, uint64_t *entry_out);

/* B5 FIX: Validasi ELF header saja TANPA memuat segmen — dipakai sys_exec()
 * untuk mengecek apakah file yang baru dibaca adalah ELF yang valid SEBELUM
 * mmu_clear_user_space() dipanggil. Jika file bukan ELF valid, address space
 * lama masih utuh, userland masih bisa lanjut (menerima return -1).
 *
 * Cek yang dilakukan:
 *   - Magic bytes \x7FELF
 *   - ELFCLASS64 (EI_CLASS = 2)
 *   - e_type == ET_EXEC (2) - belum dukung ET_DYN
 *   - e_machine == EM_X86_64 (62)
 *   - ukuran buffer minimal sizeof(Elf64_Ehdr)
 *
 * Tidak ada efek samping - tidak mengubah address space. */
bool elf_validate(const uint8_t *data, uint64_t size);

/* Bikin proses baru langsung dari buffer ELF (biasanya hasil vfs_read).
 * Membuat address space, load segmen, siapkan stack user, primed utk
 * langsung bisa dijadwalkan lewat scheduler. */
pcb_t *elf_spawn_process(const char *name, const uint8_t *data, uint64_t size);

#endif
