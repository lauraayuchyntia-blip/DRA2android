package com.dra2.launcher
import android.app.Activity
import android.net.Uri
import android.os.*
import android.system.Os
import android.view.*

class GameActivity : Activity(), SurfaceHolder.Callback {
    private var started = false
    override fun onCreate(b: Bundle?) {
        super.onCreate(b)
        Os.setenv("PS2_HOME", filesDir.path, true)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        if (Build.VERSION.SDK_INT >= 24 && intent.getBooleanExtra("perf", false)) try { window.setSustainedPerformanceMode(true) } catch (_: Throwable) {}
        window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
        val sv = SurfaceView(this); sv.holder.addCallback(this); setContentView(sv)
    }
    override fun surfaceCreated(h: SurfaceHolder) {
        if (started) return; started = true
        val pfd = contentResolver.openFileDescriptor(Uri.parse(intent.getStringExtra("iso")), "r") ?: return
        Native.nativeStart(h.surface, pfd.detachFd())
    }
    override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, hh: Int) {}
    override fun surfaceDestroyed(h: SurfaceHolder) {}
    override fun onDestroy() { Native.nativeStop(); super.onDestroy(); if (isFinishing) Process.killProcess(Process.myPid()) }
}
