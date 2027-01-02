# Paint shop

Status: **Implemented**. Every car has the game's own paint until you change it.

## For players

Open the paint shop from the launcher, or with the spray can at the top of the F1
settings.

| Line | What it does |
| --- | --- |
| Car | Each of the eight cars has paint of its own. |
| Paint | The game's paint, or your own. |
| Colour | Sixteen named colours. |
| Red, green, blue | Any other colour. |
| Finish | Gloss, metallic, pearl or matte. |
| Wheels | The game's wheels, or silver, white, black, gold, bronze or red ones. |

Open it over the game's car screen to see the car change while you choose. Otherwise
the paint is on your car in the next race.

In split screen, every player who picks the car gets its paint. Computer cars and the
demo race keep the game's paint.

Finishes show only with **Car reflections** on, in the Graphics settings.

Your paint is in `garage.json`, next to the other settings.

A car with your own paint uses the game's pictures, also with a texture pack.

## How it works

| Part | Where |
| --- | --- |
| Colours, finishes, wheels and the file | `src/lambo_paint_shop.cpp` |
| Painted copies of a car in guest memory | `src/lambo_paint_shop_runtime.cpp` |
| The game asks for the copy | `add_car()` in `guest/race_setup.c`, `show_car()` in `guest/menu_screens.c` |
| The finish in the reflections | `src/rt64_renderer.cpp`, [patch 0103](../patches/README.md) |
| The page | `src/ui/lambo_paint_shop_view.cpp`, `assets/frontend/paint_shop.rml` |

### Finding the paint

Each car has three paints in the cartridge. The three have the same meshes, and their
pictures line up. A pixel belongs to the bodywork when it has the colour of the body in
its own paint and the other two paints agree. Lamps, number plates, stripes and wheels do
not change with the paint, so they stay as they are. Each new pixel keeps the brightness
that it had against the body's colour.

The pictures have 16 colours each. The result is reduced to 16 colours again.

### Copies in guest memory

The ROM data and the game's own memory never change. The port writes a copy of the
drawing lists and pictures at `0x80940000`, and gives the game its address in place of
the original. Lists and meshes without a picture are not copied.

Each player has four places in turn, because the renderer can still read the last one.
A save state holds the address of a copy but not the copy. The port finds the missing
copy by its stamp and makes it again at the same address.

### Finishes

| Finish | Mirrored light of the flakes | Gloss |
| --- | --- | --- |
| Gloss | none | as the game's paint |
| Metallic | in the colour of the paint | as the game's paint |
| Pearl | in a neighbouring colour | as the game's paint |
| Matte | none | low |

## Checks

- `tests/test_paint_shop.cpp`: colours stay in range, a broken file gives the game's
  paint, lamps and wheels keep their colours, no more than 16 colours, the original guest
  memory does not change, and a loaded save state gets its car back.
- `tests/test_paint_shop_layout.cpp`: the page at the window sizes that players use.
- `tests/test_scene_effects.cpp`: a finish stays with its car.
