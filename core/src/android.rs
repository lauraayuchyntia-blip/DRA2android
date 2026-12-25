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
#[no_mangle] pub unsafe extern "system" fn Java_com_dra2_launcher_Native_nativeButtons(_e: *mut c_void, _c: *mut c_void, mask: i32) { crate::iop::TOUCH_BUTTONS = mask as u32; crate::iop::pad_touch(); }
#[no_mangle] pub unsafe extern "system" fn Java_com_dra2_launcher_Native_nativeStick(_e: *mut c_void, _c: *mut c_void, lx: i32, ly: i32) { crate::iop::TOUCH_LX = (lx & 0xff) as u32; crate::iop::TOUCH_LY = (ly & 0xff) as u32; crate::iop::pad_touch(); }
#[no_mangle] pub unsafe extern "system" fn Java_com_dra2_launcher_Native_nativeStop(_e: *mut c_void, _c: *mut c_void) { RUNNING = false; }

unsafe fn game_main(win: *mut c_void, iso_fd: i32, h: String) {
    let cfg = perf::PerfCfg::load(&format!("{}/config.txt", h));
    eprintln!("ps2core start, cfg={:?}", cfg);
    // renderer thread (EGL + GLES 3.0): executes the GS draw commands
    let w = win as usize;
    gs::RENDER_ON = true;
    let (sc, fs) = (cfg.res_scale, cfg.frameskip);
    std::thread::Builder::new().name("ps2-gl".into()).stack_size(8 << 20).spawn(move || gl::render_thread(w as *mut c_void, sc, fs, &is_running)).ok();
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

fn is_running() -> bool { unsafe { RUNNING } }
