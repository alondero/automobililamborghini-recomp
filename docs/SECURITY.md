# Security

This page lists what the project protects, from what, and the rules that
follow. It helps contributors be careful in the right places, and not elsewhere.

The maintainer confirmed the list of things to protect on 2026-12-25. Lines
marked **Assumption** are inferred and still need confirming.

## What we protect

| What | From | How today |
| --- | --- | --- |
| The private ROM and the tokens in GitHub Actions | Fork code, logs and uploaded files | Fork pull requests get no secrets. ROM jobs delete the ROM before packaging and fail if its name is in the archive. |
| Player saves | Crashes, failed writes and port bugs | Controller Pak files are written to a temporary file, then swapped in. |
| RetroAchievements logins | Other users of the computer, logs and the network | The password is never saved. The sign-in key's file is private to the user on Linux. See [your account details](achievements.md#your-account-details). |
| Players who install mods, textures or tracks | Broken or hostile packages | Track packages are checked for size, ROM and bounds before any write to the game. Mods have the limits below. |

## Mods are not sandboxed

A mod package can include a native library, and the runtime loads it into the game's
process. It can then do anything the player can. Checks on game ID, version and
dependencies prevent mistakes, not attacks. Players should install mods only
from people they trust.

**Assumption:** sandboxing mods is not a goal. Do not describe mods as safe.

## Rules for changes

- Never commit or upload a ROM, a save, a token or a sign-in file. Never print a
  token or a password to a log.
- Do not give fork code access to secrets, and do not use `pull_request_target`.
  [Testing](testing.md#continuous-integration) explains why.
- Treat every file from outside as hostile when parsing it: ROMs, saves, track and
  texture packages, recorded input and server replies. Check sizes, offsets and
  counts before using them. A bad file must fail with an error, not crash or
  write out of bounds.
- When a save cannot be written, keep the old one.

## Not a concern

- A player changing their own game: cheats, edited saves, debug variables and
  developer save states. Achievements pause when these affect fairness.
- Bugs in the original game that stay inside emulated N64 memory. They can
  still be worth fixing.
- **Assumption:** someone who already controls the player's computer or account.

## Report a problem

There is no private reporting channel yet. Do not put tokens, saves or ROM data in a
public issue.
