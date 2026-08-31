#include "posix.h"
static uint64_t g_posix_calls;
uint64_t tx_posix_syscall_count(void){return g_posix_calls;}
