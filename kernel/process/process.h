/*
 * TRINITY-X KERNEL PROJECT
 * kernel/process/process.h
 *
 * PERBAIKAN MENYELURUH: versi sebelumnya dari file ini rusak secara
 * struktural dan TIDAK MUNGKIN dikompilasi:
 *   - Include guard (#ifndef/#define TRINITYX_KERNEL_PROCESS_H) diletakkan
 *     DI TENGAH file, bukan di awal, sehingga beberapa baris di atasnya
 *     (termasuk enum process_state_t dan deklarasi stack_ok()) berada DI
 *     LUAR guard.
 *   - process_state_t dideklarasikan DUA KALI dengan isi berbeda
 *     (redefinition error).
 *   - stack_ok(pcb_t* p) dideklarasikan sebelum tipe pcb_t ada.
 *   - bool dipakai sebelum <stdbool.h> di-include (include-nya ada di
 *     bawah, setelah guard).
 *   - Prototipe process_create()/process_prime_stack() tidak cocok dengan
 *     signature asli di process.c (jumlah parameter berbeda).
 *   - pcb_t tidak punya field 'kernel_stack_base' padahal dipakai di
 *     process.c (stack_ok, process_create).
 * File ini ditulis ulang bersih dengan satu guard di awal, satu definisi
 * enum, dan signature yang cocok dengan implementasi di process.c.
 */

#ifndef TRINITYX_KERNEL_PROCESS_H
#define TRINITYX_KERNEL_PROCESS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "../include/spinlock.h"
#include "../include/mutex.h"

/* Konfigurasi Sistem */
#define KERNEL_STACK_SIZE       16384 // 16KB
#define PROCESS_NAME_MAX_LEN    64
#define DEFAULT_TIME_QUANTUM    20    // ms

/* TAMBAHAN (Hari 3, review poin #2): jumlah file descriptor MAKSIMUM per
 * proses. Sebelumnya VFS punya SATU tabel fd GLOBAL (kernel/filesystem/vfs/vfs.c)
 * yang dipakai bersama oleh seluruh sistem — tidak masalah selama hanya ada
 * "kernel space" sebagai satu-satunya pemakai, tapi begitu multitasking
 * sungguhan ada (banyak proses, masing-masing dengan fd 0/1/2/... miliknya
 * sendiri yang independen), tabel global akan bentrok/berantakan (fd 3 di
 * proses A bisa jadi merujuk file proses B). Sekarang fd_table jadi bagian
 * dari pcb_t setiap proses.
 */
#define PROCESS_MAX_FDS 16
#define PRIORITY_LEVELS 4  /* 0=tertinggi .. 3=terendah */
#define PRIORITY_DEFAULT 1
#define PRIORITY_IDLE (PRIORITY_LEVELS - 1)

/* Nilai sentinel penanda stack proses masih utuh (belum overflow). */
#define STACK_CANARY 0xDEADBEEFCAFEBABEULL

typedef uint64_t pid_t;

/* Forward declare saja — process.h SENGAJA tidak meng-include vfs.h supaya
 * tidak ada dependensi melingkar (vfs.c sudah meng-include process.h untuk
 * memakai pcb_t/process_fd_*). Layer proses tidak perlu tahu apapun soal
 * struktur internal vfs_node_t, cukup menyimpan pointernya. */
struct vfs_node;

/**
 * Status siklus hidup proses.
 */
typedef enum {
    PROC_STATE_CREATED = 0,
    PROC_STATE_READY,
    PROC_STATE_RUNNING,
    PROC_STATE_BLOCKED,
    PROC_STATE_TERMINATING, // Menunggu giliran switch sebelum benar-benar mati
    PROC_STATE_DEAD
} process_state_t;

/**
 * Stack Frame untuk Context Switch.
 * Harus sesuai dengan urutan 'pop' di kernel/arch/context.asm.
 */
typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    // Frame untuk IRETQ (Hardware context)
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t rsp;
    uint64_t ss;
} __attribute__((packed)) process_stack_frame_t;

/* Satu entri file descriptor milik SATU proses. */
typedef struct {
    struct vfs_node *node;
    uint64_t offset;
    bool used;
} process_fd_t;

/**
 * Process Control Block (PCB).
 * Align ke 64 bytes (Cache Line size) untuk performa akses memori optimal.
 */
#include "../object/object.h"

typedef struct process_control_block {
    object_t obj; // HARUS field pertama — pcb_t* bisa langsung di-cast ke object_t*
    pid_t pid;
    pid_t parent_pid;
    char name[PROCESS_NAME_MAX_LEN];

    process_state_t state;
    uint64_t priority;

    // Konteks Eksekusi
    uint64_t page_table_physical; // CR3
    uint64_t kernel_stack_base;   // Alamat dasar alokasi stack (untuk canary)
    uint64_t kernel_stack_ptr;    // RSP tersimpan saat context switch

    // Linkage
    struct process_control_block* next;

    // Stat
    uint64_t cpu_time_used;
    int exit_code;

    /* TAMBAHAN (Tahap 1): Thread — thread berbagi address space (CR3)
     * pemilik proses, punya kernel_stack sendiri. is_thread=true berarti
     * page_table_physical BUKAN milik sendiri (jangan di-destroy saat exit). */
    bool is_thread;
    struct process_control_block *owner_process;

    void *tls_data; // Thread-Local Storage, satu slot per thread/proses

    /* Zombie reaping: dipakai scheduler untuk daftar proses TERMINATING
     * yang siap dibebaskan (lihat kernel/scheduler/scheduler.c). */
    struct process_control_block *zombie_next;

    /* TAMBAHAN (Tahap 1): user mode. is_user=true -> proses ini punya
     * potongan memori virtual (user_stack_top) untuk berjalan di Ring3. */
    bool is_user;
    uint64_t user_stack_top;
    uint64_t user_brk_base;
    uint64_t user_brk;
    /* TAMBAHAN (syscall foundation): bump-allocator anonymous mmap.
     * region terpisah dari brk (heap) dan dari stack tetap exec (lihat
     * MMAP_BASE_VADDR di syscall.c) supaya tidak tabrakan. */
    uint64_t user_mmap_next;

    bool wait_active;
    pid_t waiting_for_pid;

    process_fd_t fd_table[PROCESS_MAX_FDS];
    mutex_t fd_lock;
} __attribute__((aligned(64))) pcb_t;

/* State global daftar proses, didefinisikan di kernel/process/process.c */
extern mutex_t g_process_lock;
extern pcb_t* g_process_list_head;
extern uint64_t g_process_count;

/* =========================================================================
 * API Fungsi
 * ========================================================================= */

/**
 * Membuat proses baru.
 * @param process_name Nama proses (disalin, boleh NULL).
 * @param parent_pid    PID proses induk (0 jika tidak ada).
 * @param entry_point   Alamat virtual di mana proses mulai dieksekusi.
 */
pcb_t* process_create(const char* process_name, uint64_t parent_pid, void* entry_point);

/**
 * Menghentikan dan membersihkan proses.
 */
void process_terminate(pid_t pid);

/**
 * Menginisialisasi "Fake Stack" agar proses siap di-schedule.
 */
void process_prime_stack(pcb_t* pcb, void* entry_point, uint64_t stack_top);

/**
 * Validasi Stack Canary — dipakai scheduler untuk mendeteksi stack overflow.
 */
bool stack_ok(pcb_t* p);

/**
 * Mendapatkan proses yang sedang berjalan saat ini (Helper).
 */
pcb_t* get_current_process(void);

/**
 * Inisialisasi scheduler dan subsystem proses.
 */
void process_init(void);

/*
 * TAMBAHAN (Hari 3): "kernel pseudo-task" (PID 0) — proses semu yang
 * merepresentasikan kernel space itu sendiri, dipakai sebagai pemilik file
 * descriptor untuk kode yang berjalan LANGSUNG dari kernel_main.c/self-test
 * (belum ada proses user sungguhan yang di-schedule pada tahap ini). Dengan
 * begini VFS TIDAK PERNAH punya tabel fd global tersembunyi — bahkan
 * "kernel" pun secara eksplisit adalah satu proses dengan fd_table
 * miliknya sendiri, persis desain UNIX asli (PID 0/1).
 */
pcb_t* process_get_kernel_task(void);

/* Reset penomoran PID ke 1 SEKALI, di titik aman sebelum trinity-init
 * dibuat (dipanggil dari kernel_main.c, lihat komentar panjang di
 * process.c). Return true kalau reset berhasil (tidak ada proses PID 1
 * yang hidup saat ini), false kalau dibatalkan demi keamanan. */
bool process_reserve_pid1_for_init(void);

/* =========================================================================
 * API File Descriptor per-proses (dipakai oleh kernel/filesystem/vfs/vfs.c)
 * ========================================================================= */

/* Cari slot fd kosong di 'proc', kaitkan ke 'node', return nomor fd (>=0)
 * atau -EMFILE jika tabel fd proses ini penuh. */
int process_fd_alloc(pcb_t *proc, struct vfs_node *node);

/* Ambil node & offset saat ini untuk fd 'fd' milik 'proc'. Return NULL
 * jika fd tidak valid/tidak dipakai. */
struct vfs_node *process_fd_get(pcb_t *proc, int fd, uint64_t *offset_out);

/* Set offset baru untuk fd 'fd' milik 'proc'. Return 0 sukses, -EBADF jika
 * fd tidak valid. */
int process_fd_set_offset(pcb_t *proc, int fd, uint64_t new_offset);

/* Lepaskan fd 'fd' milik 'proc' (tidak menutup node itu sendiri — itu
 * tanggung jawab pemanggil/VFS). Return 0 sukses, -EBADF jika tidak valid. */
int process_fd_release(pcb_t *proc, int fd);

/* =========================================================================
 * TAMBAHAN (Tahap 1): Thread, Process Exit, Priority, Idle, User Mode
 * ========================================================================= */

/* Thread baru milik 'owner' (berbagi CR3 owner). Return NULL jika owner NULL
 * atau alokasi gagal. */
pcb_t* thread_create(pcb_t *owner, void *entry_point);

/* Dipanggil DARI DALAM proses yang sedang berjalan (voluntary exit, mis.
 * lewat syscall sys_exit). Menandai TERMINATING; pembebasan aktual terjadi
 * lewat scheduler_reap_zombies() di luar konteks interrupt. */
void process_exit(int exit_code);

/* Lepaskan resource PCB yang sudah dilepas dari process/zombie list. */
void process_release(pcb_t *process);

/* Return PID child yang sudah selesai, 0 jika caller diblokir menunggu,
 * atau -ECHILD jika tidak ada child yang cocok. pid=0 atau pid=-1 berarti
 * child mana saja. */
int64_t process_wait_prepare(pcb_t *parent, pid_t pid, int *status_out);

/* Bebaskan semua proses berstatus DEAD di zombie list. Panggil dari idle
 * loop (konteks normal, BUKAN dari interrupt) — kfree/mmu_destroy tidak
 * aman dipanggil dari dalam handler interrupt. */
void scheduler_reap_zombies(void);

/* Buat & jadwalkan idle task permanen (prioritas terendah, hlt selamanya)
 * supaya scheduler selalu punya sesuatu untuk dijalankan. */
void scheduler_init_idle(void);

/* Siapkan iret frame untuk proses Ring3 (CS/SS = user selector | RPL 3). */
void process_prime_stack_user(pcb_t *pcb, void *entry_point, uint64_t user_stack_top);

/* Salin frame ring3 milik 'parent_frame' ke stack kernel 'child', dengan
 * rax dipaksa 0 (konvensi fork(): anak liat return value 0, induk liat
 * PID anak). Dipake sys_fork() supaya anak melanjutkan eksekusi persis di
 * titik yang sama dengan induknya saat memanggil fork(). */
void process_prime_stack_fork_child(pcb_t *child, const process_stack_frame_t *parent_frame);

/* Petakan satu halaman fisik 'paddr' ke 'vaddr' pada address space milik
 * 'pcb' dengan flag USER (dipakai membangun proses demo Ring3). */
int process_map_user_page(pcb_t *pcb, uint64_t vaddr, uint64_t paddr, bool writable);

#endif /* TRINITYX_KERNEL_PROCESS_H */
