use crate::*;

#[inline(always)] unsafe fn lo(r: usize) -> u64 { R[r] }
#[inline(always)] unsafe fn hi(r: usize) -> u64 { RH[r] }
#[inline(always)] unsafe fn set(r: usize, l: u64, h: u64) { if r != 0 { R[r] = l; RH[r] = h; } }
fn w4(v: u128) -> [u32; 4] { [v as u32, (v >> 32) as u32, (v >> 64) as u32, (v >> 96) as u32] }
fn from4(a: [u32; 4]) -> u128 { a[0] as u128 | (a[1] as u128) << 32 | (a[2] as u128) << 64 | (a[3] as u128) << 96 }
unsafe fn g(r: usize) -> u128 { R[r] as u128 | (RH[r] as u128) << 64 }
unsafe fn s(r: usize, v: u128) { if r != 0 { R[r] = v as u64; RH[r] = (v >> 64) as u64; } }

#[no_mangle]
pub unsafe extern "C" fn mmi_op(x: u32, rs: i32, rt: i32, rd: i32, sa: i32, f: i32) {
    let (rs, rt, rd) = (rs as usize, rt as usize, rd as usize);
    match f {
        0x00 => { // madd (3-operand on R5900)
            let p = ((HI << 32) | (LO & 0xffff_ffff)) as i64 + (R[rs] as i32 as i64) * (R[rt] as i32 as i64);
            LO = p as i32 as i64 as u64; HI = (p >> 32) as i32 as i64 as u64; if rd != 0 { R[rd] = LO; }
        }
        0x04 => { // plzcw
            let a = w4(g(rs)); let c = |v: u32| { let t = if (v as i32) < 0 { !v } else { v }; (t.leading_zeros() as i32 - 1) as u32 };
            R[rd] = (c(a[0]) as u64) | (c(a[1]) as u64) << 32;
        }
        0x10 => { if rd != 0 { R[rd] = HI1; } }
        0x11 => { HI1 = R[rs]; }
        0x12 => { if rd != 0 { R[rd] = LO1; } }
        0x13 => { LO1 = R[rs]; }
        0x18 => { let p = (R[rs] as i32 as i64) * (R[rt] as i32 as i64); LO1 = p as i32 as i64 as u64; HI1 = (p >> 32) as i32 as i64 as u64; if rd != 0 { R[rd] = LO1; } }
        0x19 => { let p = (R[rs] as u32 as u64) * (R[rt] as u32 as u64); LO1 = p as i32 as i64 as u64; HI1 = (p >> 32) as i32 as i64 as u64; if rd != 0 { R[rd] = LO1; } }
        0x1a => { let (a, b) = (R[rs] as i32, R[rt] as i32); if b == 0 { LO1 = if a < 0 { 1 } else { u64::MAX }; HI1 = a as i64 as u64; } else if a == i32::MIN && b == -1 { LO1 = a as i64 as u64; HI1 = 0; } else { LO1 = (a / b) as i64 as u64; HI1 = (a % b) as i64 as u64; } }
        0x1b => { let (a, b) = (R[rs] as u32, R[rt] as u32); if b == 0 { LO1 = u64::MAX; HI1 = a as i32 as i64 as u64; } else { LO1 = (a / b) as i32 as i64 as u64; HI1 = (a % b) as i32 as i64 as u64; } }
        0x08 => { // MMI0
            let (a, b) = (w4(g(rs)), w4(g(rt)));
            match sa {
                0x01 => { let hb = |v: u128| -> [u8; 16] { v.to_le_bytes() }; let (x, y) = (hb(g(rs)), hb(g(rt))); let mut o = [0u8; 16]; for i in 0..16 { o[i] = x[i].wrapping_sub(y[i]); } s(rd, u128::from_le_bytes(o)); }
                0x09 => { let (x, y) = (g(rs).to_le_bytes(), g(rt).to_le_bytes()); let mut o = [0u8; 16]; for i in 0..16 { o[i] = x[i].wrapping_sub(y[i]); } s(rd, u128::from_le_bytes(o)); }
                0x00 => { let mut o = [0u32; 4]; for i in 0..4 { o[i] = a[i].wrapping_add(b[i]); } s(rd, from4(o)); }
                0x12 => s(rd, from4([b[0], a[0], b[1], a[1]])), // pextlw
                0x13 => s(rd, from4([b[0], b[2], a[0], a[2]])), // ppacw
                _ => crate::sys::unimpl("MMI0", x),
            }
        }
        0x28 => { // MMI1
            let (a, b) = (w4(g(rs)), w4(g(rt)));
            match sa {
                0x10 => { let mut o = [0u32; 4]; for i in 0..4 { o[i] = a[i].saturating_add(b[i]); } s(rd, from4(o)); } // padduw
                _ => crate::sys::unimpl("MMI1", x),
            }
        }
        0x09 => { // MMI2
            match sa {
                0x0e => s(rd, (R[rs] as u128) << 64 | R[rt] as u128), // pcpyld
                0x12 => s(rd, g(rs) & g(rt)), // pand
                0x13 => s(rd, g(rs) ^ g(rt)), // pxor
                _ => crate::sys::unimpl("MMI2", x),
            }
        }
        0x29 => { // MMI3
            match sa {
                0x0e => { if rd != 0 { let (l, h) = (RH[rt], RH[rs]); R[rd] = l; RH[rd] = h; } } // pcpyud
                0x12 => s(rd, g(rs) | g(rt)), // por
                0x13 => s(rd, !(g(rs) | g(rt))), // pnor
                0x1b => { let h = (R[rt] >> 48) as u16 as u64; let l = (R[rt] >> 0) as u16 as u64; let _ = l; let a = RH[rt]; let _ = a;
                    // pcpyh: replicate halfword 0 of each 64-bit half
                    let lo = (R[rt] & 0xffff) * 0x0001_0001_0001_0001; let hi_ = (RH[rt] & 0xffff) * 0x0001_0001_0001_0001; let _ = h; s(rd, (hi_ as u128) << 64 | lo as u128); }
                _ => crate::sys::unimpl("MMI3", x),
            }
        }
        _ => crate::sys::unimpl("MMI", x),
    }
}
// ---- COP0 minimal
static mut COUNT: u32 = 0;
#[no_mangle] pub unsafe extern "C" fn mfc0(r: i32) -> u32 { match r { 9 => { COUNT = COUNT.wrapping_add(300); COUNT } 12 => 0x10000001, 15 => 0x2e20, _ => 0 } }
#[no_mangle] pub unsafe extern "C" fn mtc0(r: i32, v: u32) { if r == 14 { EPC = v; ERRM = false; } if r == 30 { ERRM = true; } }
#[no_mangle] pub unsafe extern "C" fn cop0_eret_err() -> i32 { ERRM as i32 }
static mut ERRM: bool = false;
#[no_mangle] pub unsafe extern "C" fn cop0_epc() -> u32 { EPC }
static mut EPC: u32 = 0;
#[no_mangle] pub unsafe extern "C" fn ps2_ei(on: i32) { crate::sys::set_ie(on != 0); }

// ---- COP2 (VU0 macro mode): implemented as needed
