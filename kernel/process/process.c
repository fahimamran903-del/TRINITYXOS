#include "process.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "../include/spinlock.h"
#include "../include/mutex.h"
#include "../include/memory.h"
#include "../include/string.h"
#include "../include/panic.h"
#include "../include/errno.h"
#include "../include/serial.h"
#include "../filesystem/vfs/vfs.h"

#define MAX_PROCESSES 4096
#define PROCESS_NAME_MAX_LEN 64
#define KERNEL_STACK_SIZE 16384 // 16KB

/*
 * PERBAIKAN: sebelumnya g_process_lock dan g_process_list_head hanya
 * di-`extern`-kan di sini tapi TIDAK PERNAH didefinisikan di manapun dalam
 * proyek -> "undefined reference" saat linking. process.c adalah pemilik
 * (owner) alami dari state ini, jadi definisinya sekarang ditaruh di sini;
 * modul lain (mis. scheduler.c) mengaksesnya lewat deklarasi extern di
 * process.h.
 *
 * TAMBAHAN (Hari 3, review poin #3 - locking): tipe g_process_lock diganti
 * dari spinlock_t polos menjadi mutex_t (spin-based + irqsafe, lihat
 * kernel/include/mutex.h). Sebelumnya spin_lock() biasa dipakai di sini
 * TANPA mematikan interrupt — kalau IRQ0 (timer) menyela tepat di tengah
 * critical section ini lalu schedule() juga mengambil lock yang sama pada
 * CPU yang sama, hasilnya self-deadlock. mutex_lock/unlock di sini (dan di
 * kernel/scheduler/scheduler.c) sekarang saling aman dipanggil dari
 * konteks manapun.
 */
mutex_t g_process_lock = MUTEX_INIT;
pcb_t* g_process_list_head = NULL;

uint64_t g_next_pid = 1; 
uint64_t g_process_count = 0; 

/* "Kernel pseudo-task" (PID 0) — lihat penjelasan panjang di process.h. */
static pcb_t g_kernel_task;
static bool g_kernel_task_ready = false;

extern pcb_t* get_current_process(void);

void process_release(pcb_t *process) {
    if (!process) return;
    for (int fd = 0; fd < PROCESS_MAX_FDS; fd++) {
        if (process->fd_table[fd].used) vfs_close(process, fd);
    }
    if (process->page_table_physical && !process->is_thread) {
        mmu_destroy_address_space(process->page_table_physical);
    }
    if (process->kernel_stack_base) {
        kfree((void*)process->kernel_stack_base);
    }
    object_release(&process->obj);
    kfree(process);
}

static void safe_strcpy(char* dest, const char* src, uint64_t n) {
    if (!dest || !src || n == 0) return; 
    uint64_t i;
    for (i = 0; i < n - 1 && src[i] != '\0'; i++) {
        dest[i] = src[i];
    }
    dest[i] = '\0';
}

/**
 * [FIX 4] stack_ok: Pemeriksaan Canary untuk Scheduler
 */
bool stack_ok(pcb_t* p) {
    if (!p || !p->kernel_stack_base) return false;
    return *((uint64_t*)p->kernel_stack_base) == STACK_CANARY;
}

void process_prime_stack(pcb_t* pcb, void* entry_point, uint64_t stack_top) {
    process_stack_frame_t* frame = (process_stack_frame_t*)(stack_top - sizeof(process_stack_frame_t));
    
    memset(frame, 0, sizeof(process_stack_frame_t));
    
    frame->rip = (uint64_t)entry_point;
    frame->cs = 0x08;      
    frame->rflags = 0x202; 
    frame->rsp = stack_top; 
    frame->ss = 0x10;      
    
    pcb->kernel_stack_ptr = (uint64_t)frame;
}

/**
 * process_create: Lock Granularity Diperkecil & SMP Safe
 */
pcb_t* process_create(const char* process_name, uint64_t parent_pid, void* entry_point) {
    if (!entry_point) return NULL; 

    /* [FIX 6] ALLOC di luar Lock (Mencegah Bottleneck) */
    pcb_t* new_process = (pcb_t*)kmalloc(sizeof(pcb_t));
    if (!new_process) return NULL;
    memset(new_process, 0, sizeof(pcb_t));
    mutex_init(&new_process->fd_lock);

    new_process->page_table_physical = mmu_create_address_space();
    if (!new_process->page_table_physical) {
        kfree(new_process);
        return NULL;
    }

    void* kstack = kmalloc(KERNEL_STACK_SIZE);
    if (!kstack) {
        mmu_destroy_address_space(new_process->page_table_physical);
        kfree(new_process);
        return NULL;
    }
    
    new_process->kernel_stack_base = (uint64_t)kstack;

    /* [FIX 3] Guard Page & Canary Logic
     * Stack tumbuh ke BAWAH. Overflow akan menembus 'base' menuju alamat yang lebih rendah.
     * Nantinya, area (base - PAGE_SIZE) harus di-map sebagai NO ACCESS.
     */
    *((uint64_t*)new_process->kernel_stack_base) = STACK_CANARY;

    uint64_t stack_top = (uint64_t)kstack + KERNEL_STACK_SIZE;
    stack_top &= ~0xFULL; 

    process_prime_stack(new_process, entry_point, stack_top);
    safe_strcpy(new_process->name, process_name ? process_name : "unknown", PROCESS_NAME_MAX_LEN);
    new_process->parent_pid = parent_pid;
    new_process->state = PROC_STATE_READY;
    new_process->priority = PRIORITY_DEFAULT;

    /* [FIX 1] CRITICAL SECTION: Hanya untuk insert & global state */
    mutex_lock(&g_process_lock);

    /* Validasi Limit & Race Condition di bawah Lock */
    if (g_process_count >= MAX_PROCESSES) {
        mutex_unlock(&g_process_lock);
        // Rollback alokasi
        kfree(kstack);
        mmu_destroy_address_space(new_process->page_table_physical);
        kfree(new_process);
        return NULL;
    }

    /* [FIX 5] Proteksi Overfow PID */
    if (g_next_pid == UINT64_MAX) {
        mutex_unlock(&g_process_lock);
        panic("CRITICAL: PID Exhaustion (Overflow)");
        return NULL;
    }

    new_process->pid = g_next_pid++;
    g_process_count++;

    object_init(&new_process->obj, OBJECT_TYPE_PROCESS, new_process->name, NULL);
    object_register(&new_process->obj);

    new_process->next = g_process_list_head;
    g_process_list_head = new_process;

    mutex_unlock(&g_process_lock);
    return new_process;
}

/**
 * process_terminate: Lifecyle yang presisi dan aman
 */
void process_terminate(uint64_t pid) {
    pcb_t* target_to_free = NULL;
    
    mutex_lock(&g_process_lock);
    
    pcb_t* current = g_process_list_head;
    pcb_t* prev = NULL;

    while (current) {
        if (current->pid == pid) {
            /* [FIX 2] Active Process tidak langsung dibunuh di memori */
            if (current == get_current_process()) {
                current->state = PROC_STATE_TERMINATING;
                mutex_unlock(&g_process_lock);
                return; // Tunggu giliran scheduler mengganti context, lalu Reaper yang membebaskannya
            }

            // Jika proses lain (Background/Blocked), bisa langsung DEAD dan Unlink
            current->state = PROC_STATE_DEAD;

            if (prev) prev->next = current->next;
            else g_process_list_head = current->next;

            target_to_free = current; 
            g_process_count--; // Kurangi counter di bawah lock
            break;
        }
        prev = current;
        current = current->next;
    }

    mutex_unlock(&g_process_lock);

    /* Bebaskan memori dengan aman di luar Lock */
    if (target_to_free) {
        process_release(target_to_free);
    }
}

/**
 * process_init: Inisialisasi subsistem proses.
 *
 * PERBAIKAN: dideklarasikan di process.h dan dipanggil dari kernel_main.c,
 * tapi sebelumnya tidak ada implementasinya di manapun dalam proyek ini
 * -> "undefined reference" saat linking.
 */
void process_init(void) {
    mutex_init(&g_process_lock);
    g_process_list_head = NULL;
    g_next_pid = 1;
    g_process_count = 0;

    /* TAMBAHAN (Hari 3): siapkan kernel pseudo-task (PID 0) — lihat
     * process_get_kernel_task(). Tidak lewat process_create() biasa karena
     * itu butuh entry_point/stack proses sungguhan (proses ini tidak
     * pernah benar-benar di-schedule, cuma pemilik fd_table untuk kode
     * yang jalan langsung dari kernel_main.c). */
    memset(&g_kernel_task, 0, sizeof(g_kernel_task));
    g_kernel_task.pid = 0;
    g_kernel_task.parent_pid = 0;
    safe_strcpy(g_kernel_task.name, "kernel", PROCESS_NAME_MAX_LEN);
    g_kernel_task.state = PROC_STATE_RUNNING;
    mutex_init(&g_kernel_task.fd_lock);
    g_kernel_task_ready = true;
}

pcb_t* process_get_kernel_task(void) {
    return g_kernel_task_ready ? &g_kernel_task : NULL;
}

/*
 * process_reserve_pid1_for_init: dipanggil TEPAT SEBELUM create_trinity_init()
 * dari kernel_main.c.
 *
 * BUG (ditemukan lewat audit boot log, bukan cuma kode): urutan boot yang
 * benar adalah idle -> trinity-init -> shell, TAPI self-test IPC yang
 * jalan sebelumnya (shared_memory_self_test() secara eksplisit) memanggil
 * process_create() dua kali untuk proses uji sementara ("shm_test_a/b"),
 * lalu process_terminate() keduanya sebelum kembali. Proses uji ini
 * benar-benar dibebaskan dari g_process_list_head (process_terminate()
 * unlink+free langsung karena bukan proses aktif) -- TAPI g_next_pid tidak
 * pernah mundur (memang seharusnya begitu, PID tidak boleh dipakai ulang
 * untuk proses yang MASIH hidup). Akibatnya waktu idle & trinity-init
 * akhirnya dibuat, penomoran sudah kepakai duluan: idle jadi PID lebih
 * dari 1, trinity-init jadi PID 4 -- padahal roadmap/audit secara eksplisit
 * mensyaratkan PID 1 == trinity-init secara harfiah, bukan cuma nama.
 *
 * Solusi yang paling minim risiko: TIDAK mengubah kebijakan "PID tidak
 * pernah dipakai ulang" untuk proses yang benar-benar hidup (itu properti
 * yang benar & sengaja dipertahankan) -- melainkan reset g_next_pid ke 1
 * hanya pada satu titik yang aman: setelah SEMUA self-test yang membuat
 * proses uji (shm, dst.) selesai dan proses ujinya sudah pasti dibebaskan,
 * tapi SEBELUM idle atau trinity-init dibuat. Fungsi ini memverifikasi
 * (di bawah lock) tidak ada proses PID 1 yang hidup sebelum reset --
 * kalau ada (mis. fungsi ini dipanggil dua kali atau di titik yang salah),
 * reset DIBATALKAN dan fungsi ini return false, supaya tidak pernah
 * terjadi dua proses berbeda mengklaim PID yang sama.
 */
bool process_reserve_pid1_for_init(void) {
    mutex_lock(&g_process_lock);
    for (pcb_t *cur = g_process_list_head; cur; cur = cur->next) {
        if (cur->pid == 1) {
            mutex_unlock(&g_process_lock);
            serial_puts("[process] process_reserve_pid1_for_init: PID 1 sudah dipakai, reset dibatalkan\n");
            return false;
        }
    }
    g_next_pid = 1;
    mutex_unlock(&g_process_lock);
    return true;
}

/* =========================================================================
 * TAMBAHAN (Hari 3, review poin #2): File Descriptor per-proses
 * ========================================================================= */

int process_fd_alloc(pcb_t *proc, struct vfs_node *node) {
    if (!proc || !node) return -EINVAL;

    mutex_lock(&proc->fd_lock);
    for (int fd = 0; fd < PROCESS_MAX_FDS; fd++) {
        if (!proc->fd_table[fd].used) {
            proc->fd_table[fd].node = node;
            proc->fd_table[fd].offset = 0;
            proc->fd_table[fd].used = true;
            mutex_unlock(&proc->fd_lock);
            return fd;
        }
    }
    mutex_unlock(&proc->fd_lock);
    return -EMFILE; /* tabel fd proses ini penuh */
}

struct vfs_node *process_fd_get(pcb_t *proc, int fd, uint64_t *offset_out) {
    if (!proc || fd < 0 || fd >= PROCESS_MAX_FDS) return NULL;

    mutex_lock(&proc->fd_lock);
    if (!proc->fd_table[fd].used) {
        mutex_unlock(&proc->fd_lock);
        return NULL;
    }
    struct vfs_node *node = proc->fd_table[fd].node;
    if (offset_out) *offset_out = proc->fd_table[fd].offset;
    mutex_unlock(&proc->fd_lock);
    return node;
}

int process_fd_set_offset(pcb_t *proc, int fd, uint64_t new_offset) {
    if (!proc || fd < 0 || fd >= PROCESS_MAX_FDS) return -EBADF;

    mutex_lock(&proc->fd_lock);
    if (!proc->fd_table[fd].used) {
        mutex_unlock(&proc->fd_lock);
        return -EBADF;
    }
    proc->fd_table[fd].offset = new_offset;
    mutex_unlock(&proc->fd_lock);
    return 0;
}

int process_fd_release(pcb_t *proc, int fd) {
    if (!proc || fd < 0 || fd >= PROCESS_MAX_FDS) return -EBADF;

    mutex_lock(&proc->fd_lock);
    if (!proc->fd_table[fd].used) {
        mutex_unlock(&proc->fd_lock);
        return -EBADF;
    }
    proc->fd_table[fd].node = NULL;
    proc->fd_table[fd].offset = 0;
    proc->fd_table[fd].used = false;
    mutex_unlock(&proc->fd_lock);
    return 0;
}

/* =========================================================================
 * TAMBAHAN (Tahap 1): Thread, Process Exit, User Mode
 * ========================================================================= */

pcb_t* thread_create(pcb_t *owner, void *entry_point) {
    if (!owner || !entry_point) return NULL;

    pcb_t *t = (pcb_t*)kmalloc(sizeof(pcb_t));
    if (!t) return NULL;
    memset(t, 0, sizeof(pcb_t));
    mutex_init(&t->fd_lock);

    t->is_thread = true;
    t->owner_process = owner;
    t->page_table_physical = owner->page_table_physical; /* berbagi address space */

    void *kstack = kmalloc(KERNEL_STACK_SIZE);
    if (!kstack) { kfree(t); return NULL; }
    t->kernel_stack_base = (uint64_t)kstack;
    *((uint64_t*)t->kernel_stack_base) = STACK_CANARY;

    uint64_t stack_top = ((uint64_t)kstack + KERNEL_STACK_SIZE) & ~0xFULL;
    process_prime_stack(t, entry_point, stack_top);

    safe_strcpy(t->name, owner->name, PROCESS_NAME_MAX_LEN);
    t->parent_pid = owner->pid;
    t->state = PROC_STATE_READY;
    t->priority = owner->priority;

    mutex_lock(&g_process_lock);
    if (g_next_pid == UINT64_MAX) { mutex_unlock(&g_process_lock); panic("PID Exhaustion"); return NULL; }
    t->pid = g_next_pid++;
    g_process_count++;
    t->next = g_process_list_head;
    g_process_list_head = t;
    mutex_unlock(&g_process_lock);

    return t;
}

void process_exit(int exit_code) {
    pcb_t *cur = get_current_process();
    if (!cur) return;
    cur->exit_code = exit_code;
    process_terminate(cur->pid); /* current process -> ditandai TERMINATING, direap scheduler */
}

/*
 * TAMBAHAN (Tahap 1): siapkan iret frame Ring3. Berbeda dari
 * process_prime_stack() biasa: CS/SS pakai selector user (RPL=3), dan RSP
 * di-set ke user_stack_top (virtual address DI DALAM address space proses
 * ini, bukan kernel_stack_top) — CPU otomatis pindah ke stack ini begitu
 * iretq mendarat di ring3.
 */
void process_prime_stack_user(pcb_t *pcb, void *entry_point, uint64_t user_stack_top) {
    process_stack_frame_t *frame = (process_stack_frame_t*)
        ((pcb->kernel_stack_base + KERNEL_STACK_SIZE - sizeof(process_stack_frame_t)) & ~0xFULL);

    memset(frame, 0, sizeof(process_stack_frame_t));
    frame->rip = (uint64_t)entry_point;
    frame->cs = 0x18 | 3;      /* GDT_USER_CODE, RPL=3 */
    frame->rflags = 0x202;
    frame->rsp = user_stack_top;
    frame->ss = 0x20 | 3;      /* GDT_USER_DATA, RPL=3 */

    pcb->kernel_stack_ptr = (uint64_t)frame;
    pcb->is_user = true;
    pcb->user_stack_top = user_stack_top;
}

void process_prime_stack_fork_child(pcb_t *child, const process_stack_frame_t *parent_frame) {
    process_stack_frame_t *frame = (process_stack_frame_t*)
        ((child->kernel_stack_base + KERNEL_STACK_SIZE - sizeof(process_stack_frame_t)) & ~0xFULL);

    *frame = *parent_frame;
    frame->rax = 0; /* konvensi fork(): anak melihat return value 0 */

    child->kernel_stack_ptr = (uint64_t)frame;
    child->is_user = true;
    child->user_stack_top = parent_frame->rsp;
}

int process_map_user_page(pcb_t *pcb, uint64_t vaddr, uint64_t paddr, bool writable) {
    if (!pcb) return -1;
    uint64_t flags = MMU_PAGE_USER | (writable ? MMU_PAGE_RW : 0);
    return mmu_map_page(pcb->page_table_physical, vaddr, paddr, flags);
}
