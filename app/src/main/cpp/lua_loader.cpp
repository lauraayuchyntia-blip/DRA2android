#include "lua_loader.h"

#include <cstring>

namespace dra2 {

namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}
} // namespace

std::vector<LuaScript> extractLuaScripts(const ResArchive& archive) {
    std::vector<LuaScript> out;
    auto indices = archive.findEntriesByTag("lua!");
    out.reserve(indices.size());
    for (size_t idx : indices) {
        uint32_t sz = 0;
        const uint8_t* ptr = archive.entryData(idx, sz);
        if (!ptr || sz <= 8) continue;
        LuaScript s;
        s.entry_index = idx;
        s.declared_size = readLe32(ptr);
        const char* txt = reinterpret_cast<const char*>(ptr + 8);
        uint32_t len = sz - 8;
        s.source.assign(txt, len);
        out.push_back(std::move(s));
    }
    return out;
}

} // namespace dra2
