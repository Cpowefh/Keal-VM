package keal.vm

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.graphics.Color
import android.graphics.Typeface
import android.view.Choreographer
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.widget.*

/** Displays only actual guest frames. No desktop bitmap or fake launch screen. */
class MainActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var controller: RunController
    private lateinit var status: TextView
    private lateinit var displayStatus: TextView
    private lateinit var rustStatus: TextView
    private lateinit var log: TextView
    private lateinit var scroll: ScrollView
    private lateinit var start: Button
    private lateinit var stop: Button
    private lateinit var export: Button
    private lateinit var rustHello: Button
    private lateinit var guestSurface: SurfaceView
    private lateinit var displayContainer: FrameLayout
    private var gles: GuestGlesView?=null
    private var appliedBackend=""
    private var foreground=false
    private var probingSavedMode=false
    private var localCpuFallback=false
    private val ui=Handler(Looper.getMainLooper())
    private val listener=RunController.Listener { s ->
        status.text=s.status; log.text=s.log; start.isEnabled=s.start; stop.isEnabled=s.stop; export.isEnabled=s.export
        scroll.post { scroll.fullScroll(View.FOCUS_DOWN) }
    }
    private val tick=object : Runnable {
        override fun run() { displayStatus.text=controller.displayStats();ui.postDelayed(this,1000) }
    }
    private val frameTick=object : Choreographer.FrameCallback {
        override fun doFrame(frameTimeNanos: Long) {
            if(!foreground)return
            gles?.requestGuestRender()
            Choreographer.getInstance().postFrameCallback(this)
        }
    }
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        controller=RunController.get(this)
        val root=LinearLayout(this).apply { orientation=LinearLayout.VERTICAL }
        val pad=(8*resources.displayMetrics.density).toInt(); root.setPadding(pad,pad,pad,pad)
        val version=try { packageManager.getPackageInfo(packageName,0).longVersionCode.toString() } catch(_: Exception) { "?" }
        root.addView(TextView(this).apply { text="Keal-VM · v$version · Kotlin"; textSize=19f })
        status=TextView(this).apply { text="正在初始化"; textSize=14f }; root.addView(status)
        displayStatus=TextView(this).apply { text="等待真实客体帧；未验证桌面"; textSize=11f }; root.addView(displayStatus)
        rustStatus=TextView(this).apply { text="Rust Hello World：尚未执行"; textSize=11f; setTextIsSelectable(true) }; root.addView(rustStatus)
        guestSurface=SurfaceView(this).apply { setBackgroundColor(Color.TRANSPARENT); holder.addCallback(this@MainActivity) }
        displayContainer=FrameLayout(this);displayContainer.addView(guestSurface,FrameLayout.LayoutParams(-1,-1))
        root.addView(displayContainer,LinearLayout.LayoutParams(-1,0,3f))
        val actions=LinearLayout(this)
        start=Button(this).apply { text="重新启动"; isEnabled=false; setOnClickListener { controller.start() } }
        stop=Button(this).apply { text="停止"; isEnabled=false; setOnClickListener { controller.stop() } }
        export=Button(this).apply { text="导出日志"; isEnabled=false; setOnClickListener { controller.export(false) } }
        for(button in arrayOf(start,stop,export)) actions.addView(button,LinearLayout.LayoutParams(0,-2,1f)); root.addView(actions)
        rustHello=Button(this).apply {
            text="执行 Rust Hello World"
            setOnClickListener {
                isEnabled=false
                rustStatus.text="Rust Hello World：正在复制并执行应用私有 ELF…"
                val started=RustHelloWorldRunner.runAsync(this@MainActivity) { result ->
                    runOnUiThread { rustStatus.text=result; rustHello.isEnabled=true }
                }
                if(!started) { rustStatus.text="Rust Hello World：已有一次执行正在进行"; isEnabled=true }
            }
        }
        val utilities=LinearLayout(this)
        utilities.addView(rustHello,LinearLayout.LayoutParams(0,-2,2f))
        utilities.addView(Button(this).apply { text="设置";setOnClickListener { startActivity(Intent(this@MainActivity,SettingsActivity::class.java)) } },LinearLayout.LayoutParams(0,-2,1f))
        root.addView(utilities)
        scroll=ScrollView(this); log=TextView(this).apply { setTextIsSelectable(true); textSize=10f; typeface=Typeface.MONOSPACE }; scroll.addView(log)
        root.addView(scroll,LinearLayout.LayoutParams(-1,0,1f)); setContentView(root)
    }
    override fun onStart() { super.onStart();controller.attach(listener);controller.startAutomaticallyOnce() }
    override fun onResume() { super.onResume();foreground=true;localCpuFallback=false;applyBackend();gles?.onResume();ui.removeCallbacks(tick);ui.post(tick);Choreographer.getInstance().removeFrameCallback(frameTick);Choreographer.getInstance().postFrameCallback(frameTick) }
    override fun onPause() { foreground=false;Choreographer.getInstance().removeFrameCallback(frameTick);ui.removeCallbacks(tick);gles?.onPause();super.onPause() }
    override fun onStop() { controller.detach(listener);super.onStop() }
    private fun applyBackend(){
        val wanted=if(localCpuFallback)GraphicsSettings.CPU else GraphicsSettings.selected(this);if(wanted==appliedBackend)return
        // Persisted choice is not persisted capability: recheck each process
        // before using a newly recreated system EGL context.
        if(wanted==GraphicsSettings.GLES&&GraphicsSettings.capability?.available!=true){
            if(probingSavedMode)return
            probingSavedMode=true
            Thread({val result=SystemGpuProbe.run();GraphicsSettings.capability=result;val saved=if(!result.available)GraphicsSettings.save(this,false) else true;runOnUiThread { probingSavedMode=false;if(!result.available){localCpuFallback=true;controller.graphicsEvent(result.report()+" setting_disabled_saved=$saved");Toast.makeText(this,"系统 GPU 验证失败，本次保持 CPU 显示",Toast.LENGTH_LONG).show()};if(foreground&&!isDestroyed)applyBackend() }},"keal_vm-saved-gpu-verify").start()
            return
        }
        gles?.onPause();gles=null;displayContainer.removeAllViews();appliedBackend=wanted
        if(wanted==GraphicsSettings.GLES){
            controller.detachSurface(guestSurface.holder.surface)
            gles=GuestGlesView(this,controller) { reason ->
                // Explicitly record failed mode and switch the persisted choice
                // off; never silently retain a lying checked GPU toggle.
                val saved=GraphicsSettings.save(this,false)
                localCpuFallback=true;GraphicsSettings.lastFrameProof=reason+if(saved) "；GPU 设置已关闭" else "；关闭设置保存失败，仅本 Activity 回到 CPU"
                Toast.makeText(this,GraphicsSettings.lastFrameProof,Toast.LENGTH_LONG).show()
                appliedBackend="";if(foreground)applyBackend()
            }.also { displayContainer.addView(it,FrameLayout.LayoutParams(-1,-1)) }
        }else displayContainer.addView(guestSurface,FrameLayout.LayoutParams(-1,-1))
        controller.graphicsEvent("HOST_DISPLAY_BACKEND_SELECTED mode=$wanted guest_GPU_passthrough=no")
    }
    override fun surfaceCreated(holder: SurfaceHolder) { if(appliedBackend!=GraphicsSettings.GLES)controller.attachSurface(holder.surface) }
    override fun surfaceChanged(holder: SurfaceHolder,format: Int,width: Int,height: Int) { if(appliedBackend!=GraphicsSettings.GLES)controller.attachSurface(holder.surface) }
    override fun surfaceDestroyed(holder: SurfaceHolder) { controller.detachSurface(holder.surface) }
}
