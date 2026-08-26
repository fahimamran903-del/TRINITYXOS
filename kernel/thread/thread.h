#ifndef TRINITYX_THREAD_H
#define TRINITYX_THREAD_H
#include "../process/process.h"

/* thread_create/thread_exit implementasinya di process.c (butuh akses
 * internal pcb_t/g_process_lock) — file ini nyediain nama API level
 * "thread" yang lebih jelas + fungsi tambahan (yield, self). */
pcb_t *thread_spawn(pcb_t *owner, void *entry_point);
void   thread_exit(int code);
pcb_t *thread_self(void);
void   thread_yield(void); // minta ganti context sekarang juga, gak nunggu timer

#endif
