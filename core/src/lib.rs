#![allow(static_mut_refs, non_upper_case_globals, dead_code, clippy::missing_safety_doc)]
pub mod cpu;
pub mod hw;
pub mod sys;
pub mod iop;
pub mod vu0;
pub mod iso;
pub mod perf;
pub mod gs;
pub mod vif;
pub mod vu1;
#[cfg(any(target_os = "android", feature = "gl_check"))]
pub mod gl;

extern "C" {
    pub static mut R: [u64; 32];
    pub static mut RH: [u64; 32];
    pub static mut HI: u64;
    pub static mut LO: u64;
    pub static mut HI1: u64;
    pub static mut LO1: u64;
    pub static mut SA: u32;
    pub static mut F: [f32; 32];
    pub static mut ACC: f32;
    pub static mut FC: i32;
    pub static mut EE: *mut u8;
    pub static mut SPR: [u8; 16384];
    pub static mut irq_pending: i32;
    pub fn ftab_init();
    pub fn ps2_call(addr: u32) -> i32;
}

pub const EE_RAM: usize = 32 << 20;

#[inline(always)]
pub unsafe fn rd32(a: u32) -> u32 { std::ptr::read_unaligned(EE.add((a & 0x1ffffff) as usize) as *const u32) }
#[inline(always)]
pub unsafe fn wr32(a: u32, v: u32) { std::ptr::write_unaligned(EE.add((a & 0x1ffffff) as usize) as *mut u32, v) }
pub unsafe fn cstr(a: u32) -> String {
    let mut s = Vec::new();
    let mut p = (a & 0x1ffffff) as usize;
    while p < EE_RAM && *EE.add(p) != 0 && s.len() < 512 { s.push(*EE.add(p)); p += 1; }
    String::from_utf8_lossy(&s).into_owned()
}

/// Boot: map RAM, load ELF, run the recompiled entry point.
pub unsafe fn boot(elf: &[u8]) -> Result<u32, String> {
    use std::ptr;
    extern "C" { fn mmap(a: *mut u8, l: usize, p: i32, f: i32, fd: i32, o: i64) -> *mut u8; }
    let m = mmap(ptr::null_mut(), EE_RAM, 3, 0x22, -1, 0);
    if m as isize == -1 { return Err("mmap failed".into()); }
    EE = m;
    ftab_init();
    if &elf[0..4] != b"\x7fELF" { return Err("not an ELF".into()); }
    let u32at = |o: usize| u32::from_le_bytes(elf[o..o + 4].try_into().unwrap());
    let entry = u32at(24);
    let phoff = u32at(28) as usize;
    let phn = u16::from_le_bytes(elf[44..46].try_into().unwrap()) as usize;
    for i in 0..phn {
        let p = phoff + i * 32;
        if u32at(p) != 1 { continue; }
        let (off, va, fs, ms) = (u32at(p + 4) as usize, u32at(p + 8), u32at(p + 16) as usize, u32at(p + 20) as usize);
        let d = EE.add((va & 0x1ffffff) as usize);
        ptr::copy_nonoverlapping(elf.as_ptr().add(off), d, fs);
        ptr::write_bytes(d.add(fs), 0, ms - fs);
    }
    Ok(entry)
}

#[cfg(target_os = "android")]
pub mod android;
