/* Pure decision for the ONE original CAP_BLOCK_SUSPEND query made by the
 * pinned libinputreader.so EventHub constructor. Kept separate from the shim so
 * the gate can be unit-tested without JNI, Binder or an Android device.
 *
 * Contract: the original libcap answer is authoritative. This function may only
 * turn a CLEAR answer into SET, never the other way round, and only when:
 *   - the queried capability is CAP_BLOCK_SUSPEND and the set is
 *     EFFECTIVE or PERMITTED (never INHERITABLE/BOUNDING/AMBIENT);
 *   - the immediate foreign caller was identified as the ORIGINAL EventHub
 *     constructor in libinputreader.so;
 *   - the real kernel accepted EPOLLWAKEUP for this process.
 * Anything else returns 0 and the caller must delegate the real value. */
#ifndef KEAL_VM_GUEST_INPUT_WAKE_CAPABILITY_H
#define KEAL_VM_GUEST_INPUT_WAKE_CAPABILITY_H
#define KEAL_VM_CAP_BLOCK_SUSPEND 36
#define KEAL_VM_CAP_EFFECTIVE 0
#define KEAL_VM_CAP_PERMITTED 1
#define KEAL_VM_CAP_SET 1
/* Returns 1 only when the original CLEAR value must be replaced by SET. */
static inline int keal_vm_input_wake_adapt(int cap_value,int cap_flag,int real_value,
                                           int caller_is_original_event_hub,
                                           int measured_epollwakeup){
    if(real_value!=0)return 0;   /* only an explicit CLEAR answer may change */
    if(cap_value!=KEAL_VM_CAP_BLOCK_SUSPEND)return 0;        /* other capability */
    if(cap_flag!=KEAL_VM_CAP_EFFECTIVE&&cap_flag!=KEAL_VM_CAP_PERMITTED)return 0;
    if(!caller_is_original_event_hub)return 0;               /* other caller */
    if(measured_epollwakeup!=1)return 0;                     /* kernel refused */
    return 1;
}
#endif
