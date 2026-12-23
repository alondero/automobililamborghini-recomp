#!/usr/bin/env bash
# miyoo/tools/smoke_arm.sh <build tree> [exit interrupt]: the ARM build under qemu-arm, from boot into a race, once per way
# of drawing. Every run must print the same hashes of N64 memory and of the picture (LAMBO_STATEHASH), and so must the
# 32-bit PC build, which has no second core, frame queue or NEON. The screens (LAMBO_PANELDUMP, after gamma correction)
# must match between the present thread's correction and the game thread's (LAMBO_PRESCOPY=1).
# With the options on (60 FPS, the longest draw distance, 16 cars) the ARM and PC builds must agree with each other.
# Needs qemu-arm, two cores and the tree's build/miyoo and build/hh-pc. JOBS=<n>: runs at a time (each uses two cores).
set -euo pipefail
TREE=$(cd "${1:?build tree}" && pwd)
EXIT_AT=${2:-2300}
ARM="$TREE/build/miyoo/lamborghini"; PC="$TREE/build/hh-pc/lamborghini"
SYSROOT="${MIYOO_TOOLCHAIN:-/opt/miyoomini-toolchain}/usr/arm-linux-gnueabihf/sysroot"
JOBS=${JOBS:-$(( ($(nproc) + 1) / 2 ))}
# START, then A through the menus: an arcade race is on screen from about interrupt 1700
KEYS=560:s,570:
for ((vi = 700; vi < 3000; vi += 130)); do KEYS+=",$vi:a,$((vi + 10)):"; done
OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT

run() { # <name> <program...> -- <NAME=value...>
    local name=$1 d="$OUT/$1" cmd=(); shift
    while [ "$1" != -- ]; do cmd+=("$1"); shift; done; shift
    mkdir -p "$d/data" "$d/save" "$d/panel" "$d/lambo_save"
    (cd "$d" && env SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy LAMBO_ROM="$TREE/rom.z64" LAMBO_DATA="$d/data" \
        LAMBO_SAVE_DIR="$d/save" LAMBO_NOPACE=1 LAMBO_EXIT_AT="$EXIT_AT" LAMBO_PADSCRIPT="$KEYS" LAMBO_STATEHASH=20 "$@" \
        timeout "${LIMIT:-900}" "${cmd[@]}" > "$d/out" 2>&1) || echo "exit status $?" > "$d/failed"
    cat "$d/out" "$d/data/console.log" "$d/lambo_save/console.log" 2>/dev/null > "$d/log" || true # (not every build writes every one)
    grep '^STATE' "$d/log" > "$d/state" || true
}
start() { while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n || true; done; run "$@" & }

Q=(qemu-arm -L "$SYSROOT" "$ARM")
start queue "${Q[@]}" -- LAMBO_PANELDUMP="$OUT/queue/panel"
start game-thread-gamma "${Q[@]}" -- LAMBO_PRESCOPY=1 LAMBO_PANELDUMP="$OUT/game-thread-gamma/panel"
start no-queue "${Q[@]}" -- LAMBO_FRAMEQ=0
start mixed-pipelines "${Q[@]}" -- LAMBO_FQREFUSE=3
start no-padding "${Q[@]}" -- LAMBO_TEXPAD=0
start one-thread "${Q[@]}" -- LAMBO_THREADS=1
start pc "$PC" --
MORE=(LAMBO_FPS60=1 LAMBO_DRAW_DISTANCE=0 LAMBO_RACE_CARS=16)
start options "${Q[@]}" -- "${MORE[@]}"
start options-pc "$PC" -- "${MORE[@]}"
wait

bad=0
fail() { echo "FAIL: $*"; bad=1; }
want=$((EXIT_AT / 50)) # a sample every 20 frames: about one in 40 interrupts
for d in "$OUT"/*/; do
    n=$(basename "$d"); s=$(wc -l < "$d/state")
    [ ! -e "$d/failed" ] || { fail "$n: $(cat "$d/failed")"; tail -n 15 "$d/log"; }
    [ "$s" -ge "$want" ] || fail "$n: $s samples, expected at least $want"
    base=one-thread; [ "$n" != options ] && [ "$n" != options-pc ] || base=options-pc
    cmp -s "$OUT/$base/state" "$d/state" || { fail "$n differs from $base"; diff "$OUT/$base/state" "$d/state" | head -n 6 || true; }
    echo "  $n: $s samples"
done
! cmp -s "$OUT/one-thread/state" "$OUT/options/state" || fail "the options changed nothing"
grep -q 'worker: on' "$OUT/queue/log" || fail "the second core did not start, so the queue was not tested"
p=$(find "$OUT/queue/panel" -name '*.ppm' | wc -l)
[ "$p" -ge 10 ] || fail "$p screens, expected at least 10"
diff -rq "$OUT/queue/panel" "$OUT/game-thread-gamma/panel" || fail "the screens differ"
echo "  $p screens"
[ "$bad" = 0 ] && echo "smoke_arm: every run agrees"
exit "$bad"
