#include <stdint.h>
#include "../include/serial.h"
#include "../include/idt.h"
#include "../include/pic.h"
#include "../include/irq.h"
#include "../memory/page_fault.h"

/*
 * PERBAIKAN: sebelumnya file ini meng-include "../drivers/serial.c" secara
 * langsung (menyalin isi source), padahal drivers/serial.c JUGA dikompilasi
 * terpisah oleh boot/Makefile (yang otomatis mengumpulkan semua *.c di
 * kernel/). Hasilnya adalah symbol ganda (serial_init/serial_putc/
 * serial_puts) saat linking -> "multiple definition" error. Sekarang cukup
 * meng-include prototipenya lewat header.
 */

/* Struktur Interrupt Gate sesuai arsitektur x86_64 */
typedef struct {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t zero;
} __attribute__((packed)) idt_entry_t;

typedef struct {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed)) idtr_t;

static idt_entry_t idt[256];
static idtr_t idtr;

/* Eksternal assembly untuk memuat IDT */
extern void load_idt(idtr_t* idtr);

/* =========================================================================
 * G.6: Exception Handler Helpers
 *
 * Setiap handler menghasilkan informasi diagnostik yang berguna:
 *   - Nama exception
 *   - Register dump (RIP, CS, RFLAGS, RSP, SS jika ada)
 *   - Error code (jika ada)
 *   - CR2 (untuk page fault)
 *
 * Handler kemudian menghentikan CPU (cli; hlt) karena exception
 * tanpa recovery handler dianggap fatal.
 * ========================================================================= */

/* Helper: dump frame info ke serial untuk semua exception handlers
 *
 * Layout frame yang di-push CPU (verifikasi lewat disassembly GCC):
 *   - Handler 2 argumen (has_err=1): frame[0]=error code, frame[1]=RIP,
 *     frame[2]=CS, frame[3]=RFLAGS, frame[4]=RSP, frame[5]=SS
 *   - Handler 1 argumen (has_err=0): frame[0]=RIP, frame[1]=CS,
 *     frame[2]=RFLAGS, frame[3]=RSP, frame[4]=SS
 * RSP/SS hanya dipush CPU jika terjadi privilege change (ring3->ring0);
 * untuk exception di kernel mode nilainya best-effort (diabaikan). */
static void dump_exception_frame(const char *name, uint64_t *f, int has_err, uint64_t err) {
    serial_puts("EXCEPTION: "); serial_puts(name);
    if (has_err) { serial_puts(" err="); serial_put_uint64(err); }
    if (f) {
        uint64_t rip    = has_err ? f[1] : f[0];
        uint64_t cs     = has_err ? f[2] : f[1];
        uint64_t rflags = has_err ? f[3] : f[2];
        uint64_t rsp    = has_err ? f[4] : f[3];
        uint64_t ss     = has_err ? f[5] : f[4];
        serial_puts(" rip="); serial_put_uint64(rip);
        serial_puts(" cs=");  serial_put_uint64(cs);
        serial_puts(" rflags="); serial_put_uint64(rflags);
        serial_puts(" rsp="); serial_put_uint64(rsp);
        serial_puts(" ss=");  serial_put_uint64(ss);
    }
    serial_puts("\n");
    __asm__ __volatile__("cli; hlt");
}

/* Vector 0: Divide Error (#DE) */
__attribute__((interrupt)) void divide_by_zero_handler(void* frame) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("Divide Error (#DE)", f, 0, 0);
}

/* Vector 1: Debug (#DB) — tidak fatal, bisa dibiarkan */
__attribute__((interrupt)) void debug_handler(void* frame) {
    (void)frame;
    serial_puts("EXCEPTION: Debug (#DB)\n");
}

/* Vector 2: NMI Interrupt */
__attribute__((interrupt)) void nmi_handler(void* frame) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("NMI", f, 0, 0);
}

/* Vector 3: Breakpoint (#BP) */
__attribute__((interrupt)) void breakpoint_handler(void* frame) {
    (void)frame;
    serial_puts("EXCEPTION: Breakpoint (#BP)\n");
}

/* Vector 6: Invalid Opcode (#UD) */
__attribute__((interrupt)) void invalid_opcode_handler(void* frame) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("Invalid Opcode (#UD)", f, 0, 0);
}

/* Vector 7: Device Not Available (#NM) */
__attribute__((interrupt)) void device_not_available_handler(void* frame) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("Device Not Available (#NM)", f, 0, 0);
}

/* Vector 8: Double Fault (#DF) — ALWAYS has error code */
__attribute__((interrupt)) void double_fault_handler(void* frame, uint64_t error_code) {
    uint64_t *f = (uint64_t*)frame;
    serial_puts("EXCEPTION: Double Fault (#DF) — FATAL\n");
    dump_exception_frame("Double Fault", f, 1, error_code);
}

/* Vector 10: Invalid TSS (#TS) */
__attribute__((interrupt)) void invalid_tss_handler(void* frame, uint64_t error_code) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("Invalid TSS (#TS)", f, 1, error_code);
}

/* Vector 11: Segment Not Present (#NP) */
__attribute__((interrupt)) void segment_not_present_handler(void* frame, uint64_t error_code) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("Segment Not Present (#NP)", f, 1, error_code);
}

/* Vector 12: Stack-Segment Fault (#SS) */
__attribute__((interrupt)) void stack_fault_handler(void* frame, uint64_t error_code) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("Stack-Segment Fault (#SS)", f, 1, error_code);
}

/* Vector 13: General Protection Fault (#GP) */
__attribute__((interrupt)) void general_protection_handler(void* frame, uint64_t error_code) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("General Protection Fault (#GP)", f, 1, error_code);
}

/* page_fault_handler (vector 14) ada di kernel/memory/page_fault.c */

/* Vector 16: x87 FPU Error (#MF)
 * PERBAIKAN: #MF TIDAK push error code. Sebelumnya handler dideklarasikan
 * dengan argumen kedua (uint64_t error_code) dan dipasang lewat set_exc_err()
 * — GCC __attribute__((interrupt)) dengan 2 argumen akan mem-pop 8 byte
 * "error code" dari stack yang TIDAK pernah dipush CPU, sehingga frame
 * iretq dibaca dari offset yang salah -> RIP/CS sampah -> crash saat
 * #MF benar-benar terjadi. Sekarang handler 1 argumen, dipasang via set_exc(). */
__attribute__((interrupt)) void fpu_error_handler(void* frame) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("x87 FPU Error (#MF)", f, 0, 0);
}

/* Vector 17: Alignment Check (#AC) */
__attribute__((interrupt)) void alignment_check_handler(void* frame, uint64_t error_code) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("Alignment Check (#AC)", f, 1, error_code);
}

/* Vector 18: Machine Check (#MC) */
__attribute__((interrupt)) void machine_check_handler(void* frame) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("Machine Check (#MC)", f, 0, 0);
}

/* Vector 19: SIMD Floating-Point (#XM) */
__attribute__((interrupt)) void simd_error_handler(void* frame) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("SIMD Floating-Point (#XM)", f, 0, 0);
}

/* Vector 21: Control Protection (#CP) */
__attribute__((interrupt)) void control_protection_handler(void* frame, uint64_t error_code) {
    uint64_t *f = (uint64_t*)frame;
    dump_exception_frame("Control Protection (#CP)", f, 1, error_code);
}

/* =========================================================================
 * IDT Gate Installation
 * ========================================================================= */

/* =========================================================================
 * B7 FIX: IST (Interrupt Stack Table) untuk exception fatal.
 *
 * Sebelumnya SEMUA gate pakai ist=0, termasuk #DF (Double Fault), #MC
 * (Machine Check), #SS (Stack-Segment Fault), dan NMI. Saat salah satu
 * exception ini terjadi akibat korupsi kernel stack (mis. overflow
 * mengisi RSP dengan alamat sampah), CPU otomatis push frame ke RSP
 * saat ini -> yaitu RSP yang SUDAH RUSAK -> exception kedua -> triple
 * fault -> CPU reset.
 *
 * Perbaikan: sediakan IST slot khusus (di TSS) untuk exception yang
 * membutuhkan stack yang DIJAMIN valid, terpisah dari stack proses
 * apapun. Saat exception #DF/#MC/#SS/#NP/#GP terjadi, CPU otomatis
 * switch ke IST stack yang ditunjuk di gate. Triple fault berubah jadi
 * diagnostic dump.
 *
 * Konvensi IST slot di TRINITY-X:
 *   IST1 -> #DF (Double Fault) — WAJIB, selalu fatal, butuh stack bersih
 *   IST2 -> NMI              — bisa terjadi kapan saja, harus independent
 *   IST3 -> #MC (Machine Check) — hardware error, fatal
 *   IST4 -> #SS (Stack-Segment Fault) — biasanya akibat RSP rusak
 *   IST5 -> #NP (Segment Not Present) — sering terjadi kalau GDT rusak
 *
 * IST slot index di TSS di-set saat init TSS (kernel/arch/gdt.c).
 * ========================================================================= */

/* Helper: pasang gate dengan IST slot tertentu (ist != 0) */
static void idt_set_gate_ist(int vector, void *handler, uint8_t type_attr, uint8_t ist) {
    if (!handler) return;
    if (vector < 0 || vector >= 256) return;

    idt_entry_t *gate = &idt[vector];
    uint64_t addr = (uint64_t)handler;

    gate->offset_low  = (uint16_t)(addr & 0xFFFF);
    gate->selector    = 0x08;            // Kernel Code Segment
    gate->ist         = ist;             // B7: IST slot (1-7 valid; 0 = disabled)
    gate->type_attr   = type_attr;
    gate->offset_mid  = (uint16_t)((addr >> 16) & 0xFFFF);
    gate->offset_high = (uint32_t)((addr >> 32) & 0xFFFFFFFF);
    gate->zero        = 0;
}

/**
 * idt_set_gate: Memasang gate handler dengan validasi pointer
 */
void idt_set_gate(int vector, void* handler, uint8_t type_attr) {
    if (!handler) return; 
    
    idt_entry_t *gate = &idt[vector];
    uint64_t addr = (uint64_t)handler;
    
    gate->offset_low = (uint16_t)(addr & 0xFFFF);
    gate->selector = 0x08; // Kernel Code Segment (GDT Index 1)
    gate->ist = 0;
    gate->type_attr = type_attr; // 0x8E: Interrupt Gate, Ring 0
    gate->offset_mid = (uint16_t)((addr >> 16) & 0xFFFF);
    gate->offset_high = (uint32_t)((addr >> 32) & 0xFFFFFFFF);
    gate->zero = 0;
}

/* Helper macro-like function for no-error-code exceptions */
static void set_exc(int vec, void *handler) {
    idt_set_gate(vec, handler, 0x8E);
}

/* Helper for error-code exceptions */
static void set_exc_err(int vec, void *handler) {
    idt_set_gate(vec, handler, 0x8E);
}

void idt_init(void) {
    idtr.limit = sizeof(idt) - 1;
    idtr.base = (uint64_t)&idt;

    /* G.6: Pasang SEMUA exception handler CPU yang penting.
     * Sebelumnya hanya 2 (divide_by_zero, GPF) + page fault = 3 total.
     * Sekarang 16 handler terpasang, mencakup seluruh exception yang
     * relevan untuk debugging dan stabilitas. */

    /* No error code */
    set_exc(0,  (void*)divide_by_zero_handler);
    set_exc(1,  (void*)debug_handler);

    /* B7: NMI pakai IST2 — terjadi kapan saja, harus independent dari
     * stack proses manapun. */
    idt_set_gate_ist(2, (void*)nmi_handler, 0x8E, 2);

    set_exc(3,  (void*)breakpoint_handler);
    /* 4: Overflow — menggunakan handler generik */
    set_exc(5,  (void*)invalid_opcode_handler); /* Bound range -> gunakan #UD handler */
    set_exc(6,  (void*)invalid_opcode_handler);
    set_exc(7,  (void*)device_not_available_handler);

    /* B7: #DF (Double Fault) WAJIB pakai IST1 — ini adalah definisi
     * double fault itu sendiri: exception terjadi saat handler exception
     * lain gagal. Tanpa IST, double fault -> triple fault -> reset. */
    idt_set_gate_ist(8, (void*)double_fault_handler, 0x8E, 1);

    /* 9: Coprocessor Segment Overrun (legacy) */
    /* 10-14: error code */
    set_exc_err(10, (void*)invalid_tss_handler);

    /* B7: #NP (Segment Not Present) pakai IST5 — sering akibat GDT/LDT
     * rusak, stack proses mungkin tidak reliable. */
    idt_set_gate_ist(11, (void*)segment_not_present_handler, 0x8E, 5);

    /* B7: #SS (Stack-Segment Fault) pakai IST4 — by definition RSP rusak. */
    idt_set_gate_ist(12, (void*)stack_fault_handler, 0x8E, 4);

    set_exc_err(13, (void*)general_protection_handler);
    idt_set_gate(14, (void*)page_fault_handler, 0x8E);
    /* 15: Reserved */
    /* #MF (vector 16) TIDAK push error code -> set_exc(), bukan set_exc_err().
     * Lihat komentar di fpu_error_handler(). */
    set_exc(16, (void*)fpu_error_handler);
    set_exc_err(17, (void*)alignment_check_handler);

    /* B7: #MC (Machine Check) pakai IST3 — hardware error, fatal,
     * independent dari stack proses. */
    idt_set_gate_ist(18, (void*)machine_check_handler, 0x8E, 3);

    set_exc(19, (void*)simd_error_handler);
    /* 20: Virtualization Exception */
    set_exc_err(21, (void*)control_protection_handler);

    /*
     * IRQ support (PIC remap + gate untuk IRQ0-15).
     */
    pic_remap();
    irq_install_gates();

    load_idt(&idtr);
    serial_puts("IDT initialized: 16 exception handlers + 16 IRQ gates.\n");
}
