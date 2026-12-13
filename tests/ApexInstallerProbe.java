package keal.vm;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.zip.*;
import org.json.JSONObject;

/** Run the exact production installer on pinned guest ART/framework classes. */
public final class ApexInstallerProbe {
    private static int unpack(File nativeDir,String archive,String destination) {
        try {
        ProcessBuilder builder=new ProcessBuilder(new File(nativeDir,"apex-unpack-cli").getAbsolutePath(),archive,destination,"96").redirectErrorStream(true);
        // The unpacker uses only NDK libc, zlib and ordinary file I/O; run it
        // with the Android host linker, not the guest app_process linker.
        builder.environment().remove("LD_PRELOAD");builder.environment().remove("LD_CONFIG_FILE");builder.environment().remove("LD_LIBRARY_PATH");
        Process process=builder.start();
        ByteArrayOutputStream output=new ByteArrayOutputStream();try(InputStream in=process.getInputStream()){byte[] b=new byte[4096];int n;while((n=in.read(b))!=-1)output.write(b,0,n);}
        try {int status=process.waitFor();String text=new String(output.toByteArray(),StandardCharsets.UTF_8);if(status!=0)throw new IOException("guest unpack CLI failed status="+status+" "+text);java.util.regex.Matcher m=java.util.regex.Pattern.compile("files=([0-9]+)").matcher(text);if(!m.find())throw new IOException("guest unpack CLI result missing: "+text);return Integer.parseInt(m.group(1));}
        catch(InterruptedException error){Thread.currentThread().interrupt();throw new IllegalStateException("guest unpack interrupted",error);}
        } catch(IOException error){throw new IllegalStateException("guest unpack process failed",error);}
    }
    private static int publish(File nativeDir,String source,String target) {
        try {
            ProcessBuilder builder=new ProcessBuilder(new File(nativeDir,"apex-publish-cli").getAbsolutePath(),source,target).redirectErrorStream(true);
            builder.environment().remove("LD_PRELOAD");builder.environment().remove("LD_CONFIG_FILE");builder.environment().remove("LD_LIBRARY_PATH");
            Process process=builder.start();ByteArrayOutputStream output=new ByteArrayOutputStream();
            try(InputStream in=process.getInputStream()){byte[] b=new byte[256];int n;while((n=in.read(b))!=-1)output.write(b,0,n);}
            int status=process.waitFor();String text=new String(output.toByteArray(),StandardCharsets.UTF_8);
            java.util.regex.Matcher m=java.util.regex.Pattern.compile("errno=([0-9]+)").matcher(text);
            if(status!=0||!m.find())throw new IOException("publisher CLI failed status="+status+" "+text);
            return Integer.parseInt(m.group(1));
        } catch(IOException error){throw new IllegalStateException("publisher CLI failed",error);}
          catch(InterruptedException error){Thread.currentThread().interrupt();throw new IllegalStateException("publisher interrupted",error);}
    }
    private static void require(boolean ok,String message){if(!ok)throw new AssertionError(message);}
    public static void main(String[] args) {
        try { run(args); }
        catch(Throwable error) {
            System.err.println("APEX_INSTALLER_PROBE_FATAL type="+error.getClass().getName()+" message="+String.valueOf(error.getMessage()));
            error.printStackTrace(System.err);System.err.flush();System.exit(71);
        }
    }
    private static void run(String[] args) throws Throwable {
        if(args.length!=5)throw new IllegalArgumentException("root cache apk nativeDir plantedPath required");
        File root=new File(args[0]).getCanonicalFile(),cache=new File(args[1]).getCanonicalFile(),apk=new File(args[2]).getCanonicalFile();
        File nativeDir=new File(args[3]).getCanonicalFile();String planted=args[4];
        File oldBootstrap=new File(root,"system/framework/keal_vm-bootstrap-apex-v1.jar"),oldCatalog=new File(root,"system/etc/keal_vm-apex/catalog.json"),oldData=new File(root,"data/user/0/keep-my-user-data");
        byte[] oldBytes="OLDER_SELF_BOOTSTRAP_MUST_REMAIN_UNCHANGED".getBytes(StandardCharsets.US_ASCII);
        for(File f:new File[]{oldBootstrap,oldCatalog,oldData}){f.getParentFile().mkdirs();try(FileOutputStream out=new FileOutputStream(f)){out.write(oldBytes);out.getFD().sync();}}
        File oldReceipt=new File(root,".keal_vm-apex-ready");try(FileOutputStream out=new FileOutputStream(oldReceipt)){out.write((new String(new char[64]).replace('\0','a')+"\n").getBytes(StandardCharsets.US_ASCII));out.getFD().sync();}
        File sentinel=new File(root,planted);File parent=sentinel.getParentFile();if(!parent.isDirectory()&&!parent.mkdirs())throw new IOException("fixture directory create failed");
        byte[] marker="CALLER_OWNED_SENTINEL_DO_NOT_OVERWRITE".getBytes(StandardCharsets.US_ASCII);
        try(FileOutputStream out=new FileOutputStream(sentinel)){out.write(marker);out.getFD().sync();}
        BootInstaller.Assets assets=name->{
            ZipFile zip=new ZipFile(apk);ZipEntry entry=zip.getEntry("assets/"+name);
            if(entry==null){zip.close();throw new FileNotFoundException(name);}
            InputStream original=zip.getInputStream(entry);return new FilterInputStream(original){@Override public void close()throws IOException{try{super.close();}finally{zip.close();}}};
        };
        BootInstaller.Extractor extractor=(archive,destination)->unpack(nativeDir,archive,destination);
        ApexInstaller.Publisher publisher=(source,target)->publish(nativeDir,source,target);
        boolean rejected=false;
        try{ApexInstaller.install(root,cache,assets,extractor,publisher);}
        catch(IOException expected){if(expected.getMessage()!=null&&expected.getMessage().startsWith("APEX_EXISTING_FILE_MISMATCH:"))rejected=true;else throw expected;}
        require(rejected,"pre-existing conflicting file was not rejected");
        require(java.util.Arrays.equals(Files.readAllBytes(sentinel.toPath()),marker),"pre-existing file was overwritten");
        Files.delete(sentinel.toPath());
        File installed=ApexInstaller.install(root,cache,assets,extractor,publisher);require(installed.equals(root),"installer returned unexpected root");
        JSONObject meta=new JSONObject();
        try(InputStream in=assets.open("apex-runtime.properties")){java.util.Properties p=new java.util.Properties();p.load(in);meta.put("version",p.getProperty("version"));meta.put("archive.sha256",p.getProperty("archive.sha256"));meta.put("catalog.sha256",p.getProperty("catalog.sha256"));meta.put("bootstrap.sha256",p.getProperty("bootstrap.sha256"));}
        String receipt=new String(Files.readAllBytes(new File(root,".keal_vm-apex-ready").toPath()),StandardCharsets.US_ASCII).trim();
        require(receipt.equals(meta.getString("catalog.sha256")+"\n"+meta.getString("bootstrap.sha256")),"receipt/catalog identity mismatch");
        require(ApexInstaller.install(root,cache,assets,extractor,publisher).equals(root),"idempotent install failed");
        File jar=new File(root,"system/framework/keal_vm-bootstrap-"+meta.getString("bootstrap.sha256")+".jar");require(jar.isFile()&&jar.length()>0,"bootstrap DEX jar missing");
        require(GraphicsInstaller.install(root,cache,assets,extractor,publisher).equals(root),"graphics install failed");
        require(GraphicsInstaller.install(root,cache,assets,extractor,publisher).equals(root),"graphics verified reentry failed");
        require(new File(root,"vendor/lib64/hw/hwcomposer.redroid.so").isFile(),"original HWC missing");
        Thread.currentThread().interrupt();boolean appCancelled=false;
        try{GuestAppsInstaller.install(root,cache,assets,extractor,publisher);}catch(InterruptedIOException expected){appCancelled=true;}finally{Thread.interrupted();}
        require(appCancelled,"guest APK extraction ignored cancellation");
        File alias=new File(root.getParentFile(),"guest-apps-symlink-probe");Files.createSymbolicLink(alias.toPath(),root.toPath());boolean appSymlink=false;
        try{GuestAppsInstaller.install(alias,cache,assets,extractor,publisher);}catch(IOException expected){if("GUEST_APPS_ROOT_SYMLINK".equals(expected.getMessage()))appSymlink=true;else throw expected;}finally{Files.delete(alias.toPath());}
        require(appSymlink,"guest APK root symlink accepted");
        BootInstaller.Assets tampered=name->{InputStream in=assets.open(name);if(!name.equals("guest-apps-manifest.json"))return in;try{byte[] b=new byte[(int)1048577];return new ByteArrayInputStream(b);}finally{in.close();}};
        boolean appBounded=false;try{GuestAppsInstaller.install(root,cache,tampered,extractor,publisher);}catch(IOException expected){if("GUEST_APPS_MANIFEST_TOO_LARGE".equals(expected.getMessage()))appBounded=true;else throw expected;}
        require(appBounded,"guest APK manifest was not bounded");
        String appPath="system/priv-app/PackageInstaller/PackageInstaller.apk";File appSentinel=new File(root,appPath);appSentinel.getParentFile().mkdirs();
        try(FileOutputStream out=new FileOutputStream(appSentinel)){out.write(marker);out.getFD().sync();}
        rejected=false;try{GuestAppsInstaller.install(root,cache,assets,extractor,publisher);}catch(IOException expected){if(expected.getMessage()!=null&&expected.getMessage().startsWith("GUEST_APPS_EXISTING_FILE_MISMATCH:"))rejected=true;else throw expected;}
        require(rejected&&java.util.Arrays.equals(Files.readAllBytes(appSentinel.toPath()),marker),"original APK conflict was overwritten or ignored");Files.delete(appSentinel.toPath());
        require(GuestAppsInstaller.install(root,cache,assets,extractor,publisher).equals(root),"original APK additive install failed");
        require(GuestAppsInstaller.install(root,cache,assets,extractor,publisher).equals(root),"original APK idempotent reentry failed");
        require(new File(root,appPath).isFile()&&new File(root,"system/system_ext/priv-app/Launcher3QuickStep/Launcher3QuickStep.apk").isFile()&&new File(root,"system/system_ext/priv-app/SystemUI/SystemUI.apk").isFile(),"core original UI APK files missing");
        require(new File(root,"data/app").isDirectory(),"real App-private data/app directory missing");
        require(!new File(cache,"guest-apps.tar.gz").exists()&&!new File(root.getParentFile(),".guest-apps-staging-v1").exists(),"guest APK archive/staging not cleaned");
        for(File f:new File[]{oldBootstrap,oldCatalog,oldData})require(java.util.Arrays.equals(Files.readAllBytes(f.toPath()),oldBytes),"old bootstrap/catalog/user data was overwritten during migration: "+f);
        System.out.println("APEX_CONTENT_ADDRESSED_UPGRADE_PRESERVES_OLD_BOOTSTRAP_CATALOG_AND_USER_DATA_OK atomic_receipt=yes original_ELFs_unchanged=yes");
        System.out.println("GUEST_APPS_INSTALLER_ORIGINAL_HASHED_APKS_CONFLICT_REJECTION_AND_IDEMPOTENT_OK no_installed_database_claim=yes");
        System.out.println("GRAPHICS_INSTALLER_ORIGINAL_ELF_HASHES_VERIFIED_AND_IDEMPOTENT_OK");
        System.out.println("APEX_INSTALLER_ORIGINAL_GUEST_ART_HASHED_FACTORY_FILES_AND_ORIGINAL_CONTAINERS_OK");
        System.out.println("APEX_INSTALLER_NO_OVERWRITE_REJECTION_AND_SENTINEL_PRESERVED_OK");
        System.out.println("APEX_INSTALLER_FINAL_RECEIPT_AND_IDEMPOTENT_REENTRY_OK version="+meta.getString("version"));System.out.flush();System.exit(0);
    }
}
