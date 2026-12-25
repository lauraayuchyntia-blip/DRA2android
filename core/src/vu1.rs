//! VU1 interpreter (upper + lower pipe, delay slots, E-bit, flags, EFU, XGKICK -> GIF PATH1).
//! Both pipes read the register state from before the instruction; the upper result is committed after the lower pipe ran.
use crate::vif::Vif;

const MAXF: u32 = 0x7f7fffff;
#[inline] fn f(b: u32) -> f32 { f32::from_bits(b) }
#[inline] fn vd(b: u32) -> f32 {
    match (b >> 23) & 0xff { 0 => f32::from_bits(b & 0x8000_0000), 255 => f32::from_bits((b & 0x8000_0000) | MAXF), _ => f32::from_bits(b) }
}
/// returns (bits, flags) flags: 1=O 2=U 4=Z 8=S
#[inline] fn fin(r: f32) -> (u32, u32) {
    let b = r.to_bits(); let e = (b >> 23) & 0xff; let s = b >> 31;
    if e == 255 { ((b & 0x8000_0000) | MAXF, 1 | (s << 3)) }
    else if e == 0 { (b & 0x8000_0000, (if b & 0x7f_ffff != 0 { 2 } else { 0 }) | 4 | (s << 3)) }
    else { (b, s << 3) }
}

struct Vu {
    vf: [[u32; 4]; 32], vi: [u32; 16], acc: [u32; 4], q: u32, p: u32, i: u32, r: u32, mac: u32, stat: u32, clip: u32, tpc: u32,
    runs: u64, instrs: u64, kicks: u64, unk: u32,
    cycle: u64, qpend: Option<(u64, u32, u32)>, ppend: Option<(u64, u32)>,
}
pub static mut TRACE_RUN: u64 = 0; static mut CPC: u32 = 0;
static mut VU: Vu = Vu { vf: [[0; 4]; 32], vi: [0; 16], acc: [0; 4], q: 0, p: 0, i: 0, r: 0x3f800000, mac: 0, stat: 0, clip: 0, tpc: 0, runs: 0, instrs: 0, kicks: 0, unk: 0, cycle: 0, qpend: None, ppend: None };

struct Up { vf: Option<(usize, u32, [u32; 4])>, acc: Option<(u32, [u32; 4])>, mac: Option<(u32, u32)>, clip: Option<u32> }

pub unsafe fn micro_changed(_id: usize) {}
pub unsafe fn tpc() -> u32 { VU.tpc * 8 }
pub unsafe fn stats() -> (u64, u64, u64) { (VU.runs, VU.instrs, VU.kicks) }

pub unsafe fn run(pc_bytes: u32, v: &mut Vif) {
    let vu = &mut VU;
    vu.vf[0] = [0, 0, 0, 0x3f800000];
    vu.runs += 1;
    if matches!(vu.runs, 1 | 10 | 100 | 1000 | 10000 | 100000) {
        eprintln!("[vu1] run#{} pc={:x} instrs_total={} xgkick={} unk={} top={:x} itop={:x}", vu.runs, pc_bytes, vu.instrs, vu.kicks, vu.unk, v.top, v.itop);
    }
    let mem = v.data.as_mut_ptr(); let micro = v.micro.as_ptr();
    let (top, itop) = (v.top & 0x3ff, v.itop & 0x3ff);
    let mut pc = (pc_bytes >> 3) & 0x7ff;
    let mut pend: Option<u32> = None; let mut ending = 0;
    let mut guard = 0u32;
    loop {
        guard += 1; if guard > 4_000_000 { eprintln!("[vu1] runaway program at pc={:x}", pc * 8); break; }
        let lo = std::ptr::read_unaligned(micro.add(pc as usize * 8) as *const u32);
        let hi = std::ptr::read_unaligned(micro.add(pc as usize * 8 + 4) as *const u32);
        vu.instrs += 1; CPC = pc; vu.tick();
        if TRACE_RUN == vu.runs { eprintln!("[vu1t] pc={:x} {:08x} {:08x} q={} vf4={:?} vf5={:?} vf6={:?} vf7={:?}", pc * 8, hi, lo, f(vu.q), vu.vf[4].map(f), vu.vf[5].map(f), vu.vf[6].map(f), vu.vf[7].map(f)); }
        let up = vu.upper(hi);
        let mut newbr = None;
        if hi & 0x8000_0000 != 0 { vu.i = lo; }
        else { newbr = vu.lower(lo, mem, pc, top, itop); }
        vu.commit(up);
        let was = pend.take();
        if ending == 1 { pc = was.unwrap_or((pc + 1) & 0x7ff); break; }
        if hi & 0x4000_0000 != 0 { ending = 1; }
        match was { Some(t) => pc = t & 0x7ff, None => { pc = (pc + 1) & 0x7ff; pend = newbr; } }
    }
    vu.flush_q(); vu.flush_p();
    vu.tpc = pc;
}

impl Vu {
    fn flush_q(&mut self) { if let Some((_, q, fl)) = self.qpend.take() { self.q = q; self.stat = (self.stat & 0xfcf) | fl | ((fl << 6) & 0xc00); } }
    fn flush_p(&mut self) { if let Some((_, p)) = self.ppend.take() { self.p = p; } }
    #[inline] fn tick(&mut self) {
        self.cycle += 1;
        if let Some((c, _, _)) = self.qpend { if self.cycle >= c { self.flush_q(); } }
        if let Some((c, _)) = self.ppend { if self.cycle >= c { self.flush_p(); } }
    }
    #[inline] fn vi(&self, r: u32) -> u32 { self.vi[(r & 15) as usize] }
    #[inline] fn set_vi(&mut self, r: u32, v: u32) { let r = (r & 15) as usize; if r != 0 { self.vi[r] = v & 0xffff; } }

    unsafe fn commit(&mut self, u: Up) {
        if let Some((fd, m, v)) = u.vf { if fd != 0 { for c in 0..4 { if m & (8 >> c) != 0 { self.vf[fd][c] = v[c]; } } } }
        if let Some((m, v)) = u.acc { for c in 0..4 { if m & (8 >> c) != 0 { self.acc[c] = v[c]; } } }
        if let Some((mac, cur)) = u.mac { self.mac = mac; self.stat = (self.stat & 0xff0) | cur | (cur << 6); }
        if let Some(c) = u.clip { self.clip = c; }
        self.vf[0] = [0, 0, 0, 0x3f800000];
    }

    unsafe fn upper(&mut self, hi: u32) -> Up {
        let fn_ = hi & 63; let fs = ((hi >> 11) & 31) as usize; let ft = ((hi >> 16) & 31) as usize; let fd = ((hi >> 6) & 31) as usize;
        let dm = (hi >> 21) & 15;
        let a = self.vf[fs]; let b = self.vf[ft];
        let mut up = Up { vf: None, acc: None, mac: None, clip: None };
        // arithmetic table: (kind, bsel, to_acc)  kind 0 add 1 sub 2 mul 3 madd 4 msub 5 max 6 mini ; bsel 0 vec, 1..4 bc, 5 Q, 6 I
        let t: Option<(u8, u8, bool)>;
        if fn_ < 0x3c {
            t = match fn_ {
                0..=3 => Some((0, 1 + (fn_ & 3) as u8, false)), 4..=7 => Some((1, 1 + (fn_ & 3) as u8, false)),
                8..=11 => Some((3, 1 + (fn_ & 3) as u8, false)), 12..=15 => Some((4, 1 + (fn_ & 3) as u8, false)),
                16..=19 => Some((5, 1 + (fn_ & 3) as u8, false)), 20..=23 => Some((6, 1 + (fn_ & 3) as u8, false)),
                24..=27 => Some((2, 1 + (fn_ & 3) as u8, false)),
                28 => Some((2, 5, false)), 29 => Some((5, 6, false)), 30 => Some((2, 6, false)), 31 => Some((6, 6, false)),
                32 => Some((0, 5, false)), 33 => Some((3, 5, false)), 34 => Some((0, 6, false)), 35 => Some((3, 6, false)),
                36 => Some((1, 5, false)), 37 => Some((4, 5, false)), 38 => Some((1, 6, false)), 39 => Some((4, 6, false)),
                40 => Some((0, 0, false)), 41 => Some((3, 0, false)), 42 => Some((2, 0, false)), 43 => Some((5, 0, false)),
                44 => Some((1, 0, false)), 45 => Some((4, 0, false)), 47 => Some((6, 0, false)),
                _ => None,
            };
            if fn_ == 46 { // OPMSUB
                let r = [vd(self.acc[0]) - vd(a[1]) * vd(b[2]), vd(self.acc[1]) - vd(a[2]) * vd(b[0]), vd(self.acc[2]) - vd(a[0]) * vd(b[1]), 0.0];
                self.finish(&mut up, r, dm & 14, Dst::Vf(fd), true);
                return up;
            }
        } else {
            let idx = (((hi >> 6) & 31) << 2) | (hi & 3);
            t = match idx {
                0..=3 => Some((0, 1 + (idx & 3) as u8, true)), 4..=7 => Some((1, 1 + (idx & 3) as u8, true)),
                8..=11 => Some((3, 1 + (idx & 3) as u8, true)), 12..=15 => Some((4, 1 + (idx & 3) as u8, true)),
                24..=27 => Some((2, 1 + (idx & 3) as u8, true)), 28 => Some((2, 5, true)), 30 => Some((2, 6, true)),
                32 => Some((0, 5, true)), 33 => Some((3, 5, true)), 34 => Some((0, 6, true)), 35 => Some((3, 6, true)),
                36 => Some((1, 5, true)), 37 => Some((4, 5, true)), 38 => Some((1, 6, true)), 39 => Some((4, 6, true)),
                40 => Some((0, 0, true)), 41 => Some((3, 0, true)), 42 => Some((2, 0, true)), 44 => Some((1, 0, true)), 45 => Some((4, 0, true)),
                _ => None,
            };
            if t.is_none() {
                match idx {
                    16..=19 => { let s = [0u32, 4, 12, 15][(idx - 16) as usize]; let mut r = [0u32; 4];
                        for c in 0..4 { let mut x = (a[c] as i32) as f32; if s != 0 { x *= f32::from_bits(0x3f800000 - (s << 23)); } r[c] = x.to_bits(); }
                        up.vf = Some((ft, dm, r)); }
                    20..=23 => { let s = [0u32, 4, 12, 15][(idx - 20) as usize]; let mut r = [0u32; 4];
                        for c in 0..4 { let mut x = f(a[c]); if s != 0 { x *= f32::from_bits(0x3f800000 + (s << 23)); }
                            let bits = x.to_bits();
                            r[c] = if (bits & 0x7f800000) >= 0x4f000000 { if bits & 0x8000_0000 != 0 { 0x8000_0000 } else { 0x7fff_ffff } } else { x as i32 as u32 }; }
                        up.vf = Some((ft, dm, r)); }
                    29 => { let mut r = a; for c in 0..4 { r[c] &= 0x7fff_ffff; } up.vf = Some((ft, dm, r)); }
                    31 => { // CLIP
                        let w = b[3]; let value = if w & 0x7f800000 != 0 { (w & 0x7fffffff) as i32 } else { 0x007fffff };
                        let mut c = self.clip << 6;
                        for k in 0..3 { if ((a[k] ^ 0) as i32) > value { c |= 1 << (2 * k); } if ((a[k] ^ 0x8000_0000) as i32) > value { c |= 2 << (2 * k); } }
                        up.clip = Some(c & 0xffffff); }
                    46 => { // OPMULA
                        let r = [vd(a[1]) * vd(b[2]), vd(a[2]) * vd(b[0]), vd(a[0]) * vd(b[1]), 0.0];
                        self.finish(&mut up, r, dm & 14, Dst::Acc, true); }
                    _ => {}
                }
                return up;
            }
        }
        let (kind, bsel, to_acc) = match t { Some(x) => x, None => return up };
        let mut r = [0f32; 4]; let mut bits = [0u32; 4];
        let no_flags = kind >= 5;
        for c in 0..4 {
            let bv = match bsel { 0 => b[c], 1..=4 => b[(bsel - 1) as usize], 5 => self.q, _ => self.i };
            if kind >= 5 {
                // integer-style float min/max
                let (x, y) = (a[c] as i32, bv as i32);
                let both_neg = x < 0 && y < 0;
                bits[c] = if kind == 5 { (if both_neg { x.min(y) } else { x.max(y) }) as u32 } else { (if both_neg { x.max(y) } else { x.min(y) }) as u32 };
                continue;
            }
            let (x, y, ac) = (vd(a[c]), vd(bv), vd(self.acc[c]));
            r[c] = match kind { 0 => x + y, 1 => x - y, 2 => x * y, 3 => ac + x * y, _ => ac - x * y };
        }
        if no_flags { up.vf = Some((fd, dm, bits)); return up; }
        self.finish(&mut up, r, dm, if to_acc { Dst::Acc } else { Dst::Vf(fd) }, true);
        up
    }

    fn finish(&self, up: &mut Up, r: [f32; 4], dm: u32, dst: Dst, flags: bool) {
        let mut out = [0u32; 4]; let mut mac = 0u32; let mut cur = 0u32;
        for c in 0..4 {
            let (b, fl) = fin(r[c]); out[c] = b;
            if dm & (8 >> c) != 0 { let s = 3 - c as u32; mac |= ((fl & 1) << s) | (((fl >> 1) & 1) << (4 + s)) | (((fl >> 2) & 1) << (8 + s)) | (((fl >> 3) & 1) << (12 + s)); }
        }
        if mac & 0x000f != 0 { cur |= 8; } if mac & 0x00f0 != 0 { cur |= 4; } if mac & 0x0f00 != 0 { cur |= 1; } if mac & 0xf000 != 0 { cur |= 2; }
        match dst { Dst::Vf(fd) => up.vf = Some((fd, dm, out)), Dst::Acc => up.acc = Some((dm, out)) }
        if flags { up.mac = Some((mac, cur)); }
    }

    unsafe fn lower(&mut self, lo: u32, mem: *mut u8, pc: u32, top: u32, itop: u32) -> Option<u32> {
        let op = lo >> 25; let it = (lo >> 16) & 31; let is = (lo >> 11) & 31; let dm = (lo >> 21) & 15;
        let imm11 = (((lo & 0x7ff) as i32) << 21) >> 21;
        let rd = |a: u32| -> *const u32 { mem.add(((a & 0x3ff) * 16) as usize) as *const u32 };
        let wr = |a: u32| -> *mut u32 { mem.add(((a & 0x3ff) * 16) as usize) as *mut u32 };
        let qaddr = |vi: u32| -> u32 { ((imm11 + (vi as u16 as i16 as i32)) as u32) & 0x3ff };
        let ldv = |s: &mut Vu, p: *const u32, ft: u32, m: u32| { if ft != 0 { for c in 0..4 { if m & (8 >> c) != 0 { s.vf[ft as usize][c] = std::ptr::read_unaligned(p.add(c)); } } } };
        let stv = |s: &Vu, p: *mut u32, fs: u32, m: u32| { for c in 0..4 { if m & (8 >> c) != 0 { std::ptr::write_unaligned(p.add(c), s.vf[fs as usize][c]); } } };
        let br = |t: i32| -> Option<u32> { Some(((pc as i32 + 1 + t) as u32) & 0x7ff) };
        match op {
            0x00 => { let p = rd(qaddr(self.vi(is))); ldv(self, p, it, dm); }
            0x01 => { let p = wr(qaddr(self.vi(it))); if TRACE_RUN == self.runs { eprintln!("[vu1t] SQ pc={:x} vi{}={:x} addr={:x} vf{}={:?} q={}", CPC*8, it, self.vi(it), qaddr(self.vi(it)), is, self.vf[is as usize].map(f), f(self.q)); } stv(self, p, is, dm); }
            0x04 => { let p = rd(qaddr(self.vi(is))); let c = first_comp(dm); self.set_vi(it, std::ptr::read_unaligned(p.add(c))); }
            0x05 => { let p = wr(qaddr(self.vi(is))); let v = self.vi(it); for c in 0..4 { if dm & (8 >> c) != 0 { std::ptr::write_unaligned(p.add(c), v); } } }
            0x08 => { let i15 = ((lo >> 10) & 0x7800) | (lo & 0x7ff); self.set_vi(it, self.vi(is).wrapping_add(i15)); }
            0x09 => { let i15 = ((lo >> 10) & 0x7800) | (lo & 0x7ff); self.set_vi(it, self.vi(is).wrapping_sub(i15)); }
            0x10 => { self.set_vi(1, ((self.clip & 0xffffff) == (lo & 0xffffff)) as u32); }
            0x11 => { self.clip = lo & 0xffffff; }
            0x12 => { self.set_vi(1, ((self.clip & lo & 0xffffff) != 0) as u32); }
            0x13 => { self.set_vi(1, (((self.clip | lo) & 0xffffff) == 0xffffff) as u32); }
            0x14 => { let i12 = ((lo >> 10) & 0x800) | (lo & 0x7ff); self.set_vi(it, ((self.stat & 0xfff) == i12) as u32); }
            0x15 => { let i12 = ((lo >> 10) & 0x800) | (lo & 0x7ff); self.stat = (self.stat & 0x3f) | (i12 & 0xfc0); }
            0x16 => { let i12 = ((lo >> 10) & 0x800) | (lo & 0x7ff); self.set_vi(it, self.stat & i12 & 0xfff); }
            0x17 => { let i12 = ((lo >> 10) & 0x800) | (lo & 0x7ff); self.set_vi(it, (self.stat | i12) & 0xfff); }
            0x18 => { self.set_vi(it, ((self.mac & 0xffff) == self.vi(is)) as u32); }
            0x1a => { self.set_vi(it, self.mac & self.vi(is)); }
            0x1b => { self.set_vi(it, (self.mac | self.vi(is)) & 0xffff); }
            0x1c => { self.set_vi(it, self.clip & 0xfff); }
            0x20 => return br(imm11),
            0x21 => { self.set_vi(it, pc + 2); return br(imm11); }
            0x24 => return Some(self.vi(is) & 0x7ff),
            0x25 => { self.set_vi(it, pc + 2); return Some(self.vi(is) & 0x7ff); }
            0x28 => { if self.vi(it) == self.vi(is) { return br(imm11); } }
            0x29 => { if self.vi(it) != self.vi(is) { return br(imm11); } }
            0x2c => { if (self.vi(is) as u16 as i16) < 0 { return br(imm11); } }
            0x2d => { if (self.vi(is) as u16 as i16) > 0 { return br(imm11); } }
            0x2e => { if (self.vi(is) as u16 as i16) <= 0 { return br(imm11); } }
            0x2f => { if (self.vi(is) as u16 as i16) >= 0 { return br(imm11); } }
            0x40 => {
                let id = (lo >> 6) & 15; let fn_ = lo & 63;
                match fn_ {
                    0x30 => self.set_vi(id, self.vi(is).wrapping_add(self.vi(it))),
                    0x31 => self.set_vi(id, self.vi(is).wrapping_sub(self.vi(it))),
                    0x32 => { let i5 = (((lo >> 6) & 31) as i32) << 27 >> 27; self.set_vi(it, (self.vi(is) as i32 + i5) as u32); }
                    0x34 => self.set_vi(id, self.vi(is) & self.vi(it)),
                    0x35 => self.set_vi(id, self.vi(is) | self.vi(it)),
                    0x3c..=0x3f => return self.lower2(lo, mem, top, itop),
                    _ => self.bad(lo),
                }
            }
            _ => self.bad(lo),
        }
        None
    }

    unsafe fn lower2(&mut self, lo: u32, mem: *mut u8, top: u32, itop: u32) -> Option<u32> {
        let it = (lo >> 16) & 31; let is = (lo >> 11) & 31; let dm = (lo >> 21) & 15; let fsf = ((lo >> 21) & 3) as usize; let ftf = ((lo >> 23) & 3) as usize;
        let sel = (lo >> 6) & 31; let tb = lo & 3;
        let a = self.vf[is as usize]; let b = self.vf[it as usize];
        let rd = |ad: u32| -> *const u32 { mem.add(((ad & 0x3ff) * 16) as usize) as *const u32 };
        let wr = |ad: u32| -> *mut u32 { mem.add(((ad & 0x3ff) * 16) as usize) as *mut u32 };
        macro_rules! setv { ($ft:expr, $vals:expr) => {{ let ftv = $ft as usize; if ftv != 0 { let v: [u32; 4] = $vals; for c in 0..4 { if dm & (8 >> c) != 0 { self.vf[ftv][c] = v[c]; } } } }}; }
        let sq3 = |v: [u32; 4]| -> f32 { let x = vd(v[0]); let y = vd(v[1]); let z = vd(v[2]); x * x + y * y + z * z };
        let lat = [0u64, 0, 0, 0][0]; let _ = lat; let cyc = self.cycle; let setp = |s: &mut Vu, x: f32, l: u64| { s.ppend = Some((cyc + l, fin(x).0)); };
        let q0 = self.q;
        match (tb, sel) {
            (0, 12) => setv!(it, a),
            (1, 12) => setv!(it, [a[1], a[2], a[3], a[0]]),
            (0, 13) => { let ad = self.vi(is); let p = rd(ad); if it != 0 { for c in 0..4 { if dm & (8 >> c) != 0 { self.vf[it as usize][c] = std::ptr::read_unaligned(p.add(c)); } } } if is != 0 { self.set_vi(is, ad + 1); } }
            (1, 13) => { let ad = self.vi(it); let p = wr(ad); for c in 0..4 { if dm & (8 >> c) != 0 { std::ptr::write_unaligned(p.add(c), a[c]); } } if it != 0 { self.set_vi(it, ad + 1); } }
            (2, 13) => { if is != 0 { self.set_vi(is, self.vi(is).wrapping_sub(1)); } let p = rd(self.vi(is)); if it != 0 { for c in 0..4 { if dm & (8 >> c) != 0 { self.vf[it as usize][c] = std::ptr::read_unaligned(p.add(c)); } } } }
            (3, 13) => { if it != 0 { self.set_vi(it, self.vi(it).wrapping_sub(1)); } let p = wr(self.vi(it)); for c in 0..4 { if dm & (8 >> c) != 0 { std::ptr::write_unaligned(p.add(c), a[c]); } } }
            (0, 14) => { // DIV (latency 7)
                let (fsv, ftv) = (a[fsf], b[ftf]); let (qv, fl);
                if vd(ftv) == 0.0 { fl = if vd(fsv) == 0.0 { 0x10 } else { 0x20 }; qv = if (ftv ^ fsv) & 0x8000_0000 != 0 { 0xff7fffff } else { MAXF }; }
                else { fl = 0; qv = fin(vd(fsv) / vd(ftv)).0; }
                self.qpend = Some((self.cycle + 7, qv, fl));
            }
            (1, 14) => { let ftv = b[ftf]; let fl = if ftv & 0x8000_0000 != 0 { 0x10 } else { 0 }; self.qpend = Some((self.cycle + 7, fin(vd(ftv).abs().sqrt()).0, fl)); }
            (2, 14) => { // RSQRT (latency 13)
                let (fsv, ftv) = (a[fsf], b[ftf]); let mut fl = if ftv & 0x8000_0000 != 0 { 0x10 } else { 0 }; let qv;
                if vd(ftv) == 0.0 { fl |= if vd(fsv) != 0.0 { 0x20 } else { 0x10 }; qv = (fsv & 0x8000_0000) | MAXF; }
                else { qv = fin(vd(fsv) / vd(ftv).abs().sqrt()).0; }
                self.qpend = Some((self.cycle + 13, qv, fl));
            }
            (3, 14) => { self.flush_q(); }
            (0, 15) => { self.set_vi(it, a[fsf] & 0xffff); }
            (1, 15) => { let v = self.vi(is) as u16 as i16 as i32 as u32; setv!(it, [v; 4]); }
            (2, 15) => { let p = rd(self.vi(is)); let c = first_comp(dm); self.set_vi(it, std::ptr::read_unaligned(p.add(c))); }
            (3, 15) => { let p = wr(self.vi(is)); let v = self.vi(it); for c in 0..4 { if dm & (8 >> c) != 0 { std::ptr::write_unaligned(p.add(c), v); } } }
            (0, 16) => { let x = self.r; self.r = (((x << 1) & 0x7fffff) | (((x >> 4) ^ (x >> 22)) & 1)) | 0x3f800000; setv!(it, [self.r; 4]); }
            (1, 16) => setv!(it, [self.r; 4]),
            (2, 16) => { self.r = 0x3f800000 | (a[fsf] & 0x7fffff); }
            (3, 16) => { self.r = 0x3f800000 | ((self.r ^ a[fsf]) & 0x7fffff); }
            (0, 25) => setv!(it, [self.p; 4]),
            (0, 26) => self.set_vi(it, top),
            (1, 26) => self.set_vi(it, itop),
            (0, 27) => { let ad = self.vi(is); self.xgkick(mem, ad); }
            (0, 28) => { let v = sq3(a); setp(self, v, 11); }
            (1, 28) => { let v = sq3(a); setp(self, if v == 0.0 { f32::from_bits(MAXF) } else { 1.0 / v }, 18); }
            (2, 28) => { let v = sq3(a).sqrt(); setp(self, v, 18); }
            (3, 28) => { let v = sq3(a).sqrt(); setp(self, if v == 0.0 { f32::from_bits(MAXF) } else { 1.0 / v }, 24); }
            (0, 29) => { let (x, y) = (vd(a[0]), vd(a[1])); setp(self, if x == 0.0 { if y == 0.0 { 0.0 } else { std::f32::consts::FRAC_PI_2.copysign(y) } } else { (y / x).atan() }, 54); }
            (1, 29) => { let (x, z) = (vd(a[0]), vd(a[2])); setp(self, if x == 0.0 { if z == 0.0 { 0.0 } else { std::f32::consts::FRAC_PI_2.copysign(z) } } else { (z / x).atan() }, 54); }
            (2, 29) => { let v = vd(a[0]) + vd(a[1]) + vd(a[2]) + vd(a[3]); setp(self, v, 12); }
            (0, 30) => { let v = vd(a[fsf]).abs().sqrt(); setp(self, v, 12); }
            (1, 30) => { let v = vd(a[fsf]).abs().sqrt(); setp(self, if v == 0.0 { f32::from_bits(MAXF) } else { 1.0 / v }, 18); }
            (2, 30) => { let v = vd(a[fsf]); setp(self, if v == 0.0 { f32::from_bits(MAXF) } else { 1.0 / v }, 12); }
            (0, 31) => { let v = vd(a[fsf]).sin(); setp(self, v, 29); }
            (1, 31) => { let v = vd(a[fsf]).atan(); setp(self, v, 54); }
            (2, 31) => { let v = (-vd(a[fsf])).exp(); setp(self, v, 44); }
            (3, 30) => { self.flush_p(); }
            _ => self.bad(lo),
        }
        if self.q != q0 && (self.q & 0x7fffffff) == MAXF { static mut NQ: u32 = 0; NQ += 1; if NQ <= 10 { eprintln!("[vu1] Q<-MAX run#{} pc={:x} kind=({},{}) fs=vf{}={:?} ft=vf{}={:?} fsf={} ftf={}", self.runs, CPC * 8, tb, sel, is, a.map(f), it, b.map(f), fsf, ftf); } }
        None
    }

    unsafe fn xgkick(&mut self, mem: *mut u8, addr: u32) {
        self.kicks += 1;
        let mut a = addr & 0x3ff; let mut n = 0;
        loop {
            let t = std::ptr::read_unaligned(mem.add(a as usize * 16) as *const u64);
            let nloop = (t & 0x7fff) as usize; let eop = (t >> 15) & 1 != 0; let flg = (t >> 58) & 3; let nr = ((t >> 60) & 15) as usize; let nreg = if nr == 0 { 16 } else { nr };
            if TRACE_RUN == self.runs { let w = mem.add(a as usize * 16) as *const u32; for k in 0..(1 + nloop * nreg).min(14) { eprintln!("[vu1t] gif a={:x} qw{}: {:08x} {:08x} {:08x} {:08x} | {} {} {}", a, k, *w.add(k*4), *w.add(k*4+1), *w.add(k*4+2), *w.add(k*4+3), f(*w.add(k*4)), f(*w.add(k*4+1)), f(*w.add(k*4+2))); } }
            let qw = match flg { 0 => nloop * nreg, 1 => (nloop * nreg + 1) / 2, 2 => nloop, _ => 0 };
            let mut total = 1 + qw; let mut cur = a as usize;
            while total > 0 {
                let chunk = total.min(1024 - cur);
                crate::gs::gif_data(mem.add(cur * 16), chunk);
                total -= chunk; cur = (cur + chunk) & 0x3ff;
            }
            a = cur as u32; n += 1;
            if eop || n > 64 { break; }
        }
    }

    fn bad(&mut self, op: u32) {
        self.unk += 1;
        if self.unk <= 20 { eprintln!("[vu1] unimplemented lower op {:08x}", op); }
    }
}

enum Dst { Vf(usize), Acc }
fn first_comp(dm: u32) -> usize { for c in 0..4 { if dm & (8 >> c) != 0 { return c; } } 0 }
