# World Driver Championship tracks

The launcher can prepare 58 layout and direction variants across ten
locations for Time Trials and Single Race. This feature is experimental.

## Set up and play

1. Open the launcher and choose **World Driver Championship tracks**. If
   desktop starts straight in the game, exit and launch with `--launcher`.
2. Choose **Choose ROM** and select your own unmodified North American
   *World Driver Championship* dump in big-endian `.z64` format.
3. Wait for preparation to finish, then choose **Start Engine** on desktop or
   **Play** on Android. In Time Trials or Single Race, use the circuit arrows
   to browse past the stock circuits. Hawaii A follows Circuit 6. With three
   or four players, Hawaii A follows Circuit 3. Moving left from Circuit 1
   selects Black Forest BR.

**These races share Circuit 1’s record slot.** Use a separate profile on
desktop if you want to keep your Circuit 1 records. The courses follow the
donor game’s route and elevation using generated pavement, collision, grids,
AI waypoints and minimaps. They omit the original scenery, textures, barriers
and banking. Arcade and Championship use the stock circuits.

If the launcher rejects your ROM, check its region and byte order and choose
the file again. Closing the picker cancels setup. During preparation, select
the track entry again on desktop or tap **Cancel course preparation** on
Android. A failed or cancelled import leaves your current setup in place.

## Return to the stock circuits

Exit the game, reopen the launcher, choose **World Driver Championship
tracks**, and select **Disable** before starting again. The launcher keeps
prepared courses in the current profile, including portable profiles, so you
can re-enable them without your ROM. It may ask for the ROM again if the
prepared data is damaged or a later version changes the cache format.

On desktop, the standalone WDC mod and Track Lab packages take precedence if
enabled. Turn off the standalone package in **Mods & texture packs** or remove
the Track Lab launch option to use the built-in courses.

To remove the prepared data, close the game and delete `wdc-courses.bin`
from the current profile. Android keeps this file in the app’s private storage.
