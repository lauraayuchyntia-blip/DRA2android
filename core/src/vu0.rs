//! VU0 in macro mode (COP2). Flags (MAC/STATUS/CLIP) are only approximated.
use crate::*;

pub static mut VF: [[f32; 4]; 32] = { let mut v = [[0.0f32; 4]; 32]; v[0][3] = 1.0; v };
pub static mut VI: [u32; 32] = [0; 32]; // 0..15 integer regs, 16 STATUS, 17 MAC, 18 CLIP, 20 R, 21 I, 22 Q, 23 P
static mut ACCV: [f32; 4] = [0.0; 4];

#[inline] unsafe fn ptr(a: u32) -> *mut u8 {
    let p = a & 0x1fffffff;
    if p < 0x2000000 { EE.add(p as usize) } else { SPR.as_mut_ptr().add((a & 0x3fff) as usize) }
}
fn ftoi(f: f32, s: i32) -> i32 { let v = f * (1u32 << s) as f32; if v >= 2147483647.0 { i32::MAX } else if v <= -2147483648.0 { i32::MIN } else { v as i32 } }
fn itof(i: i32, s: i32) -> f32 { i as f32 / (1u32 << s) as f32 }

#[no_mangle] pub unsafe extern "C" fn lqc2(a: u32, rt: i32) {
    let p = ptr(a & !15) as *const f32; for i in 0..4 { VF[rt as usize][i] = std::ptr::read_unaligned(p.add(i)); } VF[0] = [0.0, 0.0, 0.0, 1.0];
}
#[no_mangle] pub unsafe extern "C" fn sqc2(a: u32, rt: i32) {
    let p = ptr(a & !15) as *mut f32; for i in 0..4 { std::ptr::write_unaligned(p.add(i), VF[rt as usize][i]); }
}

#[no_mangle] pub unsafe extern "C" fn cop2_op(x: u32) {
    let rs = ((x >> 21) & 31) as usize; let rt = ((x >> 16) & 31) as usize; let rd = ((x >> 11) & 31) as usize;
    if x & (1 << 25) == 0 {
        match rs {
            0 => { R[rt] = VF[rd][0].to_bits() as i32 as i64 as u64; }              // mfc2
            1 => { // qmfc2
                R[rt] = (VF[rd][0].to_bits() as u64) | ((VF[rd][1].to_bits() as u64) << 32);
                RH[rt] = (VF[rd][2].to_bits() as u64) | ((VF[rd][3].to_bits() as u64) << 32); }
            2 => { R[rt] = ctrl_r(rd) as i32 as i64 as u64; }                       // cfc2
            4 => { if rd != 0 { VF[rd][0] = f32::from_bits(R[rt] as u32); } }       // mtc2
            5 => { if rd != 0 { // qmtc2
                VF[rd] = [f32::from_bits(R[rt] as u32), f32::from_bits((R[rt] >> 32) as u32), f32::from_bits(RH[rt] as u32), f32::from_bits((RH[rt] >> 32) as u32)]; } }
            6 => { ctrl_w(rd, R[rt] as u32); }                                      // ctc2
            _ => crate::sys::unimpl("COP2 mv", x),
        }
        return;
    }
    let dest = (x >> 21) & 15; // bit3 = x ... bit0 = w
    let m = [dest & 8 != 0, dest & 4 != 0, dest & 2 != 0, dest & 1 != 0];
    let fs = ((x >> 11) & 31) as usize; let ft = ((x >> 16) & 31) as usize; let fd = ((x >> 6) & 31) as usize;
    let fn_ = x & 63;
    let a = VF[fs]; let b = VF[ft];
    let q = f32::from_bits(VI[22]); let iv = f32::from_bits(VI[21]);
    let acc = ACCV;
    let bcv = |k: u32| -> [f32; 4] { let v = b[(k & 3) as usize]; [v; 4] };
    let wr = |dst: usize, r: [f32; 4]| { if dst != 0 { for i in 0..4 { if m[i] { VF[dst][i] = r[i]; } } } };
    let wa = |r: [f32; 4]| { for i in 0..4 { if m[i] { ACCV[i] = r[i]; } } };
    let op = |f: fn(f32, f32) -> f32, p: [f32; 4], q2: [f32; 4]| -> [f32; 4] { [f(p[0], q2[0]), f(p[1], q2[1]), f(p[2], q2[2]), f(p[3], q2[3])] };
    let add = |p: f32, q: f32| p + q; let sub = |p: f32, q: f32| p - q; let mul = |p: f32, q: f32| p * q;
    let mx = |p: f32, q: f32| if p > q { p } else { q }; let mn = |p: f32, q: f32| if p < q { p } else { q };
    let sp = |v: f32| [v; 4];
    if fn_ < 0x3c {
        match fn_ {
            0..=3 => wr(fd, op(add, a, bcv(fn_))),
            4..=7 => wr(fd, op(sub, a, bcv(fn_))),
            8..=11 => { let p = op(mul, a, bcv(fn_)); wr(fd, op(add, acc, p)) }
            12..=15 => { let p = op(mul, a, bcv(fn_)); wr(fd, op(sub, acc, p)) }
            16..=19 => wr(fd, op(mx, a, bcv(fn_))),
            20..=23 => wr(fd, op(mn, a, bcv(fn_))),
            24..=27 => wr(fd, op(mul, a, bcv(fn_))),
            28 => wr(fd, op(mul, a, sp(q))),
            29 => wr(fd, op(mx, a, sp(iv))),
            30 => wr(fd, op(mul, a, sp(iv))),
            31 => wr(fd, op(mn, a, sp(iv))),
            32 => wr(fd, op(add, a, sp(q))),
            33 => { let p = op(mul, a, sp(q)); wr(fd, op(add, acc, p)) }
            34 => wr(fd, op(add, a, sp(iv))),
            35 => { let p = op(mul, a, sp(iv)); wr(fd, op(add, acc, p)) }
            36 => wr(fd, op(sub, a, sp(q))),
            37 => { let p = op(mul, a, sp(q)); wr(fd, op(sub, acc, p)) }
            38 => wr(fd, op(sub, a, sp(iv))),
            39 => { let p = op(mul, a, sp(iv)); wr(fd, op(sub, acc, p)) }
            40 => wr(fd, op(add, a, b)),
            41 => { let p = op(mul, a, b); wr(fd, op(add, acc, p)) }
            42 => wr(fd, op(mul, a, b)),
            43 => wr(fd, op(mx, a, b)),
            44 => wr(fd, op(sub, a, b)),
            45 => { let p = op(mul, a, b); wr(fd, op(sub, acc, p)) }
            46 => { // OPMSUB: fd = ACC - (fs x ft) cross-product terms
                let r = [acc[0] - a[1] * b[2], acc[1] - a[2] * b[0], acc[2] - a[0] * b[1], 0.0]; wr(fd, r) }
            47 => wr(fd, op(mn, a, b)),
            0x30 => { let r = (VI[ft & 15] ^ 0).wrapping_add(0); let _ = r; VI[fd & 15] = (VI[fs & 15] + VI[ft & 15]) & 0xffff; } // IADD (vi in fs/ft/fd fields)
            0x31 => { VI[fd & 15] = VI[fs & 15].wrapping_sub(VI[ft & 15]) & 0xffff; }
            0x32 => { let imm = ((x >> 6) & 31) as i32; let imm = if imm & 16 != 0 { imm - 32 } else { imm }; VI[ft & 15] = (VI[fs & 15] as i32 + imm) as u32 & 0xffff; }
            0x34 => { VI[fd & 15] = VI[fs & 15] & VI[ft & 15]; }
            0x35 => { VI[fd & 15] = VI[fs & 15] | VI[ft & 15]; }
            _ => crate::sys::unimpl("COP2 upper", x),
        }
        return;
    }
    let idx = (((x >> 6) & 31) << 2) | (x & 3);
    match idx {
        0..=3 => wa(op(add, a, bcv(idx))),                       // ADDAbc  (fd=0: x,y,z,w in fn&3 -> tables 3c..3f)
        4..=7 => wa(op(sub, a, bcv(idx))),                       // SUBAbc
        8..=11 => { let p = op(mul, a, bcv(idx)); wa(op(add, acc, p)) }  // MADDAbc
        12..=15 => { let p = op(mul, a, bcv(idx)); wa(op(sub, acc, p)) } // MSUBAbc
        16 => wr(ft, [itof(a[0].to_bits() as i32, 0), itof(a[1].to_bits() as i32, 0), itof(a[2].to_bits() as i32, 0), itof(a[3].to_bits() as i32, 0)]),
        17 => wr(ft, [itof(a[0].to_bits() as i32, 4), itof(a[1].to_bits() as i32, 4), itof(a[2].to_bits() as i32, 4), itof(a[3].to_bits() as i32, 4)]),
        18 => wr(ft, [itof(a[0].to_bits() as i32, 12), itof(a[1].to_bits() as i32, 12), itof(a[2].to_bits() as i32, 12), itof(a[3].to_bits() as i32, 12)]),
        19 => wr(ft, [itof(a[0].to_bits() as i32, 15), itof(a[1].to_bits() as i32, 15), itof(a[2].to_bits() as i32, 15), itof(a[3].to_bits() as i32, 15)]),
        20..=23 => { let s = [0, 4, 12, 15][(idx - 20) as usize]; let r = [ftoi(a[0], s), ftoi(a[1], s), ftoi(a[2], s), ftoi(a[3], s)]; wr(ft, [f32::from_bits(r[0] as u32), f32::from_bits(r[1] as u32), f32::from_bits(r[2] as u32), f32::from_bits(r[3] as u32)]) }
        24..=27 => wa(op(mul, a, bcv(idx))),                     // MULAbc
        28 => wa(op(mul, a, sp(q))),                             // MULAq
        29 => wr(ft, [a[0].abs(), a[1].abs(), a[2].abs(), a[3].abs()]), // ABS
        30 => wa(op(mul, a, sp(iv))),                            // MULAi
        32 => wa(op(add, a, sp(q))), 33 => { let p = op(mul, a, sp(q)); wa(op(add, acc, p)) }
        34 => wa(op(add, a, sp(iv))), 35 => { let p = op(mul, a, sp(iv)); wa(op(add, acc, p)) }
        36 => wa(op(sub, a, sp(q))), 37 => { let p = op(mul, a, sp(q)); wa(op(sub, acc, p)) }
        38 => wa(op(sub, a, sp(iv))), 39 => { let p = op(mul, a, sp(iv)); wa(op(sub, acc, p)) }
        40 => wa(op(add, a, b)), 41 => { let p = op(mul, a, b); wa(op(add, acc, p)) }
        42 => wa(op(mul, a, b)),
        44 => wa(op(sub, a, b)), 45 => { let p = op(mul, a, b); wa(op(sub, acc, p)) }
        46 => { let r = [a[1] * b[2], a[2] * b[0], a[0] * b[1], 0.0]; wa(r) } // OPMULA
        47 => {} // NOP
        48 => wr(ft, a),                                          // MOVE
        49 => wr(ft, [a[1], a[2], a[3], a[0]]),                   // MR32
        // lower specials (fd 12..16)
        52 => { let ad = VI[fs & 15] & 0xffff; ldm(ad * 16, ft, m); VI[fs & 15] = (ad + 1) & 0xffff; }
        53 => { let ad = VI[ft & 15] & 0xffff; stm(ad * 16, fs, m); VI[ft & 15] = (ad + 1) & 0xffff; }
        54 => { let ad = (VI[fs & 15].wrapping_sub(1)) & 0xffff; VI[fs & 15] = ad; ldm(ad * 16, ft, m); }
        55 => { let ad = (VI[ft & 15].wrapping_sub(1)) & 0xffff; VI[ft & 15] = ad; stm(ad * 16, fs, m); }
        56 => { let fsf = ((x >> 21) & 3) as usize; let ftf = ((x >> 23) & 3) as usize; VI[22] = (a[fsf] / b[ftf]).to_bits(); } // DIV
        57 => { let ftf = ((x >> 23) & 3) as usize; VI[22] = b[ftf].abs().sqrt().to_bits(); }                                 // SQRT
        58 => { let fsf = ((x >> 21) & 3) as usize; let ftf = ((x >> 23) & 3) as usize; VI[22] = (a[fsf] / b[ftf].abs().sqrt()).to_bits(); } // RSQRT
        59 => {} // WAITQ
        _ => crate::sys::unimpl("COP2 special2", x),
    }
}
unsafe fn ctrl_r(i: usize) -> u32 { match i { 0..=15 => VI[i] & 0xffff, 16..=31 => VI[i], _ => 0 } }
unsafe fn ctrl_w(i: usize, v: u32) { match i { 1..=15 => VI[i] = v & 0xffff, 16..=31 => VI[i] = v, _ => {} } }

unsafe fn ldm(a: u32, r: usize, m: [bool; 4]) { // VU0 data memory is not modelled: macro-mode LQI/SQI address VU0 mem; map to a private 4KB block
    let p = VUMEM.as_ptr().add((a & 0xfff) as usize) as *const f32; if r == 0 { return; } for i in 0..4 { if m[i] { VF[r][i] = std::ptr::read_unaligned(p.add(i)); } } }
unsafe fn stm(a: u32, r: usize, m: [bool; 4]) { let p = VUMEM.as_mut_ptr().add((a & 0xfff) as usize) as *mut f32; for i in 0..4 { if m[i] { std::ptr::write_unaligned(p.add(i), VF[r][i]); } } }
pub static mut VUMEM: [u8; 4096] = [0; 4096];
