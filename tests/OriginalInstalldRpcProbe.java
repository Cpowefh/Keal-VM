import java.io.*;
import java.lang.reflect.*;
import java.util.*;
/** Real original IInstalld proxy/daemon calls; never an install-success stub. */
public final class OriginalInstalldRpcProbe {
 static Object call(Object api,String name,Object... args) throws Throwable {
  Method selected=null;for(Method m:api.getClass().getMethods())if(m.getName().equals(name)&&m.getParameterTypes().length==args.length){selected=m;break;}
  if(selected==null)throw new NoSuchMethodException(name);
  try{return selected.invoke(api,args);}catch(InvocationTargetException e){throw e.getCause();}
 }
 public static void main(String[] args){try {
  Object binder=Class.forName("android.os.ServiceManager").getMethod("checkService",String.class).invoke(null,"installd");
  if(binder==null)throw new IOException("original installd binder absent");
  Object api=Class.forName("android.os.IInstalld$Stub").getMethod("asInterface",Class.forName("android.os.IBinder")).invoke(null,binder);
  System.out.println("ORIGINAL_INSTALLD_RPC_LOOKUP actual_uid="+android.os.Process.myUid()+" binder_class="+binder.getClass().getName()+" api="+api.getClass().getName());
  for(Method m:api.getClass().getMethods())if(Arrays.asList("createAppData","createUserData","destroyAppData","invalidateMounts").contains(m.getName()))System.out.println("ORIGINAL_INSTALLD_RPC_SHAPE "+m.toGenericString());
  for(String method:new String[]{"invalidateMounts","setFirstBoot"})try {call(api,method);System.out.println("ORIGINAL_INSTALLD_RPC_CALL method="+method+" success=yes");}catch(Throwable t){System.out.println("ORIGINAL_INSTALLD_RPC_CALL method="+method+" error="+t);t.printStackTrace(System.err);}
  try {call(api,"createUserData",null,0,0,3);System.out.println("ORIGINAL_INSTALLD_CREATE_USER_DATA_SUCCESS");}catch(Throwable t){System.out.println("ORIGINAL_INSTALLD_CREATE_USER_DATA_FAILED "+t);t.printStackTrace(System.err);}
  Class<?> type=Class.forName("android.os.CreateAppDataArgs");Object request=type.getDeclaredConstructor().newInstance();
  for(Field f:type.getFields())System.out.println("ORIGINAL_INSTALLD_REQUEST_FIELD "+f.getName()+" "+f.getType());
  Map<String,Object> fields=new LinkedHashMap<>();fields.put("uuid",null);fields.put("packageName","keal.vm.installdprobe");fields.put("userId",0);fields.put("flags",3);fields.put("appId",10000);fields.put("seInfo","default");fields.put("targetSdkVersion",35);fields.put("previousAppId",0);
  for(Map.Entry<String,Object> f:fields.entrySet())type.getField(f.getKey()).set(request,f.getValue());
  try {Object result=call(api,"createAppData",request);System.out.println("ORIGINAL_INSTALLD_CREATE_APP_DATA_RETURN "+result);if(result!=null)for(Field f:result.getClass().getFields())System.out.println("ORIGINAL_INSTALLD_RESULT_FIELD "+f.getName()+"="+f.get(result));}
  catch(Throwable t){System.out.println("ORIGINAL_INSTALLD_CREATE_APP_DATA_FAILED "+t);t.printStackTrace(System.err);}
  File root=new File(args[0]);for(String path:new String[]{"data/user/0/keal.vm.installdprobe","data/user_de/0/keal.vm.installdprobe"}){File f=new File(root,path);System.out.println("ORIGINAL_INSTALLD_ACTUAL_DATA path="+path+" exists="+f.isDirectory());}
  System.out.flush();System.err.flush();System.exit(0);
 }catch(Throwable t){t.printStackTrace(System.err);System.err.flush();System.exit(71);}}
}
