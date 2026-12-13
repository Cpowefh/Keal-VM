package keal.vm

import android.opengl.EGL14
import android.opengl.EGLConfig
import android.opengl.EGLContext
import android.opengl.EGLDisplay
import android.opengl.EGLSurface
import android.opengl.GLES20
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Host App framework EGL only. No guest vendor DSO enters the host linker. */
object SystemGpuProbe {
    data class Result(val available: Boolean,val vendor: String,val renderer: String,val version: String,val details: String) {
        fun report()="HOST_SYSTEM_GLES_PROBE available=$available vendor=$vendor renderer=$renderer version=$version details=$details guest_GPU_passthrough=false guest_draw_hardware_verified=false"
    }
    fun run(): Result {
        var display: EGLDisplay=EGL14.EGL_NO_DISPLAY
        var context: EGLContext=EGL14.EGL_NO_CONTEXT
        var surface: EGLSurface=EGL14.EGL_NO_SURFACE
        var vendor="";var renderer="";var version=""
        if(EGL14.eglGetCurrentContext()!=EGL14.EGL_NO_CONTEXT)return Result(false,"","","","probe requires a dedicated EGL thread; current context untouched")
        try {
            display=EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY)
            check(display!=EGL14.EGL_NO_DISPLAY && EGL14.eglInitialize(display,IntArray(2),0,IntArray(2),0)) { "eglInitialize failed" }
            val configs=arrayOfNulls<EGLConfig>(1);val count=IntArray(1)
            val attributes=intArrayOf(EGL14.EGL_SURFACE_TYPE,EGL14.EGL_PBUFFER_BIT,EGL14.EGL_RENDERABLE_TYPE,EGL14.EGL_OPENGL_ES2_BIT,EGL14.EGL_RED_SIZE,8,EGL14.EGL_GREEN_SIZE,8,EGL14.EGL_BLUE_SIZE,8,EGL14.EGL_ALPHA_SIZE,8,EGL14.EGL_NONE)
            check(EGL14.eglChooseConfig(display,attributes,0,configs,0,1,count,0)&&count[0]>0) { "no GLES2 pbuffer config" }
            context=EGL14.eglCreateContext(display,configs[0],EGL14.EGL_NO_CONTEXT,intArrayOf(EGL14.EGL_CONTEXT_CLIENT_VERSION,2,EGL14.EGL_NONE),0)
            check(context!=EGL14.EGL_NO_CONTEXT) { "eglCreateContext failed" }
            surface=EGL14.eglCreatePbufferSurface(display,configs[0],intArrayOf(EGL14.EGL_WIDTH,2,EGL14.EGL_HEIGHT,2,EGL14.EGL_NONE),0)
            check(surface!=EGL14.EGL_NO_SURFACE&&EGL14.eglMakeCurrent(display,surface,surface,context)) { "eglMakeCurrent failed" }
            vendor=GLES20.glGetString(GLES20.GL_VENDOR) ?: "";renderer=GLES20.glGetString(GLES20.GL_RENDERER) ?: "";version=GLES20.glGetString(GLES20.GL_VERSION) ?: ""
            GLES20.glViewport(0,0,2,2);GLES20.glClearColor(0.25f,0.5f,0.75f,1f);GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
            val bytes=ByteBuffer.allocateDirect(16).order(ByteOrder.nativeOrder());GLES20.glReadPixels(0,0,2,2,GLES20.GL_RGBA,GLES20.GL_UNSIGNED_BYTE,bytes)
            check(GLES20.glGetError()==GLES20.GL_NO_ERROR) { "pbuffer readback failed" }
            for(i in 0 until 4)for(c in 0 until 4){val expected=intArrayOf(64,128,191,255)[c];check(kotlin.math.abs((bytes.get(i*4+c).toInt() and 255)-expected)<=2) { "pixel mismatch" }}
            val hardware=HostGpuPolicy.hardwareName(vendor,renderer)
            return Result(hardware,vendor,renderer,version,if(hardware) "real_pbuffer_pixel_readback=yes;host_only;not_guest_passthrough" else "pixel_readback=yes;hardware_renderer_not_verified;enable_refused")
        } catch(error: Throwable) {
            return Result(false,vendor,renderer,version,"${error.javaClass.simpleName}: ${error.message}")
        } finally {
            if(display!=EGL14.EGL_NO_DISPLAY){
                EGL14.eglMakeCurrent(display,EGL14.EGL_NO_SURFACE,EGL14.EGL_NO_SURFACE,EGL14.EGL_NO_CONTEXT)
                if(surface!=EGL14.EGL_NO_SURFACE)EGL14.eglDestroySurface(display,surface)
                if(context!=EGL14.EGL_NO_CONTEXT)EGL14.eglDestroyContext(display,context)
                EGL14.eglTerminate(display)
            }
            EGL14.eglReleaseThread()
        }
    }
}
