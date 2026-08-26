#include "../../include/hal_cpu.h"

void hal_cpu_enable_interrupts(void)  { __asm__ __volatile__("sti"); }
void hal_cpu_disable_interrupts(void) { __asm__ __volatile__("cli"); }
void hal_cpu_halt(void)               { __asm__ __volatile__("hlt"); }

void hal_cpu_halt_forever(void) {
    __asm__ __volatile__("cli");
    for (;;) __asm__ __volatile__("hlt");
}
