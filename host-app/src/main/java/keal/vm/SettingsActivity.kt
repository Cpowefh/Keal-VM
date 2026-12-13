package keal.vm

import android.app.Activity
import android.os.Bundle
import android.graphics.Typeface
import android.widget.*

/** Local host rendering preference only. Never a guest permission/UID override. */
class SettingsActivity: Activity() {
    private lateinit var toggle: Switch
    private lateinit var evidence: TextView
    private lateinit var probe: Button
    private var updating=false
    private var testing=false
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val root=LinearLayout(this).apply { orientation=LinearLayout.VERTICAL;val p=(16*resources.displayMetrics.density).toInt();setPadding(p,p,p,p) }
        root.addView(TextView(this).apply { text="设置 · 图形渲染";textSize=22f })
        root.addView(TextView(this).apply { text="默认关闭：保持现有 CPU Surface 显示。改变显示后端不会启动第二个客体，也不会改变客体 UID、Binder 或驱动文件。";textSize=14f })
        toggle=Switch(this).apply { text="系统 GPU 显示加速（OpenGLES）";isChecked=GraphicsSettings.selected(this@SettingsActivity)==GraphicsSettings.GLES }
        root.addView(toggle)
        root.addView(TextView(this).apply { text="开启后，宿主使用系统 EGL/OpenGLES 纹理显示真实客体帧。共享内存读取和 CPU→GPU 上传仍存在；这是宿主显示加速，不是客体 GPU 直通。仅系统硬件渲染器及像素回读检查通过后允许开启。";textSize=13f })
        root.addView(Switch(this).apply { text="客体系统 GPU 直通（OpenGLES）";isChecked=false;isEnabled=false })
        root.addView(TextView(this).apply { text="暂不可用：客体 GLES 指令、宿主驱动 ABI 与缓冲区导入链尚未打通。不会把 SwiftShader、ANGLE 软件渲染或宿主纹理显示冒充直通。";textSize=13f })
        probe=Button(this).apply { text="重新检测系统 GPU";setOnClickListener { probeGpu(false) } };root.addView(probe)
        evidence=TextView(this).apply { textSize=12f;typeface=Typeface.MONOSPACE;setTextIsSelectable(true) };root.addView(evidence)
        root.addView(Button(this).apply { text="返回运行界面";setOnClickListener { finish() } })
        val scroll=ScrollView(this);scroll.addView(root);setContentView(scroll)
        toggle.setOnCheckedChangeListener { _,checked ->
            if(!updating){
                if(checked)probeGpu(true)
                else { if(!GraphicsSettings.save(this,false)){Toast.makeText(this,"保存失败，设置未更改",Toast.LENGTH_LONG).show();showChoice()};showEvidence() }
            }
        }
        showEvidence()
    }
    private fun showChoice(){updating=true;toggle.isChecked=GraphicsSettings.selected(this)==GraphicsSettings.GLES;updating=false}
    private fun showEvidence(){evidence.text=(GraphicsSettings.capability?.report() ?: "本次 App 进程尚未检测系统 GPU")+"\n\n"+GraphicsSettings.lastFrameProof+"\n\n客体 GLES 硬件渲染：未验证\n真实桌面：未验证"}
    private fun probeGpu(enable: Boolean){
        if(testing)return
        testing=true;toggle.isEnabled=false;probe.isEnabled=false;evidence.text="正在独立 EGL 线程检测系统驱动及真实像素回读…"
        Thread({
            val result=SystemGpuProbe.run();GraphicsSettings.capability=result
            val saved=if(enable&&result.available)GraphicsSettings.save(this,true) else true
            runOnUiThread {
                if(isFinishing||isDestroyed)return@runOnUiThread
                testing=false;toggle.isEnabled=true;probe.isEnabled=true;showChoice();showEvidence()
                if(enable&&!result.available)Toast.makeText(this,"未验证硬件 GPU，拒绝启用；未改成软件渲染冒充成功",Toast.LENGTH_LONG).show()
                if(!saved)Toast.makeText(this,"设置保存失败，未宣称开启成功",Toast.LENGTH_LONG).show()
            }
        },"keal_vm-system-gpu-probe").start()
    }
}
