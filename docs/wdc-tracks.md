# World Driver Championship tracks

Prepare 58 layout and direction variants across ten locations for Time Trials
and Single Race. This feature is experimental.

## Set up and play

1. On desktop, press **F1**, **Escape**, or your controller’s menu button to
   open Settings. Open **Mods**, find **World Driver Championship tracks**,
   and select **Manage**. On Android, tap **World Driver Championship tracks**
   in the launcher.
2. Select **Choose ROM** and choose your own unmodified North American
   *World Driver Championship* dump in big-endian `.z64` format.
3. When preparation finishes, the courses are enabled for the next start.
   If the game is already running, close and reopen it. From the launcher,
   select **Start Engine** on desktop or **Play** on Android.
4. In Time Trials or Single Race, use the circuit arrows to browse past the
   stock circuits. Hawaii A follows Circuit 6. With three or four players,
   Hawaii A follows Circuit 3. Moving left from Circuit 1 selects Black Forest BR.

**These races share Circuit 1’s record slot.** Use a separate profile on
desktop if you want to keep your Circuit 1 records. The courses follow the
donor game’s route and elevation using generated pavement, collision, grids,
AI waypoints and minimaps. They omit the original scenery, textures, barriers
and banking. Arcade and Championship use the stock circuits.

If setup rejects your ROM, check its region and byte order and choose the file
again. Closing the picker cancels setup. During preparation, select **Cancel**
on desktop or **Cancel course preparation** on Android. A failed or cancelled
import leaves your current setup in place.

## Return to the stock circuits

On desktop, go to **Settings > Mods > World Driver Championship tracks**,
select **Manage**, then **Disable**. Restart the game to apply the change.
On Android, return to the launcher and disable the tracks before starting the
game. You can re-enable the prepared courses without your ROM. If the prepared
data is damaged, setup asks you to choose the ROM again.

On desktop, the standalone WDC mod and Track Lab packages take precedence if
enabled. Turn off the standalone package in **Settings > Mods** before starting
the game, or restart without the Track Lab launch option.

To remove the prepared data, close the game and delete
`mod_config/wdc/wdc-courses.bin` from your current profile. The game moves
existing course data there automatically when possible. If an older
`wdc-courses.bin` remains at the top of your profile, delete it too. Android
stores the cache in the app’s private storage.
