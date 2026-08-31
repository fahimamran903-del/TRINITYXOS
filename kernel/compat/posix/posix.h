#ifndef TRINITYX_POSIX_ABI_H
#define TRINITYX_POSIX_ABI_H
#include <stdint.h>
#define TX_POSIX_STDIN_FILENO 0
#define TX_POSIX_STDOUT_FILENO 1
#define TX_POSIX_STDERR_FILENO 2
#define TX_POSIX_SEEK_SET 0
#define TX_POSIX_SEEK_CUR 1
#define TX_POSIX_SEEK_END 2
#define TX_POSIX_PROT_READ  0x1
#define TX_POSIX_PROT_WRITE 0x2
#define TX_POSIX_PROT_EXEC  0x4
uint64_t tx_posix_syscall_count(void);
#endif
