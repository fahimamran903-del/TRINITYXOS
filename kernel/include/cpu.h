#ifndef TRINITYX_CPU_H
#define TRINITYX_CPU_H
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint32_t max_basic_leaf;
    uint32_t max_extended_leaf;
    uint32_t apic_id;
    uint32_t logical_cpus;
    bool apic;
    bool x2apic;
    bool nx;
    bool page1g;
    bool syscall;
    bool sse2;
    bool avx;
    bool invariant_tsc;
} cpu_features_t;

void cpu_init(void);
const cpu_features_t *cpu_features(void);
void cpu_print_features(void);

#endif
