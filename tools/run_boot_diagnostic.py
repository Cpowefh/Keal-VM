from pathlib import Path
import subprocess,os,sys,shutil
r=Path(__file__).resolve().parents[1];d=r/'diagnostics/review-20261206-binder-ep';n=d/'native';cpp=r/'host-app/src/main/cpp';cc=r/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang'
# Both production canonical fixtures and ad hoc boot diagnostics own the same
# root. Acquire their outer lock BEFORE compiling/spawning anything; fail closed.
import fcntl
lockfile=r/'diagnostics/apex-service-20261203/canonical-regression.lock'
lockfile.parent.mkdir(parents=True,exist_ok=True)
fixture_lock=lockfile.open('a')
try:fcntl.flock(fixture_lock.fileno(),fcntl.LOCK_EX|fcntl.LOCK_NB)
except BlockingIOError:raise SystemExit('Canonical/development guest-root fixture already owned; no changes made.')
tag=sys.argv[1] if len(sys.argv)>1 else 'diagnose-boot-2'
if not tag or tag in ('.','..') or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-' for c in tag):raise SystemExit('Unsafe diagnostic tag')
n.mkdir(parents=True,exist_ok=True)
rust_host=n/'libkeal_vm_native_host.a';rust_guest=n/'libkeal_vm_native_guest.a'
for role,archive in [('host',rust_host),('guest',rust_guest)]:subprocess.run(['bash',r/'scripts/build_rust_native.sh',role,archive],cwd=r,check=True)
if '--fresh-data' in sys.argv:
 import json,time
 root=r/'diagnostics/boot-root';data=root/'data';history=r/'diagnostics/review-20261208-app-v45/data-history';history.mkdir(parents=True,exist_ok=True)
 assert root.is_dir() and not root.is_symlink() and data.is_dir() and not data.is_symlink()
 target=history/('before-'+tag+'-'+str(time.time_ns()));data.rename(target);data.mkdir(mode=0o700)
 for relative in ['system/environ','dalvik-cache','resource-cache','local/tmp','misc']:(data/relative).mkdir(parents=True,exist_ok=True)
 (history/(target.name+'.json')).write_text(json.dumps({'archived':str(target),'scope':'Termux development guest data only, prior evidence retained','reason':'fresh diagnostic data prevents stale fixture package reconciliation; no production data changed'},indent=2)+'\n')

if '--composer-wire-observe' in sys.argv:
 trace_dir=d/('composer-wire-'+tag);trace_dir.mkdir(exist_ok=False)
 shutil.copytree(cpp,trace_dir/'cpp');cpp=trace_dir/'cpp'
 commands=cpp/'guest_composer_commands.inc';text=commands.read_text()
 text=text.replace(' int error=parse_command(in,&command);',' int start=AParcel_getDataPosition(in);int error=parse_command(in,&command);\n if(error){static unsigned traces;if(traces++<3){int stop=AParcel_getDataPosition(in);fprintf(stderr,"DEVELOPMENT_COMPOSER_WORDS start=%d stopped=%d bytes=%d\\n",start,stop,AParcel_getDataSize(in));AParcel_setDataPosition(in,start);for(unsigned word=0;word<96&&AParcel_getDataPosition(in)+4<=AParcel_getDataSize(in);word++){int32_t value;if(AParcel_readInt32(in,&value))break;fprintf(stderr,"DEVELOPMENT_COMPOSER_WORD offset=%d value=0x%x\\n",AParcel_getDataPosition(in)-4,(uint32_t)value);}AParcel_setDataPosition(in,stop);}}')
 commands.write_text(text)
 adapter=cpp/'guest_composer_aidl.c';text=adapter.read_text();text=text.replace('if(slots<1||slots>64)','fprintf(stderr,"DEVELOPMENT_CREATE_LAYER display=%lld slots=%d\\n",(long long)display,slots);if(slots<1||slots>64)');adapter.write_text(text)
subprocess.run([cc,'-std=c11','-D_GNU_SOURCE','-DKEAL_VM_TRACE_WIRE_FAILURE','-include','stdio.h','-fPIC','-shared','-O2','-Wall','-Wextra','-I'+str(cpp),*[cpp/x for x in ['guest_boot_shim.c','guest_graphics_compat.c','guest_redroid_stream.c','guest_composer_aidl.c','guest_ashmem_compat.c','guest_property_store.c','private_binder_client.c','guest_property_context.c','guest_property_client.c']],rust_guest,'-Wl,--gc-sections','-ldl','-lbinder_ndk','-o',n/'libguestboot.so'],check=True)
import shutil
shutil.copy2(r/'redroid15/fullroot/vendor/bin/hw/android.hardware.health-service.example',n/'libguesthealthservice.so')
(n/'libguesthealthservice.so').chmod(0o700)
shutil.copy2(r/'redroid15/fullroot/vendor/bin/hw/android.hardware.power-service.example',n/'libguestpowerservice.so')
(n/'libguestpowerservice.so').chmod(0o700)
broker_input=cpp/'private_binder_broker.c'
if '--surface-route-trace' in sys.argv:
 broker_input=d/'broker-surface-trace.c'
 b=(cpp/'private_binder_broker.c').read_text()
 b=b.replace('uint32_t flags;};','uint32_t flags;int development_surface_trace;};',1)
 a='    if(slot>=0){calls[slot]=(struct call)'
 b=b.replace(a,'    int development_surface=0;for(int si=0;si<PB_SERVICES;si++)if(services[si].used&&services[si].node==id&&!strcmp(services[si].name,"SurfaceFlingerAIDL"))development_surface=1;if(development_surface)fprintf(stderr,"DEVELOPMENT_SF_ROUTE tx=%llu code=%u caller_pid=%d owner_pid=%d nested=%d sync=%d bytes=%u flags=%x\\n",(unsigned long long)m->transaction,m->code,processes[p].pid,processes[nodes[id].owner].pid,nested,con->sync,m->size,m->flags);\n'+a)
 b=b.replace('con->sync++;}','con->sync++;calls[slot].development_surface_trace=development_surface;}')
 b=b.replace('   int caller=calls[slot].caller;','   if(calls[slot].development_surface_trace)fprintf(stderr,"DEVELOPMENT_SF_REPLY tx=%llu actual_reply_pid=%d bytes=%u flags=%x\\n",(unsigned long long)m->transaction,processes[p].pid,m->size,m->flags);\n   int caller=calls[slot].caller;')
 b=b.replace('   c->waiting=0;','   if(m.event==BR_TRANSACTION&&m.code==19)fprintf(stderr,"DEVELOPMENT_CODE19_DELIVER tx=%llu owner_pid=%d connection=%d looper=%d sync=%d\\n",(unsigned long long)m.transaction,proc->pid,i,c->looper,c->sync);\n   c->waiting=0;')
 broker_input.write_text(b)
if '--original-health-discovery' in sys.argv:
 import xml.etree.ElementTree as ET
 manifest=ET.parse(r/'redroid15/fullroot/vendor/etc/vintf/manifest/android.hardware.health-service.example.xml').getroot()
 assert any(h.findtext('name')=='android.hardware.health' and h.findtext('fqname')=='IHealth/default' and h.findtext('version')=='3' for h in manifest.findall('hal'))
 b=broker_input.read_text();original='int declared=enabled&&!strcmp(enabled,"1")&&!strcmp(name,"android.hardware.graphics.composer3.IComposer/default")&&live&&live->owner>=0&&live->owner<PB_CLIENTS&&processes[live->owner].used;'
 patched=original+'\n  if(!strcmp(name,"android.hardware.health.IHealth/default")&&live&&live->owner>=0&&live->owner<PB_CLIENTS&&processes[live->owner].used&&nodes[live->node].stability==0x3f){declared=1;fprintf(stderr,"DEVELOPMENT_ORIGINAL_HEALTH_DISCOVERY original_pinned_vendor_manifest_verified=yes original_VINTF_version=3 live_owner_pid=%d no_battery_measurement_claim=yes\\n",processes[live->owner].pid);}'
 assert original in b;b=b.replace(original,patched);broker_input=d/'broker-original-health-diagnostic.c';broker_input.write_text(b)
if '--original-power' in sys.argv and 'owned_power_pid' not in (cpp/'vm_boot.c').read_text():
 b=broker_input.read_text()
 original='int declared=enabled&&!strcmp(enabled,"1")&&!strcmp(name,"android.hardware.graphics.composer3.IComposer/default")&&live&&live->owner>=0&&live->owner<PB_CLIENTS&&processes[live->owner].used;'
 assert b.count(original)==1
 gate=(r/'tests/fixtures/boot-diagnostic/review-20261206-binder-ep/OriginalPowerDiscovery.c.inc').read_text()
 b=b.replace(original,original+gate,1)
 broker_input=d/(tag+'-broker-original-power.c');broker_input.write_text(b)
subprocess.run([cc,'-std=c11','-D_GNU_SOURCE','-DKEAL_VM_TRACE_WIRE_FAILURE','-include','stdio.h','-O2','-Wall','-Wextra','-I'+str(cpp),broker_input,*[cpp/x for x in ['guest_property_context.c','guest_property_store.c','guest_property_service.c']],'-ldl','-o',n/'libguestbinderbroker.so'],check=True)
# Trace is passed to the actual child environment by this development-only CLI,
# never a production env passthrough or mutation of the original guest image.
source=(cpp/'vm_boot.c').read_text().replace('ENV("KEAL_VM_GRAPHICS_PASSTHROUGH","1");','ENV("KEAL_VM_BINDER_TRACE","1");ENV("KEAL_VM_GRAPHICS_PASSTHROUGH","1");')
if '--quiet-wire' in sys.argv:source=source.replace('ENV("KEAL_VM_BINDER_TRACE","1");','')
if '--long-boot' in sys.argv:source=source.replace('output,errors,60000)','output,errors,180000)')
if '--original-installd' in sys.argv:
 import hashlib
 original_installd=r/'redroid15/fullroot/system/bin/installd';copy_installd=n/'libdevelopmentinstalld.so'
 copy_installd.write_bytes(original_installd.read_bytes());copy_installd.chmod(0o700)
 assert hashlib.sha256(copy_installd.read_bytes()).digest()==hashlib.sha256(original_installd.read_bytes()).digest()
 source=source.replace('static int boot_active;','static int boot_active;static pid_t development_installd_pid;')
 needle='    char suspend_path[PATH_MAX],suspend_out[PATH_MAX],suspend_err[PATH_MAX];'
 daemon='    char development_installd_path[PATH_MAX],development_installd_out[PATH_MAX],development_installd_err[PATH_MAX];\n    snprintf(development_installd_path,sizeof(development_installd_path),"%s/libdevelopmentinstalld.so",native);\n    snprintf(development_installd_out,sizeof(development_installd_out),"%s/installd_stdout.log",logs);snprintf(development_installd_err,sizeof(development_installd_err),"%s/installd_stderr.log",logs);\n    char *development_installd_argv[]={linker,development_installd_path,NULL};development_installd_pid=start_background_child(linker,development_installd_argv,items,development_installd_out,development_installd_err);\n    text(report,sizeof(report),"DEVELOPMENT_ORIGINAL_INSTALLD pid=%d actual_registration=not_inferred privilege_success=not_fabricated\\n",development_installd_pid);\n'
 source=source.replace(needle,daemon+needle)
 source=source.replace('    finish_display_children(report,sizeof(report));','    if(development_installd_pid>0){int status=0;if(getpgid(development_installd_pid)==development_installd_pid&&development_installd_pid!=getpgrp())kill(-development_installd_pid,SIGKILL);else kill(development_installd_pid,SIGKILL);pid_t got;do{got=waitpid(development_installd_pid,&status,0);}while(got<0&&errno==EINTR);text(report,sizeof(report),"DEVELOPMENT_ORIGINAL_INSTALLD_CLEANUP pid=%d status=%d reaped=%d\\n",development_installd_pid,status,got==development_installd_pid);development_installd_pid=0;}\n    finish_display_children(report,sizeof(report));')
if '--original-health' in sys.argv:
 import hashlib
 original_health=r/'redroid15/fullroot/vendor/bin/hw/android.hardware.health-service.example';copy_health=n/'libdevelopmenthealth.so'
 copy_health.write_bytes(original_health.read_bytes());copy_health.chmod(0o700)
 assert hashlib.sha256(copy_health.read_bytes()).digest()==hashlib.sha256(original_health.read_bytes()).digest()
 source=source.replace('static int boot_active;','static int boot_active;static pid_t development_health_pid;')
 needle='    char suspend_path[PATH_MAX],suspend_out[PATH_MAX],suspend_err[PATH_MAX];'
 daemon='    char development_health_path[PATH_MAX],development_health_out[PATH_MAX],development_health_err[PATH_MAX];snprintf(development_health_path,sizeof(development_health_path),"%s/libdevelopmenthealth.so",native);snprintf(development_health_out,sizeof(development_health_out),"%s/health_stdout.log",logs);snprintf(development_health_err,sizeof(development_health_err),"%s/health_stderr.log",logs);char *development_health_argv[]={linker,development_health_path,NULL};development_health_pid=start_background_child(linker,development_health_argv,items,development_health_out,development_health_err);text(report,sizeof(report),"DEVELOPMENT_ORIGINAL_HEALTH pid=%d registered=not_inferred data_validity=unverified no_faked_reading=yes\\n",development_health_pid);\n'
 assert needle in source;source=source.replace(needle,daemon+needle)
 source=source.replace('    finish_display_children(report,sizeof(report));','    if(development_health_pid>0){int status=0;if(getpgid(development_health_pid)==development_health_pid&&development_health_pid!=getpgrp())kill(-development_health_pid,SIGKILL);else kill(development_health_pid,SIGKILL);pid_t got;do{got=waitpid(development_health_pid,&status,0);}while(got<0&&errno==EINTR);text(report,sizeof(report),"DEVELOPMENT_ORIGINAL_HEALTH_CLEANUP pid=%d status=%d reaped=%d\\n",development_health_pid,status,got==development_health_pid);development_health_pid=0;}\n    finish_display_children(report,sizeof(report));')
if '--original-power' in sys.argv and 'owned_power_pid' not in (cpp/'vm_boot.c').read_text():
 import hashlib
 original_power=r'redroid15/fullroot/vendor/bin/hw/android.hardware.power-service.example';copy_power=n/'libdevelopmentpower.so'
 copy_power.write_bytes((r/original_power).read_bytes());copy_power.chmod(0o700)
 assert hashlib.sha256(copy_power.read_bytes()).digest()==hashlib.sha256((r/original_power).read_bytes()).digest()
 source=source.replace('static int boot_active;','static int boot_active;static pid_t development_power_pid;')
 needle='    char suspend_path[PATH_MAX],suspend_out[PATH_MAX],suspend_err[PATH_MAX];'
 daemon='char development_power_path[PATH_MAX],development_power_out[PATH_MAX],development_power_err[PATH_MAX],development_power_marker[256];snprintf(development_power_path,sizeof(development_power_path),"%s/libdevelopmentpower.so",native);snprintf(development_power_out,sizeof(development_power_out),"%s/power_stdout.log",logs);snprintf(development_power_err,sizeof(development_power_err),"%s/power_stderr.log",logs);char *development_power_argv[]={linker,development_power_path,NULL};development_power_pid=start_background_child(linker,development_power_argv,items,development_power_out,development_power_err);snprintf(development_power_marker,sizeof(development_power_marker),"PRIVATE_SERVICE_REGISTER name=android.hardware.power.IPower/default owner_pid=%d ",development_power_pid);if(development_power_pid<=0||wait_live_marker(development_power_pid,broker_err,development_power_marker,10000)){text(report,sizeof(report),"BOOT_ATTEMPT FAILED_ORIGINAL_POWER_SERVICE errno=%d\\n",errno);preview(report,sizeof(report),development_power_err,3000);goto done;}text(report,sizeof(report),"DEVELOPMENT_ORIGINAL_POWER_PROCESS pid=%d actual_registration=observed original_binary_sha256_verified=yes no_host_power_control=yes\\n",development_power_pid);\n    '
 assert needle in source
 source=source.replace(needle,daemon+needle,1)
 cleanup='    if(development_power_pid>0){int status=0;if(getpgid(development_power_pid)==development_power_pid&&development_power_pid!=getpgrp())kill(-development_power_pid,SIGKILL);else kill(development_power_pid,SIGKILL);pid_t got;do{got=waitpid(development_power_pid,&status,0);}while(got<0&&errno==EINTR);text(report,sizeof(report),"DEVELOPMENT_ORIGINAL_POWER_CLEANUP pid=%d status=%d reaped=%d\\n",development_power_pid,status,got==development_power_pid);development_power_pid=0;}\n    finish_display_children(report,sizeof(report));'
 assert '    finish_display_children(report,sizeof(report));' in source
 source=source.replace('    finish_display_children(report,sizeof(report));',cleanup,1)
if '--installd-crash-observer' in sys.argv:
 observer=n/'libdevelopmentinstalldobserver.so'
 subprocess.run([cc,'-std=c11','-D_GNU_SOURCE','-shared','-fPIC','-O2',r/'tests/fixtures/boot-diagnostic/review-20261206-extension-init/installd_crash_observer.c','-ldl','-o',observer],check=True)
 needle='development_installd_pid=start_background_child(linker,development_installd_argv,items,development_installd_out,development_installd_err);'
 change='char *development_installd_env[64]={0};int di=0;char *development_preload=NULL;for(int i=0;i<nenv;i++){if(!strncmp(items[i],"LD_PRELOAD=",11)){if(asprintf(&development_preload,"%s:'+str(observer)+'",items[i])<0)goto done;development_installd_env[di++]=development_preload;}else development_installd_env[di++]=items[i];}development_installd_pid=start_background_child(linker,development_installd_argv,development_installd_env,development_installd_out,development_installd_err);free(development_preload);'
 assert needle in source;source=source.replace(needle,change)
if '--installd-environment' in sys.argv:
 for tail in ['mnt/asec','mnt/expand','storage','data/misc/user']:(r/'diagnostics/boot-root'/tail).mkdir(parents=True,exist_ok=True)
 source=source.replace('ENV("BOOTCLASSPATH",bcp);','char *development_expand=join(root,"/mnt/expand"),*development_storage=join(root,"/storage"),*development_asec=join(root,"/mnt/asec");ENV("ANDROID_EXPAND",development_expand);ENV("ANDROID_STORAGE",development_storage);ENV("ASEC_MOUNTPOINT",development_asec);free(development_expand);free(development_storage);free(development_asec);ENV("BOOTCLASSPATH",bcp);')
if '--java-stacks' in sys.argv:
 # Isolated diagnostic JAR only. No edits to immutable image/original framework
 # and no production environment feature or fake framework service.
 dev=d/tag;dev.mkdir(exist_ok=False);classes=dev/'java-classes';classes.mkdir();dex=dev/'dex';dex.mkdir()
 bootstrap=(r/'guest-bootstrap/src/keal/vm/guest/KealBootstrap.java').read_text()
 if '--core-package' in sys.argv:
  core=(r/'tests/fixtures/boot-diagnostic/review-20261206-ams-publication/BootstrapCorePackage.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',core+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        publishOriginalActivityWhenStarted();','        add.invoke(null,"package",new BootstrapCorePackage(root));\n        publishOriginalActivityWhenStarted();')

 if '--core-compat' in sys.argv:
  bridge=(r/'tests/fixtures/boot-diagnostic/review-20261206-ams-publication/CoreCompatBridge.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',bridge+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        publishOriginalActivityWhenStarted();','        bridgeOriginalCompatDuringPackageBootstrap(root);\n        publishOriginalActivityWhenStarted();')
 if '--local-compat' in sys.argv and 'private static void installLocalCoreCompatCache' not in bootstrap:
  local=(r/'tests/fixtures/boot-diagnostic/review-20261206-compat-cache-icon/LocalCompatCache.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',local+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        publishOriginalActivityWhenStarted();','        installLocalCoreCompatCache(root);\n        publishOriginalActivityWhenStarted();')
 if '--internal-badging' in sys.argv and 'private static void prewarmOriginalUserBadging' not in bootstrap:
  local=(r/'tests/fixtures/boot-diagnostic/review-20261206-compat-cache-icon/InternalUserBadging.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',local+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        publishOriginalActivityWhenStarted();','        prewarmOriginalUserBadging();\n        publishOriginalActivityWhenStarted();')
 if '--compat-checks' in sys.argv:
  checks=(r/'tests/fixtures/boot-diagnostic/review-20261206-compat-cache-icon/LocalCompatChecks.java.inc').read_text()
  bootstrap=bootstrap.replace('        // Keep original services.jar/SystemServer',checks+'\n        // Keep original services.jar/SystemServer')
 if '--wtf-sink' in sys.argv and 'private static void installEarlyWtfSink' not in bootstrap:
  sink=(r/'tests/fixtures/boot-diagnostic/review-20261206-compat-cache-icon/EarlyWtfSink.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',sink+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        String value=System.getenv("KEAL_VM_GUEST_ROOT");','        installEarlyWtfSink();\n        String value=System.getenv("KEAL_VM_GUEST_ROOT");')
 if '--apex-physical-paths' in sys.argv:
  bootstrap=bootstrap.replace('set(info,"modulePath","/"+entry.getString("containerPath"));set(info,"preinstalledModulePath","/"+entry.getString("containerPath"));','set(info,"modulePath",container.getAbsolutePath());set(info,"preinstalledModulePath",container.getAbsolutePath());')
  source=source.replace('ENV("BOOTCLASSPATH",bcp);','char *apex_directory=join(root,"/apex");ENV("APEX_ROOT",apex_directory);free(apex_directory);ENV("BOOTCLASSPATH",bcp);')
 if '--internal-role' in sys.argv and 'static final class InternalRoleQueryGate' not in bootstrap:
  bridge=(r/'tests/fixtures/boot-diagnostic/review-20261206-internal-resolution/InternalRoleVisibility.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',bridge+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        prewarmOriginalUserBadging();','        installInternalRoleVisibility(root);\n        prewarmOriginalUserBadging();')
 if '--extended-role' in sys.argv:
  begin=bootstrap.index('    /** Process-local bootstrap role discovery.')
  end=bootstrap.index('    /** Private-runtime internal read client',begin) if '    /** Private-runtime internal read client' in bootstrap else bootstrap.index('    public static void main(String[] args) throws Throwable {',begin)
  bootstrap=bootstrap[:begin]+(r/'tests/fixtures/boot-diagnostic/review-20261206-extension-init/ExtendedRoleVisibility.java.inc').read_text()+'\n'+bootstrap[end:]
 if '--pid-self-user-read' in sys.argv and 'static final class SettingsSelfReadGate' not in bootstrap:
  bridge=(r/'tests/fixtures/boot-diagnostic/review-20261206-internal-resolution/PidAwareSettingsClient.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',bridge+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        installLocalCoreCompatCache(root);','        installDevelopmentSettingsSelfClient();\n        installLocalCoreCompatCache(root);')
 if '--policy-tests' in sys.argv:
  bootstrap=bootstrap.replace('        // Keep original services.jar/SystemServer','        keal.vm.guest.InternalRoleQueryPolicyTest.main(new String[0]);keal.vm.guest.SettingsSelfReadPolicyTest.main(new String[0]);keal.vm.guest.ExtendedRoleQueryPolicyTest.main(new String[0]);\n        // Keep original services.jar/SystemServer')
 if '--negative-user-client' in sys.argv:
  candidate=(r/'tests/fixtures/boot-diagnostic/review-20261206-internal-resolution/PidAwareSettingsClient.java.inc').read_text()
  first=candidate.index('        Thread negative=new Thread')
  last=candidate.index('        System.err.println("DEVELOPMENT_SETTINGS_SELF_CLIENT_INSTALLED',first)
  definitions='    private static void observeInternalUserReadNegativeCases() throws Exception {\n        final int uid=android.os.Process.myUid();Class<?> iface=Class.forName("android.permission.IPermissionManager");final Method lookup=Class.forName("android.os.ServiceManager").getDeclaredMethod("checkService",String.class);final Method asInterface=Class.forName("android.permission.IPermissionManager$Stub").getDeclaredMethod("asInterface",IBinder.class);Field cache=Class.forName("android.app.ActivityThread").getDeclaredField("sPermissionManager");cache.setAccessible(true);final Object adapter=cache.get(null);if(adapter==null||!Proxy.isProxyClass(adapter.getClass()))throw new IOException("Actual production internal user client missing");\n'+candidate[first:last]+'    }\n'
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',definitions+'    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        installInternalUserReadClient();','        installInternalUserReadClient();observeInternalUserReadNegativeCases();')
 if '--provider-ssaid-read' in sys.argv:
  observer=(r/'tests/fixtures/boot-diagnostic/review-20261207-provider-data/OriginalProviderObservation.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',observer+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        installInternalUserReadClient();','        installInternalUserReadClient();observeOriginalSystemProviders();')
 if '--provider-restrictions-client' in sys.argv and 'private static void prepareProviderRestrictionsClient' not in bootstrap:
  raise SystemExit('Diagnostic original-local-listener helper now lives in production; source unexpectedly missing')
 if '--original-global-read' in sys.argv:
  helper=(r/'tests/fixtures/boot-diagnostic/review-20261207-provider-data/OriginalGlobalReadClient.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',helper+'\n    public static void main(String[] args) throws Throwable {')
  needle='                                prepareProviderRestrictionsClient();'
  assert needle in bootstrap
  bootstrap=bootstrap.replace(needle,needle+'installOriginalGlobalReadClient();')
 if '--original-device-config-read' in sys.argv:
  helper=(r/'tests/fixtures/boot-diagnostic/review-20261207-provider-data/OriginalConfigReadClient.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',helper+'\n    public static void main(String[] args) throws Throwable {')
  anchor='                                prepareProviderRestrictionsClient();'
  assert anchor in bootstrap
  if 'installOriginalGlobalReadClient();' not in bootstrap:
   bootstrap=bootstrap.replace(anchor,anchor+'installOriginalGlobalReadClient();')
  bootstrap=bootstrap.replace('                                prepareProviderRestrictionsClient();installOriginalGlobalReadClient();','                                prepareProviderRestrictionsClient();installOriginalGlobalReadClient();installOriginalConfigReadClient();',1)
 if '--original-system-read' in sys.argv:
  helper=(r/'tests/fixtures/boot-diagnostic/review-20261207-provider-data/OriginalSystemReadClient.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',helper+'\n    public static void main(String[] args) throws Throwable {')
  anchor='                                prepareProviderRestrictionsClient();'
  assert anchor in bootstrap
  bootstrap=bootstrap.replace(anchor,anchor+'installOriginalSystemReadClient();',1)
 if '--original-secure-read' in sys.argv:
  helper=(r/'tests/fixtures/boot-diagnostic/review-20261207-provider-data/OriginalSecureReadClient.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',helper+'\n    public static void main(String[] args) throws Throwable {')
  anchor='                                prepareProviderRestrictionsClient();'
  assert anchor in bootstrap
  bootstrap=bootstrap.replace(anchor,anchor+'installOriginalSecureReadClient();',1)
 if '--private-provider-data' in sys.argv and 'private static void prepareOriginalProviderData' not in bootstrap:
  helper=(r/'tests/fixtures/boot-diagnostic/review-20261207-provider-data/PrivateProviderData.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',helper+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('                    final Field wizard=pm.getClass().getDeclaredField("mSetupWizardPackage");','                    prepareOriginalProviderData(new File(System.getenv("KEAL_VM_GUEST_ROOT")).getCanonicalFile(),pm);\n                    final Field wizard=pm.getClass().getDeclaredField("mSetupWizardPackage");')
 if '--metadata-route-trace' in sys.argv:
  needle='                            boolean actualOwner=lookup.invoke(null,"package")==binder&&owner.get(original)==pm;'
  assert needle in bootstrap
  bootstrap=bootstrap.replace(needle,'                            if(method.getName().equals("getSetupWizardPackageName")){System.err.println("DEVELOPMENT_PROVIDER_METADATA_ROUTE main="+(Thread.currentThread()==main)+" pid_self="+(Binder.getCallingPid()==pid)+" uid_self="+(Binder.getCallingUid()==uid));for(StackTraceElement frame:Thread.currentThread().getStackTrace())System.err.println("  at "+frame);System.err.flush();}\n'+needle)
 if '--provider-metadata' in sys.argv:
  bridge=(r/'tests/fixtures/boot-diagnostic/review-20261207-app-v42/ProviderMetadataClient.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',bridge+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('        installInternalUserReadClient();','        installProviderMetadataClient();\n        installInternalUserReadClient();')
 if '--role-controller-service-query' in sys.argv:
  helper=(r/'tests/fixtures/boot-diagnostic/review-20261210-role-controller/RoleControllerServiceQuery.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',helper+'\n    public static void main(String[] args) throws Throwable {',1)
  needle='                            boolean actualOwner=lookup.invoke(null,"package")==binder&&owner.get(original)==pm;'
  assert bootstrap.count(needle)==1
  route='\n                            boolean roleServiceShape=args!=null&&args.length==4&&args[0] instanceof android.content.Intent&&args[2] instanceof Long&&args[3] instanceof Integer;\n                            if(roleServiceShape&&RoleControllerServiceQueryGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),((android.content.Intent)args[0]).getAction(),((Long)args[2]).longValue(),((Integer)args[3]).intValue(),Thread.currentThread().getStackTrace()))return resolveOriginalRoleControllerService(pm,method,args);'
  bootstrap=bootstrap.replace(needle,needle+route,1)
 if '--role-controller-read' in sys.argv:
  helper=(r/'tests/fixtures/boot-diagnostic/review-20261210-role-controller/RoleControllerRead.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',helper+'\n    public static void main(String[] args) throws Throwable {',1)
  needle='                            boolean actualOwner=lookup.invoke(null,"package")==binder&&owner.get(original)==pm;'
  assert bootstrap.count(needle)==1
  bootstrap=bootstrap.replace(needle,needle+'\n                            if(RoleControllerReadGate.permits(Thread.currentThread()==main,Binder.getCallingPid()==pid,Binder.getCallingUid()==uid,actualOwner,method.getName(),args==null?0:args.length,Thread.currentThread().getStackTrace()))return readOriginalRoleControllerLocked(original,pm,proxy,method,args);',1)
 if '--diagnostic-policy-checks' in sys.argv:
  bootstrap=bootstrap.replace('        // Keep original services.jar/SystemServer','        keal.vm.guest.OriginalConfigReadPolicyTest.main(new String[0]);keal.vm.guest.RoleControllerReadPolicyTest.main(new String[0]);keal.vm.guest.RoleControllerServiceVisibilityPolicyTest.main(new String[0]);keal.vm.guest.RoleControllerServiceQueryPolicyTest.main(new String[0]);\n        // Keep original services.jar/SystemServer',1)
 if '--health-probe' in sys.argv:
  probe='        try {\n            Class<?> stub=Class.forName("android.hardware.health.IHealth$Stub");Class<?> api=Class.forName("android.hardware.health.IHealth");\n            IBinder endpoint=(IBinder)Class.forName("android.os.ServiceManager").getMethod("checkService",String.class).invoke(null,"android.hardware.health.IHealth/default");\n            if(endpoint==null)throw new IOException("Original health service not registered");\n            Object health=stub.getMethod("asInterface",IBinder.class).invoke(null,endpoint);\n            Object info=api.getMethod("getHealthInfo").invoke(health);StringBuilder fields=new StringBuilder();for(Field field:info.getClass().getFields())if(!java.lang.reflect.Modifier.isStatic(field.getModifiers()))fields.append(field.getName()).append(\'=\').append(String.valueOf(field.get(info))).append(\';\');System.err.println("DEVELOPMENT_ORIGINAL_HEALTH_READ health_info="+fields+" data_source=unmodified_original_HAL validation=not_inferred hardware_battery_data_available=unverified");System.err.flush();\n        }catch(Throwable failure){System.err.println("DEVELOPMENT_ORIGINAL_HEALTH_READ_FAILED no_data_fabricated=yes");failure.printStackTrace(System.err);System.err.flush();}\n'
  bootstrap=bootstrap.replace('        // Keep original services.jar/SystemServer',probe+'        // Keep original services.jar/SystemServer')
 if '--observe-installer' in sys.argv:
  probe=(r/'tests/fixtures/boot-diagnostic/review-20261206-app-v39/OriginalInstallerVisibilityProbe.java.inc').read_text()
  bootstrap=bootstrap.replace('    public static void main(String[] args) throws Throwable {',probe+'\n    public static void main(String[] args) throws Throwable {')
  bootstrap=bootstrap.replace('            boolean earlyInfrastructure=', '            if("AppsFilter".equals(args[0])&&message!=null&&message.equals("No setting found for non system uid "+android.os.Process.myUid()))diagnoseOriginalInstallerCandidates();\n            boolean earlyInfrastructure=')
 monitor='Thread monitor=new Thread(() -> {for(int pass=0;pass<3;pass++){try{Thread.sleep(15000);}catch(InterruptedException ex){return;}System.err.println("DEVELOPMENT_JAVA_STACKS_BEGIN pass="+pass);for(Map.Entry<Thread,StackTraceElement[]> entry:Thread.getAllStackTraces().entrySet()){System.err.println("DEVELOPMENT_THREAD name="+entry.getKey().getName()+" state="+entry.getKey().getState());for(StackTraceElement frame:entry.getValue())System.err.println("  at "+frame);}System.err.println("DEVELOPMENT_JAVA_STACKS_END");System.err.flush();}},"keal_vm-development-stack-observer");monitor.setDaemon(true);monitor.start();\n'
 bootstrap=bootstrap.replace('        // Keep original services.jar/SystemServer',monitor+'        // Keep original services.jar/SystemServer')
 js=dev/'KealBootstrap.java';js.write_text(bootstrap);sdk=r/'.toolchain/android-sdk'
 subprocess.run(['javac','-source','8','-target','8','-classpath',sdk/'platforms/android-35/android.jar','-d',classes,js,*([r/'tests/fixtures/boot-diagnostic/review-20261207-provider-data/OriginalConfigReadPolicyTest.java',r/'tests/fixtures/boot-diagnostic/review-20261210-role-controller/RoleControllerReadPolicyTest.java',r/'tests/fixtures/boot-diagnostic/review-20261210-role-controller/RoleControllerServiceVisibilityPolicyTest.java',r/'tests/fixtures/boot-diagnostic/review-20261210-role-controller/RoleControllerServiceQueryPolicyTest.java'] if '--diagnostic-policy-checks' in sys.argv else []),*([r/'tests/InternalRoleQueryPolicyTest.java',r/'tests/SettingsSelfReadPolicyTest.java',r/'tests/ExtendedRoleQueryPolicyTest.java'] if '--policy-tests' in sys.argv else [])],check=True)
 subprocess.run(['java','-cp',sdk/'build-tools/35.0.0/lib/d8.jar','com.android.tools.r8.D8','--min-api','29','--lib',sdk/'platforms/android-35/android.jar','--output',dex,*classes.rglob('*.class')],check=True)
 import zipfile
 jar=dev/'diagnostic-bootstrap.jar'
 with zipfile.ZipFile(jar,'w') as z:z.write(dex/'classes.dex','classes.dex')
 jar.chmod(0o400)
 source=source.replace('char *launch_classpath=NULL;', 'snprintf(bootstrap,sizeof(bootstrap),"'+str(jar)+'");char *launch_classpath=NULL;')
source=source.replace('#include "private_binder.h"','#include "'+str(cpp/'private_binder.h')+'"').replace('#include "vm_display.h"','#include "'+str(cpp/'vm_display.h')+'"')
(d/'vm_boot_trace.inc').write_text(source)
cli=(r/'tests/boot_attempt_capture_cli.c').read_text().replace('#include "../host-app/src/main/cpp/vm_boot.c"','#include "vm_boot_trace.inc"');(d/'boot_trace_cli.c').write_text(cli)
java=subprocess.check_output(['java','-XshowSettings:properties','-version'],stderr=subprocess.STDOUT,text=True);home=Path(java.split('java.home = ',1)[1].splitlines()[0].strip());md=list((home/'include').rglob('jni_md.h'))[0].parent
subprocess.run(['clang','-std=c11','-D_GNU_SOURCE','-DKEAL_VM_HEADLESS_DISPLAY_TEST','-O2','-pthread','-I'+str(home/'include'),'-I'+str(md),'-I'+str(cpp),d/'boot_trace_cli.c',cpp/'vm_display.c',rust_host,'-Wl,--gc-sections','-o',d/'boot-trace-cli'],check=True)
w=d/tag;w.mkdir(exist_ok='--java-stacks' in sys.argv)
with (w/'report.txt').open('wb') as out:subprocess.run([d/'boot-trace-cli',r/'diagnostics/boot-root',w,n],stdout=out,stderr=subprocess.STDOUT,check=True,timeout=240)
print((w/'report.txt').read_text(),flush=True)
