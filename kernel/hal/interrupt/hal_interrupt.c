#include "../../include/hal_interrupt.h"
#include "../../include/irq.h"
#include "../../include/pic.h"

void hal_interrupt_register(uint8_t irq, hal_interrupt_handler_fn handler) {
    irq_register_handler(irq, (irq_handler_fn)handler);
}
void hal_interrupt_enable_line(uint8_t irq)  { pic_unmask_irq(irq); }
void hal_interrupt_disable_line(uint8_t irq) { pic_mask_irq(irq); }
