/* #PF handler. Dipisah dari idt.c biar sejalan sama struktur
 * kernel/memory/{physical_memory,virtual_memory,paging,allocator,page_fault}.c */
#include "page_fault.h"
#include "../include/serial.h"

__attribute__((interrupt)) void page_fault_handler(void *frame, uint64_t error_code) {
    (void)frame;
    uint64_t cr2;
    __asm__ __volatile__("mov %%cr2, %0" : "=r"(cr2));

    serial_puts("CRITICAL: Page Fault @ addr="); serial_put_uint64(cr2);
    serial_puts(" present="); serial_put_uint64(error_code & 1);
    serial_puts(" write=");   serial_put_uint64((error_code >> 1) & 1);
    serial_puts(" user=");    serial_put_uint64((error_code >> 2) & 1);
    serial_puts("\n");

    /* Belum ada demand paging / swap / copy-on-write, jadi setiap page
     * fault saat ini adalah kondisi fatal (bug di kernel atau proses user
     * mengakses memori yang gak dipetakan/gak diizinkan). */
    __asm__ __volatile__("cli; hlt");
}
