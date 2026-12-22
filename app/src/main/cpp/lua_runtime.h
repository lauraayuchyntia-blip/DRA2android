#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

#include "lua_loader.h"

namespace dra2 {

struct LuaScriptMeta {
    size_t entry_index = 0;
    size_t source_bytes = 0;
    std::vector<std::string> doresource_deps;
    std::vector<std::string> top_tables;
    std::vector<std::string> cpp_type_refs;
};

// Lightweight DRA2 Lua host & metadata indexer (dependency-free).
// Parses real `doresource`, top-level config tables (e.g. `anglecam`, `boss_level`),
// and numeric key-value pairs directly from extracted LUA.RES scripts.
// TODO: Attach full Lua 4.0/5.x VM inside executeScript() for live gameplay logic.
class LuaRuntimeHost {
public:
    void clear();
    size_t indexScripts(const std::vector<LuaScript>& scripts);

    size_t scriptCount() const { return metas_.size(); }
    size_t totalDependencies() const { return total_deps_; }
    const std::vector<LuaScriptMeta>& metas() const { return metas_; }

    // Lookup numeric config values extracted from top-level Lua tables (e.g. "side_greedy")
    bool getNumber(const std::string& key, double& out) const;
    size_t numberCount() const { return numbers_.size(); }

    // Stubbed VM boundary — fails loudly rather than faking execution
    bool executeScript(size_t index, std::string& err) const;

private:
    std::vector<LuaScriptMeta> metas_;
    std::unordered_map<std::string, double> numbers_;
    size_t total_deps_ = 0;
};

} // namespace dra2
