package com.dra2.launcher
import android.app.*
import android.content.*
import android.net.Uri
import android.os.*
import android.system.Os
import android.view.Gravity
import android.widget.*
import java.io.File

class MainActivity : Activity() {
    private lateinit var status: TextView
    private lateinit var perfSwitch: Switch
    private lateinit var isoLabel: TextView
    private val prefs by lazy { getSharedPreferences("dra2", MODE_PRIVATE) }
    private var cfgRes = 1.0f; private var cfgSkip = 0

    override fun onCreate(b: Bundle?) {
        super.onCreate(b)
        Os.setenv("PS2_HOME", filesDir.path, true)
        val l = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 64, 48, 48); setBackgroundColor(0xFF10131A.toInt()) }
        fun tv(t: String, sz: Float, c: Int = 0xFFE8ECF4.toInt()) = TextView(this).apply { text = t; textSize = sz; setTextColor(c) }
        fun btn(t: String, f: () -> Unit) = Button(this).apply { text = t; setOnClickListener { f() } }
        l.addView(tv("Digimon Rumble Arena 2", 24f)); l.addView(tv("Launcher native (static recompilation + Rust)", 13f, 0xFF8892A6.toInt()))
        isoLabel = tv(prefs.getString("isoName", "Belum ada ISO dipilih") ?: "", 14f).apply { setPadding(0, 40, 0, 8) }
        l.addView(isoLabel)
        l.addView(btn("Pilih file .iso") { startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT).apply { addCategory(Intent.CATEGORY_OPENABLE); type = "*/*"; addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION) }, 1) })
        perfSwitch = Switch(this).apply { text = "Use Performance Mode (res 50%, frameskip, sustained perf)"; setTextColor(0xFFE8ECF4.toInt()); isChecked = prefs.getBoolean("perf", false); setPadding(0, 32, 0, 16)
            setOnCheckedChangeListener { _, c -> prefs.edit().putBoolean("perf", c).apply(); status.text = if (c) "Performance Mode: ON" else "Performance Mode: OFF" } }
        l.addView(perfSwitch)
        l.addView(btn("Test Performance") { runBench() })
        l.addView(btn("Mulai Game") { start() })
        l.addView(btn("Lihat log terakhir") { showLog() })
        l.addView(btn("Simpan log ke file") { saveLog() })
        status = tv(prefs.getString("bench", "") ?: "", 13f, 0xFFA8E6B0.toInt()).apply { setPadding(0, 32, 0, 0) }
        l.addView(ScrollView(this).apply { addView(status) })
        setContentView(l)
    }

    override fun onActivityResult(rq: Int, rs: Int, d: Intent?) {
        val u = d?.data ?: return
        if (rq == 2 && rs == RESULT_OK) {
            try {
                val f = File(filesDir, "ps2.log")
                contentResolver.openOutputStream(u, "wt")?.use { o -> if (f.exists()) f.inputStream().use { it.copyTo(o) } }
                status.text = "Log disimpan (${f.length() / 1024} KB): ${u.lastPathSegment}"
            } catch (e: Exception) { status.text = "Gagal simpan log: ${e.message}" }
            return
        }
        if (rq == 1 && rs == RESULT_OK) {
            try { contentResolver.takePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION) } catch (_: Exception) {}
            val name = u.lastPathSegment ?: u.toString()
            prefs.edit().putString("iso", u.toString()).putString("isoName", name).apply(); isoLabel.text = name
        }
    }

    private fun runBench() {
        status.text = "Menjalankan test (CPU, RAM, GPU)…"
        Thread {
            val r = Native.nativeBench(); val cpu = (r ushr 32) / 100.0; val mem = (r and 0xffffffffL).toDouble()
            val gpu = try { GpuBench.run() } catch (e: Throwable) { 0.0 }
            val am = getSystemService(ACTIVITY_SERVICE) as ActivityManager; val mi = ActivityManager.MemoryInfo(); am.getMemoryInfo(mi)
            val ramMb = mi.totalMem / 1048576; val freeMb = mi.availMem / 1048576
            var res = 1.0f; var skip = 0; var perf = false
            if (cpu < 60 || (gpu in 1.0..400.0) || ramMb < 3000) { res = 0.5f; skip = 1; perf = true }
            else if (cpu < 120 || (gpu in 1.0..900.0)) { res = 0.75f }
            cfgRes = res; cfgSkip = skip
            val txt = "CPU: %.0f pts\nRAM bandwidth: %.0f MB/s\nGPU fill: %.0f Mpix/s\nRAM: %d MB total, %d MB bebas\n\nRekomendasi: resolusi %d%%, frameskip %d, performance mode %s".format(cpu, mem, gpu, ramMb, freeMb, (res * 100).toInt(), skip, if (perf) "ON" else "OFF")
            prefs.edit().putString("bench", txt).putFloat("res", res).putInt("skip", skip).putBoolean("perf", perf).apply()
            runOnUiThread { status.text = txt; perfSwitch.isChecked = perf }
        }.start()
    }

    private fun start() {
        val iso = prefs.getString("iso", null) ?: run { status.text = "Pilih ISO dulu."; return }
        val perf = perfSwitch.isChecked
        File(filesDir, "config.txt").writeText("res_scale=${prefs.getFloat("res", 1.0f)}\nframeskip=${prefs.getInt("skip", 0)}\nperf_mode=${if (perf) 1 else 0}\ntarget_fps=60\n")
        startActivity(Intent(this, GameActivity::class.java).putExtra("iso", iso).putExtra("perf", perf))
    }

    private fun saveLog() {
        val f = File(filesDir, "ps2.log")
        if (!f.exists() || f.length() == 0L) { status.text = "Belum ada log. Jalankan game dulu."; return }
        val ts = java.text.SimpleDateFormat("yyyyMMdd-HHmmss", java.util.Locale.US).format(java.util.Date())
        startActivityForResult(Intent(Intent.ACTION_CREATE_DOCUMENT).apply { addCategory(Intent.CATEGORY_OPENABLE); type = "text/plain"; putExtra(Intent.EXTRA_TITLE, "ps2-$ts.log") }, 2)
    }

    private fun showLog() {
        val f = File(filesDir, "ps2.log"); val t = if (f.exists()) f.readLines().takeLast(120).joinToString("\n") else "(belum ada log)"
        AlertDialog.Builder(this).setTitle("ps2.log").setMessage(t).setPositiveButton("OK", null).show()
    }
}
