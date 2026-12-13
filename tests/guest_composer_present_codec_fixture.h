#ifndef KEAL_VM_PRESENT_CODEC_FIXTURE_H
#define KEAL_VM_PRESENT_CODEC_FIXTURE_H
/* Explicit DEVELOPMENT codec fixture, never compiled into the APK. It returns
 * actual kernel sync_files supplied by the test producer, NOT positive fences
 * from the original CPU HAL. This isolates codec/ownership/transport coverage
 * from the original HAL integration (which legitimately returns no fence).
 * Never published under a hardware HAL name or used to boot SurfaceFlinger. */
#include <errno.h>
#include <fcntl.h>
#include <linux/sync_file.h>
#include <sys/ioctl.h>
#include <string.h>
#ifndef MAX_LAYERS
#define MAX_LAYERS 128
#endif
#include "guest_composer_parcel.inc"
#include "guest_composer_present.inc"
struct codec_fixture_input {int fd;};
static int codec_fixture_has_layer(void *opaque,uint64_t id){(void)opaque;return id>=601&&id<=603;}
static int codec_fixture_get(void *opaque,uint64_t display,uint32_t *count,uint64_t *ids,int *fds){
 struct codec_fixture_input *input=opaque;if(display!=9001)return 2;if(!ids&&!fds){*count=3;return 0;}if(*count<3||!ids||!fds)return 6;
 for(unsigned i=0;i<3;i++){ids[i]=601+i;fds[i]=-1;}fds[0]=fcntl(input->fd,F_DUPFD_CLOEXEC,0);if(fds[0]<0)return 6;fds[2]=fcntl(input->fd,F_DUPFD_CLOEXEC,0);if(fds[2]<0)return 6;*count=3;return 0;
}
static binder_status_t present_codec_fixture_dispatch(AIBinder *binder,transaction_code_t code,const AParcel *in,AParcel *out){
 (void)binder;if(code!=5&&code!=6)return STATUS_UNKNOWN_TRANSACTION;struct present_output output;init_present_output(&output);
 if(AParcel_readParcelFileDescriptor(in,&output.present_fd)||output.present_fd<0||AParcel_getDataPosition(in)!=AParcel_getDataSize(in)){free_present_output(&output);return STATUS_BAD_VALUE;}
 struct codec_fixture_input input={output.present_fd};int error=collect_release_output(&input,9001,codec_fixture_get,codec_fixture_has_layer,NULL,&output);
 if(error){free_present_output(&output);return STATUS_BAD_VALUE;}
 AStatus *status=AStatus_newOk();binder_status_t result=AParcel_writeStatusHeader(out,status);AStatus_delete(status);
 if(!result)result=AParcel_writeInt32(out,(int32_t)present_result_count(&output));if(!result)result=write_present_outputs(out,9001,&output);
 free_present_output(&output);return result?result:code==6?STATUS_BAD_VALUE:STATUS_OK; /* explicit test-only post-serialization failure */
}
#endif
