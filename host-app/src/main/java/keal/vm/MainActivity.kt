package keal.vm

import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.view.Choreographer
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.ViewGroup
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import kotlinx.coroutines.delay
import top.yukonga.miuix.kmp.basic.*
import top.yukonga.miuix.kmp.icon.MiuixIcons
import top.yukonga.miuix.kmp.icon.icons.useful.Settings
import top.yukonga.miuix.kmp.theme.*

@Composable
internal fun KealTheme(content: @Composable () -> Unit) {
    val dark = isSystemInDarkTheme()
    MiuixTheme(colors = remember(dark) { if (dark) darkColorScheme() else lightColorScheme() }) {
        Box(Modifier.fillMaxSize().background(MiuixTheme.colorScheme.background).safeDrawingPadding()) {
            content()
        }
    }
}

// Keep the outer surface and touch target equal, not just the minimum content height.
internal val ActionHeight = 48.dp

@Composable
internal fun KealButton(
    label: String, modifier: Modifier = Modifier, enabled: Boolean = true,
    primary: Boolean = false, onClick: () -> Unit
) {
    val height = with(LocalDensity.current) { maxOf(ActionHeight, 26.sp.toDp() + 12.dp) }
    TextButton(text = label, onClick = onClick, modifier = modifier.height(height), enabled = enabled,
        colors = if (primary) ButtonDefaults.textButtonColorsPrimary() else ButtonDefaults.textButtonColors(),
        minHeight = height, insideMargin = PaddingValues(horizontal = 8.dp))
}

@Composable
private fun ActionPair(first: @Composable (Modifier) -> Unit, second: @Composable (Modifier) -> Unit) {
    val labelWidth = with(LocalDensity.current) { 76.sp.toDp() + 20.dp }
    BoxWithConstraints(Modifier.fillMaxWidth()) {
        if (maxWidth >= labelWidth * 2 + 12.dp) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                first(Modifier.weight(1f))
                second(Modifier.weight(1f))
            }
        } else {
            Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                first(Modifier.fillMaxWidth())
                second(Modifier.fillMaxWidth())
            }
        }
    }
}

class MainActivity : ComponentActivity() {
    private lateinit var controller: RunController
    private var snapshot by mutableStateOf(RunController.Snapshot("正在初始化", "", false, false, false))
    private val listener = RunController.Listener { snapshot = it }
    private var display: GuestDisplay? = null
    private var foreground by mutableStateOf(false)
    private var probing = false
    private var backend by mutableStateOf(GraphicsSettings.CPU)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        controller = RunController.get(this)
        val info = packageManager.getPackageInfo(packageName, 0)
        val version = info.versionName.orEmpty()
        setContent { KealTheme { Home(version) } }
    }
    override fun onStart() {
        super.onStart()
        controller.attach(listener)
        controller.startAutomaticallyOnce()
    }
    override fun onResume() {
        super.onResume()
        foreground = true
        selectBackend()
        display?.resumeFrames()
    }
    override fun onPause() {
        foreground = false
        display?.pauseFrames()
        super.onPause()
    }
    override fun onStop() { controller.detach(listener); super.onStop() }

    private fun selectBackend() {
        val wanted = GraphicsSettings.selected(this)
        if (wanted == GraphicsSettings.CPU || GraphicsSettings.capability?.available == true) {
            backend = wanted
            return
        }
        if (probing) return
        probing = true
        Thread({
            val result = SystemGpuProbe.run()
            GraphicsSettings.capability = result
            runOnUiThread {
                probing = false
                if (!isDestroyed && foreground && GraphicsSettings.selected(this) == GraphicsSettings.GLES) {
                    if (result.available) backend = GraphicsSettings.GLES
                    else fallback("系统 GPU 检测未通过，使用 CPU 显示")
                }
            }
        }, "keal_vm-saved-gpu-verify").start()
    }
    private fun fallback(reason: String) {
        backend = GraphicsSettings.CPU
        val saved = GraphicsSettings.save(this, false)
        GraphicsSettings.lastFrameProof = reason + if (saved) "" else "；未能保存设置"
        Toast.makeText(this, GraphicsSettings.lastFrameProof, Toast.LENGTH_LONG).show()
    }

    @Composable private fun Home(version: String) {
        var showLogs by remember { mutableStateOf(false) }
        var stats by remember { mutableStateOf("等待客体画面") }
        LaunchedEffect(foreground) {
            while (foreground) {
                stats = controller.displayStats()
                delay(1000)
            }
        }
        Column(Modifier.fillMaxSize().padding(horizontal = 16.dp)) {
            Row(Modifier.fillMaxWidth().padding(start = 6.dp, top = 6.dp, bottom = 8.dp),
                verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f).padding(end = 12.dp)) {
                    Text(stringResource(R.string.app_name), style = MiuixTheme.textStyles.title1,
                        fontWeight = FontWeight.Medium)
                    Text(version, color = MiuixTheme.colorScheme.onSurfaceVariantSummary,
                        style = MiuixTheme.textStyles.footnote1)
                }
                IconButton(onClick = { startActivity(Intent(this@MainActivity, SettingsActivity::class.java)) },
                    modifier = Modifier.size(ActionHeight), backgroundColor = MiuixTheme.colorScheme.surface) {
                    Icon(MiuixIcons.Useful.Settings, "图形设置")
                }
            }
            BoxWithConstraints(Modifier.weight(1f).fillMaxWidth().padding(bottom = 12.dp)) {
                if (maxWidth > maxHeight && maxWidth >= 480.dp) {
                    Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                        Preview(Modifier.weight(1f).fillMaxHeight())
                        Controls(Modifier.weight(1f)
                            .verticalScroll(rememberScrollState()), stats) { showLogs = true }
                    }
                } else {
                    Column(Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                        Preview(Modifier.fillMaxWidth().weight(1f))
                        Controls(Modifier.fillMaxWidth().heightIn(max = this@BoxWithConstraints.maxHeight * .49f)
                            .verticalScroll(rememberScrollState()), stats) { showLogs = true }
                    }
                }
            }
        }
        if (showLogs) LogDialog { showLogs = false }
    }

    @Composable private fun Preview(modifier: Modifier) {
        // Round only the outer surround. The full image, including all four
        // corners, is inside the rectangular, inset SurfaceView.
        Card(modifier, color = Color.Black, cornerRadius = 18.dp) {
            val selected = backend
            key(selected) {
                AndroidView(
                    factory = { context ->
                        GuestDisplay(context, controller, selected) { source, reason ->
                            if (display === source && !isDestroyed) fallback(reason)
                        }.also {
                            display = it
                            if (foreground) it.resumeFrames()
                            controller.graphicsEvent("HOST_DISPLAY_BACKEND_SELECTED mode=$selected scale=fit_center desktop_verified=no guest_GPU_passthrough=no")
                        }
                    },
                    modifier = Modifier.fillMaxSize().padding(7.dp),
                    onRelease = { view ->
                        if (display === view) display = null
                        view.release()
                    },
                    update = {}
                )
            }
        }
    }
    @Composable private fun Controls(modifier: Modifier, stats: String, logs: () -> Unit) {
        val state = snapshot
        val colors = MiuixTheme.colorScheme
        Card(modifier, insideMargin = PaddingValues(16.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("Android 15", Modifier.weight(1f), fontWeight = FontWeight.Medium, fontSize = 19.sp)
                Text(if (backend == GraphicsSettings.GLES) "OpenGL ES" else "CPU Surface",
                    color = colors.primary, style = MiuixTheme.textStyles.footnote1)
            }
            Spacer(Modifier.height(5.dp))
            Text(state.status, style = MiuixTheme.textStyles.body2, color = colors.onSurfaceSecondary)
            Spacer(Modifier.height(4.dp))
            Text(stats, style = MiuixTheme.textStyles.footnote1, color = colors.onSurfaceVariantSummary)
            Spacer(Modifier.height(16.dp))
            ActionPair(first = { slot ->
                KealButton(if (state.stop) "停止" else "重新启动", slot,
                    enabled = state.stop || state.start, primary = true) {
                    if (state.stop) controller.stop() else controller.start()
                }
            }, second = { slot -> KealButton("运行日志", slot, onClick = logs) })
        }
    }
    @Composable private fun LogDialog(close: () -> Unit) {
        Dialog(onDismissRequest = close, properties = DialogProperties(usePlatformDefaultWidth = false)) {
            val state = snapshot
            val scroll = rememberScrollState()
            LaunchedEffect(state.log) { scroll.scrollTo(scroll.maxValue) }
            Card(Modifier.safeDrawingPadding().padding(16.dp).widthIn(max = 620.dp).fillMaxWidth()
                .fillMaxHeight(.9f), insideMargin = PaddingValues(16.dp)) {
                Text("运行日志", style = MiuixTheme.textStyles.title2, fontWeight = FontWeight.Medium)
                Spacer(Modifier.height(10.dp))
                SelectionContainer(Modifier.weight(1f).fillMaxWidth().verticalScroll(scroll)) {
                    Text(state.log.ifBlank { "暂无日志" }, fontFamily = FontFamily.Monospace,
                        fontSize = 12.sp, lineHeight = 18.sp)
                }
                HorizontalDivider(Modifier.padding(vertical = 12.dp))
                ActionPair(first = { slot -> KealButton("关闭", slot, onClick = close) },
                    second = { slot ->
                        KealButton("导出日志", slot, enabled = state.export, primary = true) {
                            controller.export(false)
                        }
                    })
            }
        }
    }

}

/** AndroidView keeps the native surface; no Compose screenshot, stretch or center-crop. */
private class GuestDisplay(context: Context, private val controller: RunController, mode: String,
    failure: (GuestDisplay, String) -> Unit) : ViewGroup(context), Choreographer.FrameCallback, SurfaceHolder.Callback {
    private val gl = if (mode == GraphicsSettings.GLES) GuestGlesView(context, controller) { failure(this, it) } else null
    private val screen = gl ?: SurfaceView(context)
    private val info = LongArray(4)
    private var sourceWidth = 3
    private var sourceHeight = 5
    private var running = false
    private var released = false

    init {
        if (gl == null) screen.holder.addCallback(this)
        addView(screen)
    }
    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val w = MeasureSpec.getSize(widthMeasureSpec)
        val h = MeasureSpec.getSize(heightMeasureSpec)
        setMeasuredDimension(w, h)
        val size = fitInside(w, h, sourceWidth, sourceHeight)
        screen.measure(MeasureSpec.makeMeasureSpec(size.first, MeasureSpec.EXACTLY),
            MeasureSpec.makeMeasureSpec(size.second, MeasureSpec.EXACTLY))
    }
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) {
        val x = (r - l - screen.measuredWidth) / 2
        val y = (b - t - screen.measuredHeight) / 2
        screen.layout(x, y, x + screen.measuredWidth, y + screen.measuredHeight)
    }
    override fun surfaceCreated(holder: SurfaceHolder) { if (!released) controller.attachSurface(holder.surface) }
    override fun surfaceChanged(holder: SurfaceHolder, format: Int, w: Int, h: Int) = surfaceCreated(holder)
    override fun surfaceDestroyed(holder: SurfaceHolder) = controller.detachSurface(holder.surface)
    fun resumeFrames() {
        if (running || released) return
        running = true
        gl?.onResume()
        Choreographer.getInstance().postFrameCallback(this)
    }
    fun pauseFrames() {
        if (!running) return
        running = false
        Choreographer.getInstance().removeFrameCallback(this)
        gl?.onPause()
    }
    fun release() {
        released = true
        pauseFrames()
        gl?.release()
        if (gl == null) {
            screen.holder.removeCallback(this)
            controller.detachSurface(screen.holder.surface)
        }
    }
    override fun doFrame(frameTimeNanos: Long) {
        if (!running) return
        // Metadata only. A changed generation is distinct even if sequence restarts at one.
        if (controller.copyGraphicsFrameDirect(null, info, info[0], info[3]) > 0) {
            val w = info[1].toInt()
            val h = info[2].toInt()
            if (w in 1..4096 && h in 1..4096 && (w != sourceWidth || h != sourceHeight)) {
                sourceWidth = w
                sourceHeight = h
                requestLayout()
            }
            gl?.requestRender()
        }
        Choreographer.getInstance().postFrameCallback(this)
    }
}

/** Round the non-limiting edge only, so neither edge can exceed the available rectangle. */
internal fun fitInside(w: Int, h: Int, srcW: Int, srcH: Int): Pair<Int, Int> {
    if (w <= 0 || h <= 0 || srcW <= 0 || srcH <= 0) return 0 to 0
    val scaledHeight = w.toLong() * srcH
    val scaledWidth = h.toLong() * srcW
    return if (scaledHeight <= scaledWidth) {
        w to ((scaledHeight + srcW / 2) / srcW).toInt().coerceIn(1, h)
    } else {
        ((scaledWidth + srcH / 2) / srcH).toInt().coerceIn(1, w) to h
    }
}
