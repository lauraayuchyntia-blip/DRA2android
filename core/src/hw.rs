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
        0x10000000..=0x10001fff => timers_r(p),
        0x1000f000 => INTC_STAT,
        0x1000f010 => INTC_MASK,
        0x1000f520 => 0x1201,
        0x10008000..=0x1000ffff => DREG[((p - 0x10008000) >> 2) as usize],
        0x12001000 => GS_CSR | ((crate::sys::VBLANKS as u32 & 1) << 13) | 0x2,
        0x12000000..=0x12000fff => GS_PRIV[((p - 0x12000000) >> 3) as usize] as u32,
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
    let p = a & 0x1fffffff;
    match p {
        0x10000000..=0x10001fff => timers_w(p, v),
        0x1000f000 => INTC_STAT &= !(v as u32),
        0x1000f010 => INTC_MASK ^= v as u32 & 0x7fff,
        0x1000e010 => { let s = DREG[((p - 0x10008000) >> 2) as usize]; let cis = (s & 0x3ff) & !(v as u32 & 0x3ff); let cim = ((s >> 16) ^ ((v as u32) >> 16)) & 0x3ff; DREG[((p - 0x10008000) >> 2) as usize] = cis | (cim << 16); }
        0x10008000..=0x1000ffff => {
            DREG[((p - 0x10008000) >> 2) as usize] = v as u32;
            if let Some(ch) = CHB.iter().position(|&b| b == p) { if v & 0x100 != 0 { dma_start(ch); } }
        }
        0x12001000 => GS_CSR &= !(v as u32 & 0x1c),
        0x12000000..=0x12000fff => GS_PRIV[((p - 0x12000000) >> 3) as usize] = v,
        _ => {}
    }
    seen(1, a, v, sz);
    if TRACE && LOGN < 200 { LOGN += 1; eprintln!("hw w{} {:08x} = {:x}", sz, a, v); }
}
#[no_mangle]
pub unsafe extern "C" fn hw_w128(a: u32, lo: u64, hi: u64) {
    seen(1, a, lo, 16);
    let w = [lo as u32, (lo >> 32) as u32, hi as u32, (hi >> 32) as u32];
    match a & 0x1fffffff { 0x10004000 => crate::vif::feed(0, w.as_ptr(), 4), 0x10005000 => crate::vif::feed(1, w.as_ptr(), 4), 0x10006000 => crate::gs::gif_data(w.as_ptr() as *const u8, 1), _ => {} }
    if TRACE && LOGN < 200 { LOGN += 1; eprintln!("hw w128 {:08x} = {:x}_{:x}", a, hi, lo); }
}

// ---- DMAC / INTC / GS privileged registers ----
pub static mut DREG: [u32; 0x2000] = [0; 0x2000];
pub static mut INTC_STAT: u32 = 0; pub static mut INTC_MASK: u32 = 0;
pub static mut DMAC_PEND: u32 = 0;
pub static mut GS_PRIV: [u64; 512] = [0; 512];
const CHB: [u32; 10] = [0x10008000, 0x10009000, 0x1000a000, 0x1000b000, 0x1000b400, 0x1000c000, 0x1000c400, 0x1000c800, 0x1000d000, 0x1000d400];
pub static mut DMA_LOG: u32 = 0;

unsafe fn dptr(a: u32) -> *mut u8 { if a & 0x8000_0000 != 0 || (a >> 28) == 7 { SPR.as_mut_ptr().add((a & 0x3fff) as usize) } else { EE.add((a & 0x1ffffff) as usize) } }

unsafe fn sink(ch: usize, p: *const u8, qwc: usize) {
    if qwc == 0 { return; }
    match ch { 0 => crate::vif::feed(0, p as *const u32, qwc * 4), 1 => crate::vif::feed(1, p as *const u32, qwc * 4), 2 => crate::gs::gif_data(p, qwc), _ => {} }
}

unsafe fn dma_start(ch: usize) {
    let i0 = ((CHB[ch] - 0x10008000) >> 2) as usize;
    let chcr = DREG[i0]; let mode = (chcr >> 2) & 3; let tte = chcr & 0x40 != 0; let tie = chcr & 0x80 != 0;
    if DMA_LOG < 60 { DMA_LOG += 1; eprintln!("[dma{}] chcr={:x} madr={:x} qwc={:x} tadr={:x} sadr={:x}", ch, chcr, DREG[i0 + 4], DREG[i0 + 8], DREG[i0 + 12], DREG[i0 + 32]); }
    match ch {
        0 | 1 | 2 | 9 if mode == 1 => {
            let mut tadr = DREG[i0 + 12]; let mut asr = [0u32; 2]; let mut asp = 0usize; let mut n = 0;
            let mut spr_dst = DREG[i0 + 32] & 0x3fff;
            loop {
                n += 1; if n > 1_000_000 { break; }
                let t = *(dptr(tadr) as *const u64); let t_hi = *(dptr(tadr).add(8) as *const u64);
                let qwc = (t & 0xffff) as usize; let id = ((t >> 28) & 7) as u32; let irq = (t >> 31) & 1 != 0;
                let addr = ((t >> 32) as u32 & 0x7fff_ffff) | if (t >> 63) != 0 { 0x8000_0000 } else { 0 };
                if tte {
                    if ch == 2 { sink(2, dptr(tadr), 1); }
                    else if ch == 0 || ch == 1 { let w = [0u32, 0, t_hi as u32, (t_hi >> 32) as u32]; crate::vif::feed(ch, w.as_ptr(), 4); }
                }
                let (src, next, end): (u32, u32, bool) = match id {
                    0 => (addr, tadr + 16, true),
                    1 => (tadr + 16, tadr + 16 + qwc as u32 * 16, false),
                    2 => (tadr + 16, addr, false),
                    3 | 4 => (addr, tadr + 16, false),
                    5 => { if asp < 2 { asr[asp] = tadr + 16 + qwc as u32 * 16; asp += 1; } (tadr + 16, addr, false) }
                    6 => { if asp > 0 { asp -= 1; (tadr + 16, asr[asp], false) } else { (tadr + 16, tadr + 16 + qwc as u32 * 16, true) } }
                    _ => (tadr + 16, tadr + 16, true),
                };
                if ch == 9 { std::ptr::copy_nonoverlapping(dptr(src), SPR.as_mut_ptr().add((spr_dst & 0x3fff) as usize), (qwc * 16).min(16384 - (spr_dst & 0x3fff) as usize)); spr_dst += qwc as u32 * 16; }
                else { sink(ch, dptr(src), qwc); }
                tadr = next;
                if end || (irq && tie) { break; }
            }
            DREG[i0 + 12] = tadr; DREG[i0 + 8] = 0;
        }
        _ => {
            let madr = DREG[i0 + 4]; let qwc = (DREG[i0 + 8] & 0xffff) as usize;
            match ch {
                0 | 1 | 2 => sink(ch, dptr(madr), qwc),
                8 => { let sadr = DREG[i0 + 32] & 0x3fff; std::ptr::copy_nonoverlapping(SPR.as_ptr().add(sadr as usize), dptr(madr), (qwc * 16).min(16384 - sadr as usize)); DREG[i0 + 32] = (sadr + qwc as u32 * 16) & 0x3fff; }
                9 => { let sadr = DREG[i0 + 32] & 0x3fff; std::ptr::copy_nonoverlapping(dptr(madr), SPR.as_mut_ptr().add(sadr as usize), (qwc * 16).min(16384 - sadr as usize)); DREG[i0 + 32] = (sadr + qwc as u32 * 16) & 0x3fff; }
                _ => {}
            }
            DREG[i0 + 4] = madr.wrapping_add(qwc as u32 * 16); DREG[i0 + 8] = 0;
        }
    }
    DREG[i0] &= !0x100;
    let si = ((0x1000e010u32 - 0x10008000) >> 2) as usize;
    DREG[si] |= 1 << ch;
    if (DREG[si] >> 16) & (1 << ch) != 0 { DMAC_PEND |= 1 << ch; irq_pending = 1; }
}
