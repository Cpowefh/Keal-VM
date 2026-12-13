package keal.vm.guest;
import java.io.*;
import java.nio.file.*;
public final class PrivateRuntimeDirectoryProbe {
 static int checks;
 static void require(boolean value,String why){checks++;if(!value)throw new AssertionError(why);}
 static void reject(File root,String path) throws Exception {boolean denied=false;try{KealBootstrap.PrivateRuntimeDirectory.ensure(root,path);}catch(IOException error){denied=true;}require(denied,"unsafe path accepted: "+path);}
 public static void main(String[] args){try{
  File root=new File(args[0]).getCanonicalFile();if(!root.mkdir())throw new IOException("fixture root already exists");
  File leaf=KealBootstrap.PrivateRuntimeDirectory.ensure(root,"data/user_de/0/com.android.providers.settings");require(leaf.isDirectory(),"real leaf absent");
  android.system.StructStat st=android.system.Os.lstat(leaf.toString());require(st.st_uid==android.os.Process.myUid(),"real UID not retained");require((st.st_mode&0777)==0700,"new private leaf permissions");
  File sentinel=new File(leaf,"caller-owned.txt");Files.write(sentinel.toPath(),new byte[]{31,42,53});android.system.Os.chmod(leaf.getPath(),0750);
  require(KealBootstrap.PrivateRuntimeDirectory.ensure(root,"data/user_de/0/com.android.providers.settings").equals(leaf),"reentry mismatch");require(java.util.Arrays.equals(Files.readAllBytes(sentinel.toPath()),new byte[]{31,42,53}),"caller data overwritten");require((android.system.Os.lstat(leaf.getPath()).st_mode&0777)==0750,"existing permissions modified");
  for(String bad:new String[]{null,"","/data/system","../escape","x/../escape","./escape","x//y","x/","x\\y","x\ny","x\ry","x/\0bad"})reject(root,bad);
  require(!new File(root,"x").exists(),"invalid path partially created");
  File outside=new File(root.getParentFile(),root.getName()+"-outside");require(outside.mkdir(),"outside fixture missing");Files.createSymbolicLink(new File(root,"alias").toPath(),outside.toPath());reject(root,"alias/child");require(!new File(outside,"child").exists(),"symlink outside mutation");
  Files.write(new File(root,"regular").toPath(),new byte[]{1});reject(root,"regular/child");require(Files.readAllBytes(new File(root,"regular").toPath())[0]==1,"regular file modified");
  File rootAlias=new File(root.getParentFile(),root.getName()+"-root-alias");Files.createSymbolicLink(rootAlias.toPath(),root.toPath());reject(rootAlias,"child");require(!new File(root,"child").exists(),"aliased root mutated");
  require(!new File(leaf,"databases/settings.db").exists(),"fake database created");
  System.out.println("PRIVATE_RUNTIME_DIRECTORY_ORIGINAL_ART_OK checks="+checks+" actual_FS_owner=yes new_mode_0700=yes existing_mode_data_preserved=yes symlink_regular_traversal_alias_root_rejected=yes no_database_or_package_record_created=yes privilege_emulation=no actual_App_UID_test=no");System.out.flush();System.exit(0);
 }catch(Throwable error){error.printStackTrace();System.err.flush();System.exit(71);}}
}
