/**
 * @file service_registry.c
 * @brief Implementation of the Service Registry storage facility.
 *
 * @copyright TRINITYX Technologies. Part of the TRINITY Operating System.
 */

#include "service_registry.h"
#include "../../include/mutex.h"
#include "../../include/string.h"
#include <stddef.h>

/**
 * @brief One storage slot in the registry table.
 *
 * `in_use` distinguishes an empty slot from a slot holding a valid
 * descriptor. Slots are never physically compacted on removal (doing so
 * would invalidate pointers returned by service_registry_find_by_name()
 * and service_registry_find_by_id() for unrelated services); instead a
 * removed slot is simply marked unused and becomes available for reuse
 * by a future service_registry_add() call.
 */
typedef struct {
    bool in_use;
    service_descriptor_t descriptor;
} service_registry_slot_t;

/** Backing storage for all registered services. */
static service_registry_slot_t g_slots[SERVICE_REGISTRY_MAX_SERVICES];

/** Number of slots currently marked `in_use`. */
static uint32_t g_slot_count = 0;

/** Monotonically increasing counter used to assign unique service IDs.
 *  Identifier 0 (SERVICE_ID_INVALID) is never assigned, so the counter
 *  starts at 1. */
static uint32_t g_next_id = 1;

/** Serializes all access to the tables above. */
static mutex_t g_registry_lock = MUTEX_INIT;

void service_registry_init(void) {
    mutex_init(&g_registry_lock);
    memset(g_slots, 0, sizeof(g_slots));
    g_slot_count = 0;
    g_next_id = 1;
}

/**
 * @brief Finds the storage slot for a given name.
 *
 * Internal helper. Caller must already hold g_registry_lock.
 *
 * @return Pointer to the matching slot, or NULL if not found.
 */
static service_registry_slot_t *find_slot_by_name_locked(const char *name) {
    for (uint32_t i = 0; i < SERVICE_REGISTRY_MAX_SERVICES; i++) {
        if (g_slots[i].in_use && strcmp(g_slots[i].descriptor.name, name) == 0) {
            return &g_slots[i];
        }
    }
    return NULL;
}

/**
 * @brief Finds the storage slot for a given identifier.
 *
 * Internal helper. Caller must already hold g_registry_lock.
 *
 * @return Pointer to the matching slot, or NULL if not found.
 */
static service_registry_slot_t *find_slot_by_id_locked(service_id_t id) {
    if (id == SERVICE_ID_INVALID) {
        return NULL;
    }
    for (uint32_t i = 0; i < SERVICE_REGISTRY_MAX_SERVICES; i++) {
        if (g_slots[i].in_use && g_slots[i].descriptor.id == id) {
            return &g_slots[i];
        }
    }
    return NULL;
}

/**
 * @brief Finds the first slot with `in_use == false`.
 *
 * Internal helper. Caller must already hold g_registry_lock.
 *
 * @return Pointer to a free slot, or NULL if the table is full.
 */
static service_registry_slot_t *find_free_slot_locked(void) {
    for (uint32_t i = 0; i < SERVICE_REGISTRY_MAX_SERVICES; i++) {
        if (!g_slots[i].in_use) {
            return &g_slots[i];
        }
    }
    return NULL;
}

service_result_t service_registry_add(const service_descriptor_t *descriptor, service_id_t *out_id) {
    if (!descriptor) {
        return SERVICE_ERROR_INVALID_ARGUMENT;
    }
    if (descriptor->name[0] == '\0') {
        return SERVICE_ERROR_INVALID_ARGUMENT;
    }
    if (!descriptor->initialize || !descriptor->start) {
        return SERVICE_ERROR_INVALID_ARGUMENT;
    }
    if (descriptor->dependency_count > SERVICE_MAX_DEPENDENCIES) {
        return SERVICE_ERROR_INVALID_ARGUMENT;
    }

    mutex_lock(&g_registry_lock);

    if (find_slot_by_name_locked(descriptor->name) != NULL) {
        mutex_unlock(&g_registry_lock);
        return SERVICE_ERROR_ALREADY_EXISTS;
    }

    service_registry_slot_t *slot = find_free_slot_locked();
    if (!slot) {
        mutex_unlock(&g_registry_lock);
        return SERVICE_ERROR_REGISTRY_FULL;
    }

    slot->descriptor = *descriptor;
    slot->descriptor.id = (service_id_t)g_next_id++;
    slot->descriptor.state = SERVICE_STATE_CREATED;
    slot->descriptor.last_start_ticks = 0;
    slot->descriptor.restart_count = 0;
    slot->in_use = true;
    g_slot_count++;

    if (out_id) {
        *out_id = slot->descriptor.id;
    }

    mutex_unlock(&g_registry_lock);
    return SERVICE_OK;
}

service_result_t service_registry_remove(service_id_t id) {
    mutex_lock(&g_registry_lock);

    service_registry_slot_t *slot = find_slot_by_id_locked(id);
    if (!slot) {
        mutex_unlock(&g_registry_lock);
        return SERVICE_ERROR_NOT_FOUND;
    }

    slot->in_use = false;
    memset(&slot->descriptor, 0, sizeof(slot->descriptor));
    g_slot_count--;

    mutex_unlock(&g_registry_lock);
    return SERVICE_OK;
}

service_descriptor_t *service_registry_find_by_name(const char *name) {
    if (!name) {
        return NULL;
    }

    mutex_lock(&g_registry_lock);
    service_registry_slot_t *slot = find_slot_by_name_locked(name);
    mutex_unlock(&g_registry_lock);

    return slot ? &slot->descriptor : NULL;
}

service_descriptor_t *service_registry_find_by_id(service_id_t id) {
    mutex_lock(&g_registry_lock);
    service_registry_slot_t *slot = find_slot_by_id_locked(id);
    mutex_unlock(&g_registry_lock);

    return slot ? &slot->descriptor : NULL;
}

uint32_t service_registry_count(void) {
    return g_slot_count;
}

service_descriptor_t *service_registry_get_at(uint32_t index) {
    mutex_lock(&g_registry_lock);

    uint32_t seen = 0;
    service_descriptor_t *result = NULL;
    for (uint32_t i = 0; i < SERVICE_REGISTRY_MAX_SERVICES; i++) {
        if (!g_slots[i].in_use) {
            continue;
        }
        if (seen == index) {
            result = &g_slots[i].descriptor;
            break;
        }
        seen++;
    }

    mutex_unlock(&g_registry_lock);
    return result;
}
