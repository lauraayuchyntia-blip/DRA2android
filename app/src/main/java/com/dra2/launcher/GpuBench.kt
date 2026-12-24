package com.dra2.launcher
import android.opengl.*
/** Offscreen fill-rate test. Returns Mpix/s (blended full-screen quads, 1024x1024). */
object GpuBench {
    fun run(): Double {
        val dpy = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY); val v = IntArray(2); EGL14.eglInitialize(dpy, v, 0, v, 1)
        val cfg = arrayOfNulls<EGLConfig>(1); val n = IntArray(1)
        EGL14.eglChooseConfig(dpy, intArrayOf(EGL14.EGL_RENDERABLE_TYPE, 0x40, EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT, EGL14.EGL_NONE), 0, cfg, 0, 1, n, 0)
        if (n[0] == 0) return 0.0
        val sf = EGL14.eglCreatePbufferSurface(dpy, cfg[0], intArrayOf(EGL14.EGL_WIDTH, 1024, EGL14.EGL_HEIGHT, 1024, EGL14.EGL_NONE), 0)
        val cx = EGL14.eglCreateContext(dpy, cfg[0], EGL14.EGL_NO_CONTEXT, intArrayOf(0x3098, 3, EGL14.EGL_NONE), 0)
        EGL14.eglMakeCurrent(dpy, sf, sf, cx)
        fun sh(t: Int, s: String): Int { val i = GLES30.glCreateShader(t); GLES30.glShaderSource(i, s); GLES30.glCompileShader(i); return i }
        val p = GLES30.glCreateProgram()
        GLES30.glAttachShader(p, sh(GLES30.GL_VERTEX_SHADER, "#version 300 es\nconst vec2 q[4]=vec2[4](vec2(-1,-1),vec2(1,-1),vec2(-1,1),vec2(1,1));out vec2 uv;void main(){uv=q[gl_VertexID]*.5+.5;gl_Position=vec4(q[gl_VertexID],0,1);}"))
        GLES30.glAttachShader(p, sh(GLES30.GL_FRAGMENT_SHADER, "#version 300 es\nprecision mediump float;in vec2 uv;out vec4 o;void main(){o=vec4(uv,uv.x*uv.y,.1);}"))
        GLES30.glLinkProgram(p); GLES30.glUseProgram(p)
        GLES30.glViewport(0, 0, 1024, 1024); GLES30.glEnable(GLES30.GL_BLEND); GLES30.glBlendFunc(GLES30.GL_SRC_ALPHA, GLES30.GL_ONE_MINUS_SRC_ALPHA)
        repeat(10) { GLES30.glDrawArrays(GLES30.GL_TRIANGLE_STRIP, 0, 4) }; GLES30.glFinish()
        val t0 = System.nanoTime(); val N = 120
        repeat(N) { GLES30.glDrawArrays(GLES30.GL_TRIANGLE_STRIP, 0, 4) }; GLES30.glFinish()
        val dt = (System.nanoTime() - t0) / 1e9
        EGL14.eglMakeCurrent(dpy, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT)
        EGL14.eglDestroySurface(dpy, sf); EGL14.eglDestroyContext(dpy, cx)
        return N * 1024.0 * 1024.0 / dt / 1e6
    }
}
