#ifndef TRINITYX_SMP_H
#define TRINITYX_SMP_H
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint32_t discovered_cpus;
    uint32_t bsp_apic_id;
    bool apic_available;
    bool x2apic_available;
    bool multiprocessor_capable;
    bool secondary_cpus_online;
    uint32_t online_cpus;
    uint32_t trampoline_phys;
} smp_info_t;

void smp_init(const void *boot_params);
bool smp_boot_aps(void);
const smp_info_t *smp_info(void);
void smp_print_info(void);

#endif
