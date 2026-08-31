#ifndef TRINITYX_CAPABILITY_H
#define TRINITYX_CAPABILITY_H
#include <stdint.h>
#include <stdbool.h>

typedef uint32_t cap_handle_t;
typedef uint32_t cap_rights_t;
#define CAP_R_READ   (1U << 0)
#define CAP_R_WRITE  (1U << 1)
#define CAP_R_EXEC   (1U << 2)
#define CAP_R_MAP    (1U << 3)
#define CAP_R_IOCTL  (1U << 4)
#define CAP_R_ADMIN  (1U << 5)
#define CAP_INVALID  0U

bool cap_init(void);
cap_handle_t cap_grant(uint64_t object_id, cap_rights_t rights);
bool cap_check(cap_handle_t handle, cap_rights_t rights, uint64_t *object_id_out);
bool cap_revoke(cap_handle_t handle);
bool cap_self_test(void);

#endif
