#ifndef TRINITYX_SYSCALL_H
#define TRINITYX_SYSCALL_H
#include <stdint.h>
#include "../process/process.h"

#define SYS_EXIT   1
#define SYS_WRITE  2
#define SYS_READ   3
#define SYS_OPEN   4
#define SYS_CLOSE  5
#define SYS_FORK   6
#define SYS_EXEC   7
#define SYS_GETPID 8
#define SYS_BRK    9
#define SYS_WAIT   10
#define SYS_MMAP   11
#define SYS_STAT   12
#define SYS_LSEEK  13
#define SYS_MKDIR  14
#define SYS_PIPE   15
#define SYSCALL_MAX 16

void syscall_init(void);
/* Dipanggil dari kernel/syscall/syscall_stub.asm. frame->rax = nomor
 * syscall & tempat return value ditulis kembali. */
void syscall_dispatch(process_stack_frame_t *frame);

#endif