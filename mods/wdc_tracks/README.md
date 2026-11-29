# World Driver Championship courses

This experimental mod adds the USA World Driver Championship catalog to the Time Trials and Single Race course selectors. It includes 58 layout and direction combinations across ten locations.

## Playing a standalone package

For the full catalog, use the [built-in course setup](../../docs/wdc-tracks.md).
For a custom standalone package, enable it in **Mods & texture packs** before
starting the game. In **Time Trials** or **Single Race**, use the circuit arrows.
The original Lamborghini circuits come first. The mod’s **Initial course**
setting provides a shortcut to any entry.

The road follows the donor's 3D path samples. Pavement, road width, collision triangles, the starting grid, AI waypoints and minimaps are generated for Lamborghini's engine. WDC buildings, roadside objects, textures, barriers and banking are outside this version. The game uses its Circuit 1 record slot for these races. Use a separate game profile if you keep lap records or Controller Pak saves. Developer savestates omit the mod's selection state.

## Building a local package

Use the USA WDC big-endian cartridge and a stock USA Lamborghini Circuit 1 race snapshot. The snapshot supplies the installed game's original track buffers and the expected bytes the mod checks before writing. Capture it with the package disabled using the [Track Lab capture instructions](../../docs/TRACK_LAB.md).

From the Lamborghini repository root, run:

~~~sh
python scripts/build_wdc_tracks_mod.py --rom "World Driver Championship (USA).z64" --snapshot circuit-1.lstate --clang clang --linker ld.lld --mod-tool /path/to/RecompModTool
~~~

Use a MIPS-capable Clang and the project's RecompModTool. On Windows, add `--wsl-distro Ubuntu --clang /usr/bin/clang` to compile in WSL and pass Windows executables for the linker and mod tool. Copy the resulting `build/wdc-tracks/lambo_wdc_tracks.nrm` to the game profile's `mods` directory. The generated package contains cartridge-derived data and is for local use. Repeat `--course "Hawaii A" --course "Rome A"` to build a smaller catalog in that order.

## Conversion and runtime

The importer checks the donor ROM SHA-256. The WDC recomp's warp catalog identifies 80-byte course descriptors at USA ROM offset `0x97134` and 68-byte city descriptors at `0x91550`. City fields at +20/+24 bound each archive. Each compressed asset starts with its packed extent and unpacked size, followed by individually sized, even-padded zlib streams.

In the decoded city header, +0x54 points to per-layout section lists and +0x64 to the packed section directory. Each selected directory entry gives relative start, end and header offset. Starting at section header +40, each 24-byte sample contains two planar floats followed by elevation. The importer joins adjacent endpoints, starts near the grid and checks closure. Reverse entries follow the same loop backwards. Track Lab fits the path to 452 cross-sections, checks triangle winding and places each spawn on the collision mesh.

On the guest game thread, the circuit arrow hooks extend the selector while keeping the native circuit index in bounds. The menu and HUD share the resident IA4 map. At the first DMA call after the loader publishes the track context, the mod verifies the mode, circuit and context, then checks all replacement spans against the captured baseline before applying the course. A mismatch falls back to the loaded stock geometry.

## Built-in version

On Windows and Linux, the Mods tab uses the importer in the executable.
The importer stores prepared data at `mod_config/wdc/wdc-courses.bin` in the
current profile. Android uses the same storage path and prepares courses through
its launcher. It removes the temporary ROM copy when preparation finishes.
The standard release build needs no WDC assets, stock snapshot or separate setup tools.

On the game thread, the USA track loader publishes the Circuit 1 context
before the native hook runs. The hook checks the context and map pointers and
the full stock buffer fingerprints before it writes. The checked-in baseline
records addresses, lengths and hashes measured from a stock USA Circuit 1
capture. The game keeps the stock geometry and reports a fallback when a guard
fails. Minimap previews are restored only while the map still matches the
last preview written. Developer savestates omit the active selection.

To compare the guard table with a fresh stock capture, run
`python scripts/measure_wdc_baseline.py <capture>` and compare the output
with `src/lambo_wdc_baseline.inc`. With `WDC_ROM` and
`LAMBO_WDC_STOCK_SNAPSHOT` set, the `lambo_wdc_player_interop` CTest compares
all 58 outputs with the standalone converter.
