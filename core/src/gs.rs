//! GS emulation front end: GIF packets, GS registers, VRAM mirror (swizzled), vertex assembly,
//! texture decode. Draw work is turned into commands for the renderer thread (gl.rs).

use std::collections::HashMap;
include!("gs_tables.rs");

// ---------- VRAM addressing ----------
#[inline] fn a32(bp: u32, bw: u32, x: u32, y: u32) -> usize {
    let page = (y >> 5) * bw + (x >> 6);
    let blk = BT32[(((y >> 3) & 3) * 8 + ((x >> 3) & 7)) as usize] as u32;
    let col = CT32[(((y & 7) * 8) + (x & 7)) as usize] as u32;
    ((bp * 64 + page * 2048 + blk * 64 + col) & 0xfffff) as usize
}
#[inline] fn a16(bp: u32, bw: u32, x: u32, y: u32, s: bool) -> usize {
    let page = (y >> 6) * bw + (x >> 6);
    let blk = if s { BT16S[(((y >> 3) & 7) * 4 + ((x >> 4) & 3)) as usize] } else { BT16[(((y >> 3) & 7) * 4 + ((x >> 4) & 3)) as usize] } as u32;
    let col = CT16[(((y & 7) * 16) + (x & 15)) as usize] as u32;
    ((bp * 128 + page * 4096 + blk * 128 + col) & 0x1fffff) as usize
}
#[inline] fn a8(bp: u32, bw: u32, x: u32, y: u32) -> usize {
    let pw = ((bw + 1) >> 1).max(1);
    let page = (y >> 6) * pw + (x >> 7);
    let blk = BT8[(((y >> 4) & 3) * 8 + ((x >> 4) & 7)) as usize] as u32;
    let col = CT8[(((y & 15) * 16) + (x & 15)) as usize] as u32;
    ((bp * 256 + page * 8192 + blk * 256 + col) & 0x3fffff) as usize
}
#[inline] fn a4(bp: u32, bw: u32, x: u32, y: u32) -> usize {
    let pw = ((bw + 1) >> 1).max(1);
    let page = (y >> 7) * pw + (x >> 7);
    let blk = BT4[(((y >> 4) & 7) * 4 + ((x >> 5) & 3)) as usize] as u32;
    let col = CT4[(((y & 15) * 32) + (x & 31)) as usize] as u32;
    ((bp * 512 + page * 16384 + blk * 512 + col) & 0x7fffff) as usize
}

pub const PSM_CT32: u32 = 0; pub const PSM_CT24: u32 = 1; pub const PSM_CT16: u32 = 2; pub const PSM_CT16S: u32 = 0xa;
pub const PSM_T8: u32 = 0x13; pub const PSM_T4: u32 = 0x14; pub const PSM_T8H: u32 = 0x1b; pub const PSM_T4HL: u32 = 0x24; pub const PSM_T4HH: u32 = 0x2c;

// ---------- commands for the renderer thread ----------
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum TexSel { None, Data(u32), Surf { fbp: u32, fbw: u32, tw: u32, th: u32 } }
#[derive(Clone, Debug, PartialEq)]
pub struct DrawState {
    pub fbp: u32, pub fbw: u32, pub fbmask: u32, pub zbp: u32, pub zmax: f32, pub zmask: bool, pub zte: bool, pub ztst: u32,
    pub scis: [i32; 4], pub tex: TexSel, pub tfx: u32, pub tcc: bool, pub abe: bool, pub alpha: u64,
    pub ate: bool, pub atst: u32, pub aref: u32, pub afail: u32, pub wms: u32, pub wmt: u32, pub linear: bool, pub height: u32,
}
#[repr(C)] #[derive(Clone, Copy, Default)]
pub struct GlVert { pub x: f32, pub y: f32, pub z: f32, pub rgba: [u8; 4], pub s: f32, pub t: f32, pub q: f32 }
pub struct Batch { pub st: DrawState, pub verts: Vec<GlVert> }
pub struct PresentInfo { pub fbp: u32, pub fbw: u32, pub dbx: u32, pub dby: u32, pub w: u32, pub h: u32, pub data: Option<u32> }
pub enum Cmd { NewTex { id: u32, w: u32, h: u32, data: Vec<u8> }, FreeTex(u32), Draw(Box<Batch>), Present(PresentInfo) }

pub static Q: std::sync::Mutex<std::collections::VecDeque<Cmd>> = std::sync::Mutex::new(std::collections::VecDeque::new());
pub static QCV: std::sync::Condvar = std::sync::Condvar::new();
pub static PRESENTS: std::sync::atomic::AtomicI32 = std::sync::atomic::AtomicI32::new(0);
pub static mut RENDER_ON: bool = false;
fn push(c: Cmd) {
    unsafe { if !RENDER_ON { return; } }
    if let Cmd::Present(_) = c {
        // back-pressure: never run more than 3 frames ahead of the GPU thread
        let mut n = 0;
        while PRESENTS.load(std::sync::atomic::Ordering::Relaxed) >= 3 && n < 200 { std::thread::sleep(std::time::Duration::from_millis(1)); n += 1; }
        PRESENTS.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
    }
    Q.lock().unwrap().push_back(c); QCV.notify_one();
}

#[derive(Clone, Copy, Default)]
struct Vtx { x: i32, y: i32, z: u32, rgba: u32, s: f32, t: f32, q: f32, u: i32, v: i32, f: u8 }

struct CacheEnt { id: u32, ver: u64, p0: usize, p1: usize, w: u32, h: u32, bytes: usize }

#[derive(Default)]
struct Gif { nloop: u32, nreg: u32, flg: u32, regs: u64, idx: u32, lp: u32, active: bool, eop: bool, img: u32 }
#[derive(Default)]
struct Tx { active: bool, dbp: u32, dbw: u32, dpsm: u32, dx: u32, dy: u32, rw: u32, rh: u32, x: u32, y: u32, dir: u32 }

#[derive(Default)]
pub struct Stats { pub frames: u64, pub prims: u64, pub tris: u64, pub tex_new: u64, pub tex_hit: u64, pub uploads: u64, pub up_bytes: u64, pub batches: u64,
    pub vif_direct: u64, pub vif_unpack: u64, pub vif_mscal: u64, pub vif_mpg: u64, pub gif_qw: u64, pub l2l: u64, pub rtt: u64, pub unk: u64 }

pub struct Gs {
    pub regs: [u64; 0x80], vram: Vec<u8>, page_ver: Vec<u64>, vram_ver: u64,
    gif: Gif, tx: Tx, vq: [Vtx; 3], vn: usize, st_s: f32, st_t: f32, rq: f32, uv: u64,
    clut: [u32; 512], clut_ver: u64,
    cache: HashMap<(u64, u64, u64), CacheEnt>, cache_bytes: usize, next_id: u32,
    surf: HashMap<u32, (u32, u64)>, // fbp -> (fbw, last draw version)
    disp_tex: Option<(u32, u64, u32, u32)>, batch: Option<Batch>, memo: Option<(u64, u64, u64, TexSel)>,
    pub stats: Stats, last_log: u64, pub res_log: u32,
}

static mut GSP: *mut Gs = std::ptr::null_mut();
pub unsafe fn gs() -> &'static mut Gs {
    if GSP.is_null() {
        let mut g = Box::new(Gs {
            regs: [0; 0x80], vram: vec![0u8; 4 << 20], page_ver: vec![0u64; 512], vram_ver: 1, gif: Gif::default(), tx: Tx::default(),
            vq: [Vtx::default(); 3], vn: 0, st_s: 0.0, st_t: 0.0, rq: 1.0, uv: 0, clut: [0; 512], clut_ver: 1,
            cache: HashMap::new(), cache_bytes: 0, next_id: 1, surf: HashMap::new(), disp_tex: None, batch: None, memo: None,
            stats: Stats::default(), last_log: 0, res_log: 0,
        });
        g.regs[0x1a] = 1;
        GSP = Box::into_raw(g);
    }
    &mut *GSP
}

impl Gs {
    // ----- pixel access -----
    fn rd_pix(&self, psm: u32, bp: u32, bw: u32, x: u32, y: u32) -> u32 {
        let v = &self.vram;
        unsafe {
            match psm {
                PSM_CT32 | 0x30 => std::ptr::read_unaligned(v.as_ptr().add(a32(bp, bw, x, y) * 4) as *const u32),
                PSM_CT24 | 0x31 => std::ptr::read_unaligned(v.as_ptr().add(a32(bp, bw, x, y) * 4) as *const u32) & 0xffffff,
                PSM_CT16 | 0x32 => std::ptr::read_unaligned(v.as_ptr().add(a16(bp, bw, x, y, false) * 2) as *const u16) as u32,
                PSM_CT16S | 0x3a => std::ptr::read_unaligned(v.as_ptr().add(a16(bp, bw, x, y, true) * 2) as *const u16) as u32,
                PSM_T8 => v[a8(bp, bw, x, y)] as u32,
                PSM_T4 => { let n = a4(bp, bw, x, y); let b = v[n >> 1]; (if n & 1 != 0 { b >> 4 } else { b & 15 }) as u32 }
                PSM_T8H => std::ptr::read_unaligned(v.as_ptr().add(a32(bp, bw, x, y) * 4) as *const u32) >> 24,
                PSM_T4HL => (std::ptr::read_unaligned(v.as_ptr().add(a32(bp, bw, x, y) * 4) as *const u32) >> 24) & 15,
                PSM_T4HH => std::ptr::read_unaligned(v.as_ptr().add(a32(bp, bw, x, y) * 4) as *const u32) >> 28,
                _ => 0,
            }
        }
    }
    fn wr_pix(&mut self, psm: u32, bp: u32, bw: u32, x: u32, y: u32, val: u32) -> usize {
        let v = self.vram.as_mut_ptr();
        unsafe {
            match psm {
                PSM_CT32 | 0x30 => { let i = a32(bp, bw, x, y); std::ptr::write_unaligned(v.add(i * 4) as *mut u32, val); i * 4 }
                PSM_CT24 | 0x31 => { let i = a32(bp, bw, x, y); let p = v.add(i * 4) as *mut u32; let o = std::ptr::read_unaligned(p); std::ptr::write_unaligned(p, (o & 0xff000000) | (val & 0xffffff)); i * 4 }
                PSM_CT16 | 0x32 => { let i = a16(bp, bw, x, y, false); std::ptr::write_unaligned(v.add(i * 2) as *mut u16, val as u16); i * 2 }
                PSM_CT16S | 0x3a => { let i = a16(bp, bw, x, y, true); std::ptr::write_unaligned(v.add(i * 2) as *mut u16, val as u16); i * 2 }
                PSM_T8 => { let i = a8(bp, bw, x, y); *v.add(i) = val as u8; i }
                PSM_T4 => { let n = a4(bp, bw, x, y); let p = v.add(n >> 1); *p = if n & 1 != 0 { (*p & 0x0f) | ((val as u8 & 15) << 4) } else { (*p & 0xf0) | (val as u8 & 15) }; n >> 1 }
                PSM_T8H => { let i = a32(bp, bw, x, y); let p = v.add(i * 4) as *mut u32; let o = std::ptr::read_unaligned(p); std::ptr::write_unaligned(p, (o & 0xffffff) | ((val & 0xff) << 24)); i * 4 }
                PSM_T4HL => { let i = a32(bp, bw, x, y); let p = v.add(i * 4) as *mut u32; let o = std::ptr::read_unaligned(p); std::ptr::write_unaligned(p, (o & 0xf0ffffff) | ((val & 15) << 24)); i * 4 }
                PSM_T4HH => { let i = a32(bp, bw, x, y); let p = v.add(i * 4) as *mut u32; let o = std::ptr::read_unaligned(p); std::ptr::write_unaligned(p, (o & 0x0fffffff) | ((val & 15) << 28)); i * 4 }
                _ => 0,
            }
        }
    }
    fn mark(&mut self, b0: usize, b1: usize) {
        self.vram_ver += 1; let ver = self.vram_ver;
        let (p0, p1) = ((b0 >> 13).min(511), (b1 >> 13).min(511));
        for p in p0..=p1 { self.page_ver[p] = ver; }
        // a surface overlapped by an upload is no longer authoritative
        let hit: Vec<u32> = self.surf.iter().filter(|(&fbp, &(fbw, _))| { let st = fbp as usize; let e = st + (fbw as usize) * 14; p0 < e && p1 >= st }).map(|(&k, _)| k).collect();
        for k in hit { self.surf.remove(&k); }
    }

    // ----- CLUT -----
    fn load_clut(&mut self, tex0: u64) {
        let psm = ((tex0 >> 20) & 0x3f) as u32; if psm != PSM_T8 && psm != PSM_T4 && psm != PSM_T8H && psm != PSM_T4HL && psm != PSM_T4HH { return; }
        let cld = (tex0 >> 61) as u32; if cld == 0 { return; }
        let cbp = ((tex0 >> 37) & 0x3fff) as u32; let cpsm = ((tex0 >> 51) & 0xf) as u32; let csm = (tex0 >> 55) & 1; let csa = ((tex0 >> 56) & 31) as usize;
        if csm != 0 { self.res_log |= 1; return; } // CSM2 not supported
        let n = if psm == PSM_T8 || psm == PSM_T8H { 256 } else { 16 };
        for i in 0..n {
            let (x, y) = if n == 256 { let j = (i & !0x18) | ((i & 8) << 1) | ((i & 0x10) >> 1); ((j & 15) as u32, (j >> 4) as u32) } else { ((i & 7) as u32, (i >> 3) as u32) };
            let c = match cpsm { 0 | 1 => { let p = self.rd_pix(PSM_CT32, cbp, 1, x, y); let a = (p >> 24).min(255); let a = (a * 2).min(255); (p & 0xffffff) | (a << 24) }
                _ => { let p = self.rd_pix(PSM_CT16, cbp, 1, x, y); c16_to_rgba(p, self.regs[0x3b]) } };
            // stored as little-endian bytes r,g,b,a
            let idx = if n == 256 { i } else { csa * 16 + i } & 511; self.clut[idx] = c;
        }
        self.clut_ver += 1;
    }

    // ----- texture decode -----
    fn decode(&self, tex0: u64) -> (u32, u32, Vec<u8>, usize, usize) {
        let tbp = (tex0 & 0x3fff) as u32; let tbw = ((tex0 >> 14) & 0x3f) as u32; let psm = ((tex0 >> 20) & 0x3f) as u32;
        let w = 1u32 << ((tex0 >> 26) & 15).min(10); let h = 1u32 << ((tex0 >> 30) & 15).min(10);
        let texa = self.regs[0x3b]; let csa = ((tex0 >> 56) & 31) as usize;
        let mut out = vec![0u8; (w * h * 4) as usize];
        let bw = tbw.max(1);
        for y in 0..h { for x in 0..w {
            let p = self.rd_pix(psm, tbp, bw, x, y);
            let c: u32 = match psm {
                PSM_CT32 => { let a = (p >> 24).min(255); (p & 0xffffff) | ((a * 2).min(255) << 24) }
                PSM_CT24 => { let ta0 = (texa & 0xff) as u32; let a = if (texa >> 15) & 1 != 0 && p == 0 { 0 } else { (ta0 * 2).min(255) }; p | (a << 24) }
                PSM_CT16 | PSM_CT16S => c16_to_rgba(p, texa),
                PSM_T8 | PSM_T8H => self.clut[(p as usize) & 255],
                PSM_T4 | PSM_T4HL | PSM_T4HH => self.clut[(csa * 16 + p as usize) & 511],
                _ => 0xff00ff00,
            };
            let o = ((y * w + x) * 4) as usize; out[o..o + 4].copy_from_slice(&c.to_le_bytes());
        } }
        // page range this texture covers
        let bits = match psm { PSM_CT32 | PSM_CT24 | PSM_T8H | PSM_T4HL | PSM_T4HH => 32, PSM_CT16 | PSM_CT16S => 16, PSM_T8 => 8, _ => 4 };
        let stride = (bw * 64).max(w) as usize; let bytes = stride * h as usize * bits / 8 + 8192;
        let p0 = (tbp as usize * 256) >> 13; let p1 = p0 + (bytes >> 13);
        (w, h, out, p0, p1.min(511))
    }

    fn texture(&mut self, tex0: u64) -> TexSel {
        let psm = ((tex0 >> 20) & 0x3f) as u32; let tbp = (tex0 & 0x3fff) as u32; let tbw = ((tex0 >> 14) & 0x3f) as u32;
        let tw = 1u32 << ((tex0 >> 26) & 15).min(10); let th = 1u32 << ((tex0 >> 30) & 15).min(10);
        let texa = self.regs[0x3b];
        if let Some((m0, mv, mc, sel)) = self.memo { if m0 == tex0 && mv == self.vram_ver && mc == self.clut_ver { return sel; } }
        let sel = 'a: {
            // texture lives in a render target?
            if tbp % 32 == 0 && (psm == PSM_CT32 || psm == PSM_CT16 || psm == PSM_CT24 || psm == PSM_CT16S) {
                if let Some(&(fbw, _)) = self.surf.get(&(tbp / 32)) { self.stats.rtt += 1; break 'a TexSel::Surf { fbp: tbp / 32, fbw, tw, th }; }
            }
            let paletted = matches!(psm, PSM_T8 | PSM_T4 | PSM_T8H | PSM_T4HL | PSM_T4HH);
            let key = (tex0 & 0x3_ffff_ffff, if paletted { ((tex0 >> 37) & 0x7ff_ffff) ^ (self.clut_ver << 32) } else { 0 }, if matches!(psm, PSM_CT24 | PSM_CT16 | PSM_CT16S) { texa & 0x0000_00ff_0000_80ff } else { 0 });
            if let Some(e) = self.cache.get(&key) {
                let mut ok = true; for p in e.p0..=e.p1 { if self.page_ver[p] > e.ver { ok = false; break; } }
                if ok { self.stats.tex_hit += 1; break 'a TexSel::Data(e.id); }
            }
            if let Some(old) = self.cache.remove(&key) { push(Cmd::FreeTex(old.id)); self.cache_bytes -= old.bytes; }
            if self.cache_bytes > 48 << 20 { let ids: Vec<u32> = self.cache.values().map(|e| e.id).collect(); for i in ids { push(Cmd::FreeTex(i)); } self.cache.clear(); self.cache_bytes = 0; self.memo = None; }
            let _ = tbw;
            let (w, h, data, p0, p1) = self.decode(tex0);
            let id = self.next_id; self.next_id += 1; let bytes = data.len();
            push(Cmd::NewTex { id, w, h, data });
            self.stats.tex_new += 1; self.cache_bytes += bytes;
            self.cache.insert(key, CacheEnt { id, ver: self.vram_ver, p0, p1, w, h, bytes });
            TexSel::Data(id)
        };
        self.memo = Some((tex0, self.vram_ver, self.clut_ver, sel)); sel
    }

    // ----- GS register writes -----
    pub fn reg(&mut self, a: u32, d: u64) {
        let a = a & 0x7f;
        match a {
            0x00 => { self.regs[0] = d; self.vn = 0; }
            0x01 => { self.regs[1] = d; self.rq = f32::from_bits((d >> 32) as u32); }
            0x02 => { self.st_s = f32::from_bits(d as u32); self.st_t = f32::from_bits((d >> 32) as u32); }
            0x03 => self.uv = d,
            0x04 => self.kick(d, true, true),
            0x05 => self.kick(d, false, true),
            0x0c => self.kick(d, true, false),
            0x0d => self.kick(d, false, false),
            0x06 | 0x07 => { self.regs[a as usize] = d; self.load_clut(d); }
            0x50 | 0x51 | 0x52 => self.regs[a as usize] = d,
            0x53 => { self.regs[0x53] = d; self.tx_start(d as u32 & 3); }
            0x3f | 0x60 | 0x61 | 0x62 => {
                if a == 0x61 { unsafe { crate::hw::GS_CSR |= 2; } }
                self.regs[a as usize] = d;
            }
            _ => self.regs[a as usize] = d,
        }
    }

    fn tx_start(&mut self, dir: u32) {
        let bb = self.regs[0x50]; let pos = self.regs[0x51]; let trx = self.regs[0x52];
        let t = &mut self.tx;
        t.dir = dir; t.dbp = ((bb >> 32) & 0x3fff) as u32; t.dbw = (((bb >> 48) & 0x3f) as u32).max(1); t.dpsm = ((bb >> 56) & 0x3f) as u32;
        t.dx = ((pos >> 32) & 0x7ff) as u32; t.dy = ((pos >> 48) & 0x7ff) as u32;
        t.rw = ((trx & 0xfff) as u32).max(1); t.rh = (((trx >> 32) & 0xfff) as u32).max(1); t.x = 0; t.y = 0;
        t.active = dir == 0;
        if dir == 2 {
            // local -> local copy within the VRAM mirror
            let sbp = (bb & 0x3fff) as u32; let sbw = (((bb >> 16) & 0x3f) as u32).max(1); let spsm = ((bb >> 24) & 0x3f) as u32; let sx = (pos & 0x7ff) as u32; let sy = ((pos >> 16) & 0x7ff) as u32;
            let (dbp, dbw, dpsm, dx, dy, rw, rh) = (t.dbp, t.dbw, t.dpsm, t.dx, t.dy, t.rw, t.rh);
            self.stats.l2l += 1;
            let (mut lo, mut hi) = (usize::MAX, 0usize);
            for y in 0..rh { for x in 0..rw { let p = self.rd_pix(spsm, sbp, sbw, sx + x, sy + y); let o = self.wr_pix(dpsm, dbp, dbw, dx + x, dy + y, p); lo = lo.min(o); hi = hi.max(o); } }
            if hi >= lo && lo != usize::MAX { self.mark(lo, hi); }
        }
    }

    fn image(&mut self, p: *const u8, qwc: usize) {
        if !self.tx.active { return; }
        let (dpsm, dbp, dbw, dx, dy, rw, rh) = (self.tx.dpsm, self.tx.dbp, self.tx.dbw, self.tx.dx, self.tx.dy, self.tx.rw, self.tx.rh);
        let (bits, _) = match dpsm { PSM_CT32 | 0x30 => (32, 0), PSM_CT24 | 0x31 => (24, 0), PSM_CT16 | PSM_CT16S | 0x32 | 0x3a => (16, 0), PSM_T8 | PSM_T8H => (8, 0), PSM_T4HL | PSM_T4HH | PSM_T4 => (4, 0), _ => (32, 0) };
        let total_bits = qwc * 128; let npix = total_bits / bits;
        let (mut lo, mut hi) = (usize::MAX, 0usize);
        let data = unsafe { std::slice::from_raw_parts(p, qwc * 16) };
        let mut bitpos = 0usize;
        for _ in 0..npix {
            if self.tx.y >= rh { self.tx.active = false; break; }
            let v: u32 = match bits {
                32 => u32::from_le_bytes([data[bitpos / 8], data[bitpos / 8 + 1], data[bitpos / 8 + 2], data[bitpos / 8 + 3]]),
                24 => u32::from_le_bytes([data[bitpos / 8], data[bitpos / 8 + 1], data[bitpos / 8 + 2], 0]),
                16 => u16::from_le_bytes([data[bitpos / 8], data[bitpos / 8 + 1]]) as u32,
                8 => data[bitpos / 8] as u32,
                _ => ((data[bitpos / 8] >> (bitpos & 4)) & 15) as u32,
            };
            bitpos += bits;
            let o = self.wr_pix(dpsm, dbp, dbw, dx + self.tx.x, dy + self.tx.y, v); lo = lo.min(o); hi = hi.max(o);
            self.tx.x += 1; if self.tx.x >= rw { self.tx.x = 0; self.tx.y += 1; }
        }
        if self.tx.y >= rh { self.tx.active = false; }
        self.stats.uploads += 1; self.stats.up_bytes += (qwc * 16) as u64;
        if lo != usize::MAX {
            // convert byte offsets (units vary by format) to a byte range in vram: wr_pix returns bytes already for 32/16, byte index for 8/4
            let (b0, b1) = match dpsm { PSM_T8 | PSM_T4 => (lo, hi), _ => (lo, hi) };
            self.mark(b0, b1);
        }
    }

    // ----- vertex assembly -----
    fn kick(&mut self, d: u64, fog: bool, draw: bool) {
        let rgbaq = self.regs[1];
        let (z, f) = if fog { (((d >> 32) & 0xffffff) as u32, (d >> 56) as u8) } else { ((d >> 32) as u32, 0) };
        let v = Vtx { x: (d & 0xffff) as i32, y: ((d >> 16) & 0xffff) as i32, z, rgba: rgbaq as u32, s: self.st_s, t: self.st_t, q: self.rq,
            u: (self.uv & 0x3fff) as i32, v: ((self.uv >> 16) & 0x3fff) as i32, f };
        let ty = (self.regs[0] & 7) as u32;
        let need = match ty { 0 => 1, 1 | 2 | 6 => 2, 3 | 4 | 5 => 3, _ => 1 };
        if self.vn >= need { self.vn = need - 1; }
        self.vq[self.vn] = v; self.vn += 1;
        if self.vn == need {
            if draw { self.emit(ty); }
            match ty {
                2 => { self.vq[0] = self.vq[1]; self.vn = 1; }
                4 => { self.vq[0] = self.vq[1]; self.vq[1] = self.vq[2]; self.vn = 2; }
                5 => { self.vq[1] = self.vq[2]; self.vn = 2; }
                _ => self.vn = 0,
            }
        }
    }

    fn state(&mut self, attr: u64, ctx: usize) -> DrawState {
        let frame = self.regs[0x4c + ctx]; let zbuf = self.regs[0x4e + ctx]; let tex0 = self.regs[0x06 + ctx]; let clamp = self.regs[0x08 + ctx];
        let tex1 = self.regs[0x14 + ctx]; let scis = self.regs[0x40 + ctx]; let alpha = self.regs[0x42 + ctx]; let test = self.regs[0x47 + ctx];
        let tme = (attr >> 4) & 1 != 0;
        let tex = if tme { self.texture(tex0) } else { TexSel::None };
        let zpsm = (zbuf >> 24) & 0xf;
        let zmax = match zpsm { 0 => 4294967295.0, 1 => 16777215.0, _ => 65535.0 };
        let fbw = (((frame >> 16) & 0x3f) as u32).max(1);
        let scis_ = [(scis & 0x7ff) as i32, ((scis >> 32) & 0x7ff) as i32, ((scis >> 16) & 0x7ff) as i32, ((scis >> 48) & 0x7ff) as i32]; // x0,y0,x1,y1
        let height = ((scis_[3] as u32 + 1 + 15) & !15).max(256).min(1024);
        DrawState {
            fbp: (frame & 0x1ff) as u32, fbw, fbmask: (frame >> 32) as u32, zbp: (zbuf & 0x1ff) as u32, zmax, zmask: (zbuf >> 32) & 1 != 0,
            zte: (test >> 16) & 1 != 0, ztst: ((test >> 17) & 3) as u32, scis: scis_, tex, tfx: ((tex0 >> 35) & 3) as u32, tcc: (tex0 >> 34) & 1 != 0,
            abe: (attr >> 6) & 1 != 0, alpha, ate: test & 1 != 0, atst: ((test >> 1) & 7) as u32, aref: ((test >> 4) & 0xff) as u32, afail: ((test >> 12) & 3) as u32,
            wms: (clamp & 3) as u32, wmt: ((clamp >> 2) & 3) as u32, linear: (tex1 >> 5) & 1 != 0, height,
        }
    }

    fn emit(&mut self, ty: u32) {
        let pr = self.regs[0]; let attr = if self.regs[0x1a] & 1 == 0 { self.regs[0x1b] } else { pr };
        let ctx = ((attr >> 9) & 1) as usize;
        let st = self.state(attr, ctx);
        let xy = self.regs[0x18 + ctx]; let ofx = (xy & 0xffff) as i32; let ofy = ((xy >> 32) & 0xffff) as i32;
        let fst = (attr >> 8) & 1 != 0; let iip = (attr >> 3) & 1 != 0;
        let (tw, th) = match st.tex { TexSel::Data(_) => { let t0 = self.regs[0x06 + ctx]; (1u32 << ((t0 >> 26) & 15).min(10), 1u32 << ((t0 >> 30) & 15).min(10)) } TexSel::Surf { tw, th, .. } => (tw, th), _ => (1, 1) };
        let zmax = st.zmax;
        let conv = |v: &Vtx, col: u32| -> GlVert {
            let (s, t, q) = if fst { ((v.u as f32) / 16.0 / tw as f32, (v.v as f32) / 16.0 / th as f32, 1.0) } else { (v.s, v.t, v.q) };
            GlVert { x: (v.x - ofx) as f32 / 16.0, y: (v.y - ofy) as f32 / 16.0, z: ((v.z as f32) / zmax).clamp(0.0, 1.0), rgba: col.to_le_bytes(), s, t, q }
        };
        let q = self.vq; let n = self.vn;
        let mut out: Vec<GlVert> = Vec::with_capacity(6);
        let flat = if iip { 0 } else { q[n - 1].rgba };
        let col = |v: &Vtx| if iip { v.rgba } else { flat };
        match ty {
            3 | 4 | 5 => { for i in 0..3 { let v = &q[i]; out.push(conv(v, col(v))); } }
            6 => {
                let (a, b) = (&q[0], &q[1]); let c = b.rgba;
                let mk = |x: i32, y: i32, u: i32, v: i32, s: f32, t: f32, qq: f32| { let mut vv = *b; vv.x = x; vv.y = y; vv.u = u; vv.v = v; vv.s = s; vv.t = t; vv.q = qq; vv };
                let (sa, ta) = (a.s, a.t); let (sb, tb) = (b.s, b.t);
                let v00 = mk(a.x, a.y, a.u, a.v, sa, ta, a.q); let v10 = mk(b.x, a.y, b.u, a.v, sb, ta, b.q);
                let v01 = mk(a.x, b.y, a.u, b.v, sa, tb, a.q); let v11 = mk(b.x, b.y, b.u, b.v, sb, tb, b.q);
                for v in [&v00, &v10, &v01, &v10, &v11, &v01] { out.push(conv(v, c)); }
            }
            1 | 2 => {
                let (a, b) = (&q[0], &q[1]); let c = if iip { a.rgba } else { b.rgba };
                let (x0, y0, x1, y1) = ((a.x - ofx) as f32 / 16.0, (a.y - ofy) as f32 / 16.0, (b.x - ofx) as f32 / 16.0, (b.y - ofy) as f32 / 16.0);
                let (mut dx, mut dy) = (y1 - y0, x0 - x1); let l = (dx * dx + dy * dy).sqrt().max(1e-4); dx = dx / l * 0.5; dy = dy / l * 0.5;
                let g = |x: f32, y: f32, v: &Vtx, cc: u32| { let mut o = conv(v, cc); o.x = x; o.y = y; o };
                let c0 = g(x0 + dx, y0 + dy, a, c); let c1 = g(x0 - dx, y0 - dy, a, c); let c2 = g(x1 + dx, y1 + dy, b, if iip { b.rgba } else { c }); let c3 = g(x1 - dx, y1 - dy, b, if iip { b.rgba } else { c });
                out.extend_from_slice(&[c0, c1, c2, c1, c3, c2]);
            }
            _ => {
                let a = &q[0]; let (x, y) = ((a.x - ofx) as f32 / 16.0, (a.y - ofy) as f32 / 16.0);
                let g = |dx: f32, dy: f32| { let mut o = conv(a, a.rgba); o.x = x + dx; o.y = y + dy; o };
                let (p0, p1, p2, p3) = (g(-0.5, -0.5), g(0.5, -0.5), g(-0.5, 0.5), g(0.5, 0.5));
                out.extend_from_slice(&[p0, p1, p2, p1, p3, p2]);
            }
        }
        self.stats.prims += 1; self.stats.tris += (out.len() / 3) as u64;
        // surfaces drawn to become render targets
        let (fbp, fbw) = (st.fbp, st.fbw);
        self.surf.insert(fbp, (fbw, self.vram_ver));
        if let Some(b) = self.batch.as_mut() { if b.st == st { b.verts.extend_from_slice(&out); return; } }
        self.flush(); self.batch = Some(Batch { st, verts: out });
    }

    pub fn flush(&mut self) {
        if let Some(b) = self.batch.take() { if !b.verts.is_empty() { self.stats.batches += 1; push(Cmd::Draw(Box::new(b))); } }
    }

    // ----- GIF -----
    pub fn gif(&mut self, p: *const u8, qwc: usize) {
        self.stats.gif_qw += qwc as u64;
        let mut i = 0usize;
        while i < qwc {
            let q = unsafe { std::slice::from_raw_parts(p.add(i * 16), 16) };
            let lo = u64::from_le_bytes(q[0..8].try_into().unwrap()); let hi = u64::from_le_bytes(q[8..16].try_into().unwrap());
            if !self.gif.active {
                let nloop = (lo & 0x7fff) as u32; let flg = ((lo >> 58) & 3) as u32; let mut nreg = ((lo >> 60) & 15) as u32; if nreg == 0 { nreg = 16; }
                self.gif = Gif { nloop, nreg, flg, regs: hi, idx: 0, lp: 0, active: nloop > 0, eop: (lo >> 15) & 1 != 0, img: if flg >= 2 { nloop } else { 0 } };
                if (lo >> 46) & 1 != 0 && flg == 0 { self.reg(0, (lo >> 47) & 0x7ff); }
                i += 1; continue;
            }
            match self.gif.flg {
                0 => {
                    let d = ((self.gif.regs >> (self.gif.idx * 4)) & 15) as u32;
                    self.packed(d, lo, hi);
                    self.gif.idx += 1; if self.gif.idx >= self.gif.nreg { self.gif.idx = 0; self.gif.lp += 1; if self.gif.lp >= self.gif.nloop { self.gif.active = false; } }
                }
                1 => {
                    for h in 0..2 {
                        let d = ((self.gif.regs >> (self.gif.idx * 4)) & 15) as u32; let v = if h == 0 { lo } else { hi };
                        if d != 0xf { self.reg(d, v); }
                        self.gif.idx += 1; if self.gif.idx >= self.gif.nreg { self.gif.idx = 0; self.gif.lp += 1; if self.gif.lp >= self.gif.nloop { self.gif.active = false; break; } }
                    }
                    if self.gif.active == false { /* leftover half qword is padding */ }
                }
                _ => {
                    let n = (self.gif.img as usize).min(qwc - i);
                    self.image(unsafe { p.add(i * 16) }, n); self.gif.img -= n as u32; i += n; if self.gif.img == 0 { self.gif.active = false; }
                    continue;
                }
            }
            i += 1;
        }
    }

    fn packed(&mut self, d: u32, lo: u64, hi: u64) {
        match d {
            0 => self.reg(0, lo & 0x7ff),
            1 => { let r = lo & 0xff; let g = (lo >> 32) & 0xff; let b = hi & 0xff; let a = (hi >> 32) & 0xff; self.reg(1, r | (g << 8) | (b << 16) | (a << 24) | ((self.rq.to_bits() as u64) << 32)); }
            2 => { self.rq = f32::from_bits(hi as u32); let r = self.regs[1] & 0xffff_ffff; self.regs[1] = r | ((hi & 0xffff_ffff) << 32); self.reg(2, lo); }
            3 => { self.reg(3, (lo & 0x3fff) | (((lo >> 32) & 0x3fff) << 16)); }
            4 => { let adc = (hi >> 47) & 1 != 0; let v = (lo & 0xffff) | (((lo >> 32) & 0xffff) << 16) | (((hi >> 4) & 0xffffff) << 32) | (((hi >> 36) & 0xff) << 56); self.reg(if adc { 0x0c } else { 0x04 }, v); }
            5 => { let adc = (hi >> 47) & 1 != 0; let v = (lo & 0xffff) | (((lo >> 32) & 0xffff) << 16) | ((hi & 0xffff_ffff) << 32); self.reg(if adc { 0x0d } else { 0x05 }, v); }
            6 | 7 | 8 | 9 => self.reg(d, lo),
            0xa => self.regs[0x0a] = (hi >> 36) << 56,
            0xc | 0xd => { let v = (lo & 0xffff) | (((lo >> 32) & 0xffff) << 16) | ((hi & 0xffff_ffff) << 32); self.reg(d, v) }
            0xe => self.reg((hi & 0xff) as u32, lo),
            _ => {}
        }
    }

    // ----- vblank: present -----
    pub fn vsync(&mut self) {
        self.flush();
        self.stats.frames += 1;
        let pm = unsafe { crate::hw::GS_PRIV[0] };
        let c2 = (pm >> 1) & 1 != 0;
        let (dfb, dsp) = unsafe { if c2 { (crate::hw::GS_PRIV[0x90 / 8], crate::hw::GS_PRIV[0xa0 / 8]) } else { (crate::hw::GS_PRIV[0x70 / 8], crate::hw::GS_PRIV[0x80 / 8]) } };
        let fbp = (dfb & 0x1ff) as u32; let fbw = (((dfb >> 9) & 0x3f) as u32).max(1); let psm = ((dfb >> 15) & 0x1f) as u32;
        let dbx = ((dfb >> 32) & 0x7ff) as u32; let dby = ((dfb >> 43) & 0x7ff) as u32;
        let magh = ((dsp >> 23) & 15) as u32 + 1; let magv = ((dsp >> 27) & 3) as u32 + 1;
        let dw = (((dsp >> 32) & 0xfff) as u32 + 1) / magh; let dh = (((dsp >> 44) & 0x7ff) as u32 + 1) / magv;
        let (w, h) = (dw.clamp(64, 1024), dh.clamp(64, 1024));
        let enabled = pm & 3 != 0;
        if enabled {
            let fresh = match self.surf.get(&fbp) { Some(&(sfw, _)) => sfw == fbw, None => false };
            if fresh { push(Cmd::Present(PresentInfo { fbp, fbw, dbx, dby, w, h, data: None })); }
            else if psm == PSM_CT32 || psm == PSM_CT24 || psm == PSM_CT16 || psm == PSM_CT16S {
                // image uploaded straight into the display buffer: decode it from VRAM (cached until VRAM changes)
                let ok = matches!(self.disp_tex, Some((_, v, f, w_)) if v == self.vram_ver && f == fbp && w_ == fbw);
                if !ok {
                    if let Some((old, _, _, _)) = self.disp_tex.take() { push(Cmd::FreeTex(old)); }
                    let lw = (32 - ((fbw * 64).max(2) - 1).leading_zeros()).min(10) as u64;
                    let lh = (32 - ((dh + dby).max(2) - 1).leading_zeros()).min(10) as u64;
                    let tex0 = (fbp as u64 * 32) | ((fbw as u64) << 14) | ((psm as u64) << 20) | (lw << 26) | (lh << 30) | (1 << 34);
                    let (tw, th, data, _, _) = self.decode(tex0);
                    let id = self.next_id; self.next_id += 1;
                    push(Cmd::NewTex { id, w: tw, h: th, data });
                    self.disp_tex = Some((id, self.vram_ver, fbp, fbw));
                }
                let id = self.disp_tex.unwrap().0;
                push(Cmd::Present(PresentInfo { fbp, fbw, dbx, dby, w, h, data: Some(id) }));
            }
        } else { push(Cmd::Present(PresentInfo { fbp: 0xfff, fbw: 1, dbx: 0, dby: 0, w: 640, h: 448, data: None })); }
        let now = self.stats.frames;
        if now - self.last_log >= 120 {
            self.last_log = now; let s = &self.stats;
            eprintln!("[gs] fr={} prims={} tris={} batches={} tex new/hit={}/{} rtt={} upl={} ({} KB) gifqw={} l2l={} vif: direct={} unpack={} mscal={} mpg={} unk={} disp fbp={} fbw={} psm={:x} {}x{} pmode={:x}",
                s.frames, s.prims, s.tris, s.batches, s.tex_new, s.tex_hit, s.rtt, s.uploads, s.up_bytes / 1024, s.gif_qw, s.l2l, s.vif_direct, s.vif_unpack, s.vif_mscal, s.vif_mpg, s.unk, fbp, fbw, psm, w, h, pm);
        }
    }
}

fn c16_to_rgba(p: u32, texa: u64) -> u32 {
    let r = (p & 31) << 3; let g = ((p >> 5) & 31) << 3; let b = ((p >> 10) & 31) << 3;
    let ta0 = (texa & 0xff) as u32; let ta1 = ((texa >> 32) & 0xff) as u32; let aem = (texa >> 15) & 1 != 0;
    let a = if p & 0x8000 != 0 { ta1 } else { ta0 }; let a = if aem && (p & 0x7fff) == 0 { 0 } else { (a * 2).min(255) };
    r | (g << 8) | (b << 16) | (a << 24)
}

pub unsafe fn gif_data(p: *const u8, qwc: usize) { gs().gif(p, qwc) }
