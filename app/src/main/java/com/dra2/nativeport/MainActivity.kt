package com.dra2.nativeport

import android.content.Context
import android.content.pm.ActivityInfo
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RadialGradient
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.os.ParcelFileDescriptor
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

class MainActivity : AppCompatActivity() {

    private lateinit var root: FrameLayout
    private lateinit var glView: GLSurfaceView
    private lateinit var ps2Pad: Ps2ControllerView
    private lateinit var menuContainer: FrameLayout
    private lateinit var gameHudContainer: FrameLayout
    private lateinit var settingsOverlay: FrameLayout

    private lateinit var isoBadge: TextView
    private lateinit var isoTitle: TextView
    private lateinit var isoDetail: TextView
    private lateinit var btnRun: TextView
    private lateinit var statusView: TextView

    private var activeIsoPfd: ParcelFileDescriptor? = null
    private var isoLoaded = false
    private var inGameMode = false

    private val prefs by lazy { getSharedPreferences("dra2_settings", Context.MODE_PRIVATE) }

    // Settings state
    private var resScale = 1.0f
    private var targetFps = 60
    private var nearestFilter = false
    private var rimLight = true
    private var preferredLod = 0
    private var autoRotate = true
    private var showPad = true
    private var padScale = 1.0f
    private var padOpacity = 0.78f
    private var editLayout = false

    // Perf profiling state
    private var perfTestRunning = false
    private var lastAvgFps = 0f
    private var lastElapsedSec = 0f
    private var fullWidth = 0
    private var fullHeight = 0

    private val pickIso = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri == null) return@registerForActivityResult
        try {
            activeIsoPfd?.close()
            val pfd = contentResolver.openFileDescriptor(uri, "r") ?: return@registerForActivityResult
            activeIsoPfd = pfd
            val fd = pfd.fd
            glView.queueEvent {
                val msg = Dra2Native.onOpenIsoFd(fd)
                runOnUiThread {
                    isoLoaded = msg.contains("SLUS_210.67 OK") || msg.contains("tex=")
                    updateMenuIsoCard(msg)
                    statusView.text = msg
                }
            }
        } catch (e: Exception) {
            updateMenuIsoCard("Gagal buka ISO: ${e.message}")
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        loadPrefs()

        root = FrameLayout(this).apply {
            setBackgroundColor(Color.parseColor("#0B0F14"))
        }

        // 1. OpenGL ES 3.0 viewport (always kept ready behind the portrait launcher)
        glView = GLSurfaceView(this).apply {
            setEGLContextClientVersion(3)
            setRenderer(object : GLSurfaceView.Renderer {
                override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
                    Dra2Native.onSurfaceCreated()
                    restoreSavedButtonPositions()
                    pushAllSettingsToNative()
                }
                override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
                    if (fullWidth == 0 || fullHeight == 0) {
                        fullWidth = maxOf(width, height)
                        fullHeight = minOf(width, height)
                    }
                    Dra2Native.onSurfaceChanged(width, height)
                }
                override fun onDrawFrame(gl: GL10?) {
                    Dra2Native.onDrawFrame()
                }
            })
            renderMode = GLSurfaceView.RENDERMODE_CONTINUOUSLY
            setOnTouchListener { _, ev ->
                if (!inGameMode) return@setOnTouchListener false
                val idx = ev.actionIndex
                val pid = ev.getPointerId(idx)
                val x = ev.getX(idx)
                val y = ev.getY(idx)
                queueEvent { Dra2Native.onTouchEvent(ev.actionMasked, pid, x, y) }
                true
            }
        }
        root.addView(glView, FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.MATCH_PARENT
        ))

        // 2. Game mode HUD + custom vector DualShock 2 controller
        gameHudContainer = buildGameHud()
        gameHudContainer.visibility = View.GONE
        root.addView(gameHudContainer, FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.MATCH_PARENT
        ))

        // 3. Portrait custom console launcher menu
        menuContainer = buildPortraitLauncher()
        root.addView(menuContainer, FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.MATCH_PARENT
        ))

        // 4. Custom Pengaturan overlay (replaces plain Android AlertDialog)
        settingsOverlay = FrameLayout(this).apply {
            visibility = View.GONE
            setBackgroundColor(Color.argb(215, 6, 9, 14))
            setOnClickListener { /* swallow clicks */ }
        }
        root.addView(settingsOverlay, FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.MATCH_PARENT
        ))

        setContentView(root)
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
        hideSystemBars()
    }

    private fun buildPortraitLauncher(): FrameLayout {
        val wrap = FrameLayout(this)
        wrap.addView(LauncherBackdropView(this), FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.MATCH_PARENT
        ))

        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            setPadding(dp(24), dp(42), dp(24), dp(28))
        }

        // Custom drawn crest emblem
        col.addView(CrestView(this), LinearLayout.LayoutParams(dp(92), dp(92)).apply {
            bottomMargin = dp(16)
        })

        // App Title & Technical Subtitle
        col.addView(TextView(this).apply {
            text = "DRA2 NATIVE"
            setTextColor(Color.parseColor("#F8FAFC"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 28f)
            typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
            letterSpacing = 0.08f
            gravity = Gravity.CENTER
        })
        col.addView(TextView(this).apply {
            text = "DIGIMON RUMBLE ARENA 2  ·  SLUS_210.67"
            setTextColor(Color.parseColor("#94A3B8"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f)
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
            letterSpacing = 0.06f
            gravity = Gravity.CENTER
            setPadding(0, dp(4), 0, dp(28))
        })

        // ISO Disc Status Card
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(18), dp(16), dp(18), dp(16))
            background = roundRect(
                Color.parseColor("#111827"),
                Color.parseColor("#243041"),
                dp(14), dp(1)
            )
        }
        val topRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        topRow.addView(TextView(this).apply {
            text = "DISC IMAGE"
            setTextColor(Color.parseColor("#64748B"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f)
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
            letterSpacing = 0.1f
        }, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))

        isoBadge = TextView(this).apply {
            text = "NO ISO"
            setTextColor(Color.parseColor("#F59E0B"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f)
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
            setPadding(dp(9), dp(3), dp(9), dp(3))
            background = roundRect(Color.parseColor("#2A1D0A"), Color.parseColor("#F59E0B"), dp(99), dp(1))
        }
        topRow.addView(isoBadge)
        card.addView(topRow)

        isoTitle = TextView(this).apply {
            text = "Belum ada file ISO"
            setTextColor(Color.parseColor("#F1F5F9"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 17f)
            typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
            setPadding(0, dp(10), 0, dp(3))
        }
        card.addView(isoTitle)

        isoDetail = TextView(this).apply {
            text = "Pilih file .iso Digimon Rumble Arena 2 (USA, NTSC v1.02) untuk mulai."
            setTextColor(Color.parseColor("#94A3B8"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
            setLineSpacing(dp(2).toFloat(), 1f)
        }
        card.addView(isoDetail)

        col.addView(card, LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT
        ).apply { bottomMargin = dp(24) })

        // Primary Actions: LOAD ISO -> RUN -> PENGATURAN
        val btnLoadIso = makeConsoleButton("LOAD ISO", "#1E293B", "#38BDF8", "#F8FAFC") {
            pickIso.launch(arrayOf("*/*"))
        }
        col.addView(btnLoadIso, LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, dp(54)
        ).apply { bottomMargin = dp(12) })

        btnRun = makeConsoleButton("RUN", "#1F2937", "#334155", "#64748B") {
            if (!isoLoaded) {
                updateMenuIsoCard("Silakan pilih file ISO terlebih dahulu sebelum menekan RUN.")
                return@makeConsoleButton
            }
            enterGameMode()
        }
        col.addView(btnRun, LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, dp(58)
        ).apply { bottomMargin = dp(12) })

        val btnSettings = makeConsoleButton("PENGATURAN", "#111827", "#334155", "#CBD5E1") {
            openSettingsOverlay()
        }
        col.addView(btnSettings, LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, dp(50)
        ))

        // Spacer + build info footer
        col.addView(View(this), LinearLayout.LayoutParams(1, 0, 1f))
        col.addView(TextView(this).apply {
            text = "OpenGL ES 3.0  ·  OpenSL ES  ·  v1.0 Final"
            setTextColor(Color.parseColor("#475569"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f)
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.NORMAL)
            gravity = Gravity.CENTER
        })

        wrap.addView(col, FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.MATCH_PARENT
        ))
        return wrap
    }

    private fun updateMenuIsoCard(msg: String) {
        if (isoLoaded) {
            isoBadge.text = "READY"
            isoBadge.setTextColor(Color.parseColor("#22C55E"))
            isoBadge.background = roundRect(Color.parseColor("#0D2618"), Color.parseColor("#22C55E"), dp(99), dp(1))
            isoTitle.text = "SLUS_210.67 Loaded"
            isoDetail.text = msg
            btnRun.setTextColor(Color.parseColor("#0B0F14"))
            btnRun.background = roundRect(Color.parseColor("#F59E0B"), Color.parseColor("#FBBF24"), dp(12), dp(1))
        } else {
            isoBadge.text = "NO ISO"
            isoBadge.setTextColor(Color.parseColor("#F59E0B"))
            isoBadge.background = roundRect(Color.parseColor("#2A1D0A"), Color.parseColor("#F59E0B"), dp(99), dp(1))
            isoDetail.text = msg
            btnRun.setTextColor(Color.parseColor("#64748B"))
            btnRun.background = roundRect(Color.parseColor("#1F2937"), Color.parseColor("#334155"), dp(12), dp(1))
        }
    }

    private fun enterGameMode() {
        inGameMode = true
        menuContainer.visibility = View.GONE
        gameHudContainer.visibility = View.VISIBLE
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        applyResolutionScale()
        glView.queueEvent { pushAllSettingsToNative() }
        hideSystemBars()
    }

    private fun returnToMenu() {
        inGameMode = false
        editLayout = false
        ps2Pad.editLayout = false
        gameHudContainer.visibility = View.GONE
        menuContainer.visibility = View.VISIBLE
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
        hideSystemBars()
    }

    private fun buildGameHud(): FrameLayout {
        val hud = FrameLayout(this)

        // Custom vector PS2 DualShock 2 virtual controller overlay
        ps2Pad = Ps2ControllerView(this).apply {
            showPad = this@MainActivity.showPad
            padScale = this@MainActivity.padScale
            padOpacity = this@MainActivity.padOpacity
            onButtonLayoutChanged = { btns ->
                val ed = prefs.edit()
                ed.putInt("btn_count", btns.size)
                btns.forEachIndexed { idx, b ->
                    ed.putFloat("btn_x_$idx", b.cx)
                    ed.putFloat("btn_y_$idx", b.cy)
                }
                ed.apply()
            }
            onButtonTouch = { action, pid, x, y ->
                glView.queueEvent { Dra2Native.onTouchEvent(action, pid, x, y) }
            }
        }
        hud.addView(ps2Pad, FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.MATCH_PARENT
        ))

        // Compact floating translucent edge bar
        val bar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(8), dp(6), dp(8), dp(6))
            background = roundRect(Color.argb(175, 11, 15, 22), Color.argb(110, 51, 65, 85), dp(10), dp(1))
        }

        bar.addView(makeHudPill("MENU", "#F59E0B") { returnToMenu() })
        bar.addView(makeHudPill("◀", "#E2E8F0") {
            glView.queueEvent {
                val m = Dra2Native.onCycleArchive(-1)
                runOnUiThread { statusView.text = m }
            }
        })
        bar.addView(makeHudPill("▶", "#E2E8F0") {
            glView.queueEvent {
                val m = Dra2Native.onCycleArchive(1)
                runOnUiThread { statusView.text = m }
            }
        })
        bar.addView(makeHudPill("3D/TEX", "#38BDF8") {
            glView.queueEvent {
                val m = Dra2Native.onToggleMode()
                runOnUiThread { statusView.text = m }
            }
        })
        bar.addView(makeHudPill("LOD", "#E2E8F0") {
            glView.queueEvent {
                val m = Dra2Native.onCycleLod()
                runOnUiThread { statusView.text = m }
            }
        })
        bar.addView(makeHudPill("SFX", "#22C55E") {
            glView.queueEvent {
                val m = Dra2Native.onPlayNextSfx()
                runOnUiThread { statusView.text = m }
            }
        })
        bar.addView(makeHudPill("ATUR", "#E2E8F0") { openSettingsOverlay() })

        statusView = TextView(this).apply {
            text = "SLUS_210.67"
            setTextColor(Color.parseColor("#CBD5E1"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f)
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.NORMAL)
            maxLines = 1
            setPadding(dp(8), 0, dp(4), 0)
        }
        bar.addView(statusView, LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT
        ))

        hud.addView(bar, FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT,
            ViewGroup.LayoutParams.WRAP_CONTENT,
            Gravity.TOP or Gravity.CENTER_HORIZONTAL
        ).apply { topMargin = dp(8) })

        return hud
    }

    private fun openSettingsOverlay() {
        settingsOverlay.removeAllViews()

        val card = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(18), dp(16), dp(18), dp(16))
            background = roundRect(Color.parseColor("#0F172A"), Color.parseColor("#334155"), dp(16), dp(1))
        }

        // Header
        val hdr = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, 0, 0, dp(12))
        }
        hdr.addView(TextView(this).apply {
            text = "PENGATURAN"
            setTextColor(Color.parseColor("#F8FAFC"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 18f)
            typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
            letterSpacing = 0.06f
        }, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        hdr.addView(makeHudPill("TUTUP", "#F59E0B") {
            savePrefs()
            applyResolutionScale()
            ps2Pad.showPad = showPad
            ps2Pad.padScale = padScale
            ps2Pad.padOpacity = padOpacity
            ps2Pad.editLayout = editLayout
            glView.queueEvent { pushAllSettingsToNative() }
            settingsOverlay.visibility = View.GONE
        })
        card.addView(hdr)

        val scroll = ScrollView(this)
        val body = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }

        // Section: Performance
        body.addView(makeSectionLabel("PERFORMA & HP KENTANG"))
        body.addView(makeConsoleButton("PERFORMANCE MODE (HP KENTANG)", "#2A1D0A", "#F59E0B", "#FBBF24") {
            resScale = 0.50f; targetFps = 30; nearestFilter = true; rimLight = false; preferredLod = 2; autoRotate = false
            savePrefs()
            applyResolutionScale()
            glView.queueEvent { pushAllSettingsToNative() }
            statusView.text = "Performance Mode aktif: 50% · 30 FPS · Nearest · LOD Low"
            openSettingsOverlay()
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(44)).apply { bottomMargin = dp(8) })

        val testLabel = if (perfTestRunning) "HENTIKAN TEST PERFORMANCE" else "TEST PERFORMANCE (2-3 MENIT)"
        body.addView(makeConsoleButton(testLabel, "#0C2233", "#38BDF8", "#7DD3FC") {
            if (!perfTestRunning) {
                perfTestRunning = true
                glView.queueEvent { Dra2Native.onStartPerfTest() }
                statusView.text = "Test Performance dimulai — main/preview 2-3 menit"
                settingsOverlay.visibility = View.GONE
            } else {
                perfTestRunning = false
                glView.queueEvent {
                    Dra2Native.onStopPerfTest()
                    val st = Dra2Native.onGetPerfStats()
                    lastElapsedSec = st[1]
                    lastAvgFps = st[2]
                    runOnUiThread {
                        savePrefs()
                        statusView.text = "Hasil test: avg ${lastAvgFps.toInt()} FPS (${lastElapsedSec.toInt()}s)"
                        openSettingsOverlay()
                    }
                }
            }
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(44)).apply { bottomMargin = dp(8) })

        val usePerfLabel = if (lastAvgFps > 0f)
            "USE PERFORMANCE SETTINGS (AVG ${lastAvgFps.toInt()} FPS)"
        else "USE PERFORMANCE SETTINGS"
        body.addView(makeConsoleButton(usePerfLabel, "#0D2618", "#22C55E", "#86EFAC") {
            when {
                lastAvgFps <= 0f -> { resScale = 0.75f; targetFps = 45; nearestFilter = false; rimLight = true; preferredLod = 1 }
                lastAvgFps < 28f -> { resScale = 0.50f; targetFps = 30; nearestFilter = true; rimLight = false; preferredLod = 2; autoRotate = false }
                lastAvgFps < 45f -> { resScale = 0.75f; targetFps = 45; nearestFilter = false; rimLight = true; preferredLod = 1; autoRotate = true }
                else -> { resScale = 1.0f; targetFps = 60; nearestFilter = false; rimLight = true; preferredLod = 0; autoRotate = true }
            }
            savePrefs()
            applyResolutionScale()
            glView.queueEvent { pushAllSettingsToNative() }
            openSettingsOverlay()
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(44)).apply { bottomMargin = dp(14) })

        // Section: Graphics
        body.addView(makeSectionLabel("GRAFIS & RESOLUSI"))
        body.addView(makeSegmentedRow("Resolusi", listOf("50%", "75%", "100%"),
            when { resScale <= 0.55f -> 0; resScale <= 0.80f -> 1; else -> 2 }) { idx ->
            resScale = listOf(0.50f, 0.75f, 1.0f)[idx]
            openSettingsOverlay()
        })
        body.addView(makeSegmentedRow("Target FPS", listOf("30", "45", "60", "MAX"),
            when (targetFps) { 30 -> 0; 45 -> 1; 60 -> 2; else -> 3 }) { idx ->
            targetFps = listOf(30, 45, 60, 0)[idx]
            openSettingsOverlay()
        })
        body.addView(makeToggleRow("Filter Tekstur Nearest (Tajam & Ringan)", nearestFilter) {
            nearestFilter = !nearestFilter; openSettingsOverlay()
        })
        body.addView(makeToggleRow("Rim Light Karakter", rimLight) {
            rimLight = !rimLight; openSettingsOverlay()
        })
        body.addView(makeToggleRow("Auto-Turntable Kamera", autoRotate) {
            autoRotate = !autoRotate; openSettingsOverlay()
        })

        // Section: Controller
        body.addView(makeSectionLabel("CONTROLLER PS2 DUALSHOCK 2"))
        body.addView(makeToggleRow("Tampilkan Controller Virtual", showPad) {
            showPad = !showPad; openSettingsOverlay()
        })
        body.addView(makeToggleRow("Mode Edit Posisi (Drag Tombol)", editLayout) {
            editLayout = !editLayout; openSettingsOverlay()
        })
        body.addView(makeSliderRow("Skala Tombol", ((padScale - 0.6f) * 100f).toInt(), 80, "${(padScale * 100).toInt()}%") { p ->
            padScale = 0.6f + p / 100f
            ps2Pad.padScale = padScale
        })
        body.addView(makeSliderRow("Opacity Tombol", ((padOpacity - 0.2f) * 100f).toInt(), 80, "${(padOpacity * 100).toInt()}%") { p ->
            padOpacity = 0.2f + p / 100f
            ps2Pad.padOpacity = padOpacity
        })
        // Section: Diagnostics
        body.addView(makeSectionLabel("DIAGNOSTIK ENGINE"))
        val diagView = TextView(this).apply {
            text = "Memuat diagnostik..."
            setTextColor(Color.parseColor("#94A3B8"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f)
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.NORMAL)
            setPadding(dp(10), dp(8), dp(10), dp(8))
            background = roundRect(Color.parseColor("#0B0F14"), Color.parseColor("#1F2937"), dp(10), dp(1))
        }
        body.addView(diagView, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { bottomMargin = dp(8) })
        glView.queueEvent {
            val rep = Dra2Native.getDiagnosticsReport()
            runOnUiThread { diagView.text = rep }
        }

        body.addView(makeConsoleButton("RESET POSISI CONTROLLER", "#1E293B", "#475569", "#E2E8F0") {
            ps2Pad.resetPositions()
            glView.queueEvent { Dra2Native.onResetController() }
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(42)).apply { topMargin = dp(8) })

        scroll.addView(body)
        card.addView(scroll, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))

        val lp = FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.MATCH_PARENT
        ).apply {
            setMargins(dp(18), dp(20), dp(18), dp(20))
        }
        settingsOverlay.addView(card, lp)
        settingsOverlay.visibility = View.VISIBLE
    }

    private fun makeSectionLabel(title: String): TextView = TextView(this).apply {
        text = title
        setTextColor(Color.parseColor("#64748B"))
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f)
        typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
        letterSpacing = 0.1f
        setPadding(0, dp(8), 0, dp(6))
    }

    private fun makeSegmentedRow(label: String, options: List<String>, selected: Int, onPick: (Int) -> Unit): View {
        val row = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, dp(4), 0, dp(6))
        }
        row.addView(TextView(this).apply {
            text = label
            setTextColor(Color.parseColor("#E2E8F0"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
        }, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))

        val pills = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        options.forEachIndexed { idx, txt ->
            val active = idx == selected
            val tv = TextView(this).apply {
                text = txt
                setTextColor(if (active) Color.parseColor("#0B0F14") else Color.parseColor("#CBD5E1"))
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f)
                typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
                setPadding(dp(10), dp(6), dp(10), dp(6))
                background = roundRect(
                    if (active) Color.parseColor("#F59E0B") else Color.parseColor("#1E293B"),
                    if (active) Color.parseColor("#FBBF24") else Color.parseColor("#334155"),
                    dp(8), dp(1)
                )
                setOnClickListener { onPick(idx) }
            }
            pills.addView(tv, LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT
            ).apply { marginStart = dp(4) })
        }
        row.addView(pills)
        return row
    }

    private fun makeToggleRow(label: String, checked: Boolean, onToggle: () -> Unit): View {
        val row = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(10), dp(8), dp(10), dp(8))
            background = roundRect(Color.parseColor("#111827"), Color.parseColor("#1F2937"), dp(10), dp(1))
            setOnClickListener { onToggle() }
        }
        row.addView(TextView(this).apply {
            text = label
            setTextColor(Color.parseColor("#E2E8F0"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f)
        }, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        row.addView(TextView(this).apply {
            text = if (checked) "ON" else "OFF"
            setTextColor(if (checked) Color.parseColor("#0B0F14") else Color.parseColor("#94A3B8"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f)
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
            setPadding(dp(10), dp(4), dp(10), dp(4))
            background = roundRect(
                if (checked) Color.parseColor("#22C55E") else Color.parseColor("#1E293B"),
                if (checked) Color.parseColor("#4ADE80") else Color.parseColor("#334155"),
                dp(99), dp(1)
            )
        })
        return FrameLayout(this).apply {
            addView(row, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)
                .apply { bottomMargin = dp(6) })
        }
    }

    private fun makeSliderRow(label: String, progress: Int, maxVal: Int, valueText: String, onSlide: (Int) -> Unit): View {
        val wrap = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(10), dp(8), dp(10), dp(6))
            background = roundRect(Color.parseColor("#111827"), Color.parseColor("#1F2937"), dp(10), dp(1))
        }
        val top = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        top.addView(TextView(this).apply {
            text = label
            setTextColor(Color.parseColor("#E2E8F0"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f)
        }, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        val valView = TextView(this).apply {
            text = valueText
            setTextColor(Color.parseColor("#F59E0B"))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f)
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
        }
        top.addView(valView)
        wrap.addView(top)
        wrap.addView(SeekBar(this).apply {
            max = maxVal
            this.progress = progress.coerceIn(0, maxVal)
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(sb: SeekBar?, p: Int, fromUser: Boolean) {
                    if (fromUser) {
                        val pct = if (label.contains("Skala")) 60 + p else 20 + p
                        valView.text = "$pct%"
                        onSlide(p)
                    }
                }
                override fun onStartTrackingTouch(sb: SeekBar?) {}
                override fun onStopTrackingTouch(sb: SeekBar?) {}
            })
        })
        return FrameLayout(this).apply {
            addView(wrap, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)
                .apply { bottomMargin = dp(6) })
        }
    }

    private fun makeConsoleButton(text: String, fillHex: String, borderHex: String, textHex: String, onClick: () -> Unit): TextView {
        return TextView(this).apply {
            this.text = text
            setTextColor(Color.parseColor(textHex))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
            letterSpacing = 0.08f
            gravity = Gravity.CENTER
            background = roundRect(Color.parseColor(fillHex), Color.parseColor(borderHex), dp(12), dp(1))
            setOnClickListener { onClick() }
        }
    }

    private fun makeHudPill(text: String, textHex: String, onClick: () -> Unit): TextView {
        return TextView(this).apply {
            this.text = text
            setTextColor(Color.parseColor(textHex))
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f)
            typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
            setPadding(dp(9), dp(5), dp(9), dp(5))
            background = roundRect(Color.argb(180, 30, 41, 59), Color.argb(150, 71, 85, 105), dp(8), dp(1))
            setOnClickListener { onClick() }
            layoutParams = LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT
            ).apply { marginEnd = dp(4) }
        }
    }

    private fun roundRect(fill: Int, stroke: Int, radiusPx: Int, strokePx: Int): GradientDrawable {
        return GradientDrawable().apply {
            setColor(fill)
            cornerRadius = radiusPx.toFloat()
            setStroke(strokePx, stroke)
        }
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
        padOpacity = prefs.getFloat("pad_opacity", 0.78f)
        lastAvgFps = prefs.getFloat("last_avg_fps", 0f)
        lastElapsedSec = prefs.getFloat("last_elapsed_sec", 0f)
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
            .putFloat("last_avg_fps", lastAvgFps)
            .putFloat("last_elapsed_sec", lastElapsedSec)
            .apply()
    }

    private fun applyResolutionScale() {
        if (fullWidth > 0 && fullHeight > 0 && inGameMode) {
            val w = (fullWidth * resScale).toInt().coerceAtLeast(320)
            val h = (fullHeight * resScale).toInt().coerceAtLeast(180)
            glView.holder.setFixedSize(w, h)
        }
    }

    private fun pushAllSettingsToNative() {
        // Hide old native GL box overlay because Ps2ControllerView draws the crisp DualShock 2 vector UI
        Dra2Native.onApplySettings(false, padScale, padOpacity, autoRotate, false)
        Dra2Native.onApplyGraphicsSettings(resScale, targetFps, nearestFilter, rimLight, preferredLod)
    }

    private fun restoreSavedButtonPositions() {
        val count = prefs.getInt("btn_count", 0)
        for (i in 0 until count) {
            val x = prefs.getFloat("btn_x_$i", -1f)
            val y = prefs.getFloat("btn_y_$i", -1f)
            if (x in 0f..1f && y in 0f..1f) {
                runOnUiThread { ps2Pad.setButtonPosition(i, x, y) }
            }
        }
    }

    private fun dp(v: Int): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v.toFloat(), resources.displayMetrics).toInt()

    @Suppress("DEPRECATION")
    private fun hideSystemBars() {
        window.decorView.systemUiVisibility = (
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                or View.SYSTEM_UI_FLAG_FULLSCREEN
        )
    }

    override fun onResume() {
        super.onResume()
        glView.onResume()
        hideSystemBars()
    }

    override fun onPause() {
        super.onPause()
        glView.onPause()
    }

    override fun onDestroy() {
        super.onDestroy()
        try { activeIsoPfd?.close() } catch (_: Exception) {}
    }

    /** Custom-drawn dark slate console grid backdrop for the portrait launcher. */
    private class LauncherBackdropView(context: Context) : View(context) {
        private val p = Paint(Paint.ANTI_ALIAS_FLAG)
        override fun onDraw(canvas: Canvas) {
            val w = width.toFloat()
            val h = height.toFloat()
            p.shader = LinearGradient(
                0f, 0f, 0f, h,
                Color.parseColor("#0B0F14"),
                Color.parseColor("#0F172A"),
                Shader.TileMode.CLAMP
            )
            canvas.drawRect(0f, 0f, w, h, p)

            p.shader = RadialGradient(
                w * 0.5f, h * 0.14f, w * 0.72f,
                Color.argb(46, 245, 158, 11),
                Color.TRANSPARENT,
                Shader.TileMode.CLAMP
            )
            canvas.drawRect(0f, 0f, w, h, p)
            p.shader = null

            // Subtle technical grid
            p.color = Color.argb(18, 148, 163, 184)
            p.strokeWidth = 1f
            val step = (w / 10f).coerceAtLeast(36f)
            var x = 0f
            while (x < w) { canvas.drawLine(x, 0f, x, h, p); x += step }
            var y = 0f
            while (y < h) { canvas.drawLine(0f, y, w, y, p); y += step }
        }
    }

    /** Custom vector emblem for DRA2 Native launcher. */
    private class CrestView(context: Context) : View(context) {
        private val p = Paint(Paint.ANTI_ALIAS_FLAG)
        private val path = Path()
        private val rect = RectF()
        override fun onDraw(canvas: Canvas) {
            val w = width.toFloat()
            val h = height.toFloat()
            val cx = w * 0.5f
            val cy = h * 0.5f
            val r = minOf(w, h) * 0.44f

            // Outer hexagon
            path.reset()
            for (i in 0 until 6) {
                val ang = Math.toRadians((i * 60 - 30).toDouble())
                val px = cx + (Math.cos(ang) * r).toFloat()
                val py = cy + (Math.sin(ang) * r).toFloat()
                if (i == 0) path.moveTo(px, py) else path.lineTo(px, py)
            }
            path.close()
            p.style = Paint.Style.FILL
            p.shader = LinearGradient(cx - r, cy - r, cx + r, cy + r,
                Color.parseColor("#1E293B"), Color.parseColor("#0B0F14"), Shader.TileMode.CLAMP)
            canvas.drawPath(path, p)
            p.shader = null
            p.style = Paint.Style.STROKE
            p.strokeWidth = w * 0.032f
            p.color = Color.parseColor("#F59E0B")
            canvas.drawPath(path, p)

            // Inner play triangle / Digicore mark
            val tr = r * 0.42f
            path.reset()
            path.moveTo(cx - tr * 0.55f, cy - tr * 0.78f)
            path.lineTo(cx + tr * 0.90f, cy)
            path.lineTo(cx - tr * 0.55f, cy + tr * 0.78f)
            path.close()
            p.style = Paint.Style.FILL
            p.color = Color.parseColor("#F59E0B")
            canvas.drawPath(path, p)

            rect.set(cx - r * 0.92f, cy - r * 0.92f, cx + r * 0.92f, cy + r * 0.92f)
        }
    }
}
