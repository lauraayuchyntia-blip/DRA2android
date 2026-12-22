#include "res_archive.h"

#include <cstring>
#include <limits>

namespace dra2 {

namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}
} // namespace

bool ResArchive::parse(std::vector<uint8_t>&& raw_bytes) {
    valid_ = false;
    tags_.clear();
    entries_.clear();
    strings_.clear();
    last_error_.clear();
    buffer_ = std::move(raw_bytes);

    if (buffer_.size() < 0x28) {
        last_error_ = "RES file smaller than 0x28 header";
        return false;
    }
    if (std::memcmp(buffer_.data(), "res\n", 4) != 0) {
        last_error_ = "Invalid RES magic (expected 'res\n')";
        return false;
    }

    version_ = readLe32(buffer_.data() + 0x04);
    data_off_ = readLe32(buffer_.data() + 0x08);
    data_size_ = readLe32(buffer_.data() + 0x0c);
    uint32_t tbl_off = readLe32(buffer_.data() + 0x10);
    uint32_t tbl_size = readLe32(buffer_.data() + 0x20);
    uint32_t ntypes = readLe32(buffer_.data() + 0x24);

    if (data_off_ > buffer_.size() || data_off_ + data_size_ > buffer_.size()) {
        last_error_ = "RES data block out of bounds";
        return false;
    }
    if (tbl_off + 8 > buffer_.size() || tbl_off + tbl_size > buffer_.size()) {
        last_error_ = "RES table block out of bounds";
        return false;
    }
    if (0x28 + static_cast<size_t>(ntypes) * 8 > data_off_) {
        last_error_ = "RES type tag array overflows header";
        return false;
    }

    tags_.reserve(ntypes);
    for (uint32_t i = 0; i < ntypes; ++i) {
        ResTagInfo info;
        std::memcpy(info.fourcc, buffer_.data() + 0x28 + i * 8, 4);
        info.fourcc[4] = '\0';
        info.meta = readLe32(buffer_.data() + 0x28 + i * 8 + 4);
        tags_.push_back(info);
    }

    uint32_t count = readLe32(buffer_.data() + tbl_off);
    if (tbl_off + 8 + static_cast<size_t>(count) * 20 > buffer_.size()) {
        last_error_ = "RES entry table truncated";
        return false;
    }

    entries_.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* p = buffer_.data() + tbl_off + 8 + i * 20;
        ResEntry e;
        std::memcpy(e.fourcc, p, 4);
        e.fourcc[4] = '\0';
        e.rel_offset = readLe32(p + 4);
        e.size = readLe32(p + 8);
        e.flags = readLe32(p + 12);
        e.name_ref = readLe32(p + 16);
        entries_.push_back(e);
    }

    // Parse optional strg table
    auto strg_idx = findEntriesByTag("strg");
    if (!strg_idx.empty()) {
        uint32_t sz = 0;
        const uint8_t* sd = entryData(strg_idx[0], sz);
        if (sd && sz > 0) {
            uint32_t start = 0;
            while (start < sz) {
                if (sd[start] == 0) {
                    ++start;
                    continue;
                }
                uint32_t end = start;
                while (end < sz && sd[end] != 0) ++end;
                strings_.emplace_back(reinterpret_cast<const char*>(sd + start), end - start);
                start = end + 1;
            }
        }
    }

    valid_ = true;
    return true;
}

std::vector<size_t> ResArchive::findEntriesByTag(const char* fourcc) const {
    std::vector<size_t> out;
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (std::memcmp(entries_[i].fourcc, fourcc, 4) == 0) {
            out.push_back(i);
        }
    }
    return out;
}

const uint8_t* ResArchive::entryData(size_t index, uint32_t& out_size) const {
    out_size = 0;
    if (index >= entries_.size()) return nullptr;
    const auto& e = entries_[index];
    size_t abs_off = static_cast<size_t>(data_off_) + static_cast<size_t>(e.rel_offset);
    if (abs_off + e.size > buffer_.size()) return nullptr;
    out_size = e.size;
    return buffer_.data() + abs_off;
}


size_t ResArchive::resolveSelfRelTarget(size_t entry_index, uint32_t field_offset, const char* expected_fourcc) const {
    if (!valid_ || entry_index >= entries_.size()) return std::numeric_limits<size_t>::max();
    const auto& src = entries_[entry_index];
    if (field_offset + 4u > src.size) return std::numeric_limits<size_t>::max();
    uint32_t sz = 0;
    const uint8_t* ptr = entryData(entry_index, sz);
    if (!ptr || field_offset + 4u > sz) return std::numeric_limits<size_t>::max();
    int32_t rel = 0;
    std::memcpy(&rel, ptr + field_offset, 4);
    int64_t target_rel = static_cast<int64_t>(src.rel_offset) + static_cast<int64_t>(field_offset) + static_cast<int64_t>(rel);
    if (target_rel < 0) return std::numeric_limits<size_t>::max();
    uint32_t target_u = static_cast<uint32_t>(target_rel);
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].rel_offset == target_u) {
            if (!expected_fourcc || std::strncmp(entries_[i].fourcc, expected_fourcc, 4) == 0) {
                return i;
            }
        }
    }
    return std::numeric_limits<size_t>::max();
}

} // namespace dra2
