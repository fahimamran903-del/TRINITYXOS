#ifndef TRINITYX_ANDROID_ABI_H
#define TRINITYX_ANDROID_ABI_H
#include <stdint.h>
#define TX_ANDROID_BINDER_PROTOCOL_VERSION 8
#define TX_ANDROID_ABI_STAGE "runtime-required"
uint32_t tx_android_binder_protocol(void);
#endif
