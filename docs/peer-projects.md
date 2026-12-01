# Reference project comparison

This page records useful documentation and workflow patterns from N64
projects. The repository sources below are official. Documentation findings
are sourced; hands-on rows remain unverified until someone runs the projects.

## Quiver Nintendo 64 README review

Quiver does not label its default catalog order as a ranking. For this review,
"top 20" means the first twenty Nintendo 64 entries shown by the
[default Quiver Nintendo 64 catalog](https://quiverlauncher.com/?console=n64)
on 2026-11-30. Quiver pages identified the official source repositories; the
findings below come from the README files in those repositories, not from
Quiver's copies.

Reviewed set, in catalog order: [AeroGauge](https://github.com/alondero/aerogauge-recomp),
[Automobili Lamborghini](https://github.com/alondero/automobililamborghini-recomp),
[Banjo](https://github.com/BanjoRecomp/BanjoRecomp),
[Beetle Adventure Racing](https://github.com/danielgomesvieira2000/beetle-adventure-racing-recomp),
[Bomberman 64](https://github.com/RevoSucks/BM64Recomp),
[Bomberman Hero](https://github.com/RevoSucks/BMHeroRecomp),
[Castlevania: Legacy of Darkness](https://github.com/fliperama86/cvlod_recomp),
[Chameleon Twist](https://github.com/Rainchus/ChameleonTwist1-JP-Recomp),
[Dinosaur Planet](https://github.com/DinosaurPlanetRecomp/dino-recomp),
[DOOM64 EX+ Enhanced](https://github.com/Styd051/DOOM64-EX-Plus-Enhanced),
[Dr. Mario 64 Plus](https://github.com/theboy181/drmario64_recomp_plus),
[Duke Nukem Zero Hour](https://gitlab.com/sonicdcer/DNZHRecomp),
[Harvest Moon 64](https://github.com/HarvestMoon64Recomp/HarvestMoon64Recomp),
[Zelda 64](https://github.com/Zelda64Recomp/Zelda64Recomp),
[Mario Kart 64](https://gitlab.com/sonicdcer/MarioKart64Recomp),
[Mega Man 64](https://github.com/MegaMan64Recomp/MegaMan64Recompiled),
[Goemon 64](https://github.com/klorfmorf/Goemon64Recomp),
[SS Anne](https://github.com/mstan/PokemonStadiumRecomp),
[Snap64](https://github.com/JackandBeans/Snap64Recomp), and
[Quest 64](https://github.com/Rainchus/Quest64-Recomp).

A mechanical scan of those twenty README files found:

| Pattern | Count | Lesson |
| --- | --- | --- |
| Feature or highlights section | 13/20 | Players expect a direct answer to "what does this add?" |
| Release link near the top | 17/20 | The next action should be visible before build or technical detail. |
| ROM or game-assets requirement near the top | 11/20 | The legal requirement belongs beside the download path. |
| System requirements or supported-computer section | 13/20 | Platform claims should be easy to scan. |
| Known issues or limits | 17/20 | Strong projects sell features without hiding status. |
| Frequently asked questions | 12/20 | Repeated player questions are separated from the quick path. |
| Mod or texture-pack information | 13/20 | Extensibility is a feature, not only a developer note. |

The strongest player-facing examples share four habits:

1. The first paragraph names the game, the platforms, and the player benefit.
   [Snap64](https://github.com/JackandBeans/Snap64Recomp) is the clearest
   example: it says what runs natively, then immediately names widescreen,
   higher frame rates, input additions, export, and its special hardware feature.
2. A download or release link follows the opening before requirements or build
   instructions. [Banjo](https://github.com/BanjoRecomp/BanjoRecomp),
   [Zelda 64](https://github.com/Zelda64Recomp/Zelda64Recomp), and the projects
   using their template do this consistently.
3. Feature headings are benefits rather than subsystems: plug and play, high
   frame rate, widescreen, mod support, low input lag, instant loading, or a
   game-specific addition. The better entries explain the visible result before
   naming RT64, N64Recomp, or another implementation detail.
4. Status is concise and close to the top. [Beetle Adventure Racing](https://github.com/danielgomesvieira2000/beetle-adventure-racing-recomp)
   gives a dated playability statement, while [SS Anne](https://github.com/mstan/PokemonStadiumRecomp)
   makes its maintenance status impossible to miss.

The weaker examples are minimal or developer-first. They are useful as negative
space: a player should not need to read build instructions or subsystem notes to
discover why the port is worth trying.

For this repository, the applicable pattern is a short value proposition, a
prominent release link, a benefit-led feature section before installation,
plain platform and ROM requirements, and a compact known-limits section. The
feature section should mark experimental additions instead of implying release
quality.

## Sources and durable lessons

- [Banjo-Kazooie decompilation](https://github.com/n64decomp/banjo-kazooie)
  has a compact build README, ROM checksums, platform prerequisites, module
  targets, and visible progress.
- [Banjo: Recompiled](https://github.com/BanjoRecomp/BanjoRecomp) separates
  player installation from building and documents ROM import, settings, saves,
  portable use, platforms, and mods. Its
  [mod template](https://github.com/BanjoRecomp/BKRecompModTemplate) shows a
  manifest and native function-patch workflow.
- [Shipwright](https://github.com/HarbourMasters/Shipwright) has a task-first
  player README, a separate
  [build guide](https://github.com/HarbourMasters/Shipwright/blob/develop/docs/BUILDING.md),
  and a dedicated
  [modding guide](https://github.com/HarbourMasters/Shipwright/blob/develop/docs/MODDING.md).
- [SpaghettiKart](https://github.com/HarbourMasters/SpaghettiKart) has a
  documentation map, build guide, and candid
  [modding guide](https://github.com/HarbourMasters/SpaghettiKart/blob/main/docs/modding.md).
  Its [mods.toml reference](https://github.com/HarbourMasters/SpaghettiKart/blob/main/docs/mods-toml.md)
  makes metadata, dependencies, and load order explicit.

The standards adopted here are concrete: a short player path, settings and
save locations in one place, platform claims tied to evidence, a repeatable
developer build, and clear limits before code mods are promised.

## Comparison by task

| Project | Player path | Settings and saves | Platforms and build | Modding and developer workflow |
| --- | --- | --- | --- | --- |
| Banjo-Kazooie decompilation | Source-first README with supported ROM hashes, not a player release path. | Source reconstruction, not a finished player settings contract. | Ubuntu and Docker paths, with visible progress and module boundaries. | Strong source ownership and progress signals. |
| Banjo: Recompiled | Releases are separate from building; the README describes North American 1.0 ROM import. | In-game gameplay, graphics, input, and audio settings; save and portable locations are documented. | Windows, Linux, macOS, Linux binaries, Flatpak, Steam Deck, and a build guide. | Drag-and-drop or menu-based mods; native patch workflow in the official template. |
| Shipwright / Ship of Harkinian | Quick Start verifies the ROM and gives platform launch steps. | Keyboard defaults, menu shortcuts, save states, fullscreen, and backend selection are documented. | Windows, Linux, macOS, Switch, and Wii U build paths. | Fork-and-branch code workflow plus OTR asset mods. |
| SpaghettiKart | Documentation is primarily a build and modding map; release UX is not verified here. | Asset and track workflows are clearer than a finished player settings contract. | Windows, Linux, and macOS build and packaging paths. | Folder/archive mods with identity, version, dependencies, and load order in `mods.toml`. |

## Manual checks still unverified

The following observations require a real run. Do not infer them from
documentation alone:

| Check | Status |
| --- | --- |
| Install a release on Windows, Linux, or macOS | Unverified |
| First-run ROM selection and error recovery | Unverified |
| Default controls and remapping flow | Unverified |
| Graphics, audio, input settings, and save locations | Unverified |
| Mod installation, enable/disable, and load order | Unverified |
| Backend selection and failure recovery | Unverified |
| Update and uninstall behavior | Unverified |

When these checks are run, update the result here with the project version and
the observed behavior. Do not claim that a reference game was played without
that check.
