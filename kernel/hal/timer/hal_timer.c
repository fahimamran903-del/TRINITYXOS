#include "../../include/hal_timer.h"
#include "../../include/timer.h"

void     hal_timer_init(uint32_t hz) { pit_init(hz); }
uint64_t hal_timer_ticks(void)       { return timer_get_ticks(); }
