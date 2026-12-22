#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "res_archive.h"

namespace dra2 {

struct LuaScript {
    size_t entry_index = 0;
    uint32_t declared_size = 0;
    std::string source;
};

// Extracts plaintext Lua source scripts from DRA2 "lua!" RES entries (strips 8-byte prefix).
// TODO (Phase 4): Embed Lua 4.x/5.0 VM and bind CPPTypes / doresource() for live gameplay scripts.
std::vector<LuaScript> extractLuaScripts(const ResArchive& archive);

} // namespace dra2
