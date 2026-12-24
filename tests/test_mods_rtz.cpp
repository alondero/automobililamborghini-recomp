// Regression test for issue #227 and the mod content bridge: exercises the
// production lambo::mods::register_content() against stub runtime functions
// and intercepts the container and export registrations. The runtime rejects
// extensions containing a dot and prepends the dot itself, so passing ".rtz"
// registers nothing and texture packs stay invisible in the Mods tab.
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "lambo_log.h"
#include "lambo_mods.h"
// Test fake (tests/fakes); production builds use the runtime submodule.
#include "librecomp/mods.hpp"
#include "librecomp/overlays.hpp"

namespace recomp::mods::stub {
std::map<std::string, size_t> context_order;
std::map<std::string, std::filesystem::path> context_filenames;
}

namespace lambo::mods {
void register_game_api() {}
void register_storage_api() {}
}
namespace lambo::physics { void register_telemetry_api() {} }

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

// Observed production registration calls.
recomp::mods::ModContentType seen_content{};
bool saw_content = false;
std::string seen_extension;
std::vector<recomp::mods::ModContentTypeId> seen_content_types;
bool seen_requires_manifest = true;
int container_calls = 0;
bool stub_container_result = true;

// Captured log output.
LamboLogLevel seen_level = LAMBO_LEVEL_INFO;
std::string seen_tag;
std::string seen_message;
bool saw_log = false;
}

// Production default threshold, so the test also proves the failure log is
// visible without --verbose.
volatile int g_log_threshold = LAMBO_LEVEL_WARN;
bool lambo_log_enabled = false;

// Production links this guest export from the mod API source; the test
// provides a no-op so register_content() can pass it to the stub.
extern "C" void lambo_log_v1(uint8_t*, recomp_context*) {}

void lambo_log_write(LamboLogLevel level, const char* tag, const char* format, ...) {
    saw_log = true;
    seen_level = level;
    seen_tag = tag != nullptr ? tag : "";
    char buffer[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    seen_message = buffer;
}

namespace recomp::mods {
ModContentTypeId register_mod_content_type(const ModContentType& type) {
    saw_content = true;
    seen_content = type;
    return ModContentTypeId{7};
}
bool register_mod_container_type(const std::string& extension,
                                 const std::vector<ModContentTypeId>& content_types,
                                 bool requires_manifest) {
    ++container_calls;
    seen_extension = extension;
    seen_content_types = content_types;
    seen_requires_manifest = requires_manifest;
    return stub_container_result;
}
}

int main() {
    auto context = recomp::mods::ModContext{};
    auto make_handle = [&](const char* id) {
        recomp::mods::ModManifest manifest;
        manifest.mod_id = id;
        return recomp::mods::ModHandle(context, std::move(manifest), {}, {}, {}, {});
    };
    recomp::mods::stub::context_filenames["coolpack"] = "coolpack.rtz";
    recomp::mods::stub::context_filenames["weather"] = "weather.rtz";
    recomp::mods::stub::context_order["coolpack"] = 1;
    recomp::mods::stub::context_order["weather"] = 2;

    lambo::mods::register_content();

    expect(saw_content, "texture content type is registered");
    expect(seen_content.content_filename == "rt64.json", "content is detected by rt64.json");
    expect(seen_content.allow_runtime_toggle, "texture content is runtime-toggleable");
    expect(seen_content.on_enabled != nullptr && seen_content.on_disabled != nullptr &&
               seen_content.on_reordered != nullptr,
           "texture content sets its callbacks");
    expect(container_calls == 1, "rtz container is registered exactly once");
    expect(seen_extension == "rtz", "container extension is rtz");
    expect(seen_extension.find('.') == std::string::npos,
           "container extension has no dot for the runtime to reject");
    expect(seen_content_types.size() == 1 && seen_content_types[0].value == 7,
           "container carries the registered texture content id");
    expect(!seen_requires_manifest, "rtz container needs no manifest");

    const std::vector<std::string> expected_exports{
        "lambo_log_v1", "lambo_register_ai_maneuver_cap_v1", "lambo_register_rain_v1"};
    expect(recomp::overlays::stub::base_exports.size() == expected_exports.size(),
           "register_content exports every guest bridge");
    for (size_t i = 0; i < expected_exports.size() &&
                       i < recomp::overlays::stub::base_exports.size(); ++i) {
        expect(recomp::overlays::stub::base_exports[i].first == expected_exports[i] &&
                   recomp::overlays::stub::base_exports[i].second != nullptr,
               "guest export has the expected name and function pointer");
    }

    const auto coolpack = make_handle("coolpack");
    const auto weather = make_handle("weather");
    seen_content.on_enabled(context, coolpack);
    seen_content.on_enabled(context, weather);
    const auto both = lambo::mods::take_texture_pack_update();
    expect(both.has_value() && both->size() == 2 &&
               (*both)[0].string() == "weather.rtz" &&
               (*both)[1].string() == "coolpack.rtz",
           "enabled packs are published in runtime order");
    recomp::mods::stub::context_order["weather"] = 0;
    seen_content.on_reordered(context);
    const auto reordered = lambo::mods::take_texture_pack_update();
    expect(reordered.has_value() && reordered->size() == 2 &&
               (*reordered)[0].string() == "coolpack.rtz" &&
               (*reordered)[1].string() == "weather.rtz",
           "reordering republishes paths in the new order");
    seen_content.on_disabled(context, coolpack);
    const auto after_disable = lambo::mods::take_texture_pack_update();
    expect(after_disable.has_value() && after_disable->size() == 1 &&
               after_disable->front().string() == "weather.rtz",
           "disabling one pack publishes the remaining path");
    lambo::mods::discard_failed_load();
    const auto discarded = lambo::mods::take_texture_pack_update();
    expect(discarded.has_value() && discarded->empty(),
           "discarding a failed load publishes an empty snapshot");
    seen_content.on_reordered(context);
    const auto after_discard = lambo::mods::take_texture_pack_update();
    expect(after_discard.has_value() && after_discard->empty(),
           "discarding a failed load clears enabled pack state");

    saw_log = false;
    stub_container_result = false;
    lambo::mods::register_content();
    expect(saw_log, "failed registration is logged");
    expect(seen_level == LAMBO_LEVEL_ERROR, "failed registration logs at error level");
    expect(seen_tag == "mods", "failed registration logs under the mods tag");

    return failures == 0 ? 0 : 1;
}
