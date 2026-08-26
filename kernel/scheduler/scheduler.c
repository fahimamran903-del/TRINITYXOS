#include "../process/process.h"
#include "../include/mutex.h"
#include "../include/memory.h"
#include "../include/serial.h"
#include "../include/timer.h"
#include "../include/gdt.h"
#include "../include/panic.h"
#include "../include/errno.h"
#include "../tty/tty.h"
#include "../shell/shell.h"
#include "../network/net/net.h"
#include <stdint.h>

/*
 * TAMBAHAN (Tahap 1): Priority Scheduler + Idle Task + Zombie Reaping.
 * Sebelumnya: round-robin murni (abaikan 'priority' & 'state' sama sekali
 * -- proses BLOCKED/TERMINATING/DEAD tetap ikut dijadwalkan!), dan proses
 * yang exit (state TERMINATING) TIDAK PERNAH benar-benar dibebaskan
 * memorinya (tidak ada reaper).
 *
 * Algoritma: pilih prioritas TERTINGGI (angka terkecil) di antara proses
 * READY/RUNNING, lalu round-robin di antara proses pada prioritas itu saja
 * (mulai dari current->next, wrap-around).
 */

static pcb_t* g_current_running_process = NULL;
static pcb_t* g_idle_task = NULL;
static pcb_t* g_zombie_list = NULL; /* dipakai reuse field 'zombie_next' */

extern void switch_context(uint64_t new_stack, uint64_t new_cr3);

pcb_t* get_current_process(void) {
    return g_current_running_process;
}

static bool runnable(pcb_t *p) {
    return p && (p->state == PROC_STATE_READY || p->state == PROC_STATE_RUNNING);
}

/* Cari proses runnable berikutnya (priority-aware, round-robin dlm 1 level).
 * TIDAK mengambil lock sendiri — dipanggil dari schedule() yg sudah lock. */
static pcb_t* pick_next(void) {
    uint64_t best_priority = PRIORITY_LEVELS; /* lebih besar dari level manapun */
    for (pcb_t *p = g_process_list_head; p; p = p->next) {
        if (runnable(p) && p->priority < best_priority) best_priority = p->priority;
    }
    if (best_priority == PRIORITY_LEVELS) return NULL; /* tidak ada yg runnable */

    pcb_t *start = g_current_running_process ? g_current_running_process->next : g_process_list_head;
    for (pcb_t *p = start; p; p = p->next) {
        if (runnable(p) && p->priority == best_priority) return p;
    }
    for (pcb_t *p = g_process_list_head; p; p = p->next) {
        if (runnable(p) && p->priority == best_priority) return p;
    }
    return NULL;
}

static pcb_t *find_process_locked(pid_t pid) {
    for (pcb_t *p = g_process_list_head; p; p = p->next) {
        if (p->pid == pid) return p;
    }
    return NULL;
}

static void unlink_process_locked(pcb_t *process) {
    pcb_t *prev = NULL;
    for (pcb_t *cur = g_process_list_head; cur; cur = cur->next) {
        if (cur == process) {
            if (prev) prev->next = cur->next;
            else g_process_list_head = cur->next;
            g_process_count--;
            return;
        }
        prev = cur;
    }
}

static bool wait_matches(const pcb_t *parent, pid_t child_pid) {
    return parent->wait_active &&
           (parent->waiting_for_pid == 0 ||
            parent->waiting_for_pid == UINT64_MAX ||
            parent->waiting_for_pid == child_pid);
}

void schedule(uint64_t* stack_ptr) {
    mutex_lock(&g_process_lock);

    if (g_current_running_process) {
        g_current_running_process->kernel_stack_ptr = (uint64_t)stack_ptr;

        /* B6 FIX: cek stack canary SEBELUM schedule() berganti proses.
         * Sebelumnya stack_ok() sudah didefinisikan (kernel/process/process.c)
         * DAN canary 0xDEADBEEFCAFEBABE sudah ditulis ke kernel_stack_base
         * saat process_create() / thread_create(), TAPI tidak pernah dicek.
         * Akibatnya stack overflow kernel perlahan-lahan menimpa canary
         * tanpa dideteksi, sampai akhirnya korupsi data memori terjadi dan
         * sistem crash dengan gejala yang sangat membingungkan.
         *
         * Sekarang: setiap kali schedule() dipanggil (preempt), cek canary
         * proses yang akan diganti. Kalau canary tidak cocok, berarti stack
         * kernel proses tsb sudah overflow -> panic dengan informasi PID
         * supaya bisa di-debug. Ini meniru fungsi stack_guard di Linux. */
        if (!stack_ok(g_current_running_process)) {
            serial_puts("[PANIC] kernel stack overflow terdeteksi di PID=");
            serial_put_uint64(g_current_running_process->pid);
            serial_puts(" (canary 0xDEADBEEFCAFEBABE hilang)\n");
            /* Lepaskan lock dulu sebelum panic agar panic bisa mengambil lock lain bila perlu */
            mutex_unlock(&g_process_lock);
            panic("kernel stack overflow (canary corrupted)");
        }

        /* TAMBAHAN: reap proses yang minta exit (TERMINATING) SAAT kita
         * beralih menjauh darinya — pindahkan ke zombie list, JANGAN
         * kfree() di sini (masih konteks interrupt, allocator lock tidak
         * dijamin irqsafe untuk dipanggil bertumpuk). Pembebasan aktual
         * terjadi di scheduler_reap_zombies() dari idle loop. */
        if (g_current_running_process->state == PROC_STATE_TERMINATING) {
            g_current_running_process->state = PROC_STATE_DEAD;
            g_current_running_process->zombie_next = g_zombie_list;
            g_zombie_list = g_current_running_process;

            pcb_t *parent = find_process_locked(g_current_running_process->parent_pid);
            if (parent && parent->state == PROC_STATE_BLOCKED &&
                wait_matches(parent, g_current_running_process->pid)) {
                parent->state = PROC_STATE_READY;
            }
        }
    }

    pcb_t *next = pick_next();
    if (!next) next = g_idle_task; /* idle task selalu ada begitu scheduler_init_idle() dipanggil */
    if (!next) { mutex_unlock(&g_process_lock); return; } /* belum ada proses sama sekali */

    g_current_running_process = next;
    next->state = PROC_STATE_RUNNING;

    uint64_t new_stack = next->kernel_stack_ptr;
    uint64_t new_cr3 = next->page_table_physical;

    /*
     * G.1 FIX — Update TSS.RSP0 untuk proses 'next' SEBELUM switch_context().
     *
     * CPU memakai TSS.RSP0 untuk auto-switch kernel stack saat terjadi
     * transisi ring3 -> ring0 (interrupt atau int 0x80/syscall dari user
     * mode). Jika RSP0 tidak di-update ke stack kernel milik proses yang
     * akan berjalan berikutnya, interrupt/syscall dari proses tsb akan
     * mendarat di kernel stack proses LAIN yang sudah tidak terjadwal
     * -> korupsi stack -> crash/silent data corruption.
     *
     * Sebelumnya tss_set_rsp0() hanya dipanggil SATU kali (di
     * kernel/user/user_demo.c:48 untuk proses demo tunggal), sehingga
     * begitu ada >1 proses ring3 yang di-schedule, stack kernel saling
     * nimpa. Sekarang di-update di setiap schedule() sehingga RSP0 selalu
     * menunjuk ke kernel-stack-top proses 'next'.
     *
     * Aman untuk semua kasus:
     *   - Switch ke proses ring3: RSP0 = next->kernel_stack_base + SIZE,
     *     persis yang dipakai CPU saat interrupt/syscall berikutnya dari
     *     ring3 proses tsb.
     *   - Switch ke proses ring0 (idle task): RSP0 di-update tapi tidak
     *     pernah dipakai (tidak ada transisi ring3->ring0 dari ring0),
     *     jadi tidak ada efek samping.
     *
     * Nilai yang dipakai adalah TOP kernel stack (kernel_stack_base +
     * KERNEL_STACK_SIZE), BUKAN kernel_stack_ptr yang sedang tersimpan
     * (yang menunjuk ke tengah stack karena proses sedang di-preempt).
     * Saat interrupt/syscall baru masuk, hardware butuh stack KOSONG
     * untuk push iret frame + GPR, jadi harus top, bukan posisi RSP
     * saat ini.
     */
    tss_set_rsp0(next->kernel_stack_base + KERNEL_STACK_SIZE);

    mutex_unlock(&g_process_lock);
    switch_context(new_stack, new_cr3);
}

int64_t process_wait_prepare(pcb_t *parent, pid_t pid, int *status_out) {
    if (!parent) return -ECHILD;

    mutex_lock(&g_process_lock);

    pcb_t *zombie_prev = NULL;
    pcb_t *zombie = g_zombie_list;
    while (zombie) {
        if (!zombie->is_thread && zombie->parent_pid == parent->pid &&
            (pid == 0 || pid == UINT64_MAX || zombie->pid == pid)) {
            if (zombie_prev) zombie_prev->zombie_next = zombie->zombie_next;
            else g_zombie_list = zombie->zombie_next;
            unlink_process_locked(zombie);
            parent->wait_active = false;
            parent->waiting_for_pid = 0;
            if (status_out) *status_out = zombie->exit_code;
            pid_t child_pid = zombie->pid;
            mutex_unlock(&g_process_lock);
            process_release(zombie);
            return (int64_t)child_pid;
        }
        zombie_prev = zombie;
        zombie = zombie->zombie_next;
    }

    bool child_exists = false;
    for (pcb_t *child = g_process_list_head; child; child = child->next) {
        if (child->parent_pid == parent->pid && !child->is_thread &&
            (pid == 0 || pid == UINT64_MAX || child->pid == pid)) {
            child_exists = true;
            break;
        }
    }

    if (!child_exists) {
        parent->wait_active = false;
        parent->waiting_for_pid = 0;
        mutex_unlock(&g_process_lock);
        return -ECHILD;
    }

    parent->wait_active = true;
    parent->waiting_for_pid = pid;
    parent->state = PROC_STATE_BLOCKED;
    mutex_unlock(&g_process_lock);
    return 0;
}

void scheduler_reap_zombies(void) {
    mutex_lock(&g_process_lock);
    pcb_t *reap_list = NULL;
    pcb_t *prev = NULL;
    pcb_t *zombie = g_zombie_list;
    while (zombie) {
        pcb_t *next = zombie->zombie_next;
        pcb_t *parent = find_process_locked(zombie->parent_pid);
        bool parent_can_wait = !zombie->is_thread &&
                               zombie->parent_pid != 0 && parent &&
                               parent->state != PROC_STATE_DEAD &&
                               parent->state != PROC_STATE_TERMINATING;

        if (!parent_can_wait) {
            if (prev) prev->zombie_next = next;
            else g_zombie_list = next;
            unlink_process_locked(zombie);
            zombie->zombie_next = reap_list;
            reap_list = zombie;
        } else {
            prev = zombie;
        }
        zombie = next;
    }
    mutex_unlock(&g_process_lock);

    zombie = reap_list;
    while (zombie) {
        pcb_t *next = zombie->zombie_next;
        serial_puts("[scheduler] reaped PID="); serial_put_uint64(zombie->pid); serial_puts("\n");
        process_release(zombie);
        zombie = next;
    }
}

static void idle_task_entry(void) {
    while (1) {
        __asm__ __volatile__("sti; hlt");
        /* G.5: zombie reap, TTY, net, dan heartbeat sekarang
         * dijalankan oleh PID 1 (trinity-init). Idle task hanya
         * bertugas mengisi waktu kosong ketika tidak ada proses
         * runnable lainnya. */
    }
}

void scheduler_init_idle(void) {
    pcb_t *idle = process_create("idle", 0, (void*)idle_task_entry);
    if (!idle) return;
    idle->priority = PRIORITY_IDLE;
    g_idle_task = idle;
}
