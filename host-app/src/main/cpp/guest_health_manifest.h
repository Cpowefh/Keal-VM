#include <limits.h>
#include <fcntl.h>
/* Byte-pinned original guest vendor VINTF; compare installed bytes before discovery. */
static const char guest_health_manifest[]="<!--\n    Input:\n        hardware/interfaces/health/aidl/default/android.hardware.health-service.example.xml\n-->\n<manifest version=\"9.0\" type=\"device\">\n    <hal format=\"aidl\">\n        <name>android.hardware.health</name>\n        <version>3</version>\n        <fqname>IHealth/default</fqname>\n    </hal>\n</manifest>\n";
static int guest_health_declared(void){
 const char *enabled=getenv("KEAL_VM_ORIGINAL_HEALTH"),*root=getenv("KEAL_VM_GUEST_ROOT");
 if(!enabled||strcmp(enabled,"1")||!root)return 0;
 char path[PATH_MAX];if(snprintf(path,sizeof(path),"%s/vendor/etc/vintf/manifest/android.hardware.health-service.example.xml",root)>=(int)sizeof(path))return 0;
 int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return 0;
 char bytes[sizeof(guest_health_manifest)+1];ssize_t count=read(fd,bytes,sizeof(bytes));close(fd);
 return count==(ssize_t)sizeof(guest_health_manifest)-1&&!memcmp(bytes,guest_health_manifest,sizeof(guest_health_manifest)-1);
}
