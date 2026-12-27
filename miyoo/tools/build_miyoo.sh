#!/usr/bin/env bash
# miyoo/tools/build_miyoo.sh <build tree> [zip]: the Miyoo zip from the tree miyoo/tools/setup.sh made.
#   ZIP default: AutomobiliLamborghini-miyoo.zip in miyoo/. HH_RELEASE=<name> (default CMakeLists.txt's version), JOBS=<n>.
# Gates (all fatal) on the files that ship:
#   V. the executable carries this commit and the release name;
#   2. leak scan (tools/leak_scan.py): every 32-byte block of the ROM and of every raw-deflate stream in it inflated, in
#      N64 order and with 16/32-bit units swapped, against every byte offset of every shipped file: none at all;
#   M. no authoring metadata or host paths;
#   3. exactly the files miyoo/game.json lists, and the zip's listing (the app folder's own files, no ROM, no data,
#      no text).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TREE=$(cd "${1:?build tree}" && pwd)
OUT=$(readlink -f "${2:-$HERE/AutomobiliLamborghini-miyoo.zip}")
rm -f "$OUT"
TC="${MIYOO_TOOLCHAIN:-/opt/miyoomini-toolchain}/usr/bin/arm-linux-gnueabihf-"
GAME="$HERE/pack/game.json"
VER=${HH_VERSION:-$(git -C "$HERE" rev-parse --short HEAD)}
REL=${HH_RELEASE:-$(sed -n 's/^project(lamborghini_modern VERSION \([0-9.]*\).*/\1/p' "$HERE/../CMakeLists.txt")}
[ -n "$REL" ] || { echo "FAIL: no version in CMakeLists.txt"; exit 1; }
echo "build $REL ($VER)"
make -C "$TREE" -f "$HERE/hh/Makefile.handheld" GEN=gen PLAT=miyoo BUILD_DIR=build/miyoo HH_VERSION="$VER" HH_RELEASE="$REL" \
  -j"${JOBS:-$(nproc)}" | tail -1
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
mkdir "$STAGE/build"
"${TC}strip" -o "$STAGE/build/lamborghini" "$TREE/build/miyoo/lamborghini"
EXE="$STAGE/build/lamborghini"
echo "gate V: the version line"
grep -a -q "Automobili Lamborghini $REL" "$EXE" && grep -a -q -x -F "$VER" <(strings -n 7 "$EXE") ||
    { echo "FAIL: the executable does not carry Automobili Lamborghini $REL / $VER"; exit 1; }
echo "  Automobili Lamborghini $REL, version $VER"
ICON="$HERE/pack/icon.png"
SHIPPED=("$EXE" "$ICON" "$HERE"/pack/templates/* "$GAME" "$HERE/../LICENSE" "$HERE/LICENSE.miyoo64" "$HERE/hh/recomp/LICENSE.N64Recomp")
echo "gate 2: leak scan against the ROM and its inflated streams"
python3 "$HERE/tools/leak_scan.py" "$TREE/rom.z64" 0 "${SHIPPED[@]}"
echo "gate M: no authoring metadata or host paths"
if grep -l -a -E 'xmpmeta|Photoshop|/Users/|/home/|/root/|/dev/shm/' "${SHIPPED[@]}"; then
    echo "FAIL: identifying metadata in the files above"; exit 1
fi
echo "  clean"
echo "gate 3: only the game's files"
WANT=$(python3 -c 'import json,sys; print(" ".join(sorted(json.load(open(sys.argv[1]))["files"])))' "$GAME")
HAVE=$(cd "$STAGE/build" && ls -A | sort | tr '\n' ' ' | sed 's/ $//')
[ "$HAVE" = "$WANT" ] || { echo "FAIL: staged files '$HAVE' are not exactly '$WANT'"; exit 1; }
echo "  $HAVE"
echo "pack"
python3 "$HERE/pack/tools/miyoo_pack.py" "$GAME" --build "$STAGE/build" -o "$OUT" | sed 's/^/  /'
python3 - "$OUT" <<'PY'
import sys, zipfile
names = zipfile.ZipFile(sys.argv[1]).namelist()
app = 'App/AutomobiliLamborghini/'
want = set(app + f for f in ['lamborghini', 'launch.sh', 'config.json', 'icon.png', 'full_resolution',
                             'licenses/LICENSE', 'licenses/LICENSE.miyoo64', 'licenses/LICENSE.N64Recomp'])
have = set(n for n in names if n.startswith(app))
bad = sorted(have ^ want)
bad += [n for n in names if n.lower().endswith(('.md', '.txt', '.z64', '.v64', '.n64', '.bin', '.rom', '.u64'))]
if bad: sys.exit('FAIL: the zip: ' + ', '.join(bad))
print('  %s: %d files, no ROM, no data' % (sys.argv[1].rsplit('/', 1)[-1], len(names)))
PY
ls -l "$OUT"
sha256sum "$OUT"
