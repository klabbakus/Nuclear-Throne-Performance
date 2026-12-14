# Nuclear Throne Performance

An unofficial CPU performance patch for **Nuclear Throne**. It reduces the work that the game does in crowded rooms.

## Install on Windows or Steam Proton

**trik mode** is an opt-in mod for the 64-bit Windows build of Nuclear Throne Together. Installing the files leaves the optimizations off. Load the mod each time you want to use them.

1. Close the game. In Steam, select **Manage → Browse local files**.
2. Back up any existing local `version.dll` outside the game folder. Leave Windows system files alone.
3. Put [version.dll](downloads/standard/version.dll?raw=true) next to `nuclearthrone.exe` and [trik mode.mod.gml](downloads/standard/mods/trik%20mode.mod.gml?raw=true) in `mods`. If upgrading from the two-DLL release, remove the old `trik.dll` from the game folder.

```text
Nuclear Throne/
├── nuclearthrone.exe
├── data.win
├── version.dll
└── mods/
    └── trik mode.mod.gml
```

The single DLL includes the NTT bridge and the optimizations. At startup it forwards Windows version requests and registers the bridge. Only loading trik mode activates the performance changes. The executable and data file stay unchanged on disk.

**Windows** users can launch normally. **Proton** users should save their current Steam launch options and add the following override for the bridge.

```text
WINEDLLOVERRIDES="version=n,b" %command%
```

### Turn trik mode on or off

At character select, enter `/loadmod trik mode.mod.gml` in chat. Look for **trik mode enabled**. Use `/unloadmod trik mode.mod.gml` to turn it off. Restarting the game also clears activation. Keep the mod out of startup scripts for manual loading.

For an unpatched session, simply launch without loading the mod. See the [log check](docs/testing.md#check-the-startup-log) for optional diagnostics.

### Remove the patch

Close the game, remove the two installed files and restore any previous DLL and Steam launch options. Restoring the original always-on patch will re-enable automatic activation.

## Quick mouse clicks

[Download the experimental version.dll](downloads/mouse-test/version.dll?raw=true) to test the short-click fix. Replace only `version.dll` in the standard installation and load the same mod.

```text
Game update          Press   Release          Next game update
     │                 ↓        ↑                    │
     ├─────────────────┴────────┴────────────────────┤
                                      Standard       No press
                                      Mouse fix      One press
```

The fix preserves a short click until the next update. It applies to all five mouse buttons, including in menus.

The game can still treat two rapid clicks as one hold. Movement and aim still depend on the update rate.

[See the input tests and limits](input-test/README.md)

## What changes in crowded rooms

| Game task | What the patch does |
|---|---|
| Find nearby objects | A grid limits the search to nearby cells. |
| Check collisions | The game can skip entire groups of objects that cannot collide. |
| Check sprite shapes | The patch compares many pixels in one operation. |
| Remove defeated enemies | An index helps the game find each entry in its object lists. |
| Update objects and timers | The patch reuses information that many objects share. |
| Draw bloom | The patch reduces CPU work before drawing the glow effect. Bloom stays on. |

The goal is to reduce long frames in busy areas, such as the Loop 30 desert. Results depend on the room and the game build.

### Test status

Offline checks cover collision order, sprite bounds, input handling, and the benchmark tools.
Live Windows and Proton gameplay still need testing. Start with a solo run before you try mods or co-op.

[Check a build or report a problem](docs/testing.md) · [Check the downloads](docs/development.md#check-the-downloads)

## Install on native Linux

Use this procedure if the game folder contains `nuclearthrone` without `.exe`.
For the Windows game on Linux, use the [Proton instructions](#install-on-windows-or-steam-proton).

1. Install GCC and GNU Make.
2. Download the source from **Code → Download ZIP**.
3. Extract the ZIP into a path without spaces or colons.
4. Open a terminal in the folder that contains `Makefile`.
5. Build the patch.

   ```bash
   make nt_fastcol.so
   ```

6. Keep Steam open.
7. Start the game with the launcher.

   ```bash
   bash play_nt.sh
   ```

If Steam uses another library, specify the game folder.

```bash
NT_GAME_DIR="/path/to/steamapps/common/Nuclear Throne" bash play_nt.sh
```

To play without the patch, start the native game directly from Steam.

---

[Build from source](docs/development.md) · [Run the Loop 30 benchmark](docs/development.md#profile-the-loop-30-desert) · [Input tests](input-test/README.md)
