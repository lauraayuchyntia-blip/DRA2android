package com.dra2.nativeport

object Dra2Native {
    init {
        System.loadLibrary("dra2_native")
    }

    external fun onSurfaceCreated()
    external fun onSurfaceChanged(width: Int, height: Int)
    external fun onDrawFrame()
    external fun onTouchEvent(actionMasked: Int, pointerId: Int, x: Float, y: Float)
    external fun onOpenIsoFd(fd: Int): String
    external fun onCycleArchive(delta: Int): String
    external fun onToggleMode(): String
    external fun onCycleLod(): String
    external fun onPlayNextSfx(): String
    external fun getStatusText(): String
    external fun getDiagnosticsReport(): String

    external fun onApplySettings(
        showPad: Boolean,
        padScale: Float,
        padOpacity: Float,
        autoRotate: Boolean,
        editLayout: Boolean
    )
    external fun onApplyGraphicsSettings(
        resScale: Float,
        targetFps: Int,
        nearestFilter: Boolean,
        rimLight: Boolean,
        preferredLod: Int
    )
    external fun onStartPerfTest()
    external fun onStopPerfTest()
    external fun onGetPerfStats(): FloatArray

    external fun onResetController()
    external fun onGetButtonLayout(): FloatArray
    external fun onSetButtonPos(index: Int, cx: Float, cy: Float)
}
