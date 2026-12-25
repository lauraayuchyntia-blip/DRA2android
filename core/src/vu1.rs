//! VU1 microprogram execution (not implemented yet: counts and logs program starts so we know what the game needs).
use crate::vif::Vif;
static mut LOGGED: u32 = 0;
static mut PCS: Vec<u32> = Vec::new();
pub unsafe fn run(pc: u32, _v: &mut Vif) {
    if !PCS.contains(&pc) && PCS.len() < 64 { PCS.push(pc); if LOGGED < 40 { LOGGED += 1; eprintln!("[vu1] microprogram start pc={:x} (not emulated yet)", pc); } }
}
pub unsafe fn micro_changed(_id: usize) {}
