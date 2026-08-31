/*
 * TRINITY-X KERNEL PROJECT
 * kernel/system/trinity_init.c
 *
 * G.5: trinity-init — PID 1, proses pertama yang menggantikan shell
 * sebagai de-facto init.
 *
 * Filosofi TRINITY:
 *   - PID 1 (trinity-init) adalah induk semua proses user
 *   - trinity-init menginisialisasi service manager lalu memasuki
 *     loop utama yang menangani: shell, zombie reaping, service update
 *   - Shell TIDAK lagi menjadi init — shell adalah SERVICE yang
 *     dijalankan oleh/lewat trinity-init
 *
 * Arsitektur boot:
 *   Bootloader -> Kernel -> kernel_main() -> scheduler_init_idle()
 *     -> create_trinity_init() [PID 1] -> scheduler takes over
 *     -> trinity_init_entry() runs as PID 1
 *     -> service_manager_init() -> start shell service
 *     -> main loop (reap zombies, update services, handle input)
 */

#include "../process/process.h"
#include "../include/serial.h"
#include "../include/timer.h"
#include "../tty/tty.h"
#include "../shell/shell.h"
#include "../network/net/net.h"
#include "services/service_manager.h"
#include "services/service_types.h"
#include <stdint.h>

/*
 * trinity_init_entry: entry point PID 1.
 * Dijalankan sebagai proses kernel (ring0) oleh scheduler.
 * Tidak pernah return — loop forever.
 */
static void trinity_init_entry(void) {
    serial_puts("[trinity-init] PID 1 started\n");

    /*
     * Inisialisasi service manager.
     * Service framework self-test sudah dilakukan di kernel_main
     * sebelum scheduler aktif — di sini kita init production instance.
     */
    service_manager_init();
    serial_puts("[trinity-init] service manager initialized\n");

    /*
     * Shell sebagai service.
     * Untuk sekarang, shell_init() dipanggil langsung dari sini.
     * Nanti, shell bisa didaftarkan sebagai service_descriptor_t
     * agar lifecycle-nya dikelola oleh service manager.
     */
    shell_init();

    /*
     * Main loop PID 1 — menjalankan tugas-tugas init:
     * 1. Zombie reaping (proses yang sudah TERMINATING/DEAD)
     * 2. Service manager update
     * 3. TTY input handling (shell)
     * 4. Network polling
     * 5. Heartbeat
     */
    uint64_t last_reported = 0;

    while (1) {
        /* 1. Reap zombie processes */
        scheduler_reap_zombies();

        /* 2. Service manager periodic update */
        uint64_t ticks = timer_get_ticks();
        service_manager_update_all(1); /* 1 tick delta (approximate) */

        /* 3. TTY/Shell input */
        tty_poll();
        if (tty_line_ready()) {
            char line[256];
            tty_read_line(line, sizeof(line));
            shell_handle_line(line);
        }

        /* 4. Network polling */
        net_poll();

        /* 6. Heartbeat */
        if (ticks - last_reported >= 500) {
            serial_puts("[trinity-init] heartbeat tick=");
            serial_put_uint64(ticks);
            serial_puts("\n");
            last_reported = ticks;
        }

        __asm__ __volatile__("sti; hlt");
    }
}

/*
 * create_trinity_init: dipanggil dari kernel_main() untuk membuat PID 1.
 * Menggantikan create_ring3_demo() sebagai proses pertama.
 * Ring3 demo tetap bisa dibuat setelah init berjalan (melalui shell
 * command 'run' atau sebagai service).
 */
void create_trinity_init(void) {
    pcb_t *init = process_create("trinity-init", 0, trinity_init_entry);
    if (!init) {
        serial_puts("[trinity-init] GAGAL membuat PID 1!\n");
        return;
    }
    serial_puts("[trinity-init] PID 1 created, pid=");
    serial_put_uint64(init->pid);
    serial_puts("\n");
}
