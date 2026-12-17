// Test-only stand-in for recomp::overlays::register_base_export. The real
// signature at lib/N64ModernRuntime @ cdf5abbd is
// (const std::string&, recomp_func_t*); this fake records the calls so the
// mod tests can verify every guest export registration.
#ifndef LAMBO_TEST_FAKE_LIBRECOMP_OVERLAYS_HPP
#define LAMBO_TEST_FAKE_LIBRECOMP_OVERLAYS_HPP

#include "recomp.h"

#include <string>
#include <utility>
#include <vector>

namespace recomp::overlays {

namespace stub {
inline std::vector<std::pair<std::string, recomp_func_t*>> base_exports;
}

inline void register_base_export(const std::string& name, recomp_func_t* fn) {
    stub::base_exports.emplace_back(name, fn);
}

} // namespace recomp::overlays

#endif
