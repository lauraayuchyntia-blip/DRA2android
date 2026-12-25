//! VIF0/VIF1 stream parser. DIRECT goes to the GIF, UNPACK/MPG fill VU memories, MSCAL starts a VU program.

enum Mode { Idle, Skip(usize), Direct(usize), Unpack { code: u32, words: usize }, Mpg { addr: usize, words: usize }, StMask, StRow(usize), StCol(usize) }

pub struct Vif {
    id: usize, cl: u32, wl: u32, base: u32, ofst: u32, pub tops: u32, pub top: u32, pub itop: u32, itops: u32, dbf: bool, stmod: u32, row: [u32; 4], col: [u32; 4], mask: u32,
    mode: Mode, buf: Vec<u32>, pub data: Vec<u8>, pub micro: Vec<u8>, pub mscal_count: u64, logged: u32,
}
static mut V: [*mut Vif; 2] = [std::ptr::null_mut(); 2];
pub unsafe fn vif(id: usize) -> &'static mut Vif {
    if V[id].is_null() {
        let (d, m) = if id == 1 { (16384, 16384) } else { (4096, 4096) };
        V[id] = Box::into_raw(Box::new(Vif { id, cl: 1, wl: 1, base: 0, ofst: 0, tops: 0, top: 0, itop: 0, itops: 0, dbf: false, stmod: 0, row: [0; 4], col: [0; 4], mask: 0,
            mode: Mode::Idle, buf: Vec::new(), data: vec![0; d], micro: vec![0; m], mscal_count: 0, logged: 0 }));
    }
    &mut *V[id]
}
pub unsafe fn feed(id: usize, p: *const u32, n: usize) { vif(id).feed(p, n) }

impl Vif {
    unsafe fn start(&mut self, code: u32) {
        let cmd = (code >> 24) & 0x7f; let imm = code & 0xffff; let num = ((code >> 16) & 0xff) as usize;
        let st = unsafe { &mut crate::gs::gs().stats };
        match cmd {
            0x00 | 0x07 | 0x10 | 0x11 | 0x13 => {}
            0x01 => { self.cl = imm & 0xff; self.wl = (imm >> 8) & 0xff; }
            0x02 => { self.ofst = imm & 0x3ff; self.dbf = false; self.tops = self.base; }
            0x03 => { self.base = imm & 0x3ff; self.tops = self.base + if self.dbf { self.ofst } else { 0 }; }
            0x04 => self.itops = imm & 0x3ff,
            0x05 => self.stmod = imm & 3,
            0x06 => {}
            0x14 | 0x15 | 0x17 => { st.vif_mscal += 1; self.mscal_count += 1; self.mscal(cmd, imm); }
            0x20 => self.mode = Mode::StMask,
            0x30 => self.mode = Mode::StRow(0),
            0x31 => self.mode = Mode::StCol(0),
            0x4a => { let n = if num == 0 { 256 } else { num }; self.mode = Mode::Mpg { addr: imm as usize * 8, words: n * 2 }; st.vif_mpg += 1; }
            0x50 | 0x51 => { let n = if imm == 0 { 65536 } else { imm as usize }; self.mode = Mode::Direct(n); st.vif_direct += n as u64; }
            0x60..=0x7f => {
                let nn = if num == 0 { 256 } else { num } as u32; let vn = (cmd >> 2) & 3; let vl = cmd & 3;
                let (cl, wl) = (self.cl, self.wl.max(1));
                let src_vecs = if cl >= wl { nn } else { (nn / wl) * cl + (nn % wl).min(cl) };
                let bits = if vl == 3 { 16 } else { (vn + 1) * (32 >> vl) };
                let words = ((src_vecs * bits + 31) / 32) as usize;
                self.mode = Mode::Unpack { code, words }; st.vif_unpack += words as u64 / 4;
            }
            _ => { st.unk += 1; if self.logged < 20 { self.logged += 1; eprintln!("[vif{}] unknown vifcode {:08x}", self.id, code); } }
        }
    }

    unsafe fn mscal(&mut self, cmd: u32, imm: u32) {
        // double buffering bookkeeping (TOP/TOPS/ITOP)
        self.top = self.tops; self.itop = self.itops;
        if self.ofst != 0 { self.dbf = !self.dbf; }
        self.tops = self.base + if self.dbf { self.ofst } else { 0 };
        let _ = cmd;
        if self.id == 1 { let pc = if cmd == 0x17 { crate::vu1::tpc() } else { imm * 8 }; crate::vu1::run(pc, self); } else if self.logged < 20 { self.logged += 1; eprintln!("[vif0] MSCAL at {:x} ignored", imm * 8); }
    }

    pub unsafe fn feed(&mut self, p: *const u32, n: usize) {
        let w = std::slice::from_raw_parts(p, n);
        let mut i = 0usize;
        while i < n {
            match self.mode {
                Mode::Idle => { let c = w[i]; i += 1; self.start(c); }
                Mode::Skip(k) => { let m = k.min(n - i); i += m; self.mode = if m == k { Mode::Idle } else { Mode::Skip(k - m) }; }
                Mode::Direct(q) => {
                    if !self.buf.is_empty() {
                        while self.buf.len() < 4 && i < n { self.buf.push(w[i]); i += 1; }
                        if self.buf.len() == 4 { crate::gs::gif_data(self.buf.as_ptr() as *const u8, 1); self.buf.clear(); self.mode = if q == 1 { Mode::Idle } else { Mode::Direct(q - 1) }; }
                        continue;
                    }
                    let avail = (n - i) / 4; let m = avail.min(q);
                    if m > 0 { crate::gs::gif_data(w.as_ptr().add(i) as *const u8, m); i += m * 4; }
                    if m == q { self.mode = Mode::Idle; }
                    else { self.mode = Mode::Direct(q - m); if m == 0 || (n - i) < 4 { while i < n { self.buf.push(w[i]); i += 1; } } }
                }
                Mode::Unpack { code, words } => {
                    // gather the whole payload, then unpack
                    let need = words - self.buf.len(); let m = need.min(n - i);
                    self.buf.extend_from_slice(&w[i..i + m]); i += m;
                    if self.buf.len() == words { let b = std::mem::take(&mut self.buf); self.unpack(code, &b); self.mode = Mode::Idle; }
                }
                Mode::Mpg { addr, words } => {
                    let need = words - self.buf.len(); let m = need.min(n - i);
                    self.buf.extend_from_slice(&w[i..i + m]); i += m;
                    if self.buf.len() == words {
                        let b = std::mem::take(&mut self.buf); let len = self.micro.len();
                        for (k, x) in b.iter().enumerate() { let o = (addr + k * 4) % len; self.micro[o..o + 4].copy_from_slice(&x.to_le_bytes()); }
                        crate::vu1::micro_changed(self.id);
                        self.mode = Mode::Idle;
                    }
                }
                Mode::StMask => { self.mask = w[i]; i += 1; self.mode = Mode::Idle; }
                Mode::StRow(k) => { self.row[k] = w[i]; i += 1; self.mode = if k == 3 { Mode::Idle } else { Mode::StRow(k + 1) }; }
                Mode::StCol(k) => { self.col[k] = w[i]; i += 1; self.mode = if k == 3 { Mode::Idle } else { Mode::StCol(k + 1) }; }
            }
        }
    }

    fn unpack(&mut self, code: u32, src: &[u32]) {
        let cmd = (code >> 24) & 0x7f; let vn = ((cmd >> 2) & 3) as usize; let vl = cmd & 3; let masked = cmd & 0x10 != 0;
        let num = (((code >> 16) & 0xff) as usize).max(if (code >> 16) & 0xff == 0 { 256 } else { 0 });
        let imm = code & 0xffff; let flg = (imm >> 15) & 1 != 0 && self.id == 1; let usn = (imm >> 14) & 1 != 0;
        let (cl, wl) = (self.cl as usize, self.wl.max(1) as usize);
        let elbits = match vl { 0 => 32, 1 => 16, 2 => 8, _ => 16 };
        let comps = vn + 1;
        let vec_bits = if vl == 3 { 16 } else { comps * elbits };
        let base = (imm & 0x3ff) as usize + if flg { self.tops as usize } else { 0 };
        let dvecs = self.data.len() / 16;
        let bitget = |bitpos: usize, n: usize| -> u32 { let wi = bitpos / 32; let sh = bitpos % 32; let lo = src.get(wi).copied().unwrap_or(0) as u64 | ((src.get(wi + 1).copied().unwrap_or(0) as u64) << 32); ((lo >> sh) & ((1u64 << n) - 1)) as u32 };
        for i in 0..num {
            let (dest, srcv): (usize, Option<usize>) = if cl >= wl { (base + (i / wl) * cl + (i % wl), Some(i)) }
                else { let (c, p) = (i / wl, i % wl); (base + i, if p < cl { Some(c * cl + p) } else { None }) };
            let mut v = [0u32; 4];
            if let Some(sv) = srcv {
                let bp = sv * vec_bits;
                if vl == 3 {
                    let x = bitget(bp, 16); v = [(x & 31) << 3, ((x >> 5) & 31) << 3, ((x >> 10) & 31) << 3, ((x >> 15) & 1) << 7];
                } else {
                    for c in 0..comps {
                        let e = bitget(bp + c * elbits, elbits);
                        v[c] = if elbits == 32 { e } else if usn { e } else if elbits == 16 { e as u16 as i16 as i32 as u32 } else { e as u8 as i8 as i32 as u32 };
                    }
                }
            }
            // STMOD (row add / accumulate)
            match self.stmod { 1 => for c in 0..4 { v[c] = v[c].wrapping_add(self.row[c]); }, 2 => for c in 0..4 { self.row[c] = self.row[c].wrapping_add(v[c]); v[c] = self.row[c]; }, _ => {} }
            let d = (dest % dvecs) * 16;
            if masked {
                let r = (i % wl).min(3);
                for c in 0..4 {
                    let m = (self.mask >> (r * 8 + c * 2)) & 3;
                    let o = d + c * 4;
                    let val = match m { 0 => Some(v[c]), 1 => Some(self.row[c]), 2 => Some(self.col[r.min(3)]), _ => None };
                    if let Some(x) = val { self.data[o..o + 4].copy_from_slice(&x.to_le_bytes()); }
                }
            } else {
                for c in 0..4 { let o = d + c * 4; self.data[o..o + 4].copy_from_slice(&v[c].to_le_bytes()); }
            }
        }
    }
}
