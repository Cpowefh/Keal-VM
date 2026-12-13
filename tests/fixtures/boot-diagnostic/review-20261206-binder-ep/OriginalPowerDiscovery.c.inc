
  /* Original guest declaration plus an actually live private stable-AIDL owner.
   * This does not claim hardware capability; original version/hash are queried
   * from the registered implementation, not synthesized in the broker. */
  if(!strcmp(name,"android.hardware.power.IPower/default")&&live&&live->owner>=0&&live->owner<PB_CLIENTS&&processes[live->owner].used&&live->node>0&&live->node<PB_NODES&&nodes[live->node].used==1&&nodes[live->node].owner==live->owner&&nodes[live->node].stability==0x3f){
   static const char manifest[]="<!--\n    Input:\n        hardware/interfaces/power/aidl/default/power-default.xml\n-->\n<manifest version=\"9.0\" type=\"device\">\n    <hal format=\"aidl\">\n        <name>android.hardware.power</name>\n        <version>5</version>\n        <fqname>IPower/default</fqname>\n    </hal>\n</manifest>\n";
   const char *root=getenv("KEAL_VM_GUEST_ROOT");char path[PATH_MAX],bytes[sizeof(manifest)];int fd=-1;
   if(root&&snprintf(path,sizeof(path),"%s/vendor/etc/vintf/manifest/power-default.xml",root)<(int)sizeof(path))fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
   ssize_t count=-1;if(fd>=0){do{count=read(fd,bytes,sizeof(bytes));}while(count<0&&errno==EINTR);close(fd);}
   if(count==(ssize_t)sizeof(manifest)-1&&!memcmp(bytes,manifest,sizeof(manifest)-1)){
    declared=1;fprintf(stderr,"PRIVATE_POWER_DISCOVERY original_guest_vendor_manifest=byte_verified original_VINTF_version=5 live_owner_pid=%d no_power_capability_fabrication=yes\n",processes[live->owner].pid);
   }
  }
