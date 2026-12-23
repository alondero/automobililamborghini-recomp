#!/bin/bash
# miyoo/tools/setup.sh <dir> <your Automobili Lamborghini (USA) ROM, any byte order> [N64Recomp binary]
# Makes a build tree: the stock recompiler inputs (scripts/gen_miyoo_recomp.py) and N64Recomp's C of the game's code
# in <dir>/gen, with the functions of guest/*.c compiled in place of the ROM bodies. That C is made from the ROM: it
# stays in <dir> (never in git, never in a zip).
# Then: miyoo/tools/build_miyoo.sh <dir>.
# N64Recomp (github.com/N64Recomp/N64Recomp, MIT): the binary given (or $N64RECOMP), else cloned at the commit in
# ../N64RECOMP_COMMIT into <dir>/N64Recomp and built with cmake (its N64RecompCLI target, a program named N64Recomp).
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
REPO="$(cd "$HERE/.." && pwd)"
DIR=$(mkdir -p "${1:?dir}" && cd "$1" && pwd); ROM=$(readlink -f "${2:?rom}")
PIN=$(grep -o -E '[0-9a-f]{40}' "$HERE/N64RECOMP_COMMIT" | head -1)
R=${3:-${N64RECOMP:-}}
if [ -z "$R" ]; then
    S="$DIR/N64Recomp"; R="$S/build/N64Recomp"
    if [ ! -x "$R" ] || [ "$(git -C "$S" rev-parse HEAD 2>/dev/null)" != "$PIN" ]; then
        rm -rf "$S"
        git clone -q https://github.com/N64Recomp/N64Recomp.git "$S"
        git -C "$S" checkout -q "$PIN"
        git -C "$S" submodule update --init --recursive -q
        cmake -S "$S" -B "$S/build" -DCMAKE_BUILD_TYPE=Release > "$S/cmake.log"
        cmake --build "$S/build" --target N64RecompCLI -j"${JOBS:-$(nproc)}" > "$S/build.log"
    fi
fi
CLANG=${LAMBO_GUEST_CLANG:-clang}; LLD=${LAMBO_GUEST_LINKER:-ld.lld}
command -v "$CLANG" > /dev/null && command -v "$LLD" > /dev/null ||
    { echo "setup needs clang and ld.lld (packages clang and lld) for the sources in guest/"; exit 1; }
[ -x "$R" ] || { echo "no N64Recomp at $R"; exit 1; }
python3 - "$ROM" "$DIR/rom.z64" <<'PY'
import hashlib, sys
d = open(sys.argv[1], 'rb').read()
if d[:2] == b'\x37\x80': d = b''.join(d[i:i+2][::-1] for i in range(0, len(d), 2))
elif d[:2] == b'\x40\x12': d = b''.join(d[i:i+4][::-1] for i in range(0, len(d), 4))
assert hashlib.sha1(d).hexdigest() == '78b36b48040426478011caef5e11884af2e80375', 'not Automobili Lamborghini (USA)'
open(sys.argv[2], 'wb').write(d)
PY
G="$DIR/gen"
python3 "$REPO/scripts/gen_miyoo_recomp.py" "$DIR/rom.z64" "$G"
rm -rf "$G/funcs"; mkdir -p "$G/funcs"
(cd "$G" && "$R" lambo.recomp.toml) > "$G/recomp.log" 2>&1 || { grep -v '^\[Info\]' "$G/recomp.log" | tail -20; exit 1; }
grep -v '^\[Info\]' "$G/recomp.log" | tail -3
# The functions with readable sources (guest/*.c), as on desktop, with the game's own OPTIONS screen
rm -rf "$DIR/guest"
python3 "$REPO/scripts/build_guest_patches.py" --output "$DIR/guest" --recompiler "$(readlink -f "$R")" \
    --clang "$CLANG" --linker "$LLD" --define LAMBO_STOCK_OPTIONS > "$G/guest.log" 2>&1 || { tail -20 "$G/guest.log"; exit 1; }
python3 "$REPO/scripts/gen_miyoo_recomp.py" --guest "$DIR/guest" "$G"
python3 "$REPO/scripts/opt_miyoo_recomp.py" "$G/funcs"
echo "setup: $G ready ($(ls "$G/funcs" | wc -l) files)"
