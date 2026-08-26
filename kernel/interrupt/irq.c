/*
 * TRINITY-X KERNEL PROJECT
 * kernel/interrupt/irq.c
 *
 * Sebelumnya scheduler.c sudah punya schedule()/switch_context(), tapi TIDAK
 * ADA satupun yang pernah memanggilnya — tidak ada timer, tidak ada IRQ.
 * File ini adalah bagian yang hilang itu: setiap IRQ0 (timer PIT) memanggil
 * schedule() dengan pointer ke frame register yang baru disimpan, sehingga
 * context switch preemptive sungguhan bisa terjadi.
 */

#include "../include/irq.h"
#include "../include/idt.h"
#include "../include/pic.h"
#include "../include/timer.h"

#define IDT_GATE_INTERRUPT_RING0 0x8E

/* Diimplementasikan di kernel/scheduler/scheduler.c */
extern void schedule(uint64_t *stack_ptr);

/* Stub assembly di kernel/interrupt/irq_stubs.asm, satu per IRQ0-15 */
extern void irq_stub_0(void);
extern void irq_stub_1(void);
extern void irq_stub_2(void);
extern void irq_stub_3(void);
extern void irq_stub_4(void);
extern void irq_stub_5(void);
extern void irq_stub_6(void);
extern void irq_stub_7(void);
extern void irq_stub_8(void);
extern void irq_stub_9(void);
extern void irq_stub_10(void);
extern void irq_stub_11(void);
extern void irq_stub_12(void);
extern void irq_stub_13(void);
extern void irq_stub_14(void);
extern void irq_stub_15(void);

static void (*const g_irq_stubs[16])(void) = {
    irq_stub_0,  irq_stub_1,  irq_stub_2,  irq_stub_3,
    irq_stub_4,  irq_stub_5,  irq_stub_6,  irq_stub_7,
    irq_stub_8,  irq_stub_9,  irq_stub_10, irq_stub_11,
    irq_stub_12, irq_stub_13, irq_stub_14, irq_stub_15,
};

static irq_handler_fn g_irq_handlers[16] = {0};

void irq_install_gates(void) {
    for (int i = 0; i < 16; i++) {
        idt_set_gate(0x20 + i, (void *)g_irq_stubs[i], IDT_GATE_INTERRUPT_RING0);
    }
}

void irq_register_handler(uint8_t irq, irq_handler_fn handler) {
    if (irq < 16) {
        g_irq_handlers[irq] = handler;
    }
}

/* Dipanggil dari irq_common_stub (assembly) untuk setiap IRQ0-15. */
void irq_dispatch(uint64_t irq, uint64_t *frame) {
    if (irq == 0) {
        timer_tick();
    }

    if (irq < 16 && g_irq_handlers[irq]) {
        g_irq_handlers[irq]();
    }

    // EOI HARUS dikirim sebelum schedule(), karena schedule() untuk IRQ0
    // bisa langsung switch_context() ke proses lain lewat iretq dan TIDAK
    // PERNAH kembali ke titik ini pada context yang sekarang.
    pic_send_eoi((uint8_t)irq);

    if (irq == 0) {
        // Preemption: pindah ke proses berikutnya jika ada. Jika tidak ada
        // proses lain (belum ada proses dibuat sama sekali), schedule()
        // cukup return dan irq_common_stub melanjutkan context yang
        // sedang berjalan seperti biasa.
        schedule(frame);
    }
}
