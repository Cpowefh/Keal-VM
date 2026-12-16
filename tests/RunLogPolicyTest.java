package keal.vm;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

public final class RunLogPolicyTest {
    static void require(boolean value,String message){if(!value)throw new AssertionError(message);}
    static long count(File root)throws IOException{try(var stream=Files.list(root.toPath())){return stream.filter(p->p.getFileName().toString().startsWith("run-")).count();}}
    public static void main(String[] args)throws Exception{
        File base=Files.createTempDirectory(Path.of(args[0]),"log-policy-").toFile();long now=1796209000000L;
        LogStore store=new LogStore(new File(base,"logs"));File oldest=null,latest=null;
        for(int i=0;i<5;i++){File run=store.create("test-v10",1,now+i);if(i==0)oldest=run;latest=run;store.append(run,"payload "+i);}
        store.prune(oldest,now+10);require(oldest.isDirectory(),"active run must survive");require(count(store.root())==3,"reserve active slot in three-run limit");
        File ancient=store.create("test-v10",1,now-LogStore.KEEP_MS-1);store.prune(oldest,now+10);require(!ancient.exists(),"age retention");
        File unrelated=new File(base,"guest-data");Files.writeString(unrelated.toPath(),"never delete");
        File unknown=new File(store.root(),"unrelated");Files.writeString(unknown.toPath(),"leave alone");store.prune(oldest,now+10);require(unknown.exists()&&unrelated.exists(),"cleanup scope");
        File big=store.create("test-v10",1,now+20);try(RandomAccessFile f=new RandomAccessFile(new File(big,"boot_stderr.log"),"rw")){f.setLength(LogStore.KEEP_BYTES+1);}
        store.prune(oldest,now+30);require(!big.exists(),"history byte cap");
        File current=store.create("test-v10",1,now+40);store.state(current,"RUNNING",now);require(store.markInterrupted()>=1,"unfinished run marked interrupted");require(store.metadata(current).getProperty("state").equals("INTERRUPTED_APP_PROCESS_RESTART"),"interrupt not success");
        String cancelledReport="BOOT_ATTEMPT CANCELLED\n完整 raw report α🙂\n";
        Thread.currentThread().interrupt();
        try {
            store.writeReport(current,cancelledReport);
            require(Thread.currentThread().isInterrupted(),"report writer must preserve cancellation state");
            store.state(current,"CANCELLED",now+1);
            require(Thread.currentThread().isInterrupted(),"state writer must preserve cancellation state");
        } finally {Thread.interrupted();}
        Path report=new File(current,"boot_report.txt").toPath();
        require(Files.readString(report).equals(cancelledReport),"interrupted worker must persist complete report");
        require(store.metadata(current).getProperty("state").equals("CANCELLED"),"cancelled state persists");
        try {store.writeReport(current,"");throw new AssertionError("accepted empty report");}catch(IOException expected){}
        require(Files.readString(report).equals(cancelledReport),"empty second write must not clobber report");
        try(var entries=Files.list(current.toPath())){require(entries.noneMatch(x->x.getFileName().toString().endsWith(".tmp")),"stale temporary files");}
        String raw="完整错误证据 α🙂\n".repeat(20000);
        Files.writeString(new File(current,"boot_stderr.log").toPath(),raw);Files.writeString(new File(current,"private_binder_stderr.log").toPath(),"PRIVATE_BROKER_TRACE\n");Files.writeString(new File(current,"installd_stderr.log").toPath(),"ORIGINAL_INSTALLD_EPERM_EVIDENCE\n");
        Files.writeString(new File(current,"not-a-log.bin").toPath(),"DO_NOT_EXPORT");
        File oldcache=new File(base,"cache");new File(oldcache,"framework-test").mkdirs();Files.writeString(new File(oldcache,"framework-test/art_report.txt").toPath(),"OLD_V7_DO_NOT_MIX");Files.writeString(new File(oldcache,"HelloGuest.dex").toPath(),"keep fixture");
        ByteArrayOutputStream out=new ByteArrayOutputStream();DiagnosticBundle.write(out,current,"test metadata");String bundle=out.toString(StandardCharsets.UTF_8);
        require(bundle.contains(raw),"full UTF8 raw trace, no truncation");require(bundle.contains("PRIVATE_BROKER_TRACE"),"private broker evidence included");require(bundle.contains("ORIGINAL_INSTALLD_EPERM_EVIDENCE"),"actual installd failure evidence included");require(!bundle.contains("OLD_V7_DO_NOT_MIX")&&!bundle.contains("DO_NOT_EXPORT"),"no historical or arbitrary files");require(bundle.endsWith("===== END OF CURRENT RUN =====\n"),"complete export footer");
        require(LogStore.pruneLegacy(oldcache)==1,"known legacy log removed");require(new File(oldcache,"HelloGuest.dex").exists(),"do not delete code/data during log cleanup");
        File link=new File(current,"boot_report.txt");Files.deleteIfExists(link.toPath());Files.createSymbolicLink(link.toPath(),unrelated.toPath());
        try{DiagnosticBundle.write(new ByteArrayOutputStream(),current,"metadata");throw new AssertionError("symlink export accepted");}catch(IOException expected){}
        try{store.writeReport(current,"must not follow");throw new AssertionError("symbolic-link report target accepted");}catch(IOException expected){}
        require(Files.readString(unrelated.toPath()).equals("never delete"),"report symlink destination unchanged");
        link.delete();File externalDir=new File(base,"outside");externalDir.mkdir();Files.writeString(new File(externalDir,"sentinel").toPath(),"keep");Files.createSymbolicLink(new File(oldest,"link").toPath(),externalDir.toPath());
        store.prune(current,now+LogStore.KEEP_MS*2);require(new File(externalDir,"sentinel").exists(),"recursive cleanup must not follow symlinks");
        System.out.println("PASS: 3-run/7-day/50MiB retention, protected active run, no runtime-data deletion, interrupted report + CANCELLED state, current-run-only full UTF8 export, known legacy cleanup and symlink protections");
    }
}
