/* TRINITY-X — kernel/include/hal_timer.h
 * HAL Timer: bungkus PIT (kernel/timer/pit.c). JUJUR: satu-satunya
 * backend timer saat ini adalah PIT 100Hz — HPET/APIC timer belum ada
 * (lihat ROADMAP.md), tapi pemanggil sudah pakai nama netral ini.
 */
#ifndef TRINITYX_HAL_TIMER_H
#define TRINITYX_HAL_TIMER_H

#include <stdint.h>

void     hal_timer_init(uint32_t hz); /* -> pit_init() */
uint64_t hal_timer_ticks(void);       /* -> timer_get_ticks() */

#endif
