package keal.vm

import android.content.Context
import android.opengl.GLES20
import android.opengl.GLSurfaceView
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

/** Only displays authenticated guest pixels. It does NOT render guest GLES commands. */
class GuestGlesView(context: Context,private val controller: RunController,private val failure: (String)->Unit): GLSurfaceView(context) {
    @Volatile private var submittedSequence=0L
    @Volatile private var submittedGeneration=0L
    private val pendingMetadata=LongArray(4) // accessed by UI frame callback only
    fun requestGuestRender(){
        if(controller.copyGraphicsFrameDirect(null,pendingMetadata,submittedSequence,submittedGeneration)>0)requestRender()
    }
    private val painter=Painter()
    init { setEGLContextClientVersion(2);setEGLConfigChooser(8,8,8,8,0,0);setRenderer(painter);renderMode=RENDERMODE_WHEN_DIRTY }
    private inner class Painter: Renderer {
        var program=0;var texture=0;var position=-1;var uv=-1;var sampler=-1
        var screenWidth=0;var screenHeight=0;var textureWidth=0;var textureHeight=0;var maxTexture=0
        var upload: ByteBuffer?=null
        val metadata=LongArray(4);var sequence=0L;var generation=0L;var proved=false;var failed=false
        val vertices: FloatBuffer=ByteBuffer.allocateDirect(16*4).order(ByteOrder.nativeOrder()).asFloatBuffer().apply { put(floatArrayOf(-1f,-1f,0f,1f, 1f,-1f,1f,1f, -1f,1f,0f,0f, 1f,1f,1f,0f));position(0) }
        fun shader(type: Int,source: String): Int {
            val id=GLES20.glCreateShader(type);check(id!=0)
            try { GLES20.glShaderSource(id,source);GLES20.glCompileShader(id);val ok=IntArray(1);GLES20.glGetShaderiv(id,GLES20.GL_COMPILE_STATUS,ok,0);check(ok[0]!=0) { GLES20.glGetShaderInfoLog(id) };return id }
            catch(error: Throwable){GLES20.glDeleteShader(id);throw error}
        }
        override fun onSurfaceCreated(gl: GL10?,config: EGLConfig?) {
            // IDs from a lost context must never be deleted in the new context.
            program=0;texture=0;textureWidth=0;textureHeight=0;sequence=0;submittedSequence=0;submittedGeneration=0;proved=false;failed=false
            try {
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
                controller.graphicsEvent("HOST_GLES_CONTEXT_READY vendor=$vendor renderer=$renderer guest_GPU_passthrough=no CPU_shared_frame_transport=yes")
            } catch(error: Throwable){fail(error)}
        }
        fun fail(error: Throwable){if(failed)return;failed=true;val text="系统 OpenGLES 显示失败：${error.message}";controller.graphicsEvent("HOST_GLES_FAILURE ${error.javaClass.simpleName} ${error.message} no_guest_passthrough_claim=yes");post { failure(text) }}
        override fun onSurfaceChanged(gl: GL10?,width: Int,height: Int){screenWidth=width;screenHeight=height}
        override fun onDrawFrame(gl: GL10?) {
            GLES20.glViewport(0,0,screenWidth,screenHeight);GLES20.glClearColor(0f,0f,0f,1f);GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
            if(failed||program==0||screenWidth<=0||screenHeight<=0)return
            try {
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
                if(!changed&&textureWidth==0)return
                if(!changed)size=textureWidth*textureHeight*4
                val width=metadata[1].toInt();val height=metadata[2].toInt()
                check(width in 1..maxTexture&&height in 1..maxTexture&&width.toLong()*height*4==size.toLong()) { "invalid texture bounds" }
                GLES20.glUseProgram(program);GLES20.glActiveTexture(GLES20.GL_TEXTURE0);GLES20.glBindTexture(GLES20.GL_TEXTURE_2D,texture)
                if(changed){
                    val buffer=upload ?: error("upload buffer absent");buffer.position(0);buffer.limit(size);GLES20.glPixelStorei(GLES20.GL_UNPACK_ALIGNMENT,1)
                    if(textureWidth!=width||textureHeight!=height){GLES20.glTexImage2D(GLES20.GL_TEXTURE_2D,0,GLES20.GL_RGBA,width,height,0,GLES20.GL_RGBA,GLES20.GL_UNSIGNED_BYTE,buffer);textureWidth=width;textureHeight=height}
                    else GLES20.glTexSubImage2D(GLES20.GL_TEXTURE_2D,0,0,0,width,height,GLES20.GL_RGBA,GLES20.GL_UNSIGNED_BYTE,buffer)
                    sequence=metadata[0];generation=metadata[3]
                }
                val scale=minOf(screenWidth.toFloat()/width,screenHeight.toFloat()/height);val w=(width*scale).toInt().coerceAtLeast(1);val h=(height*scale).toInt().coerceAtLeast(1)
                GLES20.glViewport((screenWidth-w)/2,(screenHeight-h)/2,w,h);GLES20.glUniform1i(sampler,0)
                vertices.position(0);GLES20.glVertexAttribPointer(position,2,GLES20.GL_FLOAT,false,16,vertices);vertices.position(2);GLES20.glVertexAttribPointer(uv,2,GLES20.GL_FLOAT,false,16,vertices)
                GLES20.glEnableVertexAttribArray(position);GLES20.glEnableVertexAttribArray(uv);GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP,0,4)
                check(GLES20.glGetError()==GLES20.GL_NO_ERROR) { "texture upload/draw GL error" };submittedGeneration=generation;submittedSequence=sequence
                // This proves draw submission, not compositor scanout/desktop.
                if(!proved){proved=true;val text="真实客体帧已提交宿主系统 OpenGLES；CPU 上传，非客体 GPU 直通";GraphicsSettings.lastFrameProof=text;controller.graphicsEvent("HOST_GLES_GUEST_FRAME_DRAW_SUBMITTED sequence=$sequence width=$width height=$height hardware_context=yes CPU_texture_upload=yes JNI_direct_buffer=yes ByteArray_staging=no host_scanout_verified=no desktop_verified=no guest_GPU_passthrough=no")}
            } catch(error: Throwable){fail(error)}
        }
    }
}
