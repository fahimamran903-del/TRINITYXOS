#include "linux_abi.h"
int linux_abi_known_syscall(uint64_t n){switch(n){case 0:case 1:case 2:case 3:case 4:case 8:case 9:case 11:case 12:case 39:case 41:case 42:case 43:case 56:case 57:case 59:case 60:case 61:case 63:case 110:case 158:case 231:return 1;default:return 0;}}
