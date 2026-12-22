package com.dra2.nativeport

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Color
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.os.ParcelFileDescriptor
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.widget.Button
import android.widget.CheckBox
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

class MainActivity : AppCompatActivity() {

    private lateinit var glView: GLSurfaceView
    private lateinit var statusView: TextView
    private var isoPfd: ParcelFileDescriptor? = null

    private val prefs by lazy { getSharedPreferences("dra2_settings", Context.MODE_PRIVATE) }

    // Graphics & performance settings
    private var resScale = 1.0f          // 0.50 / 0.75 / 1.00
    private var targetFps = 60           // 30 / 45 / 60 / 0 (unlimited)
    private var nearestFilter = false    // Nearest (fast) vs Linear (smooth)
    private var rimLight = true
    private var preferredLod = 0         // 0=High, 1=Med, 2=Low
    private var autoRotate = true

    // Controller settings
    private var showPad = true
    private var padScale = 1.0f
    private var padOpacity = 0.55f
    private var editLayout = false

    // Last real surface dimensions for scaled resolution
    private var fullWidth = 0
    private var fullHeight = 0

    // Performance test state
    private var perfTestRunning = false
    private var lastMeasuredAvgFps = 0f
    private var lastMeasuredElapsed = 0f

    private val pickIso = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) return@registerForActivityResult
        try {
            isoPfd?.close()
            val pfd = contentResolver.openFileDescriptor(uri, "r")
            if (pfd != null) {
                isoPfd = pfd
                val dupFd = pfd.fd
                glView.queueEvent {
                    val msg = Dra2Native.onOpenIsoFd(dupFd)
                    runOnUiThread { statusView.text = msg }
                }
            }
        } catch (e: Exception) {
            statusView.text = "Gagal buka ISO: " + (e.message ?: "error")
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        loadPrefs()

        val root = FrameLayout(this)
        root.setBackgroundColor(Color.parseColor("#0E1116"))

        glView = GLSurfaceView(this).apply {
            setEGLContextClientVersion(3)
            preserveEGLContextOnPause = true
            setRenderer(object : GLSurfaceView.Renderer {
                override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
                    Dra2Native.onSurfaceCreated()
                    restoreSavedButtonPositions()
                    pushAllSettingsToNative()
                    val msg = Dra2Native.getStatusText()
                    runOnUiThread { statusView.text = msg }
                }

                override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
                    if (fullWidth == 0 || fullHeight == 0) {
                        fullWidth = width
                        fullHeight = height
                    }
                    Dra2Native.onSurfaceChanged(width, height)
                }

                override fun onDrawFrame(gl: GL10?) {
                    Dra2Native.onDrawFrame()
                }
            })
            setOnTouchListener { _, event ->
                val action = event.actionMasked
                when (action) {
                    MotionEvent.ACTION_MOVE -> {
                        for (i in 0 until event.pointerCount) {
                            val id = event.getPointerId(i)
                            val x = event.getX(i)
                            val y = event.getY(i)
                            queueEvent { Dra2Native.onTouchEvent(action, id, x, y) }
                        }
                    }
                    else -> {
                        val idx = event.actionIndex
                        val id = event.getPointerId(idx)
                        val x = event.getX(idx)
                        val y = event.getY(idx)
                        queueEvent {
                            Dra2Native.onTouchEvent(action, id, x, y)
                            if (editLayout && action == MotionEvent.ACTION_UP) {
                                saveButtonPositionsFromNative()
                            }
                        }
                    }
                }
                true
            }
        }
        root.addView(glView, FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT,
            FrameLayout.LayoutParams.MATCH_PARENT
        ))

        val topBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(10), dp(6), dp(10), dp(6))
            setBackgroundColor(Color.argb(196, 14, 17, 22))
        }

        val btnOpen = makeTopButton("Pilih ISO", "#2563EB").apply {
            setOnClickListener { pickIso.launch(arrayOf("*/*")) }
        }
        val btnPrev = makeTopButton("Prev", "#1E293B").apply {
            setOnClickListener {
                glView.queueEvent {
                    val msg = Dra2Native.onCycleArchive(-1)
                    runOnUiThread { statusView.text = msg }
                }
            }
        }
        val btnNext = makeTopButton("Next", "#1E293B").apply {
            setOnClickListener {
                glView.queueEvent {
                    val msg = Dra2Native.onCycleArchive(1)
                    runOnUiThread { statusView.text = msg }
                }
            }
        }
        val btnMode = makeTopButton("3D/TEX", "#1E293B").apply {
            setOnClickListener {
                glView.queueEvent {
                    val msg = Dra2Native.onToggleMode()
                    runOnUiThread { statusView.text = msg }
                }
            }
        }
        val btnLod = makeTopButton("LOD", "#1E293B").apply {
            setOnClickListener {
                glView.queueEvent {
                    val msg = Dra2Native.onCycleLod()
                    runOnUiThread { statusView.text = msg }
                }
            }
        }
        val btnSettings = makeTopButton("Pengaturan", "#334155").apply {
            setOnClickListener { openPengaturanDialog() }
        }

        statusView = TextView(this).apply {
            setTextColor(Color.parseColor("#E6EDF3"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f)
            setPadding(dp(8), 0, 0, 0)
            maxLines = 2
            text = "Phase 4.2 · OpenGL ES 3.0 · Pilih file ISO SLUS_210.67"
        }

        listOf(btnOpen, btnPrev, btnNext, btnMode, btnLod, btnSettings).forEach { b ->
            topBar.addView(b, LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, dp(34)
            ).apply { marginEnd = dp(4) })
        }
        topBar.addView(statusView, LinearLayout.LayoutParams(
            0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f
        ))

        root.addView(topBar, FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT,
            FrameLayout.LayoutParams.WRAP_CONTENT,
            Gravity.TOP
        ))

        setContentView(root)
        hideSystemBars()
    }

    private fun loadPrefs() {
        resScale = prefs.getFloat("res_scale", 1.0f)
        targetFps = prefs.getInt("target_fps", 60)
        nearestFilter = prefs.getBoolean("nearest_filter", false)
        rimLight = prefs.getBoolean("rim_light", true)
        preferredLod = prefs.getInt("preferred_lod", 0)
        autoRotate = prefs.getBoolean("auto_rotate", true)
        showPad = prefs.getBoolean("show_pad", true)
        padScale = prefs.getFloat("pad_scale", 1.0f)
        padOpacity = prefs.getFloat("pad_opacity", 0.55f)
        lastMeasuredAvgFps = prefs.getFloat("last_avg_fps", 0f)
        lastMeasuredElapsed = prefs.getFloat("last_elapsed_sec", 0f)
    }

    private fun savePrefs() {
        prefs.edit()
            .putFloat("res_scale", resScale)
            .putInt("target_fps", targetFps)
            .putBoolean("nearest_filter", nearestFilter)
            .putBoolean("rim_light", rimLight)
            .putInt("preferred_lod", preferredLod)
            .putBoolean("auto_rotate", autoRotate)
            .putBoolean("show_pad", showPad)
            .putFloat("pad_scale", padScale)
            .putFloat("pad_opacity", padOpacity)
            .putFloat("last_avg_fps", lastMeasuredAvgFps)
            .putFloat("last_elapsed_sec", lastMeasuredElapsed)
            .apply()
    }

    private fun applyResolutionScale() {
        if (fullWidth > 0 && fullHeight > 0) {
            val w = (fullWidth * resScale).toInt().coerceAtLeast(320)
            val h = (fullHeight * resScale).toInt().coerceAtLeast(180)
            glView.holder.setFixedSize(w, h)
        }
    }

    private fun pushAllSettingsToNative() {
        Dra2Native.onApplySettings(showPad, padScale, padOpacity, autoRotate, editLayout)
        Dra2Native.onApplyGraphicsSettings(resScale, targetFps, nearestFilter, rimLight, preferredLod)
    }

    private fun saveButtonPositionsFromNative() {
        val arr = Dra2Native.onGetButtonLayout()
        val editor = prefs.edit()
        editor.putInt("btn_count", arr.size / 2)
        for (i in 0 until arr.size / 2) {
            editor.putFloat("btn_x_" + i, arr[i * 2])
            editor.putFloat("btn_y_" + i, arr[i * 2 + 1])
        }
        editor.apply()
    }

    private fun restoreSavedButtonPositions() {
        val count = prefs.getInt("btn_count", 0)
        for (i in 0 until count) {
            val x = prefs.getFloat("btn_x_" + i, -1f)
            val y = prefs.getFloat("btn_y_" + i, -1f)
            if (x in 0f..1f && y in 0f..1f) {
                Dra2Native.onSetButtonPos(i, x, y)
            }
        }
    }

    private fun applyPerformanceModePreset() {
        resScale = 0.50f
        targetFps = 30
        nearestFilter = true
        rimLight = false
        preferredLod = 2
        autoRotate = false
        savePrefs()
        applyResolutionScale()
        glView.queueEvent { pushAllSettingsToNative() }
        statusView.text = "Performance Mode aktif (HP Kentang): 50% res · 30 FPS · Nearest · LOD Low"
    }

    private fun applyRecommendedFromPerf(avgFps: Float): String {
        return when {
            avgFps < 28f -> {
                resScale = 0.50f
                targetFps = 30
                nearestFilter = true
                rimLight = false
                preferredLod = 2
                autoRotate = false
                "Ultra Low (avg " + avgFps.toInt() + " FPS): 50% · 30 FPS · Nearest · LOD Low"
            }
            avgFps < 45f -> {
                resScale = 0.75f
                targetFps = 45
                nearestFilter = false
                rimLight = true
                preferredLod = 1
                autoRotate = true
                "Balanced (avg " + avgFps.toInt() + " FPS): 75% · 45 FPS · Linear · LOD Med"
            }
            else -> {
                resScale = 1.0f
                targetFps = 60
                nearestFilter = false
                rimLight = true
                preferredLod = 0
                autoRotate = true
                "High (avg " + avgFps.toInt() + " FPS): 100% · 60 FPS · Linear · LOD High"
            }
        }
    }

    private fun openPengaturanDialog() {
        glView.queueEvent {
            val stats = Dra2Native.onGetPerfStats()
            runOnUiThread {
                if (stats.size >= 5) {
                    perfTestRunning = stats[0] > 0.5f
                    if (stats[1] > 0f) {
                        lastMeasuredElapsed = stats[1]
                        lastMeasuredAvgFps = stats[2]
                    }
                }
                showPengaturanDialogInternal(stats)
            }
        }
    }

    private fun showPengaturanDialogInternal(stats: FloatArray) {
        val scroll = ScrollView(this)
        val container = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(18), dp(12), dp(18), dp(10))
        }
        scroll.addView(container)

        fun sectionTitle(text: String) {
            container.addView(TextView(this).apply {
                this.text = text
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
                setTextColor(Color.parseColor("#60A5FA"))
                setPadding(0, dp(10), 0, dp(4))
            })
        }

        // --- Quick Presets & Performance Test ---
        sectionTitle("Performa & Benchmark (HP Kentang)")

        val btnPerfMode = makeDialogButton("Performance Mode (HP Kentang)", "#0F766E")
        val btnPerfTest = makeDialogButton(
            if (perfTestRunning) "Hentikan Test Performance" else "Test Performance (Main 2-3 Menit)",
            if (perfTestRunning) "#B91C1C" else "#2563EB"
        )
        val btnUsePerf = makeDialogButton("Use Performance Settings", "#4F46E5")

        val perfInfo = TextView(this).apply {
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f)
            setTextColor(Color.parseColor("#CBD5E1"))
            setPadding(0, dp(4), 0, dp(6))
            text = if (lastMeasuredElapsed > 0.5f) {
                val mins = (lastMeasuredElapsed / 60f).toInt()
                val secs = (lastMeasuredElapsed % 60f).toInt()
                "Hasil tes terakhir: " + mins + "m " + secs + "s · Avg " +
                    lastMeasuredAvgFps.toInt() + " FPS · Min " +
                    (if (stats.size >= 4) stats[3].toInt() else 0) + " FPS"
            } else {
                "Belum ada data tes. Tekan Test Performance, main 2-3 menit, lalu kembali dan tekan Use Performance Settings."
            }
        }

        val dialogHolder = arrayOfNulls<AlertDialog>(1)

        btnPerfMode.setOnClickListener {
            applyPerformanceModePreset()
            dialogHolder[0]?.dismiss()
        }

        btnPerfTest.setOnClickListener {
            if (!perfTestRunning) {
                perfTestRunning = true
                glView.queueEvent { Dra2Native.onStartPerfTest() }
                statusView.text = "Test Performance dimulai — silakan main 2-3 menit lalu buka Pengaturan"
            } else {
                perfTestRunning = false
                glView.queueEvent {
                    Dra2Native.onStopPerfTest()
                    val s = Dra2Native.onGetPerfStats()
                    if (s.size >= 3) {
                        lastMeasuredElapsed = s[1]
                        lastMeasuredAvgFps = s[2]
                        savePrefs()
                        runOnUiThread {
                            statusView.text = "Test selesai (" + s[1].toInt() + "s): avg " + s[2].toInt() + " FPS"
                        }
                    }
                }
            }
            dialogHolder[0]?.dismiss()
        }

        btnUsePerf.setOnClickListener {
            if (lastMeasuredAvgFps <= 0.1f) {
                statusView.text = "Jalankan Test Performance dulu (minimal beberapa detik)"
            } else {
                val summary = applyRecommendedFromPerf(lastMeasuredAvgFps)
                savePrefs()
                applyResolutionScale()
                glView.queueEvent {
                    Dra2Native.onStopPerfTest()
                    pushAllSettingsToNative()
                }
                perfTestRunning = false
                statusView.text = "Auto-setting: " + summary
            }
            dialogHolder[0]?.dismiss()
        }

        listOf(btnPerfMode, btnPerfTest, btnUsePerf).forEach { b ->
            container.addView(b, LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, dp(40)
            ).apply { bottomMargin = dp(6) })
        }
        container.addView(perfInfo)

        // --- Graphics / Resolution Settings ---
        sectionTitle("Grafis & Resolusi")

        val resSteps = floatArrayOf(0.50f, 0.75f, 1.0f)
        val resLabel = TextView(this).apply {
            text = "Resolusi Render: " + (resScale * 100).toInt() + "%"
        }
        val resBar = SeekBar(this).apply {
            max = 2
            progress = when {
                resScale <= 0.60f -> 0
                resScale <= 0.85f -> 1
                else -> 2
            }
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(sb: SeekBar?, p: Int, fromUser: Boolean) {
                    resScale = resSteps[p.coerceIn(0, 2)]
                    resLabel.text = "Resolusi Render: " + (resScale * 100).toInt() + "%"
                }
                override fun onStartTrackingTouch(sb: SeekBar?) {}
                override fun onStopTrackingTouch(sb: SeekBar?) {}
            })
        }

        val fpsSteps = intArrayOf(30, 45, 60, 0)
        val fpsLabel = TextView(this).apply {
            text = "Target FPS: " + (if (targetFps == 0) "Unlimited" else (targetFps.toString() + " FPS"))
            setPadding(0, dp(6), 0, 0)
        }
        val fpsBar = SeekBar(this).apply {
            max = 3
            progress = when (targetFps) {
                30 -> 0
                45 -> 1
                60 -> 2
                else -> 3
            }
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(sb: SeekBar?, p: Int, fromUser: Boolean) {
                    targetFps = fpsSteps[p.coerceIn(0, 3)]
                    fpsLabel.text = "Target FPS: " + (if (targetFps == 0) "Unlimited" else (targetFps.toString() + " FPS"))
                }
                override fun onStartTrackingTouch(sb: SeekBar?) {}
                override fun onStopTrackingTouch(sb: SeekBar?) {}
            })
        }

        val cbNearest = CheckBox(this).apply {
            text = "Filter tekstur Nearest (lebih cepat, pixel tajam)"
            isChecked = nearestFilter
        }
        val cbRim = CheckBox(this).apply {
            text = "Rim light 3D (matikan untuk hemat GPU)"
            isChecked = rimLight
        }
        val cbRotate = CheckBox(this).apply {
            text = "Putar otomatis model 3D (turntable)"
            isChecked = autoRotate
        }

        listOf(resLabel, resBar, fpsLabel, fpsBar, cbNearest, cbRim, cbRotate).forEach {
            container.addView(it)
        }

        // --- Controller Settings ---
        sectionTitle("Kontrol Layar Sentuh")

        val cbShow = CheckBox(this).apply {
            text = "Tampilkan virtual controller"
            isChecked = showPad
        }
        val cbEdit = CheckBox(this).apply {
            text = "Mode geser tombol (drag to customize)"
            isChecked = editLayout
        }

        val scaleLabel = TextView(this).apply {
            text = "Ukuran controller: " + (padScale * 100).toInt() + "%"
            setPadding(0, dp(6), 0, 0)
        }
        val scaleBar = SeekBar(this).apply {
            max = 80
            progress = ((padScale - 0.6f) * 100f).toInt().coerceIn(0, 80)
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(sb: SeekBar?, p: Int, fromUser: Boolean) {
                    padScale = 0.6f + p / 100f
                    scaleLabel.text = "Ukuran controller: " + (padScale * 100).toInt() + "%"
                }
                override fun onStartTrackingTouch(sb: SeekBar?) {}
                override fun onStopTrackingTouch(sb: SeekBar?) {}
            })
        }

        val opLabel = TextView(this).apply {
            text = "Opasitas controller: " + (padOpacity * 100).toInt() + "%"
            setPadding(0, dp(6), 0, 0)
        }
        val opBar = SeekBar(this).apply {
            max = 80
            progress = ((padOpacity - 0.2f) * 100f).toInt().coerceIn(0, 80)
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(sb: SeekBar?, p: Int, fromUser: Boolean) {
                    padOpacity = 0.2f + p / 100f
                    opLabel.text = "Opasitas controller: " + (padOpacity * 100).toInt() + "%"
                }
                override fun onStartTrackingTouch(sb: SeekBar?) {}
                override fun onStopTrackingTouch(sb: SeekBar?) {}
            })
        }

        listOf(cbShow, cbEdit, scaleLabel, scaleBar, opLabel, opBar).forEach {
            container.addView(it)
        }

        val dlg = AlertDialog.Builder(this)
            .setTitle("Pengaturan")
            .setView(scroll)
            .setPositiveButton("Simpan") { _, _ ->
                nearestFilter = cbNearest.isChecked
                rimLight = cbRim.isChecked
                autoRotate = cbRotate.isChecked
                showPad = cbShow.isChecked
                editLayout = cbEdit.isChecked
                savePrefs()
                applyResolutionScale()
                glView.queueEvent {
                    pushAllSettingsToNative()
                    runOnUiThread {
                        statusView.text = if (editLayout) {
                            "Mode edit aktif: geser tombol di layar"
                        } else {
                            "Pengaturan tersimpan (" + (resScale * 100).toInt() + "% · " +
                                (if (targetFps == 0) "Max FPS" else (targetFps.toString() + " FPS")) + ")"
                        }
                    }
                }
            }
            .setNeutralButton("Reset Layout") { _, _ ->
                padScale = 1.0f
                padOpacity = 0.55f
                editLayout = false
                prefs.edit().remove("btn_count").apply()
                savePrefs()
                glView.queueEvent {
                    Dra2Native.onResetController()
                    pushAllSettingsToNative()
                }
                statusView.text = "Layout controller di-reset"
            }
            .setNegativeButton("Batal", null)
            .create()

        dialogHolder[0] = dlg
        dlg.show()
    }

    private fun makeTopButton(label: String, colorHex: String): Button = Button(this).apply {
        text = label
        isAllCaps = false
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f)
        setTextColor(Color.parseColor("#E6EDF3"))
        setBackgroundColor(Color.parseColor(colorHex))
        setPadding(dp(8), dp(4), dp(8), dp(4))
        minHeight = 0
        minimumHeight = 0
        minWidth = 0
        minimumWidth = 0
    }

    private fun makeDialogButton(label: String, colorHex: String): Button = Button(this).apply {
        text = label
        isAllCaps = false
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
        setTextColor(Color.parseColor("#F8FAFC"))
        setBackgroundColor(Color.parseColor(colorHex))
    }

    private fun dp(value: Int): Int = TypedValue.applyDimension(
        TypedValue.COMPLEX_UNIT_DIP,
        value.toFloat(),
        resources.displayMetrics
    ).toInt()

    @Suppress("DEPRECATION")
    private fun hideSystemBars() {
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.R) {
            window.insetsController?.let { controller ->
                controller.hide(WindowInsets.Type.statusBars() or WindowInsets.Type.navigationBars())
                controller.systemBarsBehavior =
                    WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
        } else {
            window.decorView.systemUiVisibility = (
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    or View.SYSTEM_UI_FLAG_FULLSCREEN
                    or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    or View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                )
        }
    }

    override fun onResume() {
        super.onResume()
        glView.onResume()
        hideSystemBars()
    }

    override fun onPause() {
        glView.onPause()
        super.onPause()
    }

    override fun onDestroy() {
        isoPfd?.close()
        isoPfd = null
        super.onDestroy()
    }
}
