// Keal-VM - private property area (prototype)
// 客体属性与宿主隔离：不读写宿主 __system_property_area__。
#ifndef KEAL_VM_VM_PROPS_H
#define KEAL_VM_VM_PROPS_H

#define VM_PROP_MAX 128
#define VM_PROP_KEY 96
#define VM_PROP_VAL 256

int  vm_props_init(const char *state_root);
int  vm_props_set(const char *key, const char *value);
const char *vm_props_get(const char *key);
int  vm_props_load(const char *file);
int  vm_props_dump(char *out, int out_len);

#endif
