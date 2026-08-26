#include "thread.h"

pcb_t *thread_spawn(pcb_t *owner, void *entry_point) {
    return thread_create(owner, entry_point); // logikanya di process.c
}

void thread_exit(int code) {
    process_exit(code);
}

pcb_t *thread_self(void) {
    return get_current_process();
}

void thread_yield(void) {
    // pura-pura timer nembak sekarang juga -> lewatin jalur schedule() yang
    // sama persis kayak IRQ0 asli (kernel/interrupt/irq_stubs.asm, vector 0x20)
    __asm__ __volatile__("int $0x20");
}
