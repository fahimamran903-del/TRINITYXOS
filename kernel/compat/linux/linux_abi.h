#ifndef TRINITYX_LINUX_ABI_H
#define TRINITYX_LINUX_ABI_H
#include <stdint.h>
/* Linux x86_64 syscall numbers. This is the stable numeric ABI boundary;
 * implementation remains a separate personality over TRINITY syscalls. */
#define LINUX_SYS_READ 0
#define LINUX_SYS_WRITE 1
#define LINUX_SYS_OPEN 2
#define LINUX_SYS_CLOSE 3
#define LINUX_SYS_STAT 4
#define LINUX_SYS_LSEEK 8
#define LINUX_SYS_MMAP 9
#define LINUX_SYS_MUNMAP 11
#define LINUX_SYS_BRK 12
#define LINUX_SYS_FORK 57
#define LINUX_SYS_EXECVE 59
#define LINUX_SYS_EXIT 60
#define LINUX_SYS_WAIT4 61
#define LINUX_SYS_GETPID 39
#define LINUX_SYS_SOCKET 41
#define LINUX_SYS_CONNECT 42
#define LINUX_SYS_ACCEPT 43
#define LINUX_SYS_CLONE 56
#define LINUX_SYS_UNAME 63
#define LINUX_SYS_GETPPID 110
#define LINUX_SYS_ARCH_PRCTL 158
#define LINUX_SYS_EXIT_GROUP 231
int linux_abi_known_syscall(uint64_t nr);
#endif
