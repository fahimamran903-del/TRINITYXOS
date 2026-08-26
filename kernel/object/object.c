/* TRINITY-X — kernel/object/object.c
 * Lihat object.h untuk desain & batasan jujur. Registry global dilindungi
 * spinlock_t (konsisten dengan lock primitif lain di kernel/include/). */
#include "object.h"
#include "../include/spinlock.h"
#include "../include/string.h"
#include "../include/serial.h"

static object_t *g_registry_head = NULL;
static spinlock_t g_registry_lock = {0};
static uint64_t g_registry_count = 0;

void object_init(object_t *obj, object_type_t type, const char *name, object_destroy_fn destroy) {
    if (!obj) return;

    obj->type = type;
    obj->refcount = 1;
    obj->destroy = destroy;
    obj->registry_next = NULL;

    if (name) {
        strncpy(obj->name, name, OBJECT_NAME_MAX - 1);
        obj->name[OBJECT_NAME_MAX - 1] = '\0';
    } else {
        obj->name[0] = '\0';
    }
}

void object_retain(object_t *obj) {
    if (!obj) return;
    __sync_fetch_and_add(&obj->refcount, 1);
}

void object_release(object_t *obj) {
    if (!obj) return;

    int32_t remaining = __sync_sub_and_fetch(&obj->refcount, 1);
    if (remaining > 0) return;

    if (obj->destroy) obj->destroy(obj);

    /* Lepaskan dari registry (no-op aman jika tidak pernah didaftarkan --
     * linear-search sederhana, cukup untuk jumlah object kernel yang
     * realistis saat ini). */
    spin_lock(&g_registry_lock);
    object_t *prev = NULL;
    object_t *cur = g_registry_head;
    while (cur) {
        if (cur == obj) {
            if (prev) prev->registry_next = cur->registry_next;
            else g_registry_head = cur->registry_next;
            g_registry_count--;
            break;
        }
        prev = cur;
        cur = cur->registry_next;
    }
    spin_unlock(&g_registry_lock);
}

void object_register(object_t *obj) {
    if (!obj) return;

    spin_lock(&g_registry_lock);
    obj->registry_next = g_registry_head;
    g_registry_head = obj;
    g_registry_count++;
    spin_unlock(&g_registry_lock);
}

object_t *object_find_by_name(const char *name) {
    if (!name) return NULL;

    spin_lock(&g_registry_lock);
    object_t *cur = g_registry_head;
    while (cur) {
        if (cur->name[0] != '\0' && strcmp(cur->name, name) == 0) {
            spin_unlock(&g_registry_lock);
            return cur;
        }
        cur = cur->registry_next;
    }
    spin_unlock(&g_registry_lock);
    return NULL;
}

uint64_t object_registry_count(void) {
    spin_lock(&g_registry_lock);
    uint64_t n = g_registry_count;
    spin_unlock(&g_registry_lock);
    return n;
}

/* ---- Self-test ---- */

static int g_test_destroy_calls = 0;

static void test_object_destroy(object_t *obj) {
    (void)obj;
    g_test_destroy_calls++;
}

bool object_self_test(void) {
    serial_puts("[object] self-test: membuat object, retain/release, cek destroy + registry...\n");

    uint64_t baseline = object_registry_count();
    g_test_destroy_calls = 0;

    object_t obj_a;
    object_init(&obj_a, OBJECT_TYPE_GENERIC, "test.object.a", test_object_destroy);
    object_register(&obj_a);

    object_t obj_b;
    object_init(&obj_b, OBJECT_TYPE_FILE, "test.object.b", test_object_destroy);
    object_register(&obj_b);

    if (object_registry_count() != baseline + 2) {
        serial_puts("[object] self-test GAGAL: registry_count tidak bertambah 2 setelah register.\n");
        return false;
    }

    /* Lookup by name harus menemukan objek yang benar. */
    if (object_find_by_name("test.object.b") != &obj_b) {
        serial_puts("[object] self-test GAGAL: object_find_by_name tidak menemukan objek yang benar.\n");
        return false;
    }
    if (object_find_by_name("tidak.ada") != NULL) {
        serial_puts("[object] self-test GAGAL: lookup nama yang tidak ada seharusnya NULL.\n");
        return false;
    }

    /* Retain menaikkan refcount -> destroy TIDAK boleh terpanggil pada
     * release pertama, HANYA pada release kedua (refcount 2 -> 1 -> 0). */
    object_retain(&obj_a);
    object_release(&obj_a);
    if (g_test_destroy_calls != 0) {
        serial_puts("[object] self-test GAGAL: destroy() terpanggil sebelum refcount benar-benar 0.\n");
        return false;
    }
    object_release(&obj_a);
    if (g_test_destroy_calls != 1) {
        serial_puts("[object] self-test GAGAL: destroy() tidak terpanggil tepat sekali saat refcount capai 0.\n");
        return false;
    }

    object_release(&obj_b);
    if (g_test_destroy_calls != 2) {
        serial_puts("[object] self-test GAGAL: destroy() obj_b tidak terpanggil.\n");
        return false;
    }

    if (object_registry_count() != baseline) {
        serial_puts("[object] self-test GAGAL: registry_count tidak kembali ke baseline setelah semua dilepas.\n");
        return false;
    }
    if (object_find_by_name("test.object.a") != NULL) {
        serial_puts("[object] self-test GAGAL: objek yang sudah dilepas masih ditemukan lookup.\n");
        return false;
    }

    serial_puts("[object] self-test: refcount, destroy tepat-sekali, registry, dan lookup semuanya benar.\n");
    serial_puts("Object Manager Stable\n");
    return true;
}
