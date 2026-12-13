package keal.vm;
import java.nio.*;
/** CPU staging only, loaded Termux development environment. No GPU/FPS claim. */
public final class DisplayDirectJniBench {
 static double run(GuestRuntime runtime,boolean direct,byte[] heap,ByteBuffer buffer,long[] metadata,int count){
  long start=System.nanoTime();
  for(int i=0;i<count;i++){
   int size;
   if(direct)size=runtime.nativeCopyDisplayFrameDirect(buffer,metadata,0,0);
   else {size=runtime.nativeCopyDisplayFrame(heap,metadata);buffer.clear();buffer.put(heap);}
   if(size!=heap.length)throw new AssertionError("size "+size);
  }
  return (System.nanoTime()-start)/1e6/count;
 }
 public static void main(String[] args){
  System.load(args[0]);GuestRuntime runtime=new GuestRuntime();long[] metadata=new long[4];
  for(int[] dim:new int[][]{{480,800},{1920,1080}}){
   int bytes=dim[0]*dim[1]*4;byte[] heap=new byte[bytes];ByteBuffer buffer=ByteBuffer.allocateDirect(bytes);
   DisplayDirectJniTest.fixture(dim[0],dim[1],0x5c,777,17);
   run(runtime,false,heap,buffer,metadata,30);run(runtime,true,heap,buffer,metadata,30);
   // Two alternating-order pairs; no GPU work, no buffer allocation in loops.
   double oldA=run(runtime,false,heap,buffer,metadata,120),directA=run(runtime,true,heap,buffer,metadata,120);
   double directB=run(runtime,true,heap,buffer,metadata,120),oldB=run(runtime,false,heap,buffer,metadata,120);
   for(int i=0;i<bytes;i++)if(buffer.get(i)!=(byte)0x5c)throw new AssertionError("pixel "+i);
   System.out.printf(java.util.Locale.ROOT,"REAL_JNI_STAGING_BENCH width=%d height=%d old_array_then_put_ms_A=%.4f direct_ms_A=%.4f direct_ms_B=%.4f old_array_then_put_ms_B=%.4f iterations_each=120 GPU_work=no loaded_Termux_not_App_UID=yes FPS_claim=no%n",dim[0],dim[1],oldA,directA,directB,oldB);
  }
  DisplayDirectJniTest.reset();
 }
}
