#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace dra2 {

struct IsoEntry {
    std::string path;      // uppercase normalized ISO path, e.g. "CHARACTE/AGUMONEN.RES"
    uint32_t lba = 0;
    uint32_t size = 0;
    bool is_dir = false;
};

class Iso9660Reader {
public:
    Iso9660Reader() = default;

    bool openFd(int fd);
    bool isOpen() const { return fd_ >= 0 && !entries_.empty(); }
    const std::string& volumeId() const { return volume_id_; }
    const std::string& lastError() const { return last_error_; }

    const IsoEntry* find(const std::string& path) const;
    bool readFile(const std::string& path, std::vector<uint8_t>& out) const;
    std::vector<std::string> listResFiles() const;

    // Logical-to-physical mapping loaded from FILEMAP.TXT (if present).
    bool loadFileMap();
    std::string resolveLogical(const std::string& logical_path) const;

private:
    bool readSectors(uint32_t lba, uint32_t byte_len, uint8_t* dst) const;
    bool scanDirectory(uint32_t lba, uint32_t size, const std::string& prefix, int depth);
    static std::string normalizePath(const std::string& raw);

    int fd_ = -1;
    std::string volume_id_;
    std::string last_error_;
    std::vector<IsoEntry> entries_;
    std::unordered_map<std::string, size_t> index_;
    std::unordered_map<std::string, std::string> filemap_;
};

} // namespace dra2
