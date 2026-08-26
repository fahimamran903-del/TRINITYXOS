#include "user_demo.h"
#include "../process/process.h"
#include "../include/memory.h"
#include "../include/gdt.h"
#include "../include/serial.h"
#include "../include/string.h"

/* PENTING: jangan pakai alamat di bawah 4GB (0x0-0xFFFFFFFF) — itu daerah
 * identity-map bootloader yang dipetakan pakai HUGE PAGE 2MB di level PD.
 * mmu_map_page() men-treat entry PD sebagai pointer ke Page Table biasa;
 * kalau ditimpa di tengah huge page, ia salah membaca isi RAM sebagai
 * page table lalu MENIMPA memori fisik sembarangan. Pakai PML4 index 1
 * (mulai 0x8000000000) yang masih kosong sama sekali di address space
 * proses manapun. */
#define USER_CODE_VADDR  0x0000008000000000ULL
#define USER_DATA_VADDR  0x0000008000001000ULL
#define USER_STACK_VADDR 0x0000008000002000ULL
#define USER_DEMO_MSG_LEN 18

extern uint8_t g_user_demo_start[], g_user_demo_end[], g_user_demo_msg[];

void create_ring3_demo(void) {
    pcb_t *pcb = process_create("ring3demo", 0, (void*)0x1 /* placeholder, di-overwrite di bawah */);
    if (!pcb) { serial_puts("[user] gagal buat proses ring3demo\n"); return; }

    void *code_phys = pfa_alloc_page();
    void *data_phys = pfa_alloc_page();
    void *stack_phys = pfa_alloc_page();
    if (!code_phys || !data_phys || !stack_phys) {
        serial_puts("[user] gagal alokasi halaman user\n");
        /* B8 FIX: sebelumnya hanya print + return tanpa membebaskan
         * halaman yang SUDAH berhasil dialokasikan. Misalnya jika
         * code_phys dan data_phys berhasil tapi stack_phys gagal, 2
         * halaman fisik bocor ke daftar free page selamanya.
         *
         * Sekarang: bebaskan SEMUA yang sudah berhasil sebelum return.
         * pfa_free_page() aman dipanggil dengan NULL (cek internal di
         * physical_memory.c — verify sebelum dipanggil di sini). */
        if (code_phys)   pfa_free_page(code_phys);
        if (data_phys)  pfa_free_page(data_phys);
        if (stack_phys) pfa_free_page(stack_phys);
        return;
    }

    memset(code_phys, 0, PAGE_SIZE);
    memcpy(code_phys, g_user_demo_start, (uint64_t)(g_user_demo_end - g_user_demo_start));
    memset(data_phys, 0, PAGE_SIZE);
    memcpy(data_phys, g_user_demo_msg, USER_DEMO_MSG_LEN);

    /* G.3 FIX: W^X enforcement
     * Code: R+X (USER, tanpa RW, tanpa NX) — executable, tidak writable
     * Data: R+W, NX — writable, tidak executable
     * Stack: R+W, NX — writable, tidak executable
     */
    uint64_t code_flags = PAGE_USER_FLAG; /* R+X, no NX, no RW -> W^X */
    uint64_t data_flags = PAGE_USER_FLAG | PAGE_RW_FLAG | PAGE_NX_FLAG; /* R+W, NX */
    uint64_t stack_flags = PAGE_USER_FLAG | PAGE_RW_FLAG | PAGE_NX_FLAG; /* R+W, NX */

    mmu_map_page(pcb->page_table_physical, USER_CODE_VADDR, (uint64_t)code_phys, code_flags);
    mmu_map_page(pcb->page_table_physical, USER_DATA_VADDR, (uint64_t)data_phys, data_flags);
    mmu_map_page(pcb->page_table_physical, USER_STACK_VADDR, (uint64_t)stack_phys, stack_flags);

    process_prime_stack_user(pcb, (void*)USER_CODE_VADDR, USER_STACK_VADDR + PAGE_SIZE - 16);

    /* TSS.RSP0: sudah di-handle oleh scheduler G.1 fix.
     * Baris ini masih dipertahankan sebagai inisialisasi awal sebelum
     * scheduler pertama kali jalan, tapi scheduler akan menimpa nilainya
     * setiap context switch. */
    tss_set_rsp0(pcb->kernel_stack_base + KERNEL_STACK_SIZE);

    serial_puts("[user] proses Ring3 demo siap, PID="); serial_put_uint64(pcb->pid); serial_puts("\n");
}
