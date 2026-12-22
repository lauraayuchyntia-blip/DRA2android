#include "recomp_bridge.h"

namespace dra2 {

bool recompInitFromIso() {
    // TODO (Phase 2): Load PS2Recomp-generated runtime state for SLUS_210.67.
    return false;
}

void recompStepFrame(uint16_t /*pad_buttons*/) {
    // TODO (Phase 2): Execute one frame of recompiled combat/update loop.
}

} // namespace dra2
