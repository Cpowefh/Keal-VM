import android.os.SharedMemory;
import android.util.Xml;
import java.io.File;
import java.io.FileInputStream;
import org.xmlpull.v1.XmlPullParser;
import android.system.ErrnoException;
import android.system.OsConstants;
import java.nio.ByteBuffer;
public final class RealSharedMemoryProbe {
 public static void main(String[] args) throws Exception {
  File config=new File(args[0]);
  try (FileInputStream input=new FileInputStream(config)) {
   if(input.available()!=config.length()||input.read()!='<'||input.available()!=config.length()-1)
    throw new AssertionError("incorrect available byte count");
  }
  try (FileInputStream input=new FileInputStream(config)) {
   XmlPullParser parser=Xml.newPullParser();
   parser.setInput(input,"UTF-8");
   if(parser.nextTag()!=XmlPullParser.START_TAG||!"config".equals(parser.getName())||
      parser.nextTag()!=XmlPullParser.START_TAG||!"setting".equals(parser.getName())||
      !"sample".equals(parser.getAttributeValue(null,"name")))throw new AssertionError("unexpected guest XML");
  }
  System.out.println("REAL_FILEINPUTSTREAM_AVAILABLE_AND_XML_OK");
  SharedMemory shared=SharedMemory.create("keal_vm-real-java-memory",4096);
  if(shared.getSize()!=4096)throw new AssertionError("wrong real size");
  ByteBuffer writer=shared.mapReadWrite();writer.putLong(0,0x1234abcdefL);
  if(!shared.setProtect(OsConstants.PROT_READ))throw new AssertionError("read-only restriction failed");
  ByteBuffer reader=shared.mapReadOnly();if(reader.getLong(0)!=0x1234abcdefL)throw new AssertionError("not shared");
  try {ByteBuffer forbidden=shared.mapReadWrite();SharedMemory.unmap(forbidden);throw new AssertionError("file backend permitted a new writer");}
  catch(ErrnoException expected){if(expected.errno!=OsConstants.EPERM&&expected.errno!=OsConstants.EACCES)throw expected;}
  if(shared.setProtect(OsConstants.PROT_READ|OsConstants.PROT_WRITE))throw new AssertionError("file backend permitted a protection upgrade");
  writer.putLong(0,0x9876fedcbaL);if(reader.getLong(0)!=0x9876fedcbaL)throw new AssertionError("existing writer lost shared visibility");
  SharedMemory.unmap(reader);SharedMemory.unmap(writer);shared.close();
  System.out.println("REAL_FRAMEWORK_SHARED_MEMORY_CREATE_MAP_GLOBAL_RO_AND_EXISTING_MAPPING_OK");
  // Match the existing standalone framework probes: exit only AFTER every real
  // assertion passed. Normal app_process return enters unrelated HIDL shutdown,
  // which is explicitly unsupported; do not fake that production capability.
  System.out.flush();System.exit(0);
 }
}
