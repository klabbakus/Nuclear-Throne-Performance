# Check the patch

[Installation guide](../README.md) · [Remove the patch](../README.md#remove-the-patch)

## Check the startup log

Close the game. If you need an old `nt_fastcol.log`, move it to a backup folder first.

### Windows

1. Keep Steam open.
2. Open the game folder in File Explorer.
3. Type `cmd` in the address bar.
4. Press **Enter**.
5. Run these commands in the new window.

   ```bat
   set "NT_FASTCOL_LOG=1"
   nuclearthrone.exe
   ```

6. Leave the mod unloaded first. Check that the game creates no new patch log.
7. Enter `/loadmod trik mode.mod.gml` in chat and check for `trik mode enabled`.
8. Test a run, return to character select and enter `/unloadmod trik mode.mod.gml`.
9. Load the mod again, confirm activation, and unload it once more.
10. Close the game and the command window.

### Steam Proton

1. Save your current Steam launch options.
2. Use these options for one launch.

   ```text
   WINEDLLOVERRIDES="version=n,b" NT_FASTCOL_LOG=1 %command%
   ```

3. Start the game from Steam.
4. Follow steps 6–9 above, then close the game.
5. Restore the launch options you used before this check.

### Read the result

Open `nt_fastcol.log` in the game folder. Check the date of the file.

| Log entry | Meaning |
|---|---|
| `Portable Active` | The patch started. |
| `trik mode disabled` | Cleanup restored the original runner code. |
| `FastGrid=1` | The grid search is active. |
| `FastBBox=1` | The shortcut for sprite bounds is active. |
| `NoRebuild=0` | The game keeps its usual rebuild behavior. This is the default. |
| `MouseTaps=1` | The optional mouse fix is active. Only the mouse build prints this setting. |
| `MouseTaps=0` | The mouse build could not apply the fix. The game keeps its usual input behavior. |

If no log appears after loading the mod, check `version.dll` and the mod path.
Check that the game can write to its folder. Steam can also restart the game without the temporary settings.

## Check gameplay on Windows

Use this optional check to compare selected patch results with the original game logic.
The extra checks take CPU time. Use normal launches for performance tests.

1. Close the game.
2. Put [verify-nt.cmd](../windows/verify-nt.cmd?raw=true) next to the patch DLL.
3. Keep Steam open.
4. Double-click `verify-nt.cmd`.
5. Enter `/loadmod trik mode.mod.gml` in chat and start a solo run.
6. Check movement near walls and projectile reflections.
7. Enter another room.
8. Restart the run.
9. Close the game normally.
10. Read the result in the command window.

The script keeps a copy of the previous log. A `VERIFY MISMATCH` entry indicates a difference.
The checks cover only part of the game.

## Report a problem

If the game cannot start, [remove the patch](../README.md#remove-the-patch) first.
Check whether the same problem occurs without the patch.

Include these details in your report.

- Operating system and game version
- Windows, Proton, or native Linux
- Standard build or mouse test build
- Active mods, character, loop, and area
- Steps to repeat the problem
- Expected result and actual result

Check the log for personal information before you share an excerpt.
