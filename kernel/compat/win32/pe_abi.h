#ifndef TRINITYX_WIN32_ABI_H
#define TRINITYX_WIN32_ABI_H
#include <stdint.h>
#include <stdbool.h>
bool tx_pe32plus_header_valid(const void *image, uint64_t size);
#endif
