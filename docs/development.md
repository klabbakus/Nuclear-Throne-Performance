# Build and test the patch

[Installation guide](../README.md) · [Gameplay checks](testing.md)

## Build from source

Use a 64-bit Linux system with Bash, GNU Make, GCC, and binutils.
For Windows builds, install the x86-64 MinGW-w64 compiler.
Run the commands from the repository root.

| Command | Output |
|---|---|
| `make version.dll` | Standard Windows and Proton DLL |
| `make input-dll` | Experimental DLL in `input-test/` |
| `make nt_fastcol.so` | Native Linux patch |
| `make -j3 all` | Standard DLL, Linux patch, profiler, and diagnostic build |
| `make package-windows` | Both DLLs and new checksums in `downloads/` |

The package command replaces the two files in `downloads/`.
Use it only when you prepare a new package.

### Check the downloads

On Linux, run this command from the repository root.

```bash
(cd downloads && sha256sum --check SHA256SUMS)
```

On Windows, open PowerShell in the folder that contains the downloaded DLL.

```powershell
Get-FileHash .\version.dll -Algorithm SHA256
```

Compare the result with the correct row in [SHA256SUMS](../downloads/SHA256SUMS).
The standard build and the mouse test build have different hashes.

## Run offline checks

Install Python 3 and GNU coreutils. Run `make test` to check the patch logic and benchmark tools.
This check uses simulated game data.

For `make test-win-logic`, install Wine development headers and MinGW-w64.
Set `WINE_HEADERS` if the headers are outside `/usr/include/wine/windows`.

These additional checks require your own game files.
Keep the game folders outside the repository.

```text
work/
├── Nuclear-Throne-Performance/
│   ├── Makefile
│   └── tests/
├── nuclear-throne/
│   ├── nuclearthrone
│   ├── assets/
│   └── lib/
└── nuclear-throne-win/
    └── nuclearthrone.exe
```

| Command | Game required | What it checks |
|---|---|---|
| `make test-input` | Windows | Mouse clicks, key presses, and the action buffer |
| `make test-bbox` | Native Linux | 12,000 comparisons of sprite bounds |
| `make bench-combat` | Native Linux | Contact events, movement, timers, and bloom |

These three commands check the executable hash first.
If the hash differs, stop. The test addresses apply to one game build.

The input test also requires Wine headers and MinGW-w64.
It runs selected Windows routines in a private copy on Linux.
It cannot confirm that Windows loads the DLL during play.

## Profile the Loop 30 desert

The profiler requires the matching native Linux game, a graphical session, and Steam.
Use the folder layout above. Keep the patch path free of spaces and colons.

1. Run `make test-bbox` to check the native game build.
2. Build the Linux libraries.

   ```bash
   make -j3 nt_fastcol.so nt_fastcol_stats.so nt_prof.so
   ```

3. Generate the local symbol table.

   ```bash
   python3 extract_symbols.py
   ```

4. Start one run with the patch.

   ```bash
   python3 compare_bench.py l30_desert --spikes
   ```

The launcher uses temporary game settings. It limits the volume to 5%.
It disables screen shake, freeze frames, and automatic pause for the test.

The test visits six sites in area 1-2. It uses Crown of Blood, Laser Brain, and Scarier Face.
The script attempts two Super Plasma Cannon shots at each site.
It overrides the cooldown and ammunition supply for this test.

Each launch has a 25-second limit. A slow run can end before the last site.
The report identifies incomplete sites. Check the layout, enemies, shots, and kills before you compare runs.

For a comparison, omit `--spikes`. The tool runs one verification and four timed launches.

```text
Verify → Original → Patched → Patched → Original
```

## Source guide

| Area | Files |
|---|---|
| Startup and patch selection | [nt_fastcol.c](../nt_fastcol.c), [version_proxy.c](../version_proxy.c) |
| Game function lookup | [Windows](../nt_resolver_win.h), [Linux](../nt_resolver.h) |
| Collision checks | [nt_pairs.h](../nt_pairs.h), [nt_dense.h](../nt_dense.h), [nt_bbox.h](../nt_bbox.h) |
| Game updates | [nt_step.h](../nt_step.h), [nt_alarm.h](../nt_alarm.h), [nt_bloom.h](../nt_bloom.h) |
| Short mouse clicks | [nt_mouse.h](../nt_mouse.h), [input tests](../tests/input.c) |
