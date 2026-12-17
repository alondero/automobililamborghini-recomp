// Test-only transcription of the N64ModernRuntime mod API surface used by
// src/lambo_mods.cpp, copied from lib/N64ModernRuntime @ cdf5abbd
// (librecomp/include/librecomp/mods.hpp, librecomp/src/recomp.cpp) with the
// ModHandle shape from patches/0036-runtime-mod-handle-complete-type.patch.
// Only this test target includes this directory; production builds use the
// real submodule headers. If the runtime changes these signatures, the full
// build (not this test) reports the drift.
#ifndef LAMBO_TEST_FAKE_LIBRECOMP_MODS_HPP
#define LAMBO_TEST_FAKE_LIBRECOMP_MODS_HPP

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "recomp.h"

namespace recomp::config {
struct Config {};
}

namespace recomp::mods {

class ModContext;
class ModHandle;

using content_enabled_callback = void(ModContext&, const ModHandle&);
using content_disabled_callback = void(ModContext&, const ModHandle&);
using content_reordered_callback = void(ModContext&);

struct ModContentType {
    std::string content_filename;
    bool allow_runtime_toggle;
    content_enabled_callback* on_enabled;
    content_disabled_callback* on_disabled;
    content_reordered_callback* on_reordered;
};

struct ModContentTypeId {
    size_t value;
    bool operator==(const ModContentTypeId& rhs) const = default;
};

// Only what src/lambo_mods.cpp touches: the manifest id of a toggled mod.
struct ModManifest {
    std::string mod_id;
};

// The real ModHandle owns config/code handles and is move-only. The fake keeps
// the real constructor shape and delete rules so the test cannot aggregate-init
// a type production could not construct.
class ModHandle {
public:
    ModManifest manifest;

    ModHandle(const ModContext&,
              ModManifest&& manifest,
              config::Config&&,
              std::vector<size_t>&&,
              std::vector<ModContentTypeId>&&,
              std::vector<char>&&)
        : manifest(std::move(manifest)) {}
    ModHandle(const ModHandle&) = delete;
    ModHandle& operator=(const ModHandle&) = delete;
    ModHandle(ModHandle&&) = default;
    ModHandle& operator=(ModHandle&&) = default;
    ~ModHandle() = default;
};

// Test-controlled stand-ins for ModContext queries used by publish().
namespace stub {
extern std::map<std::string, size_t> context_order;
extern std::map<std::string, std::filesystem::path> context_filenames;
}

class ModContext {
public:
    size_t get_mod_order_index(const std::string& id) const {
        const auto it = stub::context_order.find(id);
        return it == stub::context_order.end() ? 0 : it->second;
    }
    std::filesystem::path get_mod_filename(const std::string& id) const {
        const auto it = stub::context_filenames.find(id);
        return it == stub::context_filenames.end() ? std::filesystem::path{} : it->second;
    }
};

ModContentTypeId register_mod_content_type(const ModContentType& type);
inline bool is_mod_enabled(const std::string&) { return false; }
inline bool is_mod_auto_enabled(const std::string&) { return false; }
bool register_mod_container_type(const std::string& extension,
                                 const std::vector<ModContentTypeId>& content_types,
                                 bool requires_manifest);

} // namespace recomp::mods

#endif
