# Tyres, wind and tunnels

Status: **Implemented**. Off by default. The Modern and Ultra presets turn it on. How good it
sounds is a matter of taste; nobody has compared it with recordings of real cars.

## For players

All settings are in F1 settings, **Enhancements**, **Sound**, and apply immediately.

| Setting | What it does |
|---|---|
| Main volume | Everything in the game |
| Music volume | The game's songs or [your own](music.md) |
| Engine volume | The [detailed engine sound](engine-audio.md) |
| Tyre and wind volume | The sounds of the next row |
| Tyres, wind and road | Wind at speed, the road and its edge, sliding tyres, water on a wet road |
| Tunnel echo | Engines and tyres echo in a tunnel |
| Exhaust pops | The exhaust cracks when you lift off at high engine speed |

The volumes work on top of the volumes in the game's own SOUND menu.

## How it works

| Part | Source |
|---|---|
| Wind, road, tyres, water and the echo | `src/lambo_env_audio.*` |
| Exhaust pops | `src/lambo_engine_audio.cpp` |
| What the cars do, once per update on the game thread | `src/lambo_sound_runtime.cpp` |
| The mix and the volumes | `src/lambo_sound.*`, `src/lambo_audio.cpp` |

Every sound is computed; the port ships no recordings. With all settings at their defaults
the mix leaves each sample as the game made it.

- Wind starts to matter above 140 km/h and grows with speed.
- The tyre sound uses the slip and spin of [the car's physics](physics-telemetry.md). It
  replaces the cartridge's sound for sliding on asphalt, numbers 66 to 69. Other surfaces
  keep the cartridge's sounds.
- The game has no surface for kerbs. The rumble plays when some wheels are on asphalt and
  others are beside it.
- The game marks the cars that are in a tunnel. The echo takes about 1.8 seconds to fade by 60 dB.
  It echoes the port's own sounds, and the game's sounds too while its song does not play.
- The first pop comes within 50 ms of lifting off.

The pause menu and the other menus are silent.

## Checks

~~~text
ctest --test-dir build -R "lambo_env_audio|lambo_engine_audio|lambo_sound_runtime"
python tools/run_game_scenario.py scenarios/audio-dsp-smoke.json
~~~

The scenario drives a lap and checks that the echo is on in the tunnel and off again after
it. A run without a sound device can record its sound: `LAMBO_AUDIO_DUMP` names the WAV file.
It holds sounds of the game, so do not publish it.
