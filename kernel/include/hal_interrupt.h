/* TRINITY-X — kernel/include/hal_interrupt.h
 * HAL Interrupt: bungkus irq_register_handler()/pic_mask_irq()/unmask di
 * balik nama netral. JUJUR: forward langsung ke kernel/interrupt/irq.c
 * dan pic.c yang sudah ada & teruji — tidak ada logika baru di sini.
 */
#ifndef TRINITYX_HAL_INTERRUPT_H
#define TRINITYX_HAL_INTERRUPT_H

#include <stdint.h>

typedef void (*hal_interrupt_handler_fn)(void);

void hal_interrupt_register(uint8_t irq, hal_interrupt_handler_fn handler); /* -> irq_register_handler() */
void hal_interrupt_enable_line(uint8_t irq);   /* -> pic_unmask_irq() */
void hal_interrupt_disable_line(uint8_t irq);  /* -> pic_mask_irq() */

#endif
