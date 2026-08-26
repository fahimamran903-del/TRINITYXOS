#include "shell.h"
#include "../filesystem/vfs/vfs.h"
#include "../drivers/pci/pci.h"
#include "../filesystem/fat32/fat32.h"
#include "../loader/elf.h"
#include "../process/process.h"
#include "../console/console.h"
#include "../include/serial.h"
#include "../include/string.h"
#include "../acpi/acpi.h"
#include "../power/power.h"
#include "../network/net/net.h"

static void out(const char *s) { console_write(s); serial_puts(s); }

static void cmd_help(void) {
    out("perintah: help ls cat ps pci disk run <path> clear shutdown reboot sleep hibernate battery net arp ping\n");
}

static void cmd_ls(const char *path) {
    if (!path || !*path) path = "/";
    vfs_node_t *dir = vfs_resolve_path(path);
    if (!dir) { out("tidak ada: "); out(path); out("\n"); return; }
    if (dir->type != VFS_TYPE_DIRECTORY) {
        out("bukan direktori\n");
        vfs_release_node(dir);
        return;
    }
    if (!dir->ops || !dir->ops->readdir) {
        out("(tidak bisa listing)\n");
        vfs_release_node(dir);
        return;
    }

    for (uint64_t i = 0; ; i++) {
        vfs_node_t *e = dir->ops->readdir(dir, i);
        if (!e) break;
        out(e->name);
        if (e->type == VFS_TYPE_DIRECTORY) out("/");
        out("\n");
        vfs_release_node(e);
    }
    vfs_release_node(dir);
}

static void cmd_cat(const char *path) {
    if (!path || !*path) { out("pakai: cat <path>\n"); return; }
    pcb_t *k = process_get_kernel_task();
    int fd = vfs_open(k, path);
    if (fd < 0) { out("gagal buka: "); out(path); out("\n"); return; }

    uint8_t buf[256];
    int64_t n;
    while ((n = vfs_read(k, fd, sizeof(buf) - 1, buf)) > 0) {
        buf[n] = '\0';
        out((char*)buf);
    }
    vfs_close(k, fd);
    out("\n");
}

static void cmd_ps(void) {
    out("PID  NAMA            STATE\n");
    /* G.9: ambil lock sebelum iterate process list — mencegah
     * race condition jika scheduler mengubah list saat kita iterate */
    mutex_lock(&g_process_lock);
    for (pcb_t *p = g_process_list_head; p; p = p->next) {
        const char *st = "?";
        switch (p->state) {
            case PROC_STATE_READY: st = "READY"; break;
            case PROC_STATE_RUNNING: st = "RUN"; break;
            case PROC_STATE_BLOCKED: st = "BLOCKED"; break;
            case PROC_STATE_TERMINATING: st = "TERM"; break;
            case PROC_STATE_DEAD: st = "DEAD"; break;
            default: break;
        }
        serial_put_uint64(p->pid); serial_puts(" ");
        serial_puts(p->name); serial_puts(" ");
        serial_puts(st); serial_puts("\n");
        out(p->name); out("\n");
    }
    mutex_unlock(&g_process_lock);
}

static void cmd_pci(void) {
    pci_scan();
    out("(lihat log serial buat detail device)\n");
}

static vfs_node_t *g_disk_root = NULL;

static void cmd_disk(void) {
    /* G.9: cek apakah sudah pernah mount sebelumnya */
    if (g_disk_root) {
        out("disk sudah ter-mount di /disk\n");
        return;
    }
    g_disk_root = fat32_mount();
    if (!g_disk_root) { out("mount gagal / tidak ada disk\n"); return; }
    if (vfs_mount("/disk", g_disk_root) != 0) { out("vfs_mount gagal\n"); g_disk_root = NULL; return; }
    out("disk ter-mount di /disk\n");
}

static void cmd_run(const char *path) {
    if (!path || !*path) { out("pakai: run <path>\n"); return; }
    pcb_t *k = process_get_kernel_task();
    int fd = vfs_open(k, path);
    if (fd < 0) { out("gagal buka: "); out(path); out("\n"); return; }

    static uint8_t elf_buf[65536];
    int64_t total = 0, n;
    while ((n = vfs_read(k, fd, sizeof(elf_buf) - (uint64_t)total, elf_buf + total)) > 0) {
        total += n;
        if ((uint64_t)total >= sizeof(elf_buf)) break;
    }
    vfs_close(k, fd);

    pcb_t *p = elf_spawn_process("user", elf_buf, (uint64_t)total);
    if (!p) { out("gagal load ELF\n"); return; }
    out("proses dijalankan, PID="); serial_put_uint64(p->pid); out("\n");
}

void shell_init(void) {
    out("TrinityX shell siap. ketik 'help'.\n> ");
}

void shell_handle_line(const char *line) {
    char buf[256];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    char *cmd = buf;
    char *arg = NULL;
    for (char *p = buf; *p; p++) {
        if (*p == ' ') { *p = '\0'; arg = p + 1; break; }
    }

    if (strcmp(cmd, "") == 0) { /* baris kosong */ }
    else if (strcmp(cmd, "help") == 0) cmd_help();
    else if (strcmp(cmd, "ls") == 0) cmd_ls(arg);
    else if (strcmp(cmd, "cat") == 0) cmd_cat(arg);
    else if (strcmp(cmd, "ps") == 0) cmd_ps();
    else if (strcmp(cmd, "pci") == 0) cmd_pci();
    else if (strcmp(cmd, "disk") == 0) cmd_disk();
    else if (strcmp(cmd, "run") == 0) cmd_run(arg);
    else if (strcmp(cmd, "clear") == 0) console_clear();
    else if (strcmp(cmd, "shutdown") == 0) { out("shutdown...\n"); power_shutdown(); }
    else if (strcmp(cmd, "reboot") == 0) { out("reboot...\n"); power_restart(); }
    else if (strcmp(cmd, "sleep") == 0) {
        out(power_sleep() ? "masuk sleep (S3)...\n" : "S3 gak didukung firmware ini\n");
    }
    else if (strcmp(cmd, "hibernate") == 0) {
        out(power_hibernate() ? "masuk hibernate (S4)...\n" : "S4 gak didukung firmware ini\n");
    }
    else if (strcmp(cmd, "battery") == 0) {
        power_battery_status_t b = power_get_battery_status();
        if (b.state == POWER_BATTERY_NOT_PRESENT) out("tidak ada baterai\n");
        else out("baterai terdeteksi (level belum bisa dibaca, belum ada AML interpreter)\n");
    }
    else if (strcmp(cmd, "net") == 0) net_print_status();
    else if (strcmp(cmd, "arp") == 0) net_send_arp_request(net_ip(10,0,2,2));
    else if (strcmp(cmd, "ping") == 0) net_send_ping(net_ip(10,0,2,2));
    else { out("perintah tidak dikenal: "); out(cmd); out("\n"); }

    out("> ");
}
