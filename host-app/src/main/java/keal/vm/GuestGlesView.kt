package keal.vm

import android.content.Context
import android.opengl.GLES20
import android.opengl.EGL14
import android.opengl.EGLConfig
import android.os.Handler
import android.os.HandlerThread
import android.view.SurfaceHolder
import android.view.SurfaceView
import java.util.concurrent.atomic.AtomicBoolean
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer

/** Only displays authenticated guest pixels. It does NOT render guest GLES commands. */
class GuestGlesView(context: Context,private val controller: RunController,private val failure: (String)->Unit): SurfaceView(context), SurfaceHolder.Callback {
    // GLSurfaceView swaps after onDrawFrame returns, without exposing that result.
    // This window has exactly one EGL owner; the native swap is the only swap.
    private var worker: WindowWorker? = null
    private var resumed = false
    private var released = false
    private var widthPx = 0
    private var heightPx = 0
    init { holder.addCallback(this) }
    override fun surfaceCreated(holder: SurfaceHolder) = Unit
    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        widthPx = width; heightPx = height
        startIfReady()
    }
    override fun surfaceDestroyed(holder: SurfaceHolder) {
        widthPx = 0; heightPx = 0; shutdown()
    }
    fun onResume() { resumed = true; startIfReady() }
    fun onPause() { resumed = false; shutdown() }
    fun release() { released = true; holder.removeCallback(this); onPause() }
    fun requestRender() { worker?.request() }
    private fun startIfReady() {
        if (released || !resumed || widthPx <= 0 || heightPx <= 0 || !holder.surface.isValid) return
        val active = worker ?: WindowWorker().also { worker = it; it.start() }
        active.resize(widthPx, heightPx)
    }
    private fun shutdown() {
        val old = worker ?: return
        worker = null
        old.close()
    }
    private inner class WindowWorker {
        private val thread = HandlerThread("KealVM-GuestEGL")
        private lateinit var handler: Handler
        private val queued = AtomicBoolean(false)
        @Volatile private var closing = false
        private var failed = false
        private var display = EGL14.EGL_NO_DISPLAY
        private var context = EGL14.EGL_NO_CONTEXT
        private var window = EGL14.EGL_NO_SURFACE
        private var initialized = false
        private val painter = Painter()
        fun start() {
            thread.start()
            handler = Handler(thread.looper)
            handler.post { guarded { openWindow() } }
        }
        private fun guarded(block: () -> Unit) {
            if (closing || failed) return
            try { block() } catch (error: Throwable) {
                failed = true
                if (closing) return
                val message = error.message ?: error.javaClass.simpleName
                controller.graphicsEvent("HOST_GLES_FAILURE $message desktop_verified=no")
                this@GuestGlesView.post {
                    if (worker === this@WindowWorker && !released) failure("系统 OpenGL ES 显示失败：$message")
                }
            }
        }
        private fun egl(ok: Boolean, step: String) {
            check(ok) { "$step EGL error 0x${EGL14.eglGetError().toString(16)}" }
        }
        private fun openWindow() {
            display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY)
            egl(display != EGL14.EGL_NO_DISPLAY, "getDisplay")
            egl(EGL14.eglInitialize(display, IntArray(2), 0, IntArray(2), 0), "initialize")
            initialized = true
            val configs = arrayOfNulls<EGLConfig>(1)
            val count = IntArray(1)
            val attr = intArrayOf(EGL14.EGL_SURFACE_TYPE, EGL14.EGL_WINDOW_BIT,
                EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                EGL14.EGL_RED_SIZE, 8, EGL14.EGL_GREEN_SIZE, 8, EGL14.EGL_BLUE_SIZE, 8,
                EGL14.EGL_ALPHA_SIZE, 8, EGL14.EGL_NONE)
            egl(EGL14.eglChooseConfig(display, attr, 0, configs, 0, 1, count, 0) && count[0] > 0, "chooseConfig")
            context = EGL14.eglCreateContext(display, configs[0], EGL14.EGL_NO_CONTEXT,
                intArrayOf(EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE), 0)
            egl(context != EGL14.EGL_NO_CONTEXT, "createContext")
            window = EGL14.eglCreateWindowSurface(display, configs[0], holder.surface, intArrayOf(EGL14.EGL_NONE), 0)
            egl(window != EGL14.EGL_NO_SURFACE, "createWindowSurface")
            egl(EGL14.eglMakeCurrent(display, window, window, context), "makeCurrent")
            painter.create()
        }
        fun resize(width: Int, height: Int) {
            handler.post { guarded {
                painter.screenWidth = width; painter.screenHeight = height
                painter.draw(true)
            } }
        }
        fun request() {
            if (!closing && queued.compareAndSet(false, true)) handler.post {
                queued.set(false)
                guarded { painter.draw(false) }
            }
        }
        fun close() {
            closing = true
            handler.post {
                try {
                    if (initialized) {
                        EGL14.eglMakeCurrent(display,EGL14.EGL_NO_SURFACE,EGL14.EGL_NO_SURFACE,EGL14.EGL_NO_CONTEXT)
                        if (window != EGL14.EGL_NO_SURFACE) EGL14.eglDestroySurface(display,window)
                        if (context != EGL14.EGL_NO_CONTEXT) EGL14.eglDestroyContext(display,context)
                        EGL14.eglTerminate(display)
                    }
                    EGL14.eglReleaseThread()
                } finally { thread.quit() }
            }
            // SurfaceHolder requires all use to end before surfaceDestroyed returns.
            var interrupted = false
            while (thread.isAlive) try { thread.join() } catch (_: InterruptedException) { interrupted = true }
            if (interrupted) Thread.currentThread().interrupt()
        }
    }
    private inner class Painter {
        var program=0;var texture=0;var position=-1;var uv=-1;var sampler=-1
        var screenWidth=0;var screenHeight=0;var textureWidth=0;var textureHeight=0;var maxTexture=0
        var upload: ByteBuffer?=null
        val metadata=LongArray(4);var sequence=0L;var generation=0L;var proved=false
        val vertices: FloatBuffer=ByteBuffer.allocateDirect(16*4).order(ByteOrder.nativeOrder()).asFloatBuffer().apply { put(floatArrayOf(-1f,-1f,0f,1f, 1f,-1f,1f,1f, -1f,1f,0f,0f, 1f,1f,1f,0f));position(0) }
        fun shader(type: Int,source: String): Int {
            val id=GLES20.glCreateShader(type);check(id!=0)
            try { GLES20.glShaderSource(id,source);GLES20.glCompileShader(id);val ok=IntArray(1);GLES20.glGetShaderiv(id,GLES20.GL_COMPILE_STATUS,ok,0);check(ok[0]!=0) { GLES20.glGetShaderInfoLog(id) };return id }
            catch(error: Throwable){GLES20.glDeleteShader(id);throw error}
        }
        fun create() {
            val vendor=GLES20.glGetString(GLES20.GL_VENDOR) ?: "";val renderer=GLES20.glGetString(GLES20.GL_RENDERER) ?: ""
            check(HostGpuPolicy.hardwareName(vendor,renderer)) { "hardware renderer not verified: $vendor / $renderer" }
            val v=shader(GLES20.GL_VERTEX_SHADER,"attribute vec2 aPosition;attribute vec2 aUv;varying vec2 vUv;void main(){vUv=aUv;gl_Position=vec4(aPosition,0.0,1.0);}")
            var f=0
            try { f=shader(GLES20.GL_FRAGMENT_SHADER,"precision mediump float;varying vec2 vUv;uniform sampler2D uFrame;void main(){gl_FragColor=texture2D(uFrame,vUv);}");program=GLES20.glCreateProgram();GLES20.glAttachShader(program,v);GLES20.glAttachShader(program,f);GLES20.glLinkProgram(program);val ok=IntArray(1);GLES20.glGetProgramiv(program,GLES20.GL_LINK_STATUS,ok,0);check(ok[0]!=0) { GLES20.glGetProgramInfoLog(program) } }
            finally { GLES20.glDeleteShader(v);if(f!=0)GLES20.glDeleteShader(f) }
            position=GLES20.glGetAttribLocation(program,"aPosition");uv=GLES20.glGetAttribLocation(program,"aUv");sampler=GLES20.glGetUniformLocation(program,"uFrame");check(position>=0&&uv>=0&&sampler>=0)
            val ids=IntArray(1);GLES20.glGenTextures(1,ids,0);texture=ids[0];check(texture!=0);GLES20.glBindTexture(GLES20.GL_TEXTURE_2D,texture)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D,GLES20.GL_TEXTURE_MIN_FILTER,GLES20.GL_LINEAR);GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D,GLES20.GL_TEXTURE_MAG_FILTER,GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D,GLES20.GL_TEXTURE_WRAP_S,GLES20.GL_CLAMP_TO_EDGE);GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D,GLES20.GL_TEXTURE_WRAP_T,GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glGetIntegerv(GLES20.GL_MAX_TEXTURE_SIZE,ids,0);maxTexture=ids[0];check(maxTexture>=1)
            controller.graphicsEvent("HOST_GLES_CONTEXT_READY vendor=$vendor renderer=$renderer guest_GPU_passthrough=no CPU_shared_frame_transport=yes desktop_verified=no")
        }
        fun draw(force: Boolean) {
            if (program == 0 || screenWidth <= 0 || screenHeight <= 0) return
            // One native snapshot directly into reusable GL-owned memory.
            // A resize returns required bytes, never a partial image.
            var size=controller.copyGraphicsFrameDirect(upload,metadata,sequence,generation)
            check(size>=0) { "native frame snapshot failed: $size" }
            if(size>0&&size>(upload?.capacity() ?: 0)){
                check(size<=64*1024*1024)
                upload=ByteBuffer.allocateDirect(size)
                size=controller.copyGraphicsFrameDirect(upload,metadata,sequence,generation)
                check(size>=0) { "native resized snapshot failed: $size" }
                if(size>(upload?.capacity() ?: 0)){requestRender();return}
            }
            val changed=size>0
            // On unchanged frames keep the existing GPU texture; resize of
            // the host Surface can still redraw it without a pixel copy.
            if (!changed && (!force || textureWidth == 0)) return
            if(!changed)size=textureWidth*textureHeight*4
            val width=metadata[1].toInt();val height=metadata[2].toInt()
            check(width in 1..maxTexture&&height in 1..maxTexture&&width.toLong()*height*4==size.toLong()) { "invalid texture bounds" }
            GLES20.glViewport(0,0,screenWidth,screenHeight)
            GLES20.glClearColor(0f,0f,0f,1f);GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
            GLES20.glUseProgram(program);GLES20.glActiveTexture(GLES20.GL_TEXTURE0);GLES20.glBindTexture(GLES20.GL_TEXTURE_2D,texture)
            if(changed){
                val buffer=upload ?: error("upload buffer absent");buffer.position(0);buffer.limit(size);GLES20.glPixelStorei(GLES20.GL_UNPACK_ALIGNMENT,1)
                if(textureWidth!=width||textureHeight!=height){GLES20.glTexImage2D(GLES20.GL_TEXTURE_2D,0,GLES20.GL_RGBA,width,height,0,GLES20.GL_RGBA,GLES20.GL_UNSIGNED_BYTE,buffer);textureWidth=width;textureHeight=height}
                else GLES20.glTexSubImage2D(GLES20.GL_TEXTURE_2D,0,0,0,width,height,GLES20.GL_RGBA,GLES20.GL_UNSIGNED_BYTE,buffer)
                sequence=metadata[0];generation=metadata[3]
            }
            val (w,h)=fitInside(screenWidth,screenHeight,width,height)
            GLES20.glViewport((screenWidth-w)/2,(screenHeight-h)/2,w,h);GLES20.glUniform1i(sampler,0)
            vertices.position(0);GLES20.glVertexAttribPointer(position,2,GLES20.GL_FLOAT,false,16,vertices);vertices.position(2);GLES20.glVertexAttribPointer(uv,2,GLES20.GL_FLOAT,false,16,vertices)
            GLES20.glEnableVertexAttribArray(position);GLES20.glEnableVertexAttribArray(uv);GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP,0,4)
            check(GLES20.glGetError()==GLES20.GL_NO_ERROR) { "texture upload/draw GL error" }
            val result = controller.swapGuestFrame(sequence, generation)
            check(result >= 0) { "eglSwapBuffers failed: 0x${(-result).toString(16)}" }
            if (result == 1 && !proved) {
                proved = true
                GraphicsSettings.lastFrameProof = "客体帧已通过宿主 EGL 提交至 Surface；CPU 上传，非客体 GPU 直通"
                controller.graphicsEvent("HOST_GLES_GUEST_FRAME_SWAPPED sequence=$sequence generation=$generation width=$width height=$height CPU_texture_upload=yes JNI_direct_buffer=yes host_scanout_verified=no desktop_verified=no guest_GPU_passthrough=no")
            }
        }
    }
}
