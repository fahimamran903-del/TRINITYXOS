/* ELF64 loader, statis, PT_LOAD saja. Tidak dukung dynamic linking/PIE
 * relocation — cukup buat menjalankan binary static sederhana.
 *
 * G.3 FIX: Sekarang menghormati p_flags (PF_R/PF_W/PF_X) dari setiap
 * program header untuk menentukan permission halaman.
 *   - PF_X (execute) tanpa PF_W: R+X (code)
 *   - PF_W (writable): R+W (data, bss)
 *   - Jika tidak ada PF_X dan tidak ada PF_W: R saja (read-only data)
 *   - NX flag (PAGE_NX_FLAG) di-set untuk halaman NON-executable
 *   - RWX bersama dihindari kecuali ELF benar-benar memintanya
 */
#include "elf.h"
#include "../include/memory.h"
#include "../include/string.h"
#include "../include/serial.h"

#define EI_NIDENT 16
#define PT_LOAD 1

/* ELF segment permission flags */
#define PF_X 0x1
#define PF_W 0x2
#define PF_R 0x4

#ifndef EM_X86_64
#define EM_X86_64 62
#endif
#ifndef USER_ADDR_MIN
#define USER_ADDR_MIN 0x0000008000000000ULL
#endif
#ifndef USER_ADDR_MAX
#define USER_ADDR_MAX 0x00007FFFFFFFFFFFULL
#endif

typedef struct {
    uint8_t  e_ident[EI_NIDENT];
    uint16_t e_type, e_machine;
    uint32_t e_version;
    uint64_t e_entry, e_phoff, e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx;
} __attribute__((packed)) elf64_ehdr_t;

typedef struct {
    uint32_t p_type, p_flags;
    uint64_t p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align;
} __attribute__((packed)) elf64_phdr_t;

/* Konversi ELF p_flags ke TRINITY page flags (PAGE_USER_FLAG, PAGE_RW_FLAG, PAGE_NX_FLAG) */
static uint64_t elf_flags_to_page_flags(uint32_t p_flags) {
    uint64_t flags = PAGE_USER_FLAG; /* semua halaman user harus punya USER bit */

    bool is_exec  = (p_flags & PF_X) != 0;
    bool is_write = (p_flags & PF_W) != 0;

    if (is_write) {
        /* Data/bss segment: R+W, NX (tidak executable) */
        flags |= PAGE_RW_FLAG;
        flags |= PAGE_NX_FLAG;
    } else if (is_exec) {
        /* Code segment: R+X, tidak writable */
        /* Tidak set PAGE_RW_FLAG — W^X: code tidak boleh writable */
        /* Tidak set PAGE_NX_FLAG — ini executable */
    } else {
        /* Read-only data: R saja, NX */
        flags |= PAGE_NX_FLAG;
    }

    return flags;
}

bool elf_load(pcb_t *pcb, const uint8_t *data, uint64_t size, uint64_t *entry_out) {
    if (!pcb || !data || !entry_out || size < sizeof(elf64_ehdr_t)) return false;
    const elf64_ehdr_t *eh = (const elf64_ehdr_t*)data;

    /* Jangan hanya mengandalkan caller melakukan elf_validate().  elf_load()
     * juga merupakan API publik internal dan sebelumnya langsung
     * mendereference program-header table tanpa memastikan tabel itu berada
     * di dalam buffer.  ELF yang rusak bisa membuat kernel membaca melewati
     * buffer dan bahkan menghitung ukuran/range dengan overflow. */
    if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F') {
        serial_puts("[elf] bukan file ELF\n"); return false;
    }
    if (eh->e_ident[4] != 2 || eh->e_ident[5] != 1) {
        serial_puts("[elf] ELF bukan 64-bit little-endian\n"); return false;
    }
    if (eh->e_type != 2 || eh->e_machine != EM_X86_64) {
        serial_puts("[elf] executable bukan ET_EXEC x86_64\n"); return false;
    }
    if (eh->e_ehsize < sizeof(elf64_ehdr_t) || eh->e_phentsize < sizeof(elf64_phdr_t) ||
        eh->e_phnum == 0 || eh->e_phoff >= size) {
        serial_puts("[elf] header/program-header tidak valid\n"); return false;
    }
    uint64_t ph_total = (uint64_t)eh->e_phnum * (uint64_t)eh->e_phentsize;
    if (ph_total > size - eh->e_phoff) {
        serial_puts("[elf] program-header table di luar buffer\n"); return false;
    }

    const elf64_phdr_t *ph = (const elf64_phdr_t*)(data + eh->e_phoff);
    uint64_t image_end = 0;
    bool entry_in_exec = false;
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;

        /* Semua operasi range dilakukan dengan subtraction checks agar ELF
         * yang sengaja dibuat overflow tidak bisa membypass validasi. */
        if (ph[i].p_memsz < ph[i].p_filesz) {
            serial_puts("[elf] p_memsz < p_filesz\n"); return false;
        }
        if (ph[i].p_offset > size || ph[i].p_filesz > size - ph[i].p_offset) {
            serial_puts("[elf] segment file range di luar buffer\n"); return false;
        }
        if (ph[i].p_vaddr < USER_ADDR_MIN || ph[i].p_vaddr > USER_ADDR_MAX) {
            serial_puts("[elf] segment berada di luar user address space\n"); return false;
        }
        if (ph[i].p_memsz == 0) continue;
        if (ph[i].p_memsz - 1 > USER_ADDR_MAX - ph[i].p_vaddr) {
            serial_puts("[elf] segment melampaui user address space\n"); return false;
        }

        uint64_t vaddr_start = ph[i].p_vaddr & ~0xFFFULL;
        uint64_t mem_end = ph[i].p_vaddr + ph[i].p_memsz;
        uint64_t vaddr_end = (mem_end + 0xFFFULL) & ~0xFFFULL;
        if (vaddr_end < mem_end || vaddr_end < vaddr_start) {
            serial_puts("[elf] overflow alamat segment\n"); return false;
        }
        uint64_t num_pages = (vaddr_end - vaddr_start) / PAGE_SIZE;
        if (vaddr_end > image_end) image_end = vaddr_end;

        if ((ph[i].p_flags & PF_X) && eh->e_entry >= ph[i].p_vaddr &&
            eh->e_entry - ph[i].p_vaddr < ph[i].p_memsz) {
            entry_in_exec = true;
        }

        /* G.3: hitung page flags dari ELF p_flags, BUKAN hardcoded true (RW) */
        uint64_t page_flags = elf_flags_to_page_flags(ph[i].p_flags);

        for (uint64_t pgi = 0; pgi < num_pages; pgi++) {
            void *phys = pfa_alloc_page();
            if (!phys) { serial_puts("[elf] kehabisan memori fisik saat load segmen\n"); return false; }
            memset(phys, 0, PAGE_SIZE);

            uint64_t page_vaddr = vaddr_start + pgi * PAGE_SIZE;
            uint64_t seg_file_start = ph[i].p_vaddr;
            uint64_t seg_file_end = ph[i].p_vaddr + ph[i].p_filesz;
            uint64_t page_start = page_vaddr, page_end = page_vaddr + PAGE_SIZE;

            uint64_t copy_start = seg_file_start > page_start ? seg_file_start : page_start;
            uint64_t copy_end = seg_file_end < page_end ? seg_file_end : page_end;
            if (copy_end > copy_start) {
                uint64_t file_off = ph[i].p_offset + (copy_start - ph[i].p_vaddr);
                uint64_t page_off = copy_start - page_vaddr;
                memcpy((uint8_t*)phys + page_off, data + file_off, copy_end - copy_start);
            }

            if (mmu_map_page(pcb->page_table_physical, page_vaddr,
                             (uint64_t)phys, page_flags) != 0) {
                /* Page belum masuk page table, jadi harus dibebaskan di sini.
                 * Page-page yang sudah berhasil dipetakan tetap akan dibersihkan
                 * oleh process_terminate()/mmu_clear_user_space() di caller. */
                pfa_free_page(phys);
                serial_puts("[elf] gagal memetakan segment\n");
                return false;
            }
        }
    }

    if (!entry_in_exec) {
        serial_puts("[elf] entry point bukan bagian segment executable\n");
        return false;
    }

    *entry_out = eh->e_entry;
    pcb->user_brk_base = image_end;
    pcb->user_brk = image_end;
    /* mmap region: base tetap, di bawah user_stack_top exec (0x92...) dan
     * jauh di atas image/brk supaya tidak pernah tabrakan dengan heap yang
     * tumbuh lewat brk(). Lihat MMAP_BASE_VADDR di syscall.c. */
    pcb->user_mmap_next = 0x0000008000000000ULL;
    serial_puts("[elf] load ok, entry="); serial_put_uint64(eh->e_entry);
    /* Log permission info */
    serial_puts(" (W^X enforced)\n");
    return true;
}

/* B5 FIX: elf_validate — cek ELF header tanpa memuat segmen.
 *
 * Dipakai sys_exec() SEBELUM mmu_clear_user_space() supaya kalau file
 * bukan ELF valid, syscall bisa balik -1 ke userland dengan address space
 * lama yang masih utuh. Jika elf_load() yang dipakai dulu untuk validasi,
 * efek sampingnya adalah sebagian segmen mungkin sudah dipetakan ke address
 * space sebelum gagal -> korupsi parsial.
 *
 * Lihat kernel/syscall/syscall.c catatan B5 FIX. */
#ifndef ET_EXEC
#define ET_EXEC   2
#endif

bool elf_validate(const uint8_t *data, uint64_t size) {
    if (!data) return false;
    if (size < sizeof(elf64_ehdr_t)) {
        serial_puts("[elf_validate] buffer terlalu kecil untuk ELF header\n");
        return false;
    }

    const elf64_ehdr_t *eh = (const elf64_ehdr_t*)data;

    /* Magic: \x7F 'E' 'L' 'F' */
    if (eh->e_ident[0] != 0x7F ||
        eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L' ||
        eh->e_ident[3] != 'F') {
        serial_puts("[elf_validate] magic bytes tidak cocok (bukan ELF)\n");
        return false;
    }

    /* ELFCLASS64 */
    if (eh->e_ident[4] != 2) {
        serial_puts("[elf_validate] bukan ELF64 (EI_CLASS != 2)\n");
        return false;
    }

    /* Data encoding: ELFDATA2LSB (little-endian) = 1 */
    if (eh->e_ident[5] != 1) {
        serial_puts("[elf_validate] bukan little-endian (EI_DATA != 1)\n");
        return false;
    }

    /* e_type == ET_EXEC (statis). ET_DYN (3, PIE) belum didukung. */
    if (eh->e_type != ET_EXEC) {
        serial_puts("[elf_validate] bukan ET_EXEC (PIE/DYN belum didukung)\n");
        return false;
    }

    /* e_machine == EM_X86_64 */
    if (eh->e_machine != EM_X86_64) {
        serial_puts("[elf_validate] bukan x86_64 (EM_X86_64 != 62)\n");
        return false;
    }

    /* Pastikan program header table offset valid di dalam buffer */
    if (eh->e_phoff == 0 || eh->e_phoff >= size) {
        serial_puts("[elf_validate] program header offset tidak valid\n");
        return false;
    }

    /* Pastikan kita punya minimal 1 program header, dan tabel phdr muat di buffer */
    uint64_t ph_total = (uint64_t)eh->e_phnum * (uint64_t)eh->e_phentsize;
    if (eh->e_phnum == 0 || ph_total > size - eh->e_phoff) {
        serial_puts("[elf_validate] program header table melampaui buffer\n");
        return false;
    }

    return true;
}

#define ELF_USER_STACK_VADDR 0x0000009100000000ULL

pcb_t *elf_spawn_process(const char *name, const uint8_t *data, uint64_t size) {
    pcb_t *pcb = process_create(name, 0, (void*)0x1);
    if (!pcb) return NULL;

    uint64_t entry;
    if (!elf_load(pcb, data, size, &entry)) {
        /* G.9: cleanup pcb jika elf_load gagal — sebelumnya langsung
         * return NULL tanpa membebaskan process structure yang sudah
         * dialokasi (leak: pcb, kernel stack, page table). */
        process_terminate(pcb->pid);
        return NULL;
    }

    void *stack_phys = pfa_alloc_page();
    if (!stack_phys) {
        serial_puts("[elf] gagal alokasi stack user\n");
        process_terminate(pcb->pid);
        return NULL;
    }
    memset(stack_phys, 0, PAGE_SIZE);

    /* G.3: stack = R+W, NX (tidak executable) */
    uint64_t stack_flags = PAGE_USER_FLAG | PAGE_RW_FLAG | PAGE_NX_FLAG;
    mmu_map_page(pcb->page_table_physical, ELF_USER_STACK_VADDR, (uint64_t)stack_phys, stack_flags);

    process_prime_stack_user(pcb, (void*)entry, ELF_USER_STACK_VADDR + PAGE_SIZE - 16);
    return pcb;
}
