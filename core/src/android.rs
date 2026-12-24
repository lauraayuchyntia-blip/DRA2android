//! Android entry points (JNI) + minimal EGL presenter. Config/ISO come from the Kotlin launcher.
use crate::*;
use std::ffi::c_void;
use std::os::unix::io::FromRawFd;

#[link(name = "android")] extern "C" { fn ANativeWindow_fromSurface(env: *mut c_void, surface: *mut c_void) -> *mut c_void; fn ANativeWindow_release(w: *mut c_void); }
#[link(name = "EGL")] extern "C" {
    fn eglGetDisplay(d: *mut c_void) -> *mut c_void; fn eglInitialize(d: *mut c_void, a: *mut i32, b: *mut i32) -> u32;
    fn eglChooseConfig(d: *mut c_void, attr: *const i32, cfg: *mut *mut c_void, n: i32, num: *mut i32) -> u32;
    fn eglCreateWindowSurface(d: *mut c_void, c: *mut c_void, w: *mut c_void, a: *const i32) -> *mut c_void;
    fn eglCreateContext(d: *mut c_void, c: *mut c_void, s: *mut c_void, a: *const i32) -> *mut c_void;
    fn eglMakeCurrent(d: *mut c_void, dr: *mut c_void, rd: *mut c_void, c: *mut c_void) -> u32;
    fn eglSwapBuffers(d: *mut c_void, s: *mut c_void) -> u32; fn eglSwapInterval(d: *mut c_void, i: i32) -> u32;
}
#[link(name = "GLESv3")] extern "C" { fn glClearColor(r: f32, g: f32, b: f32, a: f32); fn glClear(m: u32); }
extern "C" { fn dup2(a: i32, b: i32) -> i32; }

static mut RUNNING: bool = false;

fn home() -> String { std::env::var("PS2_HOME").unwrap_or_else(|_| "/data/local/tmp".into()) }

/// returns (cpu_score*100)<<32 | mem_mb_s
#[no_mangle] pub unsafe extern "system" fn Java_com_dra2_launcher_Native_nativeBench(_e: *mut c_void, _c: *mut c_void) -> i64 {
    let (c, m) = perf::bench_cpu(); (((c * 100.0) as i64) << 32) | (m as i64 & 0xffff_ffff)
}

#[no_mangle] pub unsafe extern "system" fn Java_com_dra2_launcher_Native_nativeStart(env: *mut c_void, _c: *mut c_void, surface: *mut c_void, iso_fd: i32) {
    if RUNNING { return; } RUNNING = true;
    let win = ANativeWindow_fromSurface(env, surface) as usize;
    let h = home();
    if let Ok(f) = std::fs::OpenOptions::new().create(true).write(true).truncate(true).open(format!("{}/ps2.log", h)) { use std::os::unix::io::AsRawFd; dup2(f.as_raw_fd(), 2); std::mem::forget(f); }
    std::thread::Builder::new().name("ps2-game".into()).stack_size(128 << 20).spawn(move || game_main(win as *mut c_void, iso_fd, h)).ok();
}
#[no_mangle] pub unsafe extern "system" fn Java_com_dra2_launcher_Native_nativeStop(_e: *mut c_void, _c: *mut c_void) { RUNNING = false; }

unsafe fn game_main(win: *mut c_void, iso_fd: i32, h: String) {
    let cfg = perf::PerfCfg::load(&format!("{}/config.txt", h));
    eprintln!("ps2core start, cfg={:?}", cfg);
    // presenter thread (EGL) -- placeholder until the GS renderer lands; shows boot progress as a colour pulse
    let w = win as usize;
    std::thread::spawn(move || present_loop(w as *mut c_void));
    let iso = match iso::Iso::from_file(std::fs::File::from_raw_fd(iso_fd)) { Ok(i) => i, Err(e) => { eprintln!("ISO open failed: {}", e); return; } };
    let elf = match iso.read_file("SLUS_210.67") { Some(e) => e, None => { eprintln!("SLUS_210.67 not found in ISO"); return; } };
    iop::set_iso(iso);
    let entry = boot(&elf).expect("boot");
    drop(elf);
    sys::SYSLOG = std::env::var("PS2_SYSLOG").is_ok();
    sys::init();
    R[29] = 0x1ffff00;
    eprintln!("entry {:08x}", entry);
    ps2_call(entry);
}

unsafe fn present_loop(win: *mut c_void) {
    let d = eglGetDisplay(std::ptr::null_mut()); eglInitialize(d, std::ptr::null_mut(), std::ptr::null_mut());
    let ca = [0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3040, 0x40, 0x3038]; // RGB8, ES3
    let mut cfg: *mut c_void = std::ptr::null_mut(); let mut n = 0;
    eglChooseConfig(d, ca.as_ptr(), &mut cfg, 1, &mut n);
    let s = eglCreateWindowSurface(d, cfg, win, std::ptr::null());
    let cx = eglCreateContext(d, cfg, std::ptr::null_mut(), [0x3098, 3, 0x3038].as_ptr());
    eglMakeCurrent(d, s, s, cx); eglSwapInterval(d, 1);
    let mut f = 0u32;
    while RUNNING { f += 1; let t = (sys::VBLANKS as f32 * 0.02).sin() * 0.5 + 0.5; glClearColor(0.05, 0.05 + 0.2 * t, 0.15, 1.0); glClear(0x4000); eglSwapBuffers(d, s); let _ = f; }
    ANativeWindow_release(win);
}
