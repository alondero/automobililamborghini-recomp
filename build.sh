#!/usr/bin/env bash
#
# Build Automobili Lamborghini: Recompiled on Linux.
#
# Mirrors the build-linux job in .github/workflows/build-release.yml so a local
# build is the same flow as a CI release build (modulo the apt-get install
# step). Idempotent: each step detects what's already done and skips.
#
# Steps:
#   1. Toolchain detection (cmake, gcc, g++, ninja, git, nproc).
#   2. ROM check — the USA ROM is required to translate game code (it's also
#      git-ignored; CI fetches it from a private assets repo, locally you
#      place it next to this script).
#   3. Reset dirty patch-series checkouts, then submodule init (recursive;
#      core.longpaths isn't needed on Linux).
#   4. Reset the patched dependencies and apply patches/series.txt with
#      tools/apply_patches.py (a run that died mid-apply would otherwise
#      leave patch-created files that block the next apply).
#   5. First CMake configure — the initial one runs before N64Recomp/
#      RSPRecomp generate sources. The CMakeLists uses if(EXISTS) on the
#      ROM-derived files so the first configure can succeed without them.
#   6. Build N64RecompCLI + RSPRecomp tools.
#   7. Run them against the ROM to (re)generate RecompiledFuncs/ and
#      src/aspMain.cpp (git-ignored; deterministic given the ROM).
#   8. SECOND CMake configure — picks up the newly generated sources. The
#      CMakeLists uses CONFIGURE_DEPENDS on RecompiledFuncs/ globs AND
#      if(EXISTS src/aspMain.cpp). The EXISTS check is configure-time only;
#      the second configure wires it in. Without this, src/aspMain.cpp is
#      silently excluded.
#   9. Build lamborghini_modern.
#
# Usage:
#   ./build.sh           # incremental build
#   ./build.sh --clean   # wipe build/ first (slow: ~5-10 min cold link)

set -euo pipefail

# --- 0. Locate repo root from script location --------------------------------
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

# --- 1. Argument parsing ----------------------------------------------------
CLEAN=0
for arg in "$@"; do
    case "$arg" in
        --clean) CLEAN=1 ;;
        -h|--help)
            sed -n '2,30p' "$0"; exit 0 ;;
        *) echo "Unknown arg: $arg (try --help)" >&2; exit 1 ;;
    esac
done

# --- 2. Toolchain detection -------------------------------------------------
log()  { printf '\033[1;36m%s\033[0m\n' "$*"; }
warn() { printf '\033[1;33mWARN\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31mERR\033[0m  %s\n' "$*" >&2; exit 1; }

log "[repo] $(pwd)"

for tool in cmake gcc g++ ninja git python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        die "missing tool: $tool. Install with:
  sudo apt-get install -y --no-install-recommends \\
    build-essential cmake ninja-build python3 clang lld pkg-config \\
    libsdl2-dev libvulkan-dev libfreetype-dev \\
    libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \\
    libdbus-1-dev"
    fi
done

NPROC="$(nproc)"
log "[tools] cmake=$(command -v cmake)  gcc=$(command -v gcc)  g++=$(command -v g++)  ninja=$(command -v ninja)  nproc=$NPROC"

# --- 3. ROM check -----------------------------------------------------------
# Default to the standard filename; CI overrides via the same ROM_FILENAME
# env var the workflow already defines (workflow env block, .github/workflows/
# build-release.yml). Reading the env var directly (rather than a CLI flag)
# matches the workflow's convention so a future rename stays single-sourced.
ROM="${ROM_FILENAME:-Automobili Lamborghini (USA).z64}"
if [ ! -f "$ROM" ]; then
    die "missing ROM: $ROM
Place your legally-dumped USA ROM at the repo root and re-run."
fi

# --- 4. Submodules ----------------------------------------------------------
log ""
log "[1/5] Initialising submodules..."
# Dependency pins cannot be checked out while a previous build's patch output
# occupies those files. The ordinary build reconstructs those files anyway, so
# reset existing series checkouts before updating the pins.
python3 tools/apply_patches.py --platform linux --reset-existing
git submodule update --init --recursive

# --- 5. Reset and patch dependencies ---------------------------------------
# The ordinary build reconstructs dependency files: a run that died mid-apply
# leaves patch-created files behind that would block the next apply. Nested
# submodules are left to `git submodule update`. patches/series.txt names the
# directories and patches; CMake configure re-checks the same series.
log "[2/5] Resetting dependencies and applying patches/series.txt..."
python3 tools/apply_patches.py --platform linux --reset

# --- 6. Optional clean ------------------------------------------------------
if [ "$CLEAN" -eq 1 ] && [ -d build ]; then
    log ""
    log "[clean] Removing build/..."
    rm -rf build
fi

# --- 7. CMake configure (FIRST) ---------------------------------------------
log ""
log "[3/5] Configuring CMake (first pass)..."
mkdir -p build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++

# --- 8. Build recompiler tools ----------------------------------------------
log "[4/5] Building N64RecompCLI + RSPRecomp..."
cmake --build build --target N64RecompCLI RSPRecomp -j"$NPROC"

# --- 9. Regenerate ROM-derived translations --------------------------------
log "[4/5] Regenerating RecompiledFuncs/ and src/aspMain.cpp..."
N64RECOMP=build/lib/N64ModernRuntime/librecomp/N64Recomp/N64Recomp
RSPRECOMP=build/lib/N64ModernRuntime/librecomp/N64Recomp/RSPRecomp
[ -x "$N64RECOMP" ] || die "missing tool: $N64RECOMP"
[ -x "$RSPRECOMP" ] || die "missing tool: $RSPRECOMP"
# CMake compiles every funcs_*.c here, so one left by an earlier, larger output would define its functions twice.
rm -f RecompiledFuncs/funcs_*.c
"$N64RECOMP" lamborghini.us.toml
"$RSPRECOMP" aspMain.us.toml

# --- 10. CMake configure (SECOND) -------------------------------------------
log "[4/5] Configuring CMake (second pass — wires in generated sources)..."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++

# --- 11. Build lamborghini_modern -------------------------------------------
log ""
log "[5/5] Building lamborghini_modern..."
cmake --build build --target lamborghini_modern -j"$NPROC"

# --- 12. Done ---------------------------------------------------------------
EXE=build/lamborghini_modern
if [ -x "$EXE" ]; then
    log ""
    log "[done] $EXE  ($(stat -c '%y' "$EXE" 2>/dev/null || stat -f '%Sm' "$EXE"))"
    log "Run from repo root:  ./build/lamborghini_modern"
else
    warn "lamborghini_modern not found at expected path: $EXE"
fi
