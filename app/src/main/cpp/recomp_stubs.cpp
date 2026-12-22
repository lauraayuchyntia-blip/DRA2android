#include "recomp_stubs.h"

namespace dra2 {

namespace {
constexpr RecompStubEntry kStubs[] = {
    { "sceGsResetGraph", 0x003F0120u, RecompStubCategory::Gs, RecompStubStatus::GsHleReady },
    { "sceGsSyncV", 0x003F02C0u, RecompStubCategory::Gs, RecompStubStatus::GsHleReady },
    { "sceGsSetDefStoreImage", 0x003F0358u, RecompStubCategory::Gs, RecompStubStatus::GsHleReady },
    { "sceGsExecStoreImage", 0x003F0498u, RecompStubCategory::Gs, RecompStubStatus::GsHleReady },
    { "sceDmaGetChan", 0x003F0C90u, RecompStubCategory::Dma, RecompStubStatus::GsHleReady },
    { "sceDmaSend", 0x003F0CC8u, RecompStubCategory::Dma, RecompStubStatus::GsHleReady },
    { "sceDmaPause", 0x003F0D50u, RecompStubCategory::Dma, RecompStubStatus::GsHleReady },
    { "sceCdSyncS", 0x003F1030u, RecompStubCategory::Cd, RecompStubStatus::IsoHookReady },
    { "sceCdInit", 0x003F1210u, RecompStubCategory::Cd, RecompStubStatus::IsoHookReady },
    { "sceCdDiskReady", 0x003F16E8u, RecompStubCategory::Cd, RecompStubStatus::IsoHookReady },
    { "sceCdMmode", 0x003F18F0u, RecompStubCategory::Cd, RecompStubStatus::IsoHookReady },
    { "sceCdReadClock", 0x003F19C0u, RecompStubCategory::Cd, RecompStubStatus::IsoHookReady },
    { "sceMcInit", 0x003F1AB8u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcOpen", 0x003F1CB0u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcMkdir", 0x003F1DD8u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcClose", 0x003F1E10u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "mceIntrReadFixAlign", 0x003F1ED0u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcRead", 0x003F1F68u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcWrite", 0x003F2080u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcSync", 0x003F21F8u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "mceGetInfoApdx", 0x003F22C0u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcGetInfo", 0x003F2318u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcGetDir", 0x003F2498u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcFormat", 0x003F25F0u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcDelete", 0x003F26C0u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcUnformat", 0x003F27F8u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "sceMcGetEntSpace", 0x003F28C8u, RecompStubCategory::Mc, RecompStubStatus::AndroidSaveReady },
    { "scePadInit", 0x003F2AF0u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadInit2", 0x003F2C30u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadPortOpen", 0x003F2CD0u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadGetDmaStr", 0x003F2EB8u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadRead", 0x003F2F18u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadGetState", 0x003F3080u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadSetReqState", 0x003F3100u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadInfoAct", 0x003F3170u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadInfoMode", 0x003F3298u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadSetMainMode", 0x003F33D0u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadSetActDirect", 0x003F3488u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadSetActAlign", 0x003F3548u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadGetButtonMask", 0x003F3620u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadSetButtonInfo", 0x003F36D8u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadInfoPressMode", 0x003F3788u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadEnterPressMode", 0x003F37E8u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadGetSlotMax", 0x003F3858u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "scePadGetModVersion", 0x003F38C0u, RecompStubCategory::Pad, RecompStubStatus::TouchPadReady },
    { "sceVpu0Reset", 0x003F3D38u, RecompStubCategory::Vpu, RecompStubStatus::StubTracked },
    { "__ieee754_rem_pio2f", 0x003F7198u, RecompStubCategory::Math, RecompStubStatus::NativeHost },
    { "__kernel_cosf", 0x003F76B0u, RecompStubCategory::Math, RecompStubStatus::NativeHost },
    { "__kernel_sinf", 0x003F8158u, RecompStubCategory::Math, RecompStubStatus::NativeHost },
    { "exit", 0x003F9860u, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "memcmp", 0x003FD7C8u, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "memcpy", 0x003FD85Cu, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "memmove", 0x003FD90Cu, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "memset", 0x003FDA10u, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "rand", 0x00400D38u, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "strcasecmp", 0x00401F18u, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "strrchr", 0x00402548u, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "write", 0x00408B68u, RecompStubCategory::Fs, RecompStubStatus::StubTracked },
    { "read", 0x00408BE8u, RecompStubCategory::Fs, RecompStubStatus::StubTracked },
    { "_sceSDC", 0x00408D60u, RecompStubCategory::Cache, RecompStubStatus::NativeHost },
    { "_sceIDC", 0x00408E90u, RecompStubCategory::Cache, RecompStubStatus::NativeHost },
    { "InitThread", 0x00409238u, RecompStubCategory::Kernel, RecompStubStatus::StubTracked },
    { "iWakeupThread", 0x00409310u, RecompStubCategory::Kernel, RecompStubStatus::StubTracked },
    { "sceTtyHandler", 0x00409548u, RecompStubCategory::Tty, RecompStubStatus::StubTracked },
    { "sceTtyWrite", 0x004096E0u, RecompStubCategory::Tty, RecompStubStatus::StubTracked },
    { "sceTtyRead", 0x00409858u, RecompStubCategory::Tty, RecompStubStatus::StubTracked },
    { "sceTtyInit", 0x00409928u, RecompStubCategory::Tty, RecompStubStatus::StubTracked },
    { "_printf", 0x00409D10u, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "scePrintf", 0x0040A340u, RecompStubCategory::Libc, RecompStubStatus::NativeHost },
    { "sceSifInitCmd", 0x0040A3F8u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifExitCmd", 0x0040A678u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifAddCmdHandler", 0x0040A6B0u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifRemoveCmdHandler", 0x0040A728u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "_sceSifSendCmd", 0x0040A778u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifSendCmd", 0x0040A8B0u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "_sceSifCmdIntrHdlr", 0x0040A930u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifWriteBackDCache", 0x0040AA78u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifInitRpc", 0x0040AB28u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "_sceRpcGetFPacket", 0x0040ADB8u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "_sceRpcGetFPacket2", 0x0040ADE8u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifBindRpc", 0x0040B168u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifCallRpc", 0x0040B338u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifCheckStatRpc", 0x0040B530u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifSetRpcQueue", 0x0040B570u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifRegisterRpc", 0x0040B608u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifGetNextRequest", 0x0040B6E0u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifExecRequest", 0x0040B738u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifRpcLoop", 0x0040B900u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "_sceFsSemInit", 0x0040BE50u, RecompStubCategory::Fs, RecompStubStatus::StubTracked },
    { "sceFsInit", 0x0040BF30u, RecompStubCategory::Fs, RecompStubStatus::StubTracked },
    { "sceFsReset", 0x0040C1C8u, RecompStubCategory::Fs, RecompStubStatus::StubTracked },
    { "sceOpen", 0x0040C200u, RecompStubCategory::Fs, RecompStubStatus::StubTracked },
    { "sceClose", 0x0040C488u, RecompStubCategory::Fs, RecompStubStatus::StubTracked },
    { "sceSifInitIopHeap", 0x0040C668u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifAllocSysMemory", 0x0040C6F0u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifLoadFileReset", 0x0040C918u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "_sceSifLoadModule", 0x0040C960u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifResetIop", 0x0040CBD0u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifSyncIop", 0x0040CD28u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "sceSifRebootIop", 0x0040CD78u, RecompStubCategory::Sif, RecompStubStatus::StubTracked },
    { "InitAlarm", 0x0040D390u, RecompStubCategory::Kernel, RecompStubStatus::StubTracked },
    { "sceDeci2Open", 0x0040E3E8u, RecompStubCategory::Deci2, RecompStubStatus::StubTracked },
    { "sceDeci2ReqSend", 0x0040E438u, RecompStubCategory::Deci2, RecompStubStatus::StubTracked },
    { "sceDeci2Poll", 0x0040E468u, RecompStubCategory::Deci2, RecompStubStatus::StubTracked },
    { "sceDeci2ExRecv", 0x0040E498u, RecompStubCategory::Deci2, RecompStubStatus::StubTracked },
    { "sceDeci2ExSend", 0x0040E4D0u, RecompStubCategory::Deci2, RecompStubStatus::StubTracked },
    { "InitTLB", 0x0040E688u, RecompStubCategory::Kernel, RecompStubStatus::StubTracked },
    { "__divdi3", 0x0040EA20u, RecompStubCategory::Math, RecompStubStatus::NativeHost },
};
} // namespace

const RecompStubEntry* recompStubTable(size_t& out_count) {
    out_count = sizeof(kStubs) / sizeof(kStubs[0]);
    return kStubs;
}

const RecompStubEntry* recompFindStubByName(std::string_view name) {
    for (const auto& s : kStubs) {
        if (name == s.name) {
            return &s;
        }
    }
    return nullptr;
}

const RecompStubEntry* recompFindStubByAddress(uint32_t vaddr) {
    for (const auto& s : kStubs) {
        if (s.vaddr == vaddr) {
            return &s;
        }
    }
    return nullptr;
}

size_t recompCountStubsByCategory(RecompStubCategory category) {
    size_t n = 0;
    for (const auto& s : kStubs) {
        if (s.category == category) {
            ++n;
        }
    }
    return n;
}

size_t recompCountStubsByStatus(RecompStubStatus status) {
    size_t n = 0;
    for (const auto& s : kStubs) {
        if (s.status == status) {
            ++n;
        }
    }
    return n;
}

const char* recompStubCategoryName(RecompStubCategory category) {
    switch (category) {
        case RecompStubCategory::Gs:     return "GS";
        case RecompStubCategory::Dma:    return "DMA";
        case RecompStubCategory::Cd:     return "CD/DVD";
        case RecompStubCategory::Mc:     return "MemoryCard";
        case RecompStubCategory::Pad:    return "Pad";
        case RecompStubCategory::Vpu:    return "VU/VPU";
        case RecompStubCategory::Sif:    return "SIF/RPC";
        case RecompStubCategory::Fs:     return "FS";
        case RecompStubCategory::Tty:    return "TTY";
        case RecompStubCategory::Deci2:  return "DECI2";
        case RecompStubCategory::Kernel: return "Kernel";
        case RecompStubCategory::Cache:  return "Cache";
        case RecompStubCategory::Math:   return "Math";
        case RecompStubCategory::Libc:   return "Libc";
    }
    return "Unknown";
}

const char* recompStubStatusName(RecompStubStatus status) {
    switch (status) {
        case RecompStubStatus::StubTracked:      return "Tracked";
        case RecompStubStatus::GsHleReady:       return "GS-HLE Ready";
        case RecompStubStatus::IsoHookReady:     return "ISO Hook Ready";
        case RecompStubStatus::AndroidSaveReady: return "Android Save Ready";
        case RecompStubStatus::TouchPadReady:    return "TouchPad Ready";
        case RecompStubStatus::NativeHost:       return "Native Host";
    }
    return "Unknown";
}

} // namespace dra2
