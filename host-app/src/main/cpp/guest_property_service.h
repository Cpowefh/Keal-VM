/* Original Keal-VM authenticated private property protocol/policy. */
#ifndef KEAL_VM_GUEST_PROPERTY_SERVICE_H
#define KEAL_VM_GUEST_PROPERTY_SERVICE_H
#include "guest_property_context.h"
#include "private_binder.h"
#define GP_NAME_MAX 255u
#define GP_VALUE_MAX 91u
#define GP_PERSIST_MAX 512u
#define GP_PERSIST_MAGIC 0x56505031u
#define GP_META_OP 100u
#define GP_SET_OP 101u
#define GP_CLIENT_KIND 3u
struct gp_metadata {uint32_t schema,size;uint64_t device,inode;uint32_t uid,properties;};
int gp_validate_name(const char *key);
int gp_validate_value(const char *value);
int gp_service_start(const char *root,const char *area_file);
int gp_service_message(const struct pb_message *request,struct pb_message *reply);
int gp_service_fatal(void);
int gp_client_attach(void);
int gp_client_set(const char *key,const char *value);
#endif
