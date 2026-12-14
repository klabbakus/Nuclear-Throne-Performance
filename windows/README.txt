trik mode for Nuclear Throne Together (64-bit Windows test build)

Close the game. Back up any local version.dll outside the game folder.
Copy version.dll beside nuclearthrone.exe. The optional verify-nt.cmd
goes in the same folder.
Merge the mods folder with your existing mods folder. Leave system files alone.
If upgrading from the two-DLL release, remove its old trik.dll.

On Windows, start the game normally. For Proton, use this launch option
to load the bridge and save any previous options before changing them.

WINEDLLOVERRIDES="version=n,b" %command%

The game starts with the optimizations off. At character select, enter
/loadmod trik mode.mod.gml
Look for "trik mode enabled" in chat. To turn it off, enter
/unloadmod trik mode.mod.gml
Restarting the game also clears activation. Keep the mod out of startup scripts.

Optional Windows verification

1. Keep Steam running. Launch verify-nt.cmd. It archives the previous
   nt_fastcol.log and enables diagnostics only for this launch.
2. First leave trik mode unloaded and check that no new patch log appears.
3. Load trik mode as above. Try a solo run, movement near walls, collisions,
   reflections, a room transition and a restart. Unload, reload and unload again before exiting.
4. Check nt_fastcol.log for Portable Active, Verify=1, FastGrid=1,
   FastBBox=1, NoRebuild=0, trik mode disabled and no VERIFY MISMATCH.
   These sampled checks cannot establish gameplay equivalence.

If activation fails, check version.dll, the mod path and the game version.
To uninstall, close the game and remove the supplied files. Restore any
previous launch options and any unrelated local DLL you backed up.
