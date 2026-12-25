/* Unit fixture for the CAP_BLOCK_SUSPEND view applied to the ORIGINAL
 * libinputreader.so EventHub constructor.
 *
 * This exercises the real production header and the real decision function.
 * It does NOT verify Android input, a device, or a desktop: a capability view
 * is not a capability grant, and measured_epollwakeup here is an input value.
 * desktop_verified=no is reported truthfully. */
#include <assert.h>
#include <stdio.h>
#include "../host-app/src/main/cpp/guest_input_wake_capability.h"

static unsigned cases;

static void expect_adapt(int cap_value,int cap_flag,int real_value,int caller,int measured,int expected){
    int actual=keal_vm_input_wake_adapt(cap_value,cap_flag,real_value,caller,measured);
    if(actual!=expected){
        fprintf(stderr,"FAIL case=%u cap=%d flag=%d real=%d caller=%d measured=%d actual=%d expected=%d\n",
                cases,cap_value,cap_flag,real_value,caller,measured,actual,expected);
        assert(0);
    }
    cases++;
}

int main(void){
    const int BLOCK=KEAL_VM_CAP_BLOCK_SUSPEND;
    /* The one accepted case: original EventHub, CLEAR value, kernel allows wake. */
    expect_adapt(BLOCK,KEAL_VM_CAP_EFFECTIVE,0,1,1,1);
    expect_adapt(BLOCK,KEAL_VM_CAP_PERMITTED,0,1,1,1);
    /* A real SET value is never rewritten. */
    expect_adapt(BLOCK,KEAL_VM_CAP_EFFECTIVE,1,1,1,0);
    expect_adapt(BLOCK,KEAL_VM_CAP_PERMITTED,1,1,1,0);
    /* Kernel refused EPOLLWAKEUP: keep the original CLEAR answer. */
    expect_adapt(BLOCK,KEAL_VM_CAP_EFFECTIVE,0,1,0,0);
    expect_adapt(BLOCK,KEAL_VM_CAP_PERMITTED,0,1,0,0);
    expect_adapt(BLOCK,KEAL_VM_CAP_EFFECTIVE,0,1,-1,0);
    /* Caller is not the original EventHub constructor. */
    expect_adapt(BLOCK,KEAL_VM_CAP_EFFECTIVE,0,0,1,0);
    expect_adapt(BLOCK,KEAL_VM_CAP_PERMITTED,0,0,1,0);
    /* Every other capability is delegated untouched. */
    for(int cap=0;cap<64;cap++){
        if(cap==BLOCK)continue;
        expect_adapt(cap,KEAL_VM_CAP_EFFECTIVE,0,1,1,0);
        expect_adapt(cap,KEAL_VM_CAP_PERMITTED,0,1,1,0);
    }
    /* Sets other than EFFECTIVE/PERMITTED are never adapted. */
    for(int flag=2;flag<8;flag++){
        expect_adapt(BLOCK,flag,0,1,1,0);
    }
    /* Negative flag values and a negative capability id stay delegated. */
    expect_adapt(BLOCK,-1,0,1,1,0);
    expect_adapt(-1,KEAL_VM_CAP_EFFECTIVE,0,1,1,0);
    /* Real value other than 0/1 (libcap could return anything) is not SET. */
    expect_adapt(BLOCK,KEAL_VM_CAP_EFFECTIVE,-1,1,1,0);
    expect_adapt(BLOCK,KEAL_VM_CAP_EFFECTIVE,2,1,1,0);
    /* Everything false at once. */
    expect_adapt(0,0,0,0,0,0);
    printf("GUEST_INPUT_WAKE_CAPABILITY_UNIT_OK cases=%u adaptation_is_view_not_grant=yes other_capabilities_delegated=yes kernel_refusal_preserved=yes desktop_verified=no\n",cases);
    return 0;
}
