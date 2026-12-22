#include "iso9660.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <unistd.h>

namespace dra2 {

namespace {
constexpr uint32_t kSectorSize = 2048;

uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

std::string trimSpaces(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}
} // namespace

std::string Iso9660Reader::normalizePath(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if (c == '\\') c = '/';
        if (c == ';') break;
        if (c == '/' && (out.empty() || out.back() == '/')) continue;
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    while (!out.empty() && out.back() == '/') out.pop_back();
    return out;
}

bool Iso9660Reader::readSectors(uint32_t lba, uint32_t byte_len, uint8_t* dst) const {
    if (fd_ < 0) return false;
    off64_t offset = static_cast<off64_t>(lba) * static_cast<off64_t>(kSectorSize);
    uint32_t done = 0;
    while (done < byte_len) {
        ssize_t n = pread64(fd_, dst + done, byte_len - done, offset + done);
        if (n <= 0) return false;
        done += static_cast<uint32_t>(n);
    }
    return true;
}

bool Iso9660Reader::openFd(int fd) {
    fd_ = fd;
    entries_.clear();
    index_.clear();
    filemap_.clear();
    volume_id_.clear();
    last_error_.clear();

    if (fd_ < 0) {
        last_error_ = "Invalid file descriptor";
        return false;
    }

    uint8_t pvd[kSectorSize]{};
    bool found_pvd = false;
    for (uint32_t s = 16; s < 32; ++s) {
        if (!readSectors(s, kSectorSize, pvd)) break;
        if (std::memcmp(pvd + 1, "CD001", 5) != 0) break;
        if (pvd[0] == 1) {
            found_pvd = true;
            break;
        }
        if (pvd[0] == 255) break;
    }

    if (!found_pvd) {
        last_error_ = "ISO9660 Primary Volume Descriptor not found";
        return false;
    }

    volume_id_ = trimSpaces(std::string(reinterpret_cast<const char*>(pvd + 40), 32));
    uint32_t root_lba = readLe32(pvd + 156 + 2);
    uint32_t root_size = readLe32(pvd + 156 + 10);

    if (!scanDirectory(root_lba, root_size, "", 0)) {
        last_error_ = "Failed to scan ISO9660 root directory";
        return false;
    }

    loadFileMap();
    return true;
}

bool Iso9660Reader::scanDirectory(uint32_t lba, uint32_t size, const std::string& prefix, int depth) {
    if (depth > 16 || size == 0 || size > 32 * 1024 * 1024) return false;
    uint32_t padded = ((size + kSectorSize - 1) / kSectorSize) * kSectorSize;
    std::vector<uint8_t> buf(padded);
    if (!readSectors(lba, padded, buf.data())) return false;

    uint32_t pos = 0;
    while (pos < size) {
        uint8_t rec_len = buf[pos];
        if (rec_len == 0) {
            pos = ((pos / kSectorSize) + 1) * kSectorSize;
            continue;
        }
        if (pos + rec_len > padded || rec_len < 34) break;

        uint32_t entry_lba = readLe32(buf.data() + pos + 2);
        uint32_t entry_size = readLe32(buf.data() + pos + 10);
        uint8_t flags = buf[pos + 25];
        uint8_t name_len = buf[pos + 32];
        if (pos + 33 + name_len > pos + rec_len) break;

        const uint8_t* name_ptr = buf.data() + pos + 33;
        if (!(name_len == 1 && (name_ptr[0] == 0x00 || name_ptr[0] == 0x01))) {
            std::string raw_name(reinterpret_cast<const char*>(name_ptr), name_len);
            std::string full = normalizePath(prefix.empty() ? raw_name : (prefix + "/" + raw_name));
            bool is_dir = (flags & 0x02) != 0;

            IsoEntry e;
            e.path = full;
            e.lba = entry_lba;
            e.size = entry_size;
            e.is_dir = is_dir;
            index_[e.path] = entries_.size();
            entries_.push_back(e);

            if (is_dir) {
                scanDirectory(entry_lba, entry_size, full, depth + 1);
            }
        }
        pos += rec_len;
    }
    return true;
}

const IsoEntry* Iso9660Reader::find(const std::string& path) const {
    auto key = normalizePath(path);
    auto it = index_.find(key);
    if (it == index_.end()) return nullptr;
    return &entries_[it->second];
}

bool Iso9660Reader::readFile(const std::string& path, std::vector<uint8_t>& out) const {
    const IsoEntry* e = find(path);
    if (!e || e->is_dir) return false;
    out.resize(e->size);
    if (e->size == 0) return true;
    return readSectors(e->lba, e->size, out.data());
}

std::vector<std::string> Iso9660Reader::listResFiles() const {
    std::vector<std::string> res;
    for (const auto& e : entries_) {
        if (e.is_dir) continue;
        if (e.path.size() >= 4 && e.path.substr(e.path.size() - 4) == ".RES") {
            res.push_back(e.path);
        }
    }
    std::sort(res.begin(), res.end());
    return res;
}

bool Iso9660Reader::loadFileMap() {
    std::vector<uint8_t> data;
    if (!readFile("FILEMAP.TXT", data)) return false;
    std::string text(reinterpret_cast<const char*>(data.data()), data.size());

    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = trimSpaces(text.substr(start, end - start));
        if (!line.empty()) lines.push_back(normalizePath(line));
        start = end + 1;
    }
    for (size_t i = 0; i + 1 < lines.size(); i += 2) {
        filemap_[lines[i]] = lines[i + 1];
    }
    return !filemap_.empty();
}

std::string Iso9660Reader::resolveLogical(const std::string& logical_path) const {
    std::string norm = normalizePath(logical_path);
    auto it = filemap_.find(norm);
    return it == filemap_.end() ? norm : it->second;
}

} // namespace dra2
