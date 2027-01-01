# Steam Deck

Use the Linux package. Status: **Unverified** on a real Steam Deck. This is not a
Steam Deck Verified rating, which only Valve gives.

## First start

On a Steam Deck the first start chooses these settings:

| Setting | Value |
| --- | --- |
| Window | Borderless fullscreen, 1280x800 |
| Frame rate | The screen's rate: 60 Hz, or up to 90 Hz on the OLED model |
| Dynamic resolution | On, so that the picture gets softer before the game slows down |

They are ordinary settings. Change them in **Graphics**; the game does not set them
again. If you already have a `graphics.json`, it stays as it is. To get the
settings above, close the game, move that file away and start again.

The game knows a Steam Deck by the `SteamDeck=1` that Steam sets, or by the name of
the computer. On another handheld PC, start it once with `LAMBO_HANDHELD=1`.
`LAMBO_HANDHELD=0` turns this off.

## Without a keyboard

| To do this | Press |
| --- | --- |
| Move, choose | D-pad, A |
| Change tab | L1 and R1 |
| Apply changes | Y on an option, or choose Apply when you close Settings |
| Open and close Settings | Select; in a race, pause first |
| Quit | Settings, the door symbol at the top, then Quit |

Only text needs a keyboard: your player name and the RetroAchievements sign-in. Use
Steam's on-screen keyboard, **Steam** and **X**.

Buttons are named as on an Xbox controller. Matching button pictures are
[a separate task](https://github.com/alondero/automobililamborghini-recomp/issues/605).

## What was checked

`tests/test_live_config.cpp` checks the detection, the first start, and that later
starts keep the player's settings.

On a Linux PC with `SteamDeck=1`, a 1280x800 screen, a software renderer and a virtual
controller, these worked with no keyboard event: launcher, changing and applying a
setting, Quick race, Settings in a race, and Quit.

Not checked: a Steam Deck, Gaming Mode, Proton, the frame rate, battery use, and
Steam's on-screen keyboard.
