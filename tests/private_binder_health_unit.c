/* Production discovery + pinned guest VINTF, real private files; test fixture only. */
#define main keal_vm_broker_original_entry
#include "../host-app/src/main/cpp/private_binder_broker.c"
#undef main
#include <assert.h>
#include <sys/stat.h>
static unsigned checks;
static int query(void){struct pb_message *request=calloc(1,sizeof(*request)),*reply=calloc(1,sizeof(*reply));assert(request&&reply);pb_init(request,PB_TX);request->code=8;assert(!string16(request,"android.os.IServiceManager")&&!string16(request,"android.hardware.health.IHealth/default"));assert(!manager(0,request,reply)&&reply->size==8);int32_t value;memcpy(&value,reply->data+4,4);free(request);free(reply);checks++;return value;}
int main(int argc,char **argv){assert(argc==2);char root[PATH_MAX],path[PATH_MAX];snprintf(root,sizeof(root),"%s/manifest-fixture",argv[1]);assert(!mkdir(root,0700));setenv("KEAL_VM_GUEST_ROOT",root,1);setenv("KEAL_VM_ORIGINAL_HEALTH","1",1);
 const char *parts[]={"vendor","vendor/etc","vendor/etc/vintf","vendor/etc/vintf/manifest"};for(unsigned i=0;i<4;i++){snprintf(path,sizeof(path),"%s/%s",root,parts[i]);assert(!mkdir(path,0700));}
 snprintf(path,sizeof(path),"%s/vendor/etc/vintf/manifest/android.hardware.health-service.example.xml",root);
 processes[0]=(struct process){.used=1,.pid=getpid(),.uid=getuid()};connections[0].process=0;
 services[0]=(struct service){.used=1,.node=1,.owner=0};strcpy(services[0].name,"android.hardware.health.IHealth/default");nodes[1]=(struct node){.used=1,.owner=0,.stability=0x3f};assert(!query());
 FILE *f=fopen(path,"w");assert(f&&fwrite(guest_health_manifest,1,sizeof(guest_health_manifest)-1,f)==sizeof(guest_health_manifest)-1&&!fclose(f));assert(query());
 unsetenv("KEAL_VM_ORIGINAL_HEALTH");assert(!query());setenv("KEAL_VM_ORIGINAL_HEALTH","1",1);
 services[0].used=0;assert(!query());services[0].used=1;
 processes[0].used=0;assert(!query());processes[0].used=1;
 nodes[1].used=0;assert(!query());nodes[1].used=1;
 nodes[1].owner=1;assert(!query());nodes[1].owner=0;
 nodes[1].stability=0xc;assert(!query());nodes[1].stability=0x3f;
 f=fopen(path,"a");assert(f&&fputs("changed",f)>=0&&!fclose(f));assert(!query());
 assert(!unlink(path)&&!symlink("/system/etc/hosts",path));assert(!query());assert(!unlink(path));
 printf("PRIVATE_HEALTH_DISCOVERY_UNIT_OK checks=%u actual_production_manager=yes exact_guest_VINTF_required=yes missing_changed_symlink_disabled_dead_owner_wrong_node_unstable_all_refused=yes explicit_unit_fixture_only=yes\n",checks);return 0;}
