# HDR output

Status: **Experimental**, default off. The renderer path is tested without a
game image or an HDR screen. Nobody has played the game with it on a real HDR
display yet, so the look and the defaults are **Unverified**.

## Use it

1. Turn on HDR in your system's display settings.
2. Open Settings > Graphics and turn on **HDR output**.
3. Choose Apply. No restart is needed.

| Setting | What it does |
| --- | --- |
| HDR highlights | How much brighter the brightest areas get. 0% keeps the usual look. |
| HDR normal brightness | Brightness of the menus and of normal white. Raise it if the picture looks dim. |
| HDR peak brightness | The brightest your screen can go. Auto uses what the screen reports, or 600 nits. |

If nothing changes, the game cannot use HDR on that screen. It keeps the normal
picture. The log then says `HDR output: unavailable on this display`.

| System | Needs |
| --- | --- |
| Windows, Direct3D 12 | HDR turned on for the display the window is on. |
| Windows or Linux, Vulkan | A driver and desktop that offer HDR10 to the game. X11 desktops generally do not. |
| Android, Miyoo Mini | Not available. |

On Vulkan, turn the setting off and on again after moving the window to an HDR
screen.

## What it can and cannot do

The game draws each colour in a fixed range and clips anything brighter. That
detail is lost before the renderer could show it. HDR output therefore expands
the bright end of the finished picture. It does not recover hidden detail.

It cannot tell a light from white paint. White race HUD text and pale paintwork
also get brighter. The port's own menus stay at normal brightness.

## How it works

RT64 draws the game and the port's interface into two layers, using the formats
their pipelines already have. One pass then combines and encodes them:

- Gamma 2.2 is decoded. Luminance up to 0.8 maps straight to paper white.
- Above 0.8 a quadratic adds up to `highlights * (peak - paper white)`. Its slope
  is continuous at 0.8, so sky gradients get no visible edge.
- Colours scale by luminance, which keeps their hue.
- The interface blends over the game in gamma space, as it does without HDR.

Direct3D 12 presents scRGB (16-bit float, 1.0 is 80 nits), and only while Windows
reports the window's display in HDR mode. Vulkan presents HDR10 (10-bit, PQ,
Rec. 2020), and only when the surface lists it. With HDR off, presentation takes
its previous path. No HDR static metadata is sent.

RT64's own `hpfb_option`, High-precision colour, is separate. It stores the
game's intermediate images more precisely and does not change the display output.
The two work together.

Renderer evidence captures (see [testing](testing.md)) read 8-bit images, so they
keep HDR off.

The code is in patches 0077 and 0078; see the
[patch inventory](../patches/README.md). `src/lambo_config.cpp` owns the
settings and `src/rt64_renderer.cpp` passes them on.

## Other N64 ports

Checked on 2026-12-21:

- [RT64](https://github.com/rt64/rt64) uses "HDR" for high-precision internal
  images. Its swap chain is always 8-bit SDR.
- [vpw64recomp](https://github.com/jessetbh/vpw64recomp) has experimental scRGB
  output with a paper-white choice, applied in every shader that draws to the
  screen. Changing it needs a restart.
- [Rogue Squadron 64 Recomp](https://github.com/MikeSemicolonD/RogueSquadron64Recomp)
  keeps game and interface layers and encodes them in one pass, with highlight
  expansion and a mask for glowing effects.

This port uses the single-pass layered shape, written for this patch series. It
has no glow mask: that needs a per-draw list of the game's light sources, which
has not been made. Such a list is the natural next step for headlights and sun.

## Tests

~~~text
python -m unittest tests.test_hdr_output_curve tests.test_d3d12_swapchain_hdr tests.test_vulkan_swapchain -v
~~~

CI fails if any of these is skipped.

- The first compiles the shader's curve and checks its range, smoothness and PQ
  values. It then runs `HdrOutputPS.hlsl` itself on the CPU: colour primaries,
  both encodings, and menus blended over the game.
- The second runs the patched Direct3D 12 resize code against a fake DXGI chain
  that fails at each step. The recorded format and colour space must always match
  the chain, and nothing is presented until they agree.
- The third runs the patched Vulkan swap chain against a recording driver:
  switching on and off, resizing, a surface without HDR10, failures on entering
  HDR and during it, and Android ignoring the request.

RecompFrontend and ImGui both blend colour with `SRC_ALPHA / INV_SRC_ALPHA` and
alpha with `ONE / INV_SRC_ALPHA`. That leaves premultiplied colour in the cleared
interface layer, which is what the shader expects. The anti-aliased menu path
draws its resolved image with the same blend.

Checked once by hand with a local program that is not in the repository: RT64
presenting a grey ramp through a software Vulkan driver, with HDR10 support
faked. Both encodings matched the expected brightness. A plain interface layer,
a window resize and the return to normal output were also checked.

Not checked: the Direct3D 12 code on Windows. It has been cross-compiled, and
its shader builds to DXIL, but neither has run on a GPU.
