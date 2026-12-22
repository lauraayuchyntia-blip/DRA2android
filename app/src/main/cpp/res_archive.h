#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dra2 {

struct ResTagInfo {
    char fourcc[5]{};
    uint32_t meta = 0;
};

struct ResEntry {
    char fourcc[5]{};
    uint32_t rel_offset = 0;
    uint32_t size = 0;
    uint32_t flags = 0;
    uint32_t name_ref = 0;
};

// Verified parser for Digimon Rumble Arena 2 (SLUS_210.67) "res\n" v0x00020007 archives.
class ResArchive {
public:
    bool parse(std::vector<uint8_t>&& raw_bytes);
    bool isValid() const { return valid_; }
    uint32_t version() const { return version_; }
    const std::string& lastError() const { return last_error_; }
    const std::vector<ResTagInfo>& tags() const { return tags_; }
    const std::vector<ResEntry>& entries() const { return entries_; }
    const std::vector<std::string>& strings() const { return strings_; }

    std::vector<size_t> findEntriesByTag(const char* fourcc) const;
    const uint8_t* entryData(size_t index, uint32_t& out_size) const;
    size_t resolveSelfRelTarget(size_t entry_index, uint32_t field_offset, const char* expected_fourcc = nullptr) const;

private:
    bool valid_ = false;
    uint32_t version_ = 0;
    uint32_t data_off_ = 0;
    uint32_t data_size_ = 0;
    std::vector<uint8_t> buffer_;
    std::vector<ResTagInfo> tags_;
    std::vector<ResEntry> entries_;
    std::vector<std::string> strings_;
    std::string last_error_;
};

} // namespace dra2
