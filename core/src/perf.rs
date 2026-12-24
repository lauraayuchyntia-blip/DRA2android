// Performance configuration + benchmark (used by the Android launcher buttons)
use std::time::Instant;
#[derive(Clone, Copy, Debug)]
pub struct PerfCfg { pub res_scale: f32, pub frameskip: u32, pub perf_mode: bool, pub target_fps: u32 }
impl Default for PerfCfg { fn default() -> Self { PerfCfg { res_scale: 1.0, frameskip: 0, perf_mode: false, target_fps: 60 } } }
impl PerfCfg {
    /// Load "key=value" lines (written by the Kotlin launcher into files/config.txt)
    pub fn load(path: &str) -> PerfCfg {
        let mut c = PerfCfg::default();
        if let Ok(t) = std::fs::read_to_string(path) {
            for l in t.lines() { if let Some((k, v)) = l.split_once('=') { match k.trim() {
                "res_scale" => c.res_scale = v.trim().parse().unwrap_or(1.0),
                "frameskip" => c.frameskip = v.trim().parse().unwrap_or(0),
                "perf_mode" => c.perf_mode = v.trim() == "1",
                "target_fps" => c.target_fps = v.trim().parse().unwrap_or(60),
                _ => {} } } }
        }
        if c.perf_mode { c.res_scale = c.res_scale.min(0.5); if c.frameskip == 0 { c.frameskip = 1; } }
        c
    }
}
/// Quick CPU + memory benchmark. Returns (cpu_score, mem_mb_s). Score ~ millions of "guest-ish" ops/sec.
pub fn bench_cpu() -> (f64, f64) {
    let t = Instant::now();
    let mut x: u64 = 0x1234_5678; let mut acc: u64 = 0;
    for i in 0..60_000_000u64 { x = x.wrapping_mul(6364136223846793005).wrapping_add(i); acc ^= x >> 7; }
    std::hint::black_box(acc);
    let cpu = 60.0 / t.elapsed().as_secs_f64();
    let mut buf = vec![0u8; 16 << 20]; let t = Instant::now();
    for r in 0..16 { for (i, b) in buf.iter_mut().enumerate().step_by(64) { *b = (i + r) as u8; } }
    std::hint::black_box(&buf);
    let mem = (16.0 * 16.0) / t.elapsed().as_secs_f64();
    (cpu, mem)
}
/// Pick a config from benchmark numbers (GPU test result is passed in as fill-rate in Mpix/s; 0 = unknown)
pub fn recommend(cpu: f64, gpu_mpix: f64) -> PerfCfg {
    let mut c = PerfCfg::default();
    if cpu < 60.0 || (gpu_mpix > 0.0 && gpu_mpix < 400.0) { c.res_scale = 0.5; c.frameskip = 1; c.perf_mode = true; }
    else if cpu < 120.0 || (gpu_mpix > 0.0 && gpu_mpix < 900.0) { c.res_scale = 0.75; c.frameskip = 0; }
    c
}
