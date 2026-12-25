package com.dra2.launcher
import android.app.Activity
import android.net.Uri
import android.os.*
import android.system.Os
import android.view.*
import android.widget.FrameLayout

class GameActivity : Activity(), SurfaceHolder.Callback {
    private var started = false
    private lateinit var pad: PadView
    override fun onCreate(b: Bundle?) {
        super.onCreate(b)
        Os.setenv("PS2_HOME", filesDir.path, true)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        if (Build.VERSION.SDK_INT >= 24 && intent.getBooleanExtra("perf", false)) try { window.setSustainedPerformanceMode(true) } catch (_: Throwable) {}
        window.decorView.systemUiVisibility = View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
        val sv = SurfaceView(this); sv.holder.addCallback(this)
        val root = FrameLayout(this); root.addView(sv); pad = PadView(this); root.addView(pad); setContentView(root)
    }
    override fun surfaceCreated(h: SurfaceHolder) {
        if (started) return; started = true
        val pfd = contentResolver.openFileDescriptor(Uri.parse(intent.getStringExtra("iso")), "r") ?: return
        Native.nativeStart(h.surface, pfd.detachFd())
    }
    private fun keyBit(k: Int): Int = when (k) {
        KeyEvent.KEYCODE_BUTTON_A -> 0x4000; KeyEvent.KEYCODE_BUTTON_B -> 0x2000; KeyEvent.KEYCODE_BUTTON_X -> 0x8000; KeyEvent.KEYCODE_BUTTON_Y -> 0x1000
        KeyEvent.KEYCODE_BUTTON_L1 -> 0x400; KeyEvent.KEYCODE_BUTTON_R1 -> 0x800; KeyEvent.KEYCODE_BUTTON_L2 -> 0x100; KeyEvent.KEYCODE_BUTTON_R2 -> 0x200
        KeyEvent.KEYCODE_BUTTON_START -> 0x8; KeyEvent.KEYCODE_BUTTON_SELECT -> 0x1
        KeyEvent.KEYCODE_DPAD_UP -> 0x10; KeyEvent.KEYCODE_DPAD_RIGHT -> 0x20; KeyEvent.KEYCODE_DPAD_DOWN -> 0x40; KeyEvent.KEYCODE_DPAD_LEFT -> 0x80
        else -> 0 }
    override fun dispatchKeyEvent(e: KeyEvent): Boolean {
        val b = keyBit(e.keyCode)
        if (b != 0) { pad.keyMask = if (e.action == KeyEvent.ACTION_DOWN) pad.keyMask or b else pad.keyMask and b.inv(); pad.push(); pad.invalidate(); return true }
        return super.dispatchKeyEvent(e)
    }
    override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, hh: Int) {}
    override fun surfaceDestroyed(h: SurfaceHolder) {}
    override fun onDestroy() { Native.nativeStop(); super.onDestroy(); if (isFinishing) Process.killProcess(Process.myPid()) }
}
