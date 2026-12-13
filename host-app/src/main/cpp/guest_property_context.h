/* Original pinned-guest private property context adapter. No kernel identity emulation. */
#ifndef KEAL_VM_GUEST_PROPERTY_CONTEXT_H
#define KEAL_VM_GUEST_PROPERTY_CONTEXT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
#include <sys/system_properties.h>
#define GP_AREA_SIZE (1024u*1024u)
#define GP_AREA_MAGIC 0x504f5250u
#define GP_AREA_VERSION 0xfc6ed0abu
#define GP_SCHEMA_MAGIC 0x56475031u
#define GP_SCHEMA_VERSION 1u
/* AOSP pinned prop_area and prop_info ABI. Original Bionic performs every trie/read/write operation. */
struct gp_area {uint32_t used;_Atomic uint32_t serial;uint32_t magic,version;uint32_t reserved[28];unsigned char data[];};
_Static_assert(sizeof(struct gp_area)==128,"Pinned property area header");
struct gp_native_api {
 const prop_info *(*find)(const char*);
 int (*get)(const char*,char*);
 int (*read)(const prop_info*,char*,char*);
 void (*read_callback)(const prop_info*,void(*)(void*,const char*,const char*,uint32_t),void*);
 uint32_t (*serial)(const prop_info*),(*area_serial)(void);
 const prop_info *(*find_nth)(unsigned);
 int (*foreach)(void(*)(const prop_info*,void*),void*);
 bool (*wait)(const prop_info*,uint32_t,uint32_t*,const struct timespec*);
 uint32_t (*wait_any)(uint32_t);
 int (*add)(const char*,unsigned,const char*,unsigned);
 int (*update)(prop_info*,const char*,unsigned);
};
int gp_area_format(void *area,size_t size);
int gp_context_attach(void *area,size_t size);
const struct gp_native_api *gp_native(void);
int gp_context_contains(const prop_info *pi);
const char *gp_context_build_id(void);
#endif
