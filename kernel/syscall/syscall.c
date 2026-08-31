#include "syscall.h"
#include "../include/gdt.h"
#include "../include/idt.h"
#include "../include/serial.h"
#include "../include/memory.h"
#include "../include/user_access.h"
#include "../include/string.h"
#include "../include/errno.h"
#include "../console/console.h"
#include "../filesystem/vfs/vfs.h"
#include "../loader/elf.h"
#include "../ipc/pipe_vfs.h"
#include "../memory/paging.h"
extern void schedule(uint64_t *stack_ptr);
#include <stddef.h>

/* Base tetap region anonymous mmap per-proses; lihat elf.c (user_mmap_next
 * di-init ke nilai yang sama saat image di-load) dan komentar di
 * kernel/process/process.h dekat field user_mmap_next. */
#define MMAP_REGION_LIMIT 0x0000008F00000000ULL /* batas atas, jauh di bawah stack exec (0x92...) */

typedef int64_t (*syscall_fn)(uint64_t a1, uint64_t a2, uint64_t a3);
static syscall_fn g_syscall_table[SYSCALL_MAX] = {0};

static int64_t sys_exit_frame(process_stack_frame_t *frame) {
    pcb_t *proc = get_current_process();
    if (!proc) return -EINVAL;
    process_exit((int)frame->rdi);
    schedule((uint64_t*)frame);
    __builtin_unreachable();
}

/* G.2: sys_write sekarang memvalidasi pointer user sebelum dereference.
 * Sebelumnya: langsung (const char*)str_ptr dan akses s[i] — user bisa
 * memberikan pointer kernel dan membaca memory kernel. */
static int64_t sys_write(uint64_t str_ptr, uint64_t len, uint64_t a3) {
    (void)a3;

    /* Validasi: pointer harus di user space, len tidak overflow */
    if (!user_access_ok((const void*)str_ptr, len, false)) {
        serial_puts("[syscall] SYS_WRITE: pointer user tidak valid\n");
        return -EINVAL;
    }

    /* Salin ke buffer kernel dulu, baru cetak. Ini mencegah user mengubah
     * buffer di tengah-tengah operasi (TOCTOU). */
    char buf[256];
    uint64_t to_copy = len < sizeof(buf) ? len : sizeof(buf);
    uint64_t copied = copy_from_user(buf, (const void*)str_ptr, to_copy);
    if (copied == 0) return -EINVAL;

    for (uint64_t i = 0; i < copied; i++) {
        serial_putc(buf[i]);
        console_putchar(buf[i]);
    }
    return (int64_t)copied;
}

/* G.2: sys_read — validasi buffer user sebelum menulis kenya. */
static int64_t sys_read(uint64_t fd, uint64_t buf_ptr, uint64_t len) {
    pcb_t *proc = get_current_process();
    if (!proc) return -EINVAL;

    /* Validasi buffer user yang akan ditulis */
    if (!user_access_ok((void*)buf_ptr, len, true)) {
        return -EINVAL;
    }

    /* Baca ke buffer kernel dulu, lalu copy ke user */
    uint8_t kbuf[256];
    uint64_t to_read = len < sizeof(kbuf) ? len : sizeof(kbuf);
    int64_t n = vfs_read(proc, (int)fd, to_read, kbuf);
    if (n > 0) {
        copy_to_user((void*)buf_ptr, kbuf, (uint64_t)n);
    }
    return n;
}

/* G.2: sys_open — validasi path string dari user. */
static int64_t sys_open(uint64_t path_ptr, uint64_t a2, uint64_t a3) {
    (void)a2; (void)a3;
    pcb_t *proc = get_current_process();
    if (!proc) return -EINVAL;

    /* Validasi pointer path */
    if (!user_access_ok((const void*)path_ptr, 1, false)) {
        return -EINVAL;
    }

    /* Salin path ke kernel buffer */
    char path[256];
    uint64_t copied = strncpy_from_user(path, (const char*)path_ptr, sizeof(path));
    if (copied == 0) return -EINVAL;

    return vfs_open(proc, path);
}

static int64_t sys_close(uint64_t fd, uint64_t a2, uint64_t a3) {
    (void)a2; (void)a3;
    pcb_t *proc = get_current_process();
    if (!proc) return -EINVAL;
    return vfs_close(proc, (int)fd);
}

/*
 * sys_fork/sys_exec butuh akses langsung ke process_stack_frame_t (fork
 * buat nyalin seluruh register ring3 induk ke anak, exec buat nimpa
 * rip/rsp yang lagi kepake balik ke ring3) — gak cukup lewat signature
 * generik syscall_fn(a1,a2,a3). Makanya dua-duanya di-handle KHUSUS di
 * syscall_dispatch(), gak lewat g_syscall_table.
 */
static int64_t sys_fork(process_stack_frame_t *frame) {
    pcb_t *parent = get_current_process();
    if (!parent) return -1;

    pcb_t *child = process_create(parent->name, parent->pid, (void*)0x1);
    if (!child) return -1;

    if (!mmu_clone_user_space(child->page_table_physical, parent->page_table_physical)) {
        process_terminate(child->pid);
        return -ENOMEM;
    }
    child->user_brk_base = parent->user_brk_base;
    child->user_brk = parent->user_brk;
    child->user_mmap_next = parent->user_mmap_next;
    process_prime_stack_fork_child(child, frame);
    child->user_stack_top = parent->user_stack_top;

    serial_puts("[syscall] SYS_FORK: PID induk="); serial_put_uint64(parent->pid);
    serial_puts(" -> PID anak="); serial_put_uint64(child->pid); serial_puts("\n");

    return (int64_t)child->pid; /* induk liat PID anak; anak liat 0 (di-set process_prime_stack_fork_child) */
}

/* G.2: sys_exec — validasi path dari user sebelum dereference. */
#define MAX_ELF_SIZE (256 * 1024) /* 256KB — cukup untuk binary user awal */

static int64_t sys_exec(process_stack_frame_t *frame) {
    pcb_t *proc = get_current_process();
    if (!proc) return -1;

    const char *user_path = (const char*)frame->rdi;

    /* Validasi path pointer dari user */
    if (!user_access_ok(user_path, 1, false)) {
        serial_puts("[syscall] SYS_EXEC: path pointer tidak valid\n");
        return -EINVAL;
    }

    /* Salin path ke kernel buffer */
    char path[256];
    uint64_t copied = strncpy_from_user(path, user_path, sizeof(path));
    if (copied == 0) {
        serial_puts("[syscall] SYS_EXEC: path kosong atau tidak valid\n");
        return -EINVAL;
    }

    int fd = vfs_open(proc, path);
    if (fd < 0) { serial_puts("[syscall] SYS_EXEC: gagal buka file\n"); return -1; }

    /* Alokasi buffer dinamis untuk ELF — bukan static 64KB yang tidak
     * thread-safe dan bisa terlewat jika ELF > 64KB. */
    uint8_t *elf_buf = (uint8_t*)kmalloc(MAX_ELF_SIZE);
    if (!elf_buf) {
        vfs_close(proc, fd);
        serial_puts("[syscall] SYS_EXEC: gagal alokasi ELF buffer\n");
        return -ENOMEM;
    }

    int64_t total = 0, n;
    while ((n = vfs_read(proc, fd, MAX_ELF_SIZE - (uint64_t)total, elf_buf + total)) > 0) {
        total += n;
        if ((uint64_t)total >= MAX_ELF_SIZE) break;
    }
    vfs_close(proc, fd);

    /* B5 FIX: sebelumnya mmu_clear_user_space() dipanggil SEBELUM elf_load().
     * Jika elf_load() gagal setelahnya, address space user sudah kosong
     * (semua page table user dibebaskan), tapi syscall balik -1 ke userland.
     * Begitu iretq, prosesor lompat ke program LAMA yang RIP-nya sekarang
     * menunjuk ke halaman yang TIDAK lagi di-map -> instant page fault ->
     * process crash (atau malah korupsi kalau halaman kebetulan sudah
     * dipakai ulang).
     *
     * Sekarang: ELF di-load dulu ke buffer sementara, baru kalau berhasil,
     * clear user space, lalu petakan ulang code+stack program baru. Kalau
     * ELF gagal, address space LAMA masih utuh -> userland masih bisa jalan
     * (setidaknya return -1 dengan aman).
     *
     * Elf_load juga butuh address space baru yang masih utuh untuk memetakan
     * segmen ELF, jadi urutan yang benar adalah: clear dulu lalu load. Tapi
     * untuk menghindari masalah di atas, kita verifikasi ELF valid DULU
     * (header parsing) sebelum clear. Implementasi sederhana: parse ELF
     * header di tempat, validasi magic, baru kemudian clear+load+map. */
    
    /* Validasi ELF header SEBELUM mengubah address space apapun.
     * elf_validate() dideklarasikan di ../loader/elf.h (sudah di-include). */
    uint64_t entry;
    if (!elf_validate(elf_buf, (uint64_t)total)) {
        serial_puts("[syscall] SYS_EXEC: ELF header tidak valid\n");
        kfree(elf_buf);
        return -1;
    }

    /* Sekarang aman untuk clear user space — ELF pasti bisa di-load */
    mmu_clear_user_space(proc->page_table_physical);

    if (!elf_load(proc, elf_buf, (uint64_t)total, &entry)) {
        serial_puts("[syscall] SYS_EXEC: ELF gagal di-load (pasang setelah clear)\n");
        /* B5 mitigation: kalau elf_load gagal di sini (sudah clear), proses
         * tidak bisa lanjut. Bunuh proses lewat process_exit() — tidak aman
         * balik ke userland dengan address space kosong. */
        process_exit(0xDEAD);
        __builtin_unreachable();
        return -1;
    }

    void *stack_phys = pfa_alloc_page();
    if (!stack_phys) {
        /* B5 mitigation: OOM setelah clear — bunuh proses */
        process_exit(0xDEAD);
        __builtin_unreachable();
        return -1;
    }
    uint64_t user_stack_vaddr = 0x0000009200000000ULL;
    /* G.3: stack = R+W, NX */
    uint64_t stack_flags = PAGE_USER_FLAG | PAGE_RW_FLAG | PAGE_NX_FLAG;
    /* B1 FIX: mmu_map_page() signature is (uint64_t pml4_phys, ...), bukan
     * (pcb_t*, ...). Sebelumnya 'proc' (pcb_t*) dilewatkan sebagai argumen
     * pertama — GCC hanya warning (implicit cast pointer->uint64_t) tanpa
     * -Werror, tapi di runtime alamat PCB diinterpretasikan sebagai alamat
     * PML4 fisik, sehingga paging_map() menulis ke lokasi RAM sembarangan
     * tiap kali sys_exec dipanggil. Korupsi memori diam-diam.
     *
     * Argumen yang benar adalah proc->page_table_physical (alamat fisik
     * PML4 milik proses). */
    mmu_map_page(proc->page_table_physical, user_stack_vaddr,
                 (uint64_t)stack_phys, stack_flags);

    /* Timpa frame ring3 yang lagi kepake ini juga: begitu syscall_isr
     * balik lewat iretq, prosesor bakal lompat ke program BARU, bukan
     * balik ke instruksi setelah "int 0x80" punya program lama. */
    frame->rip = entry;
    frame->rsp = user_stack_vaddr + PAGE_SIZE - 16;
    proc->is_user = true;
    proc->user_stack_top = frame->rsp;

    /* Buffer ELF tidak lagi diperlukan setelah segmen di-petakan */
    kfree(elf_buf);

    serial_puts("[syscall] SYS_EXEC: proses PID="); serial_put_uint64(proc->pid);
    serial_puts(" ganti image, entry="); serial_put_uint64(entry); serial_puts("\n");

    return 0;
}

/* G.2: sys_getpid — tidak butuh validasi pointer (tidak menerima pointer). */
static int64_t sys_getpid(uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)a1; (void)a2; (void)a3;
    pcb_t *proc = get_current_process();
    return proc ? (int64_t)proc->pid : -1;
}

/* G.2: sys_brk — ganti user program break. */
static int64_t sys_brk(uint64_t new_brk, uint64_t a2, uint64_t a3) {
    (void)a2; (void)a3;
    pcb_t *proc = get_current_process();
    if (!proc || !proc->is_user || proc->user_brk_base == 0) return -EINVAL;
    if (new_brk == 0) return (int64_t)proc->user_brk;
    if (new_brk < proc->user_brk_base) return -EINVAL;

    uint64_t heap_limit = proc->user_stack_top > PAGE_SIZE
        ? proc->user_stack_top - PAGE_SIZE
        : USER_ADDR_MAX;
    if (new_brk >= heap_limit || new_brk > USER_ADDR_MAX) return -ENOMEM;

    uint64_t old_end = (proc->user_brk + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    uint64_t new_end = (new_brk + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);

    if (new_end > old_end) {
        uint64_t mapped_end = old_end;
        for (uint64_t vaddr = old_end; vaddr < new_end; vaddr += PAGE_SIZE) {
            if (paging_translate(proc->page_table_physical, vaddr) != 0) {
                for (uint64_t rollback = old_end; rollback < mapped_end; rollback += PAGE_SIZE) {
                    uint64_t phys = mmu_unmap_page(proc->page_table_physical, rollback);
                    if (phys) pfa_free_page((void*)phys);
                }
                return -ENOMEM;
            }

            void *phys = pfa_alloc_page();
            if (!phys) {
                for (uint64_t rollback = old_end; rollback < mapped_end; rollback += PAGE_SIZE) {
                    uint64_t mapped = mmu_unmap_page(proc->page_table_physical, rollback);
                    if (mapped) pfa_free_page((void*)mapped);
                }
                return -ENOMEM;
            }
            memset(phys, 0, PAGE_SIZE);
            if (mmu_map_page(proc->page_table_physical, vaddr, (uint64_t)phys,
                             PAGE_USER_FLAG | PAGE_RW_FLAG | PAGE_NX_FLAG) != 0) {
                pfa_free_page(phys);
                for (uint64_t rollback = old_end; rollback < mapped_end; rollback += PAGE_SIZE) {
                    uint64_t mapped = mmu_unmap_page(proc->page_table_physical, rollback);
                    if (mapped) pfa_free_page((void*)mapped);
                }
                return -ENOMEM;
            }
            mapped_end = vaddr + PAGE_SIZE;
        }
    } else if (new_end < old_end) {
        for (uint64_t vaddr = new_end; vaddr < old_end; vaddr += PAGE_SIZE) {
            uint64_t phys = mmu_unmap_page(proc->page_table_physical, vaddr);
            if (phys) pfa_free_page((void*)phys);
        }
    }

    proc->user_brk = new_brk;
    return (int64_t)new_brk;
}

/* SYS_MMAP: anonymous-only bump allocator per-proses (tidak ada MAP_FIXED,
 * tidak ada file-backed mapping — cukup untuk userland butuh memori
 * tambahan tanpa lewat brk()). a1=length (byte), a2=prot (bit0=PROT_READ
 * diabaikan karena user selalu butuh baca, bit1=PROT_WRITE, bit2=PROT_EXEC).
 * Return alamat virtual awal mapping, atau -errno. */
#define PROT_WRITE_BIT 0x2
#define PROT_EXEC_BIT  0x4
static int64_t sys_mmap(uint64_t length, uint64_t prot, uint64_t a3) {
    (void)a3;
    pcb_t *proc = get_current_process();
    if (!proc || !proc->is_user) return -EINVAL;
    if (length == 0) return -EINVAL;

    uint64_t pages = (length + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t start = (proc->user_mmap_next + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    uint64_t end = start + pages * PAGE_SIZE;
    if (end <= start || end > MMAP_REGION_LIMIT) return -ENOMEM;

    uint64_t flags = PAGE_USER_FLAG;
    flags |= (prot & PROT_WRITE_BIT) ? PAGE_RW_FLAG : 0;
    flags |= (prot & PROT_EXEC_BIT) ? 0 : PAGE_NX_FLAG; /* NX kecuali diminta exec (W^X: exec+write dilarang) */
    if ((prot & PROT_WRITE_BIT) && (prot & PROT_EXEC_BIT)) return -EINVAL; /* W^X */

    uint64_t mapped = start;
    for (uint64_t vaddr = start; vaddr < end; vaddr += PAGE_SIZE) {
        void *phys = pfa_alloc_page();
        if (!phys) {
            for (uint64_t rb = start; rb < mapped; rb += PAGE_SIZE) {
                uint64_t p = mmu_unmap_page(proc->page_table_physical, rb);
                if (p) pfa_free_page((void*)p);
            }
            return -ENOMEM;
        }
        memset(phys, 0, PAGE_SIZE);
        if (mmu_map_page(proc->page_table_physical, vaddr, (uint64_t)phys, flags) != 0) {
            pfa_free_page(phys);
            for (uint64_t rb = start; rb < mapped; rb += PAGE_SIZE) {
                uint64_t p = mmu_unmap_page(proc->page_table_physical, rb);
                if (p) pfa_free_page((void*)p);
            }
            return -ENOMEM;
        }
        mapped = vaddr + PAGE_SIZE;
    }

    proc->user_mmap_next = end;
    serial_puts("[syscall] SYS_MMAP: PID="); serial_put_uint64(proc->pid);
    serial_puts(" addr="); serial_put_uint64(start);
    serial_puts(" len="); serial_put_uint64(pages * PAGE_SIZE); serial_puts("\n");
    return (int64_t)start;
}

/* SYS_STAT: a1=path_ptr (user), a2=vfs_stat_t* (user, out). */
static int64_t sys_stat(uint64_t path_ptr, uint64_t out_ptr, uint64_t a3) {
    (void)a3;
    if (!user_access_ok((const void*)path_ptr, 1, false)) return -EINVAL;
    if (!user_access_ok((void*)out_ptr, sizeof(vfs_stat_t), true)) return -EINVAL;

    char path[256];
    if (strncpy_from_user(path, (const char*)path_ptr, sizeof(path)) == 0) return -EINVAL;

    vfs_stat_t st;
    int rc = vfs_stat(path, &st);
    if (rc != 0) return rc;

    if (copy_to_user((void*)out_ptr, &st, sizeof(st)) != sizeof(st)) return -EINVAL;
    return 0;
}

/* SYS_LSEEK: a1=fd, a2=offset (signed dikemas di uint64_t), a3=whence
 * (0=SEEK_SET, 1=SEEK_CUR, 2=SEEK_END). Return offset baru, atau -errno. */
#define SEEK_SET_ 0
#define SEEK_CUR_ 1
#define SEEK_END_ 2
static int64_t sys_lseek(uint64_t fd, uint64_t offset, uint64_t whence) {
    pcb_t *proc = get_current_process();
    if (!proc) return -EINVAL;

    uint64_t cur_offset = 0;
    struct vfs_node *node = process_fd_get(proc, (int)fd, &cur_offset);
    if (!node) return -EBADF;

    int64_t signed_offset = (int64_t)offset;
    int64_t new_offset;
    if (whence == SEEK_SET_) {
        new_offset = signed_offset;
    } else if (whence == SEEK_CUR_) {
        new_offset = (int64_t)cur_offset + signed_offset;
    } else if (whence == SEEK_END_) {
        new_offset = (int64_t)node->length + signed_offset;
    } else {
        return -EINVAL;
    }
    if (new_offset < 0) return -EINVAL;

    int rc = process_fd_set_offset(proc, (int)fd, (uint64_t)new_offset);
    if (rc != 0) return rc;
    return new_offset;
}

/* SYS_MKDIR: a1=path_ptr (user). */
static int64_t sys_mkdir(uint64_t path_ptr, uint64_t a2, uint64_t a3) {
    (void)a2; (void)a3;
    if (!user_access_ok((const void*)path_ptr, 1, false)) return -EINVAL;
    char path[256];
    if (strncpy_from_user(path, (const char*)path_ptr, sizeof(path)) == 0) return -EINVAL;
    return vfs_mkdir(path);
}

/* SYS_PIPE: a1=fds_ptr (user, int[2] out — fds[0]=read end, fds[1]=write end). */
static int64_t sys_pipe(uint64_t fds_ptr, uint64_t a2, uint64_t a3) {
    (void)a2; (void)a3;
    pcb_t *proc = get_current_process();
    if (!proc) return -EINVAL;
    if (!user_access_ok((void*)fds_ptr, sizeof(int) * 2, true)) return -EINVAL;

    int fds[2];
    int rc = pipe_vfs_create_pair(proc, fds);
    if (rc != 0) return rc;

    if (copy_to_user((void*)fds_ptr, fds, sizeof(fds)) != sizeof(fds)) {
        process_fd_release(proc, fds[0]);
        process_fd_release(proc, fds[1]);
        return -EINVAL;
    }
    serial_puts("[syscall] SYS_PIPE: PID="); serial_put_uint64(proc->pid);
    serial_puts(" rfd="); serial_put_uint64((uint64_t)fds[0]);
    serial_puts(" wfd="); serial_put_uint64((uint64_t)fds[1]); serial_puts("\n");
    return 0;
}

static int64_t sys_wait_frame(process_stack_frame_t *frame) {
    pcb_t *proc = get_current_process();
    if (!proc) return -ECHILD;
    uint64_t pid = frame->rdi;
    uint64_t status_ptr = frame->rsi;
    if (status_ptr && !user_access_ok((void*)status_ptr, sizeof(int), true)) return -EINVAL;

    for (;;) {
        int status = 0;
        int64_t result = process_wait_prepare(proc, (pid_t)pid, &status);
        if (result != 0) {
            if (result > 0 && status_ptr &&
                copy_to_user((void*)status_ptr, &status, sizeof(status)) != sizeof(status)) return -EINVAL;
            return result;
        }
        /* Blocked parent: switch using the SAME saved syscall frame.  Do not
         * invoke int 0x20 from ring3; vector 0x20 is intentionally DPL0. */
        schedule((uint64_t*)frame);
        /* When this process is made runnable again, schedule() restores this
         * frame and execution resumes here. */
    }
}

void syscall_init(void) {
    g_syscall_table[SYS_WRITE] = sys_write;
    g_syscall_table[SYS_READ] = sys_read;
    g_syscall_table[SYS_OPEN] = sys_open;
    g_syscall_table[SYS_CLOSE] = sys_close;
    g_syscall_table[SYS_GETPID] = sys_getpid;
    g_syscall_table[SYS_BRK] = sys_brk;
    g_syscall_table[SYS_MMAP] = sys_mmap;
    g_syscall_table[SYS_STAT] = sys_stat;
    g_syscall_table[SYS_LSEEK] = sys_lseek;
    g_syscall_table[SYS_MKDIR] = sys_mkdir;
    g_syscall_table[SYS_PIPE] = sys_pipe;
    /* SYS_FORK dan SYS_EXEC sengaja TIDAK dimasukkan ke tabel ini — lihat
     * catatan di atas sys_fork(); keduanya ditangani langsung di
     * syscall_dispatch() karena butuh akses ke process_stack_frame_t. */

    /* 0xEE = Present|DPL3|InterruptGate -> WAJIB DPL3 supaya ring3 boleh
     * memicu int 0x80 (default DPL0 akan #GP jika dipanggil dari ring3). */
    extern void syscall_isr(void);
    idt_set_gate(0x80, (void*)syscall_isr, 0xEE);
    serial_puts("[syscall] table + gate 0x80 terpasang.\n");
}

void syscall_dispatch(process_stack_frame_t *frame) {
    uint64_t num = frame->rax;

    if (num == SYS_EXIT) { (void)sys_exit_frame(frame); __builtin_unreachable(); }
    if (num == SYS_WAIT) { frame->rax = (uint64_t)sys_wait_frame(frame); return; }
    if (num == SYS_FORK) { frame->rax = (uint64_t)sys_fork(frame); return; }
    if (num == SYS_EXEC) { frame->rax = (uint64_t)sys_exec(frame); return; }

    if (num >= SYSCALL_MAX || !g_syscall_table[num]) {
        serial_puts("[syscall] nomor tidak dikenal: "); serial_put_uint64(num); serial_puts("\n");
        frame->rax = (uint64_t)-1;
        return;
    }
    frame->rax = (uint64_t)g_syscall_table[num](frame->rdi, frame->rsi, frame->rdx);
}
