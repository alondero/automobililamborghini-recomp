# RetroAchievements

You can earn achievements from [RetroAchievements](https://retroachievements.org)
while you play. You need a free account from that site.

## Sign in

1. Open **Settings**, then the **Achievements** tab.
2. Type your user name and password. Choose **Sign in**.
3. The tab now lists every achievement for the game. The ones you already have say
   **Earned**.

The game stays signed in the next time you play. Choose **Sign out** to forget the account.

You need a keyboard to type your details. A controller cannot type them.

## Earn achievements

When you earn one, a card appears in the top corner and a sound plays. The game sends
it to your RetroAchievements account. The list updates too. Some achievements count
towards a total. The list shows your progress for those.

**You earn achievements in casual mode only.** RetroAchievements does not accept
hardcore mode from recompiled games. Leaderboards need hardcore mode, so there are none.

**Some things pause achievements.** The Achievements tab tells you when they are paused.

- A [cheat](cheats.md) is on.
- You are on an extra or changed track. This includes
  [World Driver Championship tracks](wdc-tracks.md) and [Track Lab](TRACK_LAB.md) packages.

**You need an internet connection.** Achievements start after the game connects. If the
connection drops while you play, the game keeps trying to send what you earned. Keep it
open until it says **Connected again**. If you close it first, that achievement is lost.

Achievements are for Windows and Linux. The Windows version has not been tested yet. On Linux the game needs the `libcurl` library,
which most systems have. Android does not have achievements yet.

## Your account details

- The game sends your password to RetroAchievements once, to sign in. It does not save it.
- It saves your user name and a sign-in key in `retroachievements.json`. The key lets
  the game act as you on RetroAchievements. Do not share the file.
- While you are signed in, it sends the game's identity, your unlocks and a regular
  "still playing" message.

Nothing is sent before you sign in.

## For developers

### Status

| Item | State |
| --- | --- |
| Sign-in, list, card, sound, pause and offline screens | Checked on Linux in the running game, against the test server below. |
| Session rules | `lambo_achievements` host test. |
| The real server | Not checked. The live set, and whether it accepts this ROM's hash, are unconfirmed. |
| Windows | `lambo_http.cpp` compiles with MinGW. No Windows build or run has been done. |

### Parts

| File | Role |
| --- | --- |
| `lib/rcheevos` | RetroAchievements' own library. It evaluates conditions and forms requests. |
| `src/lambo_achievements.cpp` | The session: account, list, unlocks, reconnection. |
| `src/lambo_achievements_runtime.cpp` | Decides whether the running game counts. |
| `src/lambo_achievements_stub.cpp` | Replaces these files on Android, which does not build `rcheevos`. |
| `src/lambo_http.cpp` | HTTP through WinHTTP, or `libcurl` loaded at run time. |
| `src/lambo_achievement_chime.cpp` | The sound, synthesized in the audio sink. |
| `src/ui/lambo_achievements_ui.cpp` | The settings tab and the card. |

Conditions are evaluated once per vertical interrupt, on the VI thread. Two worker
threads own network waits. The comment at the top of `lambo_achievements.h` has the
threading rules.

Casual mode is set in the client. The session also refuses to send any request that
contains `h=1`.

Partial progress is discarded when guest memory jumps: after a reset, after a save
state loads, and when a pause ends.

### Guest memory

Achievement conditions name a byte by its offset into RDRAM. `rcheevos` maps offset 0 to
guest address `0x80000000` (`src/rcheevos/consoleinfo.c`). The established N64 emulators
expose RDRAM to that library as host-order 32-bit words. N64Recomp stores guest memory the
same way, so the port copies bytes from the host image without the usual `^ 3`. The set's
offset `0x1000` is therefore guest byte `0x80001003`.

This follows from the two layouts. It still needs a check against a live achievement. If
unlocks behave as though the address were wrong, look here first.

The game is identified by the MD5 of the supported big-endian ROM,
`ec39579f066a9714ff030d07dec3c9d3`. The runtime accepts no other ROM.

### Test without an account

`tools/mock_retroachievements.py` is a small stand-in server with an invented set. Any
user name works with the password `test`. The first unlock comes after five seconds.

```bash
python tools/mock_retroachievements.py --port 8099
LAMBO_RA_HOST=http://127.0.0.1:8099 LAMBO_UI_PAGE=achievements ./build/lamborghini_modern
```

`LAMBO_RA_HOST` replaces the server. Use a separate profile, because the sign-in is saved
there. Headless, warp and replay runs do not start achievements unless this is set, so
they cannot earn anything on a real account.
