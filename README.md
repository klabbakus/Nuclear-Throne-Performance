# Nuclear Throne Performance

An unofficial CPU performance patch for **Nuclear Throne**. It reduces the work that the game does in crowded rooms.

## Install on Windows or Steam Proton

Use the **64-bit Windows game** with `nuclearthrone.exe`. You need only one DLL. Both builds are for testing.

**[Download the standard version.dll](downloads/standard/version.dll?raw=true)** · [Experimental mouse fix](#quick-mouse-clicks) · [Native Linux](#install-on-native-linux)

1. Close Nuclear Throne.
2. In your Steam Library, right-click **Nuclear Throne**.
3. Select **Manage → Browse local files**.
4. Find `nuclearthrone.exe` in the game folder.
5. If the folder contains `version.dll`, move that file to a backup folder.
6. Put the downloaded `version.dll` next to `nuclearthrone.exe`.

```text
Nuclear Throne/
├── nuclearthrone.exe
├── data.win
└── version.dll          ← Put the patch here
```

> [!IMPORTANT]
> Use only the game folder. Leave Windows system files alone.
> If another mod uses `version.dll`, keep its backup. These two DLLs cannot occupy the same location.

**On Windows**, start the game from Steam.

**On Proton**, open **Properties → General → Launch Options**. Save your current options. Enter this line.

```text
WINEDLLOVERRIDES="version=n,b" %command%
```

Start the game from Steam. Keep this line in place while you use the patch.

### Check the installation

Start a solo run. Move near a wall, enter another room, and restart the run.

The patch has no menu. To confirm that it loaded, use the [startup log check](docs/testing.md#check-the-startup-log).

### Remove the patch

1. Close the game.
2. Delete the patch DLL from the game folder.
3. If you made a backup, restore the original `version.dll`.
4. On Proton, restore your previous Steam launch options.

The patch changes the running game in memory. It leaves `nuclearthrone.exe` and `data.win` unchanged on disk.

## Quick mouse clicks

**[Download version.dll with the experimental mouse fix](downloads/mouse-test/version.dll?raw=true)**

This build includes the standard performance changes. Use it if the game misses quick clicks at low frame rates.

Follow the [same installation steps](#install-on-windows-or-steam-proton). If you already use the standard patch, replace its DLL. Keep your original backup.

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
