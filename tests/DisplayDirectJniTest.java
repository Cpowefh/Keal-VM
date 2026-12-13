package keal.vm;
import java.nio.*;
import java.util.concurrent.atomic.*;
// Real JVM JNI direct-buffer test; fixture setter is test DSO only.
final class GuestRuntime {
 native int nativeCopyDisplayFrame(byte[] output,long[] metadata);
 native int nativeCopyDisplayFrameDirect(ByteBuffer output,long[] metadata,long sequence,long generation);
}
public final class DisplayDirectJniTest {
 static native void fixture(int width,int height,int value,long sequence,long generation);
 static native void reset();
 static int checks;
 static void req(boolean yes){checks++;if(!yes)throw new AssertionError("case "+checks);}
 public static void main(String[] args) throws Exception {
  System.load(args[0]);GuestRuntime runtime=new GuestRuntime();long[] metadata=new long[4];
  req(runtime.nativeCopyDisplayFrameDirect(null,metadata,0,0)==0);
  req(runtime.nativeCopyDisplayFrameDirect(null,null,0,0)==-22);
  req(runtime.nativeCopyDisplayFrameDirect(null,new long[3],0,0)==-22);
  req(runtime.nativeCopyDisplayFrameDirect(ByteBuffer.allocate(24),metadata,0,0)==-22);
  fixture(3,2,0x5c,99,4);
  ByteBuffer backing=ByteBuffer.allocateDirect(1026);for(int i=0;i<1026;i++)backing.put(i,(byte)0x7f);
  backing.position(1);backing.limit(25);ByteBuffer exact=backing.slice();
  req(runtime.nativeCopyDisplayFrameDirect(exact,metadata,0,0)==24);
  req(metadata[0]==99&&metadata[1]==3&&metadata[2]==2&&metadata[3]==4);
  for(int i=0;i<24;i++)req(exact.get(i)==0x5c);
  backing.clear();req(backing.get(0)==0x7f&&backing.get(25)==0x7f);
  ByteBuffer shortBuffer=ByteBuffer.allocateDirect(23);req(runtime.nativeCopyDisplayFrameDirect(shortBuffer,metadata,0,0)==24);
  for(int i=0;i<23;i++)req(shortBuffer.get(i)==0);
  req(runtime.nativeCopyDisplayFrameDirect(shortBuffer,metadata,99,4)==0);
  req(runtime.nativeCopyDisplayFrameDirect(null,metadata,99,3)==24);
  AtomicReference<Throwable> failure=new AtomicReference<>();AtomicBoolean done=new AtomicBoolean();
  Thread writer=new Thread(()->{try{for(int i=1;i<=10000;i++)fixture(i%2==0?3:8,2,i&255,i,7);}catch(Throwable e){failure.set(e);}finally{done.set(true);}});
  ByteBuffer output=ByteBuffer.allocateDirect(1024);writer.start();int reads=0;
  do {int n=runtime.nativeCopyDisplayFrameDirect(output,metadata,0,0);req(n>0&&n==metadata[1]*metadata[2]*4);byte first=output.get(0);for(int i=1;i<n;i++)req(output.get(i)==first);reads++;}while(!done.get());
  writer.join();if(failure.get()!=null)throw new AssertionError(failure.get());reset();req(runtime.nativeCopyDisplayFrameDirect(output,metadata,0,0)==0);
  System.out.println("DISPLAY_REAL_JNI_DIRECT_OK checks="+checks+" concurrent_reads="+reads+" replacements=10000 real_GetDirectBufferAddress=yes real_direct_slices=yes heap_rejected=yes bounds_unchanged_generation=yes App_UID_acceptance=no");
 }
}
