/* Deterministic HAL/ioctl response fixtures ONLY. These tests exercise real
 * descriptor ownership/cleanup but do NOT call ordinary files sync_files.
 * Genuine kernel sync_file codec tests and original-HAL output tests are
 * separate integration modes, never inferred from these unit fixtures. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/sync_file.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#define MAX_LAYERS 128
static int valid_fd[8192],closes[8192],status_value,interrupts,ioctl_calls;static unsigned cases;
static int allocate_fd(int valid){int fd=open("/dev/null",O_RDONLY);assert(fd>=0&&fd<8192);valid_fd[fd]=valid;closes[fd]=0;return fd;}
static int fixture_ioctl(int fd,unsigned long command,void *arg){assert(command==SYNC_IOC_FILE_INFO);ioctl_calls++;if(interrupts){interrupts--;errno=EINTR;return -1;}if(fd<0||fd>=8192||!valid_fd[fd]){errno=ENOTTY;return -1;}((struct sync_file_info*)arg)->status=status_value;return 0;}
static int counted_close(int fd){assert(fd>=0&&fd<8192);closes[fd]++;return close(fd);}
#define ioctl fixture_ioctl
#define close counted_close
#define KEAL_VM_PRESENT_NO_CODEC 1
#include "guest_composer_present.inc"
#undef ioctl
#undef close
struct hal_fixture {unsigned first_count,second_count;int first_error,second_error,invalid_id,duplicate_id,alias_fd,alias_present,negative_fd,invalid_type,present_fd;unsigned calls;};
static int exists(void *unused,uint64_t id){(void)unused;return id>=101&&id<101+MAX_LAYERS;}
static int get_fixture(void *opaque,uint64_t display,uint32_t *count,uint64_t *ids,int *fds){
 struct hal_fixture *f=opaque;assert(display==77);f->calls++;
 if(!ids&&!fds){*count=f->first_count;return f->first_error;}
 assert(ids&&fds);for(unsigned i=0;i<f->second_count;i++){ids[i]=101+i;fds[i]=allocate_fd(!f->invalid_type);}
 if(f->invalid_id&&f->second_count)ids[0]=9999;
 if(f->duplicate_id&&f->second_count>1)ids[1]=ids[0];
 if(f->alias_fd&&f->second_count>1){close(fds[1]);fds[1]=fds[0];}
 if(f->alias_present&&f->second_count){close(fds[0]);fds[0]=f->present_fd;}
 if(f->negative_fd&&f->second_count){close(fds[0]);fds[0]=-2;}
 *count=f->second_count;return f->second_error;
}
static unsigned descriptors(void){DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;struct dirent *e;while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))n++;closedir(d);return n;}
static void reset(struct present_output *o,struct hal_fixture *f){init_present_output(o);memset(f,0,sizeof(*f));status_value=interrupts=ioctl_calls=0;cases++;}
static void cleanup_check(struct present_output *o,unsigned baseline){free_present_output(o);assert(o->present_fd==-1&&o->count==0&&o->query_calls==0);assert(descriptors()==baseline);}
int main(void){struct present_output o;struct hal_fixture f;unsigned base=descriptors();
 reset(&o,&f);assert(collect_release_output(&f,77,NULL,exists,NULL,&o)==8);cleanup_check(&o,base);
 reset(&o,&f);assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==0&&o.query_calls==2&&o.count==0&&present_result_count(&o)==1);cleanup_check(&o,base);
 reset(&o,&f);o.present_fd=allocate_fd(1);f.first_count=f.second_count=3;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==0&&o.query_calls==2&&o.count==3&&present_result_count(&o)==2);for(unsigned i=0;i<3;i++)assert(fcntl(o.fds[i],F_GETFD)&FD_CLOEXEC);assert(fcntl(o.present_fd,F_GETFD)&FD_CLOEXEC);cleanup_check(&o,base);
 reset(&o,&f);o.present_fd=allocate_fd(0);assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6&&o.query_calls==0);cleanup_check(&o,base);
 reset(&o,&f);o.present_fd=-2;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);cleanup_check(&o,base);
 reset(&o,&f);o.present_fd=allocate_fd(1);f.first_count=129;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6&&o.query_calls==1);cleanup_check(&o,base);
 reset(&o,&f);o.present_fd=allocate_fd(1);f.first_error=8;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==8&&o.query_calls==1);cleanup_check(&o,base);
 reset(&o,&f);o.present_fd=allocate_fd(1);f.first_count=f.second_count=3;f.second_error=6;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6&&o.query_calls==2&&o.count==0);cleanup_check(&o,base); /* partial FDs must close despite count=0 */
 reset(&o,&f);f.first_count=1;f.second_count=2;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);cleanup_check(&o,base);
 reset(&o,&f);f.first_count=f.second_count=2;f.invalid_id=1;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);cleanup_check(&o,base);
 reset(&o,&f);f.first_count=f.second_count=2;f.duplicate_id=1;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);cleanup_check(&o,base);
 reset(&o,&f);f.first_count=f.second_count=2;f.alias_fd=1;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);int alias=o.fds[0];cleanup_check(&o,base);assert(closes[alias]==1);
 reset(&o,&f);o.present_fd=f.present_fd=allocate_fd(1);f.first_count=f.second_count=1;f.alias_present=1;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);alias=o.present_fd;cleanup_check(&o,base);assert(closes[alias]==1);
 reset(&o,&f);f.first_count=f.second_count=2;f.negative_fd=1;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);cleanup_check(&o,base);
 reset(&o,&f);f.first_count=f.second_count=2;f.invalid_type=1;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);cleanup_check(&o,base);
 reset(&o,&f);status_value=-EIO;o.present_fd=allocate_fd(1);f.first_count=f.second_count=2;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==0&&present_result_count(&o)==2);cleanup_check(&o,base); /* preserve real error fence, not fake completion */
 reset(&o,&f);interrupts=2;o.present_fd=allocate_fd(1);assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==0&&ioctl_calls==3);cleanup_check(&o,base);
 reset(&o,&f);interrupts=100;o.present_fd=allocate_fd(1);assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6&&ioctl_calls==8);cleanup_check(&o,base);
 reset(&o,&f);status_value=2;o.present_fd=allocate_fd(1);assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);cleanup_check(&o,base);
 reset(&o,&f);f.first_count=f.second_count=MAX_LAYERS;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==0&&o.count==MAX_LAYERS);cleanup_check(&o,base);
 reset(&o,&f);f.first_error=-EINVAL;assert(collect_release_output(&f,77,get_fixture,exists,NULL,&o)==6);cleanup_check(&o,base);
 printf("COMPOSER_PRESENT_POLICY_UNIT_OK cases=%u bounded_count_and_ID_validation=yes real_FD_cleanup_on_partial_HAL_failure=yes duplicate_numeric_FD_closed_once=yes negative_fences_never_serialized=yes error_sync_file_not_converted_to_success=yes EINTR_bounded=yes HAL_and_ioctl_response_fixture=yes real_kernel_and_original_HAL_proofs=separate_integration desktop_verified=no\n",cases);return 0;
}
