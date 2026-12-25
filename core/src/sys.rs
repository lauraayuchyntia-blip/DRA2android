use crate::*;
use std::time::Instant;
static mut T0: Option<Instant> = None;
static mut IE: bool = true;
pub unsafe fn set_ie(on: bool) { IE = on; }
pub unsafe fn init() { init_sched(); start_irq_timer(); }
pub unsafe fn now_ticks() -> u64 { let t = T0.get_or_insert_with(Instant::now); (t.elapsed().as_micros() as u64) * 147 / 1000 }
pub unsafe fn unimpl(what: &str, x: u32) { eprintln!("UNIMPLEMENTED {} {:08x}", what, x); std::process::exit(3); }

#[no_mangle] pub unsafe extern "C" fn ps2_trap(pc: u32) { eprintln!("TRAP at {:08x}", pc); std::process::exit(3); }
extern "C" { fn dyn_call(t: u32) -> i32; }
#[no_mangle] pub unsafe extern "C" fn ps2_dispatch(t: u32) { if dyn_call(t) != 0 { return; } eprintln!("CALLX to unknown function {:08x} (ra={:08x})", t, R[31] as u32); std::process::exit(4); }


use std::sync::{Mutex, Condvar};
use std::collections::VecDeque;
pub static mut SYSLOG: bool = false;

#[derive(Clone, Copy, PartialEq, Debug)]
enum St { Free, Dormant, Ready, Running, WaitSema(usize), Sleep, Suspended }
#[derive(Clone)]
struct Ctx { r: [u64; 32], rh: [u64; 32], f: [f32; 32], hi: u64, lo: u64, hi1: u64, lo1: u64, sa: u32, acc: f32, fc: i32 }
struct Thr { st: St, prio: i32, entry: u32, arg: u32, stack: u32, stack_size: u32, gp: u32, wake: i32, ctx: Option<Ctx>, started: bool, ret: u64 }
struct Sema { used: bool, count: i32, max: i32, waitq: VecDeque<usize> }
struct Sched { thr: Vec<Thr>, sema: Vec<Sema>, cur: usize }
static SCHED: Mutex<Option<Sched>> = Mutex::new(None);
static CV: Condvar = Condvar::new();
static mut SYSCALL_H: [u32; 256] = [0; 256];
static mut HANDLERS: Vec<(u32, u32, u32, u32)> = Vec::new(); // (kind<<16|cause, func, arg, id)

unsafe fn save_ctx() -> Ctx { Ctx { r: R, rh: RH, f: F, hi: HI, lo: LO, hi1: HI1, lo1: LO1, sa: SA, acc: ACC, fc: FC } }
unsafe fn load_ctx(c: &Ctx) { R = c.r; RH = c.rh; F = c.f; HI = c.hi; LO = c.lo; HI1 = c.hi1; LO1 = c.lo1; SA = c.sa; ACC = c.acc; FC = c.fc; }

pub fn init_sched() {
    let mut g = SCHED.lock().unwrap();
    let mut thr = Vec::new();
    thr.push(Thr { st: St::Free, prio: 0, entry: 0, arg: 0, stack: 0, stack_size: 0, gp: 0, wake: 0, ctx: None, started: true, ret: 0 });
    thr.push(Thr { st: St::Running, prio: 1, entry: 0, arg: 0, stack: 0, stack_size: 0, gp: 0, wake: 0, ctx: None, started: true, ret: 0 }); // main thread id 1
    *g = Some(Sched { thr, sema: vec![Sema { used: false, count: 0, max: 0, waitq: VecDeque::new() }], cur: 1 });
}
fn pick(s: &Sched) -> Option<usize> {
    let mut best: Option<usize> = None;
    for (i, t) in s.thr.iter().enumerate() { if t.st == St::Ready || t.st == St::Running { if best.map_or(true, |b| t.prio < s.thr[b].prio) { best = Some(i); } } }
    best
}
/// Switch to the best runnable thread. Called with the lock held on entry; blocks the calling host thread until it is current again.
unsafe fn resched(mut g: std::sync::MutexGuard<'static, Option<Sched>>, me: usize) {
    loop {
        let s = g.as_mut().unwrap();
        // mark running thread as ready if still running
        if s.thr[me].st == St::Running { s.thr[me].st = St::Ready; }
        match pick(s) {
            Some(n) => {
                if n != me || s.cur != me {
                    s.thr[me].ctx = Some(save_ctx());
                    if s.thr[me].st == St::Ready && n == me {}
                    s.cur = n; s.thr[n].st = St::Running;
                    if !s.thr[n].started { s.thr[n].started = true; spawn_host(n); }
                    else if let Some(c) = s.thr[n].ctx.clone() { if n != me { /* regs loaded by n itself on wake */ let _ = c; } }
                    CV.notify_all();
                    // wait until we are current again
                    while g.as_ref().unwrap().cur != me || g.as_ref().unwrap().thr[me].st == St::Free { 
                        if g.as_ref().unwrap().thr[me].st == St::Free { return; }
                        g = CV.wait(g).unwrap(); }
                    let c = g.as_ref().unwrap().thr[me].ctx.clone(); if let Some(c) = c { load_ctx(&c); }
                    return;
                } else { s.thr[me].st = St::Running; return; }
            }
            None => { // idle: wait for an interrupt (vblank) to make something runnable
                IDLE_N += 1; if IDLE_N == 1500 { for (i, t) in s.thr.iter().enumerate() { eprintln!("IDLE thr{} st={:?} prio={} entry={:x}", i, t.st, t.prio, t.entry); } for (i, m) in s.sema.iter().enumerate() { if m.used { eprintln!("IDLE sema{} count={} waiters={:?}", i, m.count, m.waitq); } } }
                drop(g);
                std::thread::sleep(std::time::Duration::from_micros(2000));
                crate::sys::run_irqs();
                g = SCHED.lock().unwrap();
            }
        }
    }
}
unsafe fn spawn_host(id: usize) {
    let b = std::thread::Builder::new().stack_size(24 << 20);
    b.spawn(move || {
        let (entry, arg, gp, sp) = { let g = SCHED.lock().unwrap(); let t = &g.as_ref().unwrap().thr[id]; (t.entry, t.arg, t.gp, t.stack + t.stack_size) };
        // wait to be current
        { let mut g = SCHED.lock().unwrap(); while g.as_ref().unwrap().cur != id { g = CV.wait(g).unwrap(); } }
        R = [0; 32]; RH = [0; 32];
        R[4] = arg as u64; R[28] = gp as u64; R[29] = (sp - 0x10) as u64; R[31] = 0; 
        ps2_call_entry(entry);
        thread_exit(id);
    }).unwrap();
}
unsafe fn ps2_call_entry(e: u32) { ps2_call(e); }
unsafe fn thread_exit(id: usize) {
    let mut g = SCHED.lock().unwrap();
    { let s = g.as_mut().unwrap(); s.thr[id].st = St::Dormant; s.thr[id].started = false; s.thr[id].ctx = None; }
    // schedule someone else; this host thread then ends
    let s = g.as_mut().unwrap();
    loop {
        match pick(s) {
            Some(n) => { s.cur = n; s.thr[n].st = St::Running; if !s.thr[n].started { s.thr[n].started = true; spawn_host(n); } CV.notify_all(); return; }
            None => { drop(g); std::thread::sleep(std::time::Duration::from_micros(2000)); run_irqs(); g = SCHED.lock().unwrap(); return thread_exit_idle(g); }
        }
    }
}
unsafe fn thread_exit_idle(mut g: std::sync::MutexGuard<'static, Option<Sched>>) {
    loop { let s = g.as_mut().unwrap(); if let Some(n) = pick(s) { s.cur = n; s.thr[n].st = St::Running; if !s.thr[n].started { s.thr[n].started = true; spawn_host(n); } CV.notify_all(); return; }
        drop(g); std::thread::sleep(std::time::Duration::from_micros(2000)); run_irqs(); g = SCHED.lock().unwrap(); }
}
fn cur_id() -> usize { SCHED.lock().unwrap().as_ref().unwrap().cur }

// ---- interrupts: vblank tick
static mut VSYNC_FLAGS: (u32, u32) = (0, 0);
pub static mut VBLANKS: u64 = 0;
static mut NEXT_VBL: Option<Instant> = None;
pub unsafe fn run_irqs() {
    let now = Instant::now();
    let nv = NEXT_VBL.get_or_insert(now + std::time::Duration::from_micros(16667));
    if now >= *nv {
        *nv += std::time::Duration::from_micros(16667); if now > *nv { *nv = now + std::time::Duration::from_micros(16667); }
        VBLANKS += 1; crate::iop::pad_vblank(); crate::hw::GS_CSR |= 8; crate::hw::INTC_STAT |= 0xc; crate::gs::gs().vsync();
        if VSYNC_FLAGS.0 != 0 { wr32(VSYNC_FLAGS.0, 1); }
        if VSYNC_FLAGS.1 != 0 { wr32(VSYNC_FLAGS.1, 0x2000_0000 | (VBLANKS as u32 & 1) << 13); }
        if IE { fire_intc(2); fire_intc(3); } // VBLANK_START=2, VBLANK_END=3
    }
    if IE { crate::iop::deliver(); }
    if IE && crate::hw::DMAC_PEND != 0 { let p = crate::hw::DMAC_PEND; crate::hw::DMAC_PEND = 0; for ch in 0..10 { if p & (1 << ch) != 0 { fire_dmac(ch); } } }
}
pub unsafe fn fire_dmac(ch: u32) {
    let hs: Vec<(u32, u32, u32, u32)> = HANDLERS.iter().cloned().filter(|h| h.0 == (0x100 | ch)).collect();
    for h in hs { let saved = save_ctx(); R[4] = ch as u64; R[5] = h.2 as u64; R[6] = 0; R[29] = R[29].wrapping_sub(0x400) & !0xf; ps2_call(h.1); load_ctx(&saved); }
}
unsafe fn fire_intc(cause: u32) {
    let hs: Vec<(u32, u32, u32, u32)> = HANDLERS.iter().cloned().filter(|h| h.0 == cause).collect();
    for h in hs { if ENABLED_INTC & (1 << cause) != 0 {
        let saved = save_ctx();
        R[4] = cause as u64; R[5] = 0; R[6] = h.2 as u64; R[29] = R[29].wrapping_sub(0x400) & !0xf;
        ps2_call(h.1);
        load_ctx(&saved);
    } }
}
static mut ENABLED_INTC: u32 = 0;
#[no_mangle] pub unsafe extern "C" fn ps2_poll() { irq_pending = 0; run_irqs(); }
pub unsafe fn start_irq_timer() { std::thread::spawn(|| loop { std::thread::sleep(std::time::Duration::from_micros(4000)); irq_pending = 1; }); }

pub static mut REBOOT_PENDING: bool = false;
pub static mut SIFREG: [u32; 32] = { let mut r = [0u32; 32]; r[4] = 0x70000; r }; // SMFLAG: SIFINIT|BOOTEND|CMDINIT
static mut NEXT_HID: u32 = 1;
#[no_mangle]
pub unsafe extern "C" fn ps2_syscall(pc: u32) {
    let n = R[3] as i32; let num = n.unsigned_abs() as usize;
    let a = [R[4] as u32, R[5] as u32, R[6] as u32, R[7] as u32];
    if SYSLOG { eprintln!("syscall {:#x} a0={:x} a1={:x} a2={:x} a3={:x} @{:08x}", num, a[0], a[1], a[2], a[3], pc);
        if num == 0x44 && a[0] == 0 { let sp = R[29] as u32; let mut v = vec![]; for i in 0..96 { let x = rd32(sp + i * 4); if x >= 0x100000 && x < 0x429380 && x & 3 == 0 { v.push(format!("{:x}", x)); } } eprintln!("   WaitSema(0) ra={:x} gp616={:x} gp7620={:x} gp7624={:x} gp7628={:x} gp5404={:x} stack-ra: {}", R[31] as u32, rd32(R[28] as u32+616), rd32(R[28] as u32+7620), rd32(R[28] as u32+7624), rd32(R[28] as u32+7628), rd32(R[28] as u32+5404), v.join(" ")); } }
    if num == 0x83 { // game-installed memory word finder: HLE (bounded to real RAM)
        let lo = a[0] & 0x1fffffff; let hi = (a[1] & 0x1fffffff).min(EE_RAM as u32); let mut found = 0u32;
        if a[0] >= 0x1000 { let mut p = lo & !3; while p + 4 <= hi { if rd32(p) == a[2] { found = p | (a[0] & 0xe0000000); break; } p += 4; } }
        R[2] = found as u64; return; }
    if num < 256 && SYSCALL_H[num] != 0 && !matches!(num, 0x74) { ps2_call(SYSCALL_H[num]); return; }
    let mut g_ret: Option<u64> = None;
    let me = cur_id();
    match num {
        0x3c => { let (stack, size) = (a[1], a[2]); let sp = (if stack == 0xffffffff { 0x02000000 } else { stack + size }) - 0x2a0; R[28] = a[0] as u64; g_ret = Some(sp as u64); }
        0x3d => g_ret = Some(a[0] as u64),
        0x77 => { let mut cnt = a[1]; let mut p = a[0]; while cnt > 0 { let (src, dst, sz, at) = (rd32(p), rd32(p+4), rd32(p+8), rd32(p+12)); crate::iop::sif_dma(src, dst, sz, at); p += 16; cnt -= 1; } g_ret = Some(1); }
        0x6b => g_ret = Some(0),
        0x76 | 0x78 => g_ret = Some(-1i64 as u64),
        0x79 => { let i = if a[0] >= 0x80000000 { (a[0] & 0xf) as usize + 16 } else { (a[0] & 0xf) as usize }; if i == 4 { SIFREG[4] &= !a[1]; } else { SIFREG[i] = a[1]; } g_ret = Some(0); }
        0x7a => { if a[0] == 4 && REBOOT_PENDING { REBOOT_PENDING = false; SIFREG[4] |= 0x70000; } let i = if a[0] >= 0x80000000 { (a[0] & 0xf) as usize + 16 } else { (a[0] & 0xf) as usize }; g_ret = Some(SIFREG[i] as u64); }
        0x7c if a[0] == 0x10 => { eprintln!("[kputs] {}", cstr(rd32(a[1]))); { let sp = R[29] as u32; let mut v = vec![]; for i in 0..400 { let x = rd32(sp + i * 4); if x >= 0x100000 && x < 0x429380 && x & 3 == 0 { v.push(format!("{:x}", x)); } } eprintln!("   stack: {}", v.join(" ")); } g_ret = Some(0); }
        0x7c => g_ret = Some(if a[0] == 3 || a[0] == 4 { (-1i64) as u64 } else { 0 }),
        0x64 | 0x65 | 0x70 | 0x71 => g_ret = Some(0),
        0x74 => { let old = SYSCALL_H[a[0] as usize & 255]; SYSCALL_H[a[0] as usize & 255] = a[1]; wr32(0x11000 + (a[0] & 255) * 4, a[1]); g_ret = Some(old as u64); }
        0x7f => { let sp = R[29] as u32; let mut v = vec![]; for i in 0..200 { let x = rd32(sp + i * 4); if x >= 0x100000 && x < 0x429380 && x & 3 == 0 { v.push(format!("{:x}", x)); } } eprintln!("GetMemSize stack-ra: {}", v.join(" ")); g_ret = Some(0x2000000) }
        0x14 => { ENABLED_INTC |= 1 << a[0]; g_ret = Some(1); }
        0x15 => { ENABLED_INTC &= !(1 << a[0]); g_ret = Some(1); }
        0x16 | 0x17 => g_ret = Some(1),
        0x10 => { let id = NEXT_HID; NEXT_HID += 1; HANDLERS.push((a[0], a[1], a[3], id)); g_ret = Some(id as u64); }
        0x12 => { let id = NEXT_HID; NEXT_HID += 1; HANDLERS.push((0x100 | a[0], a[1], a[3], id)); g_ret = Some(id as u64); }
        0x11 | 0x13 => { HANDLERS.retain(|h| h.3 != a[1] && h.3 != a[0]); g_ret = Some(0); }
        0x73 => { VSYNC_FLAGS = (a[0], a[1]); g_ret = Some(0); }
        0x02 => g_ret = Some(0),
        0x04 => { dbg_strings(); { let sp = R[29] as u32; let mut v = vec![]; for i in 0..300 { let x = rd32(sp + i * 4); if x >= 0x100000 && x < 0x429380 && x & 3 == 0 { v.push(format!("{:x}", x)); } } eprintln!("Exit() called ra={:08x} sp={:08x} stack-ra: {}", R[31] as u32, R[29] as u32, v.join(" ")); } std::process::exit(0); }
        // ---- threads
        0x20 => { let p = a[0]; let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap();
            let t = Thr { st: St::Dormant, prio: rd32(p + 20) as i32, entry: rd32(p + 4), arg: 0, stack: rd32(p + 8), stack_size: rd32(p + 12), gp: rd32(p + 16), wake: 0, ctx: None, started: false, ret: 0 };
            s.thr.push(t); g_ret = Some((s.thr.len() - 1) as u64); }
        0x21 => { let mut g = SCHED.lock().unwrap(); g.as_mut().unwrap().thr[a[0] as usize].st = St::Free; g_ret = Some(a[0] as u64); }
        0x22 => { let id = a[0] as usize; { let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap(); s.thr[id].arg = a[1]; s.thr[id].st = St::Ready; s.thr[id].started = false;
            let must = s.thr[id].prio < s.thr[s.cur].prio; if must { resched_cur(g); } } g_ret = Some(id as u64); }
        0x23 | 0x24 => { thread_exit_now(me); return; }
        0x25 => { let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap(); s.thr[a[0] as usize].st = St::Dormant; s.thr[a[0] as usize].started = false; g_ret = Some(a[0] as u64); }
        0x29 => { let id = if a[0] == 0 { me } else { a[0] as usize }; let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap(); let old = s.thr[id].prio; s.thr[id].prio = a[1] as i32; resched_cur(g); g_ret = Some(old as u64); }
        0x2b => { let g = SCHED.lock().unwrap(); resched_cur(g); g_ret = Some(0); }
        0x2f => g_ret = Some(me as u64),
        0x30 | 0x31 => { let id = if a[0] == 0 { me } else { a[0] as usize }; let (pr, en, stk, ssz, gp) = { let g = SCHED.lock().unwrap(); let t = &g.as_ref().unwrap().thr[id]; (t.prio, t.entry, t.stack, t.stack_size, t.gp) };
            let p = a[1]; if p != 0 { for i in 0..16 { wr32(p + i * 4, 0); } wr32(p + 8, 1); wr32(p + 12, en); wr32(p + 16, stk); wr32(p + 20, ssz); wr32(p + 24, gp); wr32(p + 28, pr as u32); wr32(p + 32, pr as u32); } g_ret = Some(0); }
        0x4a => { IMR = rd32(a[0]) as u64 | ((rd32(a[0] + 4) as u64) << 32); g_ret = Some(0); }
        0x4b => { wr32(a[0], IMR as u32); wr32(a[0] + 4, (IMR >> 32) as u32); g_ret = Some(0); }
        0x32 => { let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap(); if s.thr[me].wake > 0 { s.thr[me].wake -= 1; } else { s.thr[me].st = St::Sleep; resched_cur(g); } g_ret = Some(0); }
        0x33 | 0x34 => { let id = a[0] as usize; let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap(); if s.thr[id].st == St::Sleep { s.thr[id].st = St::Ready; if num == 0x33 { resched_cur(g); } } else { s.thr[id].wake += 1; } g_ret = Some(0); }
        0x35 => g_ret = Some(0),
        // ---- semaphores
        0x40 => { let p = a[0]; let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap(); s.sema.push(Sema { used: true, count: rd32(p + 8) as i32, max: rd32(p + 4) as i32, waitq: VecDeque::new() }); g_ret = Some((s.sema.len() - 1) as u64); }
        0x41 => { let mut g = SCHED.lock().unwrap(); g.as_mut().unwrap().sema[a[0] as usize].used = false; g_ret = Some(a[0] as u64); }
        0x42 | 0x43 => { let id = a[0] as usize; let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap();
            if id >= s.sema.len() || !s.sema[id].used { g_ret = Some((-1i64) as u64); } else
            if let Some(t) = s.sema[id].waitq.pop_front() { s.thr[t].st = St::Ready; if num == 0x42 { resched_cur(g); } } else { s.sema[id].count += 1; }
            if g_ret.is_none() { g_ret = Some(id as u64); } }
        0x44 => { let id = a[0] as usize; let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap();
            if id >= s.sema.len() || !s.sema[id].used { g_ret = Some((-1i64) as u64); } else
            if s.sema[id].count > 0 { s.sema[id].count -= 1; } else { s.sema[id].waitq.push_back(me); s.thr[me].st = St::WaitSema(id); resched_cur(g); }
            if g_ret.is_none() { g_ret = Some(id as u64); } }
        0x45 | 0x46 => { let id = a[0] as usize; let mut g = SCHED.lock().unwrap(); let s = g.as_mut().unwrap(); if id < s.sema.len() && s.sema[id].used && s.sema[id].count > 0 { s.sema[id].count -= 1; g_ret = Some(id as u64); } else { g_ret = Some((-1i64) as u64); } }
        _ => { eprintln!("UNIMPLEMENTED syscall {:#x} a0={:x} a1={:x} a2={:x} a3={:x} @{:08x} ra={:08x}", num, a[0], a[1], a[2], a[3], pc, R[31] as u32); }
    }
    R[2] = g_ret.unwrap_or(0);
}
unsafe fn resched_cur(g: std::sync::MutexGuard<'static, Option<Sched>>) { let me = g.as_ref().unwrap().cur; resched(g, me); }
unsafe fn thread_exit_now(me: usize) {
    if me == 1 { eprintln!("main thread exited"); std::process::exit(0); }
    thread_exit(me);
    // never return into the exited thread's code: park this host thread forever
    loop { std::thread::park(); }
}

pub unsafe fn irq_pending_set() { irq_pending = 1; }
pub unsafe fn irq_poke() { irq_pending = 1; }

static mut IMR: u64 = 0;

static mut IDLE_N: u32 = 0;

unsafe fn dbg_strings() {
    let ram = std::slice::from_raw_parts(EE, EE_RAM);
    let pats: [&[u8]; 8] = [b"attempt to", b"bad argument", b"error", b"cannot", b"not enough", b".lua", b"stack overflow", b"nil value"];
    let mut shown = 0;
    for pat in pats.iter() {
        let mut i = 0x600000usize;
        while i + pat.len() < ram.len() && shown < 40 {
            if &ram[i..i + pat.len()] == *pat {
                let mut a = i; while a > 0 && ram[a - 1] >= 32 && ram[a - 1] < 127 && i - a < 120 { a -= 1; }
                let mut b = i; while b < ram.len() && ram[b] >= 32 && ram[b] < 127 && b - i < 200 { b += 1; }
                eprintln!("[dbgstr {:08x}] {}", a, String::from_utf8_lossy(&ram[a..b])); shown += 1; i = b;
            } else { i += 1; }
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn lua_throw_dbg(l: u32, code: u64) {
    eprintln!("[luathrow] L={:08x} code={} errorJmp={:08x}", l, code as i32, rd32(l + 80));
    let ok = |a: u32| a >= 0x100000 && a < 0x1fff000;
    for i in 0..60u32 {
        let w = rd32(l + i * 4);
        for p in [w, w.wrapping_sub(16)] {
            if !ok(p) || !ok(p + 16) { continue; }
            if rd32(p + 8) == 4 {
                let ts = rd32(p);
                if ok(ts) && ok(ts + 16) { let len = rd32(ts + 12); if len > 0 && len < 600 { let b: Vec<u8> = (0..len).map(|k| *EE.add(((ts + 16 + k) & 0x1ffffff) as usize)).collect();
                    if b.iter().all(|c| *c >= 32 && *c < 127 || *c == 10) { eprintln!("[luathrow] L+{}*4 -> {:08x} str: {}", i, p, String::from_utf8_lossy(&b)); } } }
            }
        }
    }
}
