//! IOP HLE: SIF command/RPC layer
use crate::*;
use std::collections::VecDeque;
pub static mut EE_CMDBUF: u32 = 0;
static mut OUTQ: VecDeque<Vec<u32>> = VecDeque::new();
static mut SERVERS: Vec<(u32, u32)> = Vec::new(); // (server ptr, sid)
static mut NEXT_SRV: u32 = 0x4000;
fn pkt(psize: u32, cid: u32, opt: u32, body: &[u32]) -> Vec<u32> {
    let mut v = vec![psize | 0, 0, cid, opt]; v.extend_from_slice(body); v[0] = (v.len() as u32) * 4; v
}
static mut IOPRAM: Vec<u8> = Vec::new();
unsafe fn iop_ram() -> &'static mut Vec<u8> { if IOPRAM.is_empty() { IOPRAM = vec![0u8; 0x200000]; } &mut IOPRAM }
unsafe fn iop_rd(a: u32, n: usize) -> Vec<u8> { let r = iop_ram(); let a = (a & 0x1fffff) as usize; r[a..(a + n).min(r.len())].to_vec() }
/// RPC server dispatch by sid. Returns the receive-buffer contents.
unsafe fn serve(sid: u32, fno: u32, data: &[u8], rsize: usize) -> Vec<u8> {
    if sid != 0x10 && sid != 0x80000100 && sid != 0x80000101 { eprintln!("IOP RPC sid={:08x} fno={:x} send={:02x?} rsize={:x}", sid, fno, &data[..data.len().min(32)], rsize); }
    let mut out = vec![0u8; rsize];
    let put = |o: &mut Vec<u8>, i: usize, v: u32| { if i * 4 + 4 <= o.len() { o[i * 4..i * 4 + 4].copy_from_slice(&v.to_le_bytes()); } };
    match sid {
        0x80000006 => match fno { // loadfile
            0 | 5 | 6 | 7 => { // load module (file / buffer / with args)
                let end = data.iter().skip(8).position(|&c| c == 0).map(|p| p + 8).unwrap_or(data.len());
                let path = String::from_utf8_lossy(data.get(8..end.max(8)).unwrap_or(&[])).to_string();
                MODID += 1; eprintln!("IOP: load module '{}' -> id {}", path, MODID); put(&mut out, 0, MODID); put(&mut out, 1, 0);
            }
            3 | 4 => { put(&mut out, 0, 0); } // start/stop/unload
            0xff => { put(&mut out, 0, 0x30303832); }
            _ => {}
        },
        0x80000400 | 0x80000401 => { // memory card server: report versions, no card inserted
            if fno == 0xfe { put(&mut out, 0, 0); put(&mut out, 1, 0x020a); put(&mut out, 2, 0x020e); }
            else if fno == 0x70 || fno == 0x71 { put(&mut out, 0, 0); } // init-type calls
            else { put(&mut out, 0, 0xffff_ffff); } // -1: no card / changed
        }
        0x12 => disk(fno, data, &mut out),
        0x11 => {}
        0x10 => {}
        0x80000100 | 0x80000101 => { if fno == 1 {
            let wd = |i: usize| u32::from_le_bytes([data[i * 4], data[i * 4 + 1], data[i * 4 + 2], data[i * 4 + 3]]);
            let cmd = wd(0);
            { static mut NPAD: u32 = 0; NPAD += 1; if NPAD < 60 { eprintln!("IOP padcmd sid={:x} {:x} args={:x} {:x} {:x} {:x} {:x}", sid, cmd, wd(1), wd(2), wd(3), wd(4), wd(5)); } }
            match cmd {
                0x12 => put(&mut out, 3, 0x400),
                0x10 => put(&mut out, 3, 1),
                0x01 => { eprintln!("IOP pad: open port={} slot={} area={:08x}", wd(1), wd(2), wd(3)); if wd(2) == 0 { PADAREA[(wd(1) & 1) as usize] = wd(4); } put(&mut out, 3, 1); }
                0x0c => put(&mut out, 3, 2),   // port max
                0x0d => put(&mut out, 3, 1),   // slot max
                0x09 => put(&mut out, 3, 0xffff),
                0x06 | 0x07 | 0x08 | 0x0a | 0x0b | 0x0e | 0x0f => put(&mut out, 3, 1),
                _ => { eprintln!("IOP pad: unhandled cmd {:x} {:02x?}", cmd, &data[..data.len().min(32)]); }
            } } }
        _ => {}
    }
    out
}
pub static mut PADAREA: [u32; 2] = [0; 2];
// ---- IOP -> EE RPC client (used for IOPHOOEY disk callbacks, EE-side sid 0x20)
static mut CL_BOUND: bool = false; static mut CL_SERVER: u32 = 0; static mut CL_BUFF: u32 = 0; static mut CL_INFLIGHT: bool = false; static mut CL_BINDSENT: bool = false;
static mut CL_Q: VecDeque<(u32, Vec<u8>)> = VecDeque::new();
unsafe fn ee_call(fno: u32, payload: Vec<u8>) { CL_Q.push_back((fno, payload)); cl_pump(); }
unsafe fn cl_pump() {
    if CL_INFLIGHT { return; }
    if !CL_BOUND {
        if !CL_BINDSENT { CL_BINDSENT = true; CL_INFLIGHT = true; OUTQ.push_back(pkt(0, 0x80000009, 0, &[0xc0, 0x140c0, 0x1, 0x140e0, 0x20])); crate::sys::irq_poke(); }
        return;
    }
    if let Some((fno, p)) = CL_Q.pop_front() {
        for (i, b) in p.iter().enumerate() { *EE.add(((CL_BUFF + i as u32) & 0x1ffffff) as usize) = *b; }
        CL_INFLIGHT = true;
        OUTQ.push_back(pkt(0, 0x8000000a, 0, &[0xc0, 0x140c0, 0x1, 0x140e0, fno, p.len() as u32, 0, 0, 0, CL_SERVER])); crate::sys::irq_poke();
    }
}
// ---- IOPHOOEY disk server state
struct DFile { lsn: u32, size: u32 }
static mut FILES: Vec<DFile> = Vec::new();
unsafe fn cb(id: u32, result: i32) { let mut v = Vec::new(); for x in [id, result as u32, 0, 0] { v.extend_from_slice(&x.to_le_bytes()); } ee_call(0, v); }
unsafe fn disk(fno: u32, data: &[u8], out: &mut Vec<u8>) {
    let wd = |i: usize| -> u32 { if data.len() >= i * 4 + 4 { u32::from_le_bytes([data[i * 4], data[i * 4 + 1], data[i * 4 + 2], data[i * 4 + 3]]) } else { 0 } };
    let id = wd(0);
    match fno {
        0 => { // open(path)
            let end = data.iter().skip(4).position(|&c| c == 0).map(|p| p + 4).unwrap_or(data.len());
            let path = String::from_utf8_lossy(&data[4..end]).to_string();
            let r = match ISO.as_ref().and_then(|i| i.find(&path)) { Some((lsn, size)) => { FILES.push(DFile { lsn, size }); FILES.len() as i32 - 1 } None => -1 };
            eprintln!("IOP disk: open '{}' -> {}", path, r); cb(id, r);
        }
        1 => { let fd = wd(1) as usize; let r = FILES.get(fd).map(|f| f.size as i32).unwrap_or(-1); cb(id, r); }
        2 => { // read(fd, offset, eebuf, len)
            let (fd, off, buf, len) = (wd(1) as usize, wd(2), wd(3), wd(4));
            let r = match (FILES.get(fd), ISO.as_ref()) { (Some(f), Some(iso)) => {
                let avail = f.size.saturating_sub(off).min(len) as usize; let dst = std::slice::from_raw_parts_mut(EE.add((buf & 0x1ffffff) as usize), avail);
                iso.read_at(f.lsn as u64 * 2048 + off as u64, dst) as i32 } _ => -1 };
            cb(id, r);
        }
        4 => { // read one tail sector: (fd, offset, eebuf) -- 2048 bytes, zero padded past EOF
            let (fd, off, buf) = (wd(1) as usize, wd(2), wd(3));
            let r = match (FILES.get(fd), ISO.as_ref()) { (Some(f), Some(iso)) => {
                let dst = std::slice::from_raw_parts_mut(EE.add((buf & 0x1ffffff) as usize), 2048); dst.fill(0);
                let n = f.size.saturating_sub(off).min(2048) as usize; iso.read_at(f.lsn as u64 * 2048 + off as u64, &mut dst[..n]); 0 } _ => -1 };
            cb(id, r);
        }
        3 => { eprintln!("IOP disk: stream op {} {:02x?}", fno, &data[..data.len().min(24)]); cb(id, 0); }
        5 => { let _ = out; }
        _ => {}
    }
}
static mut MODID: u32 = 0;
/// EE -> IOP
pub unsafe fn sif_dma(src: u32, dst: u32, sz: u32, at: u32) {
    let log = std::env::var("PS2_SYSLOG").is_ok();
    if log { eprintln!("SIFDMA src={:08x} dst={:08x} size={:x} attr={:x}", src, dst, sz, at);
        let n = (sz as usize).min(0x60); let mut s = String::new(); let mut i = 0; while i < n { s += &format!("{:08x} ", rd32(src + i as u32)); i += 4; } eprintln!("   {}", s); }
    if dst == 0x140c0 && sz >= 0x24 && (rd32(src + 0x20) == 0x8000000a || rd32(src + 0x20) == 0x80000009) {
        if rd32(src + 0x20) == 0x80000009 { CL_BOUND = true; CL_SERVER = rd32(src + 0x24); CL_BUFF = rd32(src + 0x28); }
        CL_INFLIGHT = false; cl_pump(); if !OUTQ.is_empty() { crate::sys::irq_poke(); } return;
    }
    if !(dst == 0 && at == 0x44) { let r = iop_ram(); for i in 0..sz as usize { r[((dst as usize) + i) & 0x1fffff] = *EE.add(((src as usize) + i) & 0x1ffffff); } return; }
    if log { let sp = R[29] as u32; let mut v = vec![]; for i in 0..64 { let x = rd32(sp + i * 4); if x >= 0x100000 && x < 0x429380 && x & 3 == 0 { v.push(format!("{:x}", x)); } } eprintln!("   stack-ra: {}", v.join(" ")); }
    let cid = rd32(src + 8); let opt = rd32(src + 12);
    let w = |i: u32| rd32(src + 16 + i * 4);
    match cid {
        0x80000002 => { if opt == 0 { EE_CMDBUF = w(0); crate::sys::SIFREG[16 + 2] = 0x1000; } }
        0x80000009 => { // RPC_BIND
            let (rec, pk, rid, client, sid) = (w(0), w(1), w(2), w(3), w(4));
            let sp = if let Some(x) = SERVERS.iter().find(|x| x.1 == sid) { x.0 } else { NEXT_SRV += 0x100; SERVERS.push((NEXT_SRV, sid)); NEXT_SRV };
            OUTQ.push_back(pkt(0, 0x80000008, 0, &[rec, pk, rid, client, 0x80000009, sp, sp + 0x10, sp + 0x20]));
        }
        0x80000008 => { // RPC_END from EE (reply to an IOP->EE bind/call)
            let (ccid, server, buff) = (w(4), w(5), w(6));
            if ccid == 0x80000009 { CL_BOUND = true; CL_SERVER = server; CL_BUFF = buff; }
            CL_INFLIGHT = false; cl_pump();
        }
        0x80000003 => { // IOP reboot (SifRebootIop / IOPRP image)
            let n = rd32(src + 16); let mut p = src + 24; let mut name = String::new(); while name.len() < 64 { let c = *EE.add((p & 0x1ffffff) as usize); if c == 0 { break; } name.push(c as char); p += 1; }
            eprintln!("IOP: reboot with '{}' (len {})", name, n);
            SERVERS.clear(); OUTQ.clear(); EE_CMDBUF = 0; crate::sys::SIFREG[16 + 2] = 0; crate::sys::REBOOT_PENDING = true;
        }
        0x8000000a => { // RPC_CALL
            let (rec, pk, rid, client, fno, ssz, recv, rsz, _rmode, server) = (w(0), w(1), w(2), w(3), w(4), w(5), w(6), w(7), w(8), w(9));
            let sid = SERVERS.iter().find(|x| x.0 == server).map(|x| x.1).unwrap_or(0);
            let data = iop_rd(rd32(src + 4), ssz as usize);
            let out = serve(sid, fno, &data, rsz as usize);
            for (i, b) in out.iter().enumerate() { *EE.add(((recv + i as u32) & 0x1ffffff) as usize) = *b; }
            OUTQ.push_back(pkt(0, 0x80000008, 0, &[rec, pk, rid, client, 0x8000000a, server, 0, 0]));
        }
        _ => { eprintln!("IOP: unhandled SIF cmd {:08x} opt={:x}", cid, opt); }
    }
    if !OUTQ.is_empty() { crate::sys::irq_poke(); }
}
static mut BUSY: bool = false;
/// IOP -> EE delivery, one packet at a time
pub unsafe fn deliver() {
    if BUSY || EE_CMDBUF == 0 { return; }
    if let Some(p) = OUTQ.pop_front() {
        if std::env::var("PS2_SYSLOG").is_ok() { eprintln!("IOP->EE pkt cid={:08x} {:x?}", p[2], &p[4..p.len().min(14)]); }
        for (i, w) in p.iter().enumerate() { wr32(EE_CMDBUF + i as u32 * 4, *w); }
        BUSY = true; crate::sys::fire_dmac(5); BUSY = false;
    }
}

static mut PADFRAME: u32 = 0;
/// called once per vblank: refresh pad buffers in EE memory
pub unsafe fn pad_vblank() {
    PADFRAME += 1;
    { static mut AUTO: i32 = -1; if AUTO == -1 { AUTO = std::env::var("PS2_AUTOPRESS").ok().and_then(|v| v.parse().ok()).unwrap_or(0); }
      if AUTO > 0 { let ph = PADFRAME % (AUTO as u32 * 2); TOUCH_BUTTONS = if ph < 20 { 0x4008 } else { 0 }; } }
    // min-hold: a tap shorter than one game frame would otherwise be missed (game polls once per game frame)
    let cur = TOUCH_BUTTONS & 0xffff; let mut m = 0u32;
    for k in 0..16 { if cur & (1 << k) != 0 { HOLD[k] = if (0x00f0u32 >> k) & 1 != 0 && k < 8 { 1 } else { 10 }; } else if HOLD[k] > 0 { HOLD[k] -= 1; } if HOLD[k] > 0 { m |= 1 << k; } }
    if m != LASTM { eprintln!("[pad] buttons {:04x} (raw {:04x}) stick {:02x},{:02x}", m, cur, TOUCH_LX, TOUCH_LY); LASTM = m; }
    pad_write(m);
}
/// immediate refresh from the touch thread (no waiting for the next vblank); d-pad/stick are never held
pub unsafe fn pad_touch() {
    let cur = TOUCH_BUTTONS & 0xffff;
    pad_write(LASTM | cur);
}
unsafe fn pad_write(effm: u32) {
    for p in 0..2 { let a = PADAREA[p]; if a == 0 { continue; }
        for half in 0..2u32 { let b = a + half * 0x80;
            let mut d = [0u8; 0x80];
            let btn = effm;
            let bt = !btn as u16; // active low
            d[0] = 0x00; d[1] = 0x79; d[2] = bt as u8; d[3] = (bt >> 8) as u8;
            { // DualShock2 pressure bytes (right,left,up,down,tri,circle,cross,square,L1,R1,L2,R2); 0xff when pressed
              let order = [0x20u32, 0x80, 0x10, 0x40, 0x1000, 0x2000, 0x4000, 0x8000, 0x400, 0x800, 0x100, 0x200];
              for (i, m) in order.iter().enumerate() { d[8 + i] = if btn & m != 0 { 0xff } else { 0 }; } }
            d[4] = 0x80; d[5] = 0x80; d[6] = TOUCH_LX as u8; d[7] = TOUCH_LY as u8;
            d[0x58..0x5c].copy_from_slice(&PADFRAME.to_le_bytes()); d[0x60] = 32;
            d[0x50] = 4; d[0x52] = 7; d[0x64] = 0; d[0x65] = 0x79; d[0x68] = 2; d[0x69] = 1;
            d[0x70] = 6; d[0x71] = 0; d[0x72] = 1;
            for (i, v) in d.iter().enumerate() { *EE.add(((b + i as u32) & 0x1ffffff) as usize) = *v; }
        } }
}
/// button bitmask (PS2 order, bit set = pressed) written by the Android touch overlay
static mut HOLD: [u32; 16] = [0; 16];
static mut LASTM: u32 = 0;
pub static mut TOUCH_BUTTONS: u32 = 0;
/// left analog stick (0..255, 0x80 centered) from the on-screen joystick
pub static mut TOUCH_LX: u32 = 0x80;
pub static mut TOUCH_LY: u32 = 0x80;

pub static mut ISO: Option<crate::iso::Iso> = None;
pub unsafe fn set_iso(i: crate::iso::Iso) { ISO = Some(i); }
