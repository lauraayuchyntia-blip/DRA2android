use crate::*;
// Memory-mapped hardware (anything outside EE RAM / scratchpad). Filled in as the game needs it.
static mut LOGN: u32 = 0;
static mut SEEN: Vec<u64> = Vec::new();
unsafe fn seen(rw: u64, a: u32, v: u64, sz: i32) { let k = (rw << 40) | (a as u64 & 0x1fffffff); if !crate::sys::SYSLOG || (0x10000000..=0x10001fff).contains(&(a & 0x1fffffff)) { return; } if !SEEN.contains(&k) && SEEN.len() < 4000 { SEEN.push(k); eprintln!("[hwseen] {} sz{} {:08x} = {:x}", if rw == 0 { "r" } else { "w" }, sz, a, v); } }
pub static mut TRACE: bool = false;
#[no_mangle]
pub unsafe extern "C" fn hw_r(a: u32, sz: i32) -> u32 {
    let p = a & 0x1fffffff;
    let v = match p {
        0x10000000..=0x1000ffff => timers_r(p),
        0x12001000 => GS_CSR | ((crate::sys::VBLANKS as u32 & 1) << 13) | 0x2,
        _ => 0,
    };
    seen(0, a, v as u64, sz);
    if TRACE && LOGN < 200 { LOGN += 1; eprintln!("hw r{} {:08x} -> {:x}", sz, a, v); }
    v
}
static mut TMODE: [u32; 4] = [0; 4]; static mut TCOMP: [u32; 4] = [0; 4]; static mut TBASE: [u64; 4] = [0; 4];
fn bus_ticks() -> u64 { use std::time::Instant; static mut T0: Option<Instant> = None; unsafe { if T0.is_none() { T0 = Some(Instant::now()); } (T0.unwrap().elapsed().as_nanos() as u64 * 147456) / 1_000_000 } }
unsafe fn tdiv(t: usize) -> u64 { match TMODE[t] & 3 { 0 => 1, 1 => 16, 2 => 256, _ => 9372 } }
unsafe fn timers_r(p: u32) -> u32 {
    let t = ((p >> 11) & 3) as usize;
    match (p >> 4) & 0xf { 0 => (((bus_ticks() / tdiv(t)).wrapping_sub(TBASE[t])) & 0xffff) as u32, 1 => TMODE[t], 2 => TCOMP[t], _ => 0 }
}
unsafe fn timers_w(p: u32, v: u64) {
    let t = ((p >> 11) & 3) as usize;
    match (p >> 4) & 0xf { 0 => { TBASE[t] = (bus_ticks() / tdiv(t)).wrapping_sub(v & 0xffff); } 1 => { let old = tdiv(t); let c = (bus_ticks() / old).wrapping_sub(TBASE[t]); TMODE[t] = (v as u32) & !0xc00 | (TMODE[t] & 0xc00) & !((v as u32) & 0xc00); TBASE[t] = (bus_ticks() / tdiv(t)).wrapping_sub(c); } 2 => TCOMP[t] = v as u32, _ => {} }
}
pub static mut GS_CSR: u32 = 0;
#[no_mangle]
pub unsafe extern "C" fn hw_w(a: u32, v: u64, sz: i32) {
    let p = a & 0x1fffffff; if (0x10000000..=0x1000ffff).contains(&p) { timers_w(p, v); } if p == 0x12001000 { GS_CSR &= !(v as u32 & 0x1c); }
    seen(1, a, v, sz);
    if TRACE && LOGN < 200 { LOGN += 1; eprintln!("hw w{} {:08x} = {:x}", sz, a, v); }
}
#[no_mangle]
pub unsafe extern "C" fn hw_w128(a: u32, lo: u64, hi: u64) {
    seen(1, a, lo, 16);
    if TRACE && LOGN < 200 { LOGN += 1; eprintln!("hw w128 {:08x} = {:x}_{:x}", a, hi, lo); }
}
