#include "../include/capability.h"
#include "../include/spinlock.h"
#include <stddef.h>

#define CAP_MAX 256
#define CAP_MAGIC 0xC4A7U

typedef struct { uint16_t magic; uint16_t generation; uint64_t object_id; cap_rights_t rights; bool used; } cap_entry_t;
static cap_entry_t g_caps[CAP_MAX];
static spinlock_t g_cap_lock = {0};

bool cap_init(void) { uint64_t f = spin_lock_irqsave(&g_cap_lock); for (size_t i=0;i<CAP_MAX;i++) g_caps[i]=(cap_entry_t){0}; spin_unlock_irqrestore(&g_cap_lock,f); return true; }

cap_handle_t cap_grant(uint64_t object_id, cap_rights_t rights) {
    if (!object_id || !rights) return CAP_INVALID;
    uint64_t f=spin_lock_irqsave(&g_cap_lock); for (uint32_t i=1;i<CAP_MAX;i++) if(!g_caps[i].used){ g_caps[i].magic=CAP_MAGIC; g_caps[i].generation++; if(!g_caps[i].generation)g_caps[i].generation=1; g_caps[i].object_id=object_id; g_caps[i].rights=rights; g_caps[i].used=true; cap_handle_t h=(g_caps[i].generation<<16)|i; spin_unlock_irqrestore(&g_cap_lock,f); return h; } spin_unlock_irqrestore(&g_cap_lock,f); return CAP_INVALID;
}

bool cap_check(cap_handle_t h, cap_rights_t rights, uint64_t *out) {
    uint32_t i=h&0xFFFFU, gen=h>>16; if(i==0||i>=CAP_MAX||!rights)return false; uint64_t f=spin_lock_irqsave(&g_cap_lock); bool ok=g_caps[i].used&&g_caps[i].magic==CAP_MAGIC&&g_caps[i].generation==gen&&(g_caps[i].rights&rights)==rights; if(ok&&out)*out=g_caps[i].object_id; spin_unlock_irqrestore(&g_cap_lock,f); return ok;
}

bool cap_revoke(cap_handle_t h) { uint32_t i=h&0xFFFFU,gen=h>>16; if(i==0||i>=CAP_MAX)return false; uint64_t f=spin_lock_irqsave(&g_cap_lock); bool ok=g_caps[i].used&&g_caps[i].generation==gen; if(ok)g_caps[i].used=false; spin_unlock_irqrestore(&g_cap_lock,f); return ok; }

bool cap_self_test(void){ if(!cap_init())return false; cap_handle_t h=cap_grant(42,CAP_R_READ|CAP_R_WRITE); uint64_t id=0; bool ok=cap_check(h,CAP_R_READ,&id)&&id==42&&!cap_check(h,CAP_R_EXEC,NULL); ok=ok&&cap_revoke(h)&&!cap_check(h,CAP_R_READ,NULL); return ok; }
