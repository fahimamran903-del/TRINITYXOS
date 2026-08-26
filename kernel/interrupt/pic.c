/*
 * TRINITY-X KERNEL PROJECT
 * kernel/interrupt/pic.c
 */

#include "../include/pic.h"

#define PIC1_CMD  0x20
#define PIC1_DATA 0x21
#define PIC2_CMD  0xA0
#define PIC2_DATA 0xA1

#define ICW1_INIT     0x10
#define ICW1_ICW4     0x01
#define ICW4_8086     0x01
#define PIC_EOI       0x20

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ __volatile__("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ __volatile__("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

/* Jeda kecil dengan I/O ke port yang tidak dipakai (0x80), dibutuhkan pada
 * hardware asli karena PIC lama tidak secepat CPU modern saat inisialisasi.
 * Aman/tidak berbahaya walau di emulator seperti QEMU. */
static inline void io_wait(void) {
    outb(0x80, 0);
}

void pic_remap(void) {
    // ICW1: mulai inisialisasi, mode cascade, akan diikuti ICW4
    outb(PIC1_CMD, ICW1_INIT | ICW1_ICW4); io_wait();
    outb(PIC2_CMD, ICW1_INIT | ICW1_ICW4); io_wait();

    // ICW2: vektor dasar interrupt untuk tiap PIC
    outb(PIC1_DATA, PIC1_VECTOR_BASE); io_wait();
    outb(PIC2_DATA, PIC2_VECTOR_BASE); io_wait();

    // ICW3: beri tahu PIC master ada PIC slave di IRQ2 (bitmask 0000_0100),
    // beri tahu PIC slave identitas kaskadenya (2)
    outb(PIC1_DATA, 0x04); io_wait();
    outb(PIC2_DATA, 0x02); io_wait();

    // ICW4: mode 8086
    outb(PIC1_DATA, ICW4_8086); io_wait();
    outb(PIC2_DATA, ICW4_8086); io_wait();

    // Mask SEMUA IRQ secara eksplisit. Kondisi mask PIC setelah
    // ExitBootServices tidak bisa diandalkan (bergantung firmware), jadi
    // kita mulai dari keadaan aman (semua tertutup) dan buka satu-satu
    // lewat pic_unmask_irq() hanya untuk IRQ yang memang sudah punya
    // handler siap (lihat idt_init() / kernel_main.c).
    outb(PIC1_DATA, 0xFF);
    outb(PIC2_DATA, 0xFF);
}

void pic_mask_irq(uint8_t irq) {
    uint16_t port = (irq < 8) ? PIC1_DATA : PIC2_DATA;
    uint8_t irq_line = (irq < 8) ? irq : (uint8_t)(irq - 8);
    uint8_t mask = inb(port);
    outb(port, mask | (uint8_t)(1 << irq_line));
}

void pic_unmask_irq(uint8_t irq) {
    uint16_t port = (irq < 8) ? PIC1_DATA : PIC2_DATA;
    uint8_t irq_line = (irq < 8) ? irq : (uint8_t)(irq - 8);
    uint8_t mask = inb(port);
    outb(port, mask & (uint8_t)~(1 << irq_line));
}

void pic_send_eoi(uint8_t irq) {
    if (irq >= 8) {
        outb(PIC2_CMD, PIC_EOI); // PIC slave juga harus di-EOI
    }
    outb(PIC1_CMD, PIC_EOI); // PIC master selalu di-EOI
}
