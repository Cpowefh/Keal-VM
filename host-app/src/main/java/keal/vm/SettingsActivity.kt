package keal.vm

import android.os.Bundle
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import top.yukonga.miuix.kmp.basic.*
import top.yukonga.miuix.kmp.extra.SuperSwitch
import top.yukonga.miuix.kmp.icon.MiuixIcons
import top.yukonga.miuix.kmp.icon.icons.useful.Back
import top.yukonga.miuix.kmp.theme.MiuixTheme

class SettingsActivity : ComponentActivity() {
    private var selected by mutableStateOf(false)
    private var testing by mutableStateOf(false)
    private var result by mutableStateOf(GraphicsSettings.capability)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        selected = GraphicsSettings.selected(this) == GraphicsSettings.GLES
        setContent { KealTheme { Settings() } }
    }

    @Composable private fun Settings() {
        Column(Modifier.fillMaxSize()) {
            SmallTopAppBar(title = "图形设置", defaultWindowInsetsPadding = false, horizontalPadding = 12.dp,
                navigationIcon = {
                    IconButton(onClick = { finish() }, modifier = Modifier.padding(start = 8.dp).size(ActionHeight)) {
                        Icon(MiuixIcons.Useful.Back, "返回")
                    }
                })
            Column(Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).padding(bottom = 20.dp)) {
                SmallTitle("画面显示")
                Card(Modifier.padding(horizontal = 16.dp).fillMaxWidth()) {
                    SuperSwitch(checked = selected, enabled = !testing, title = "宿主 OpenGL ES",
                        summary = "用手机 GPU 显示客体帧，仍需 CPU 上传。关闭时使用 CPU Surface。",
                        onCheckedChange = { if (it) probe(true) else save(false) })
                    HorizontalDivider(Modifier.padding(horizontal = 20.dp))
                    SuperSwitch(checked = false, enabled = false, onCheckedChange = null,
                        title = "客体 GPU 直通", summary = "暂不支持。宿主显示加速不改变客体渲染方式。")
                }
                Spacer(Modifier.height(10.dp))
                SmallTitle("系统 GPU")
                Card(Modifier.padding(horizontal = 16.dp).fillMaxWidth(), insideMargin = PaddingValues(16.dp)) {
                    val gpu = result
                    Text(when {
                        testing -> "正在检测系统驱动和像素回读…"
                        gpu == null -> "本次尚未检测"
                        gpu.available -> "宿主图形检测通过"
                        else -> "未验证硬件渲染"
                    }, style = MiuixTheme.textStyles.headline1)
                    Spacer(Modifier.height(8.dp))
                    SelectionContainer {
                        Text(listOfNotNull(gpu?.renderer?.takeIf { it.isNotBlank() }, gpu?.details,
                            GraphicsSettings.lastFrameProof, "客体硬件渲染与桌面均未验证").joinToString("\n"),
                            color = MiuixTheme.colorScheme.onSurfaceVariantSummary, style = MiuixTheme.textStyles.body2)
                    }
                    Spacer(Modifier.height(16.dp))
                    KealButton("重新检测", Modifier.fillMaxWidth(), enabled = !testing) { probe(false) }
                }
            }
        }
    }
    private fun save(enable: Boolean) {
        if (GraphicsSettings.save(this, enable)) selected = enable
        else Toast.makeText(this, "保存失败，设置未更改", Toast.LENGTH_LONG).show()
    }
    private fun probe(enable: Boolean) {
        if (testing) return
        testing = true
        Thread({
            val detected = SystemGpuProbe.run()
            runOnUiThread {
                if (isFinishing || isDestroyed) return@runOnUiThread
                GraphicsSettings.capability = detected
                result = detected
                testing = false
                if (enable && detected.available) save(true)
                if (enable && !detected.available) Toast.makeText(this, "检测未通过，未启用硬件显示", Toast.LENGTH_LONG).show()
            }
        }, "keal_vm-system-gpu-probe").start()
    }
}
