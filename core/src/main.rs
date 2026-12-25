use ps2core::*;
fn main() {
    let a: Vec<String> = std::env::args().collect();
    let elf = std::fs::read(a.get(1).map(|s| s.as_str()).unwrap_or("../work/SLUS_210.67")).expect("elf");
    unsafe {
        if let Ok(d) = std::env::var("PS2_DIR") { iop::set_iso(iso::Iso::open_dir(&d).expect("dir")); } else if let Ok(p) = std::env::var("PS2_ISO") { iop::set_iso(iso::Iso::open(&p).expect("iso")); }
        hw::TRACE = std::env::var("PS2_TRACE").is_ok();
        #[cfg(feature = "gl_headless")] { gs::RENDER_ON = true; std::thread::spawn(|| gl::render_thread(std::ptr::null_mut(), 1.0, 0, &|| true)); }
        if let Ok(t) = std::env::var("VU_TRACE") { vu1::TRACE_RUN = t.parse().unwrap_or(0); }
        let entry = boot(&elf).expect("boot");
        sys::SYSLOG = std::env::var("PS2_SYSLOG").is_ok();
        sys::init();
        R[29] = 0x1ffff00;
        eprintln!("entry {:08x}", entry);
        ps2_call(entry);
    }
}
