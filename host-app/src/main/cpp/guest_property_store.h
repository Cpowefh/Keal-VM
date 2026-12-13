/* Original Keal-VM read-only guest property snapshot, not Android's property service. */
#ifndef KEAL_VM_GUEST_PROPERTY_STORE_H
#define KEAL_VM_GUEST_PROPERTY_STORE_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char *key;
    char *value;
    char *source;
    unsigned line;
} guest_property;

typedef struct {
    guest_property *items;
    size_t count;
    size_t capacity;
    size_t files;
    size_t aliases;
} guest_property_store;

/* Caller zero-initializes store. Failure empties it, with no host fallback. */
int guest_properties_load(guest_property_store *store, const char *root, char *error, size_t cap);
void guest_properties_free(guest_property_store *store);
const guest_property *guest_property_find(const guest_property_store *store, const char *key);
int32_t guest_property_int(const guest_property *property, int32_t fallback);
int64_t guest_property_long(const guest_property *property, int64_t fallback);
int guest_property_boolean(const guest_property *property, int fallback);
#endif
