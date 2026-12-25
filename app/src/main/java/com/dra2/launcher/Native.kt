package com.dra2.launcher
import android.view.Surface
object Native {
    init { System.loadLibrary("ps2core") }
    external fun nativeBench(): Long
    external fun nativeStart(surface: Surface, isoFd: Int)
    external fun nativeStop()
    external fun nativeButtons(mask: Int)
    external fun nativeStick(lx: Int, ly: Int)
}
