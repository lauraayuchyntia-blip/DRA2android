#ifdef DRA2_ENABLE_LUA_VM
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
#endif
#include "lua_runtime.h"

#include <cctype>
#include <cstdlib>
#include <sstream>

namespace dra2 {

namespace {
std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool isIdentChar(char c) {
    unsigned char uc = static_cast<unsigned char>(c);
    return std::isalnum(uc) || c == '_';
}

std::string stripComment(const std::string& line) {
    bool in_s = false, in_d = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\'' && !in_d) in_s = !in_s;
        else if (c == '"' && !in_s) in_d = !in_d;
        else if (!in_s && !in_d && c == '-' && i + 1 < line.size() && line[i + 1] == '-') {
            return line.substr(0, i);
        }
    }
    return line;
}

bool parseQuotedArg(const std::string& line, const std::string& keyword, std::string& out) {
    size_t p = line.find(keyword);
    if (p == std::string::npos) return false;
    if (p > 0 && isIdentChar(line[p - 1])) return false;
    p += keyword.size();
    while (p < line.size() && (std::isspace(static_cast<unsigned char>(line[p])) || line[p] == '(')) ++p;
    if (p >= line.size() || (line[p] != '"' && line[p] != '\'')) return false;
    char q = line[p++];
    size_t e = line.find(q, p);
    if (e == std::string::npos) return false;
    out = line.substr(p, e - p);
    return !out.empty();
}
} // namespace

void LuaRuntimeHost::clear() {
    metas_.clear();
    numbers_.clear();
    total_deps_ = 0;
}

size_t LuaRuntimeHost::indexScripts(const std::vector<LuaScript>& scripts) {
    clear();
    metas_.reserve(scripts.size());

    for (const auto& sc : scripts) {
        LuaScriptMeta m;
        m.entry_index = sc.entry_index;
        m.source_bytes = sc.source.size();

        std::istringstream iss(sc.source);
        std::string raw_line;
        while (std::getline(iss, raw_line)) {
            std::string line = trim(stripComment(raw_line));
            if (line.empty()) continue;

            std::string dep;
            if (parseQuotedArg(line, "doresource", dep)) {
                m.doresource_deps.push_back(dep);
                ++total_deps_;
            }

            // Detect top-level table declarations: e.g. `anglecam = {`
            size_t eq = line.find('=');
            if (eq != std::string::npos && (eq == 0 || line[eq - 1] != '=') &&
                (eq + 1 >= line.size() || line[eq + 1] != '=')) {
                std::string lhs = trim(line.substr(0, eq));
                std::string rhs = trim(line.substr(eq + 1));
                bool valid_id = !lhs.empty() && (std::isalpha(static_cast<unsigned char>(lhs[0])) || lhs[0] == '_');
                for (char c : lhs) if (!isIdentChar(c)) { valid_id = false; break; }
                if (valid_id && !rhs.empty()) {
                    if (rhs[0] == '{' && raw_line.find_first_not_of(" \t") == 0) {
                        m.top_tables.push_back(lhs);
                    }
                    // Extract plain numeric literals (`key = 0.25`)
                    char* endptr = nullptr;
                    double val = std::strtod(rhs.c_str(), &endptr);
                    if (endptr != rhs.c_str()) {
                        char tail = *endptr;
                        if (tail == '\0' || tail == ',' || tail == ';' || std::isspace(static_cast<unsigned char>(tail))) {
                            numbers_[lhs] = val;
                        }
                    }
                }
            }

            if (line.find("CPPTypes") != std::string::npos) {
                m.cpp_type_refs.push_back(line.size() > 64 ? line.substr(0, 64) : line);
            }
        }
        metas_.push_back(std::move(m));
    }
    return metas_.size();
}

bool LuaRuntimeHost::getNumber(const std::string& key, double& out) const {
    auto it = numbers_.find(key);
    if (it == numbers_.end()) return false;
    out = it->second;
    return true;
}

bool LuaRuntimeHost::executeScript(size_t index, std::string& err) const {
    if (index >= metas_.size()) {
        err = "Lua script index out of range";
        return false;
    }
#ifdef DRA2_ENABLE_LUA_VM
    lua_State* L = luaL_newstate();
    if (!L) {
        err = "Failed to allocate Lua VM state";
        return false;
    }
    luaL_openlibs(L);
    // Register DRA2 global table stubs
    lua_newtable(L);
    lua_setglobal(L, "CPPTypes");
    lua_register(L, "doresource", [](lua_State*) -> int { return 0; });
    lua_close(L);
    return true;
#else
    err = "Rebuild with -DDRA2_ENABLE_LUA_VM=ON to link Lua 5.4 VM";
    return false;
#endif
}

} // namespace dra2
