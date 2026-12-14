# Short mouse clicks on Windows and Proton

[Download the mouse test DLL](../downloads/mouse-test/version.dll?raw=true) · [Install or remove the patch](../README.md#install-on-windows-or-steam-proton)

The mouse test DLL includes the performance patch.
Replace only `version.dll`. Keep the same GML mod. The standard build keeps the original mouse behavior.

## What changes

If you press and release a mouse button between updates, the game can miss the press.

The test DLL keeps the press until the next input update.
The game still registers the release. It clears the press after one update.
This change applies to all five mouse buttons, including in menus.

The patch does not change movement, aim, or cooldowns.
If two clicks occur in one update, the game can register only one press.

To check the fix, [open the startup log](../docs/testing.md#check-the-startup-log).
Look for `MouseTaps=1`.

## Offline test results

The test simulated 40 ms clicks. Each game update took 100 ms.
The test varied the start time of each click across 100 positions in the update interval.

| Build | Clicks the input routine detected |
|---|---:|
| Standard | 40 of 100 |
| Mouse test | 100 of 100 |

These results describe the input routine. Other game rules can still prevent an action.

### How the game handles a second click

The game uses a single flag, `clicked`, to remember a pending action.
The table shows results for a simulated player with the Ultra Shovel and sufficient resources.

| Input | Result |
|---|---|
| Press when ready | One action |
| Press with 1 to 14 reload units left | One action when ready |
| Press with 15 or 16 units left | No pending action |
| Two separate presses during the buffer period | One pending action |
| Two active updates in a row | The game reads a press followed by a hold |

Reload units are game values. Their duration depends on reload speed and the update rate.

Code inspection also showed that a weapon swap clears `clicked`.
The swap routine checks `canswap` before it reads the swap press.
The offline tests do not cover a full swap.

## Repeat the checks

Follow the [offline test instructions](../docs/development.md#run-offline-checks).
Run `make test-input`.

The test runs `scrKeyContNext` and `scrPlayerStepShootImpl` from the Windows game.
It sets cooldown values and counts requests to `scrFire`. It does not simulate a full room.

For a live comparison, try quick clicks when the Ultra Shovel is ready.
Compare each click with the keyboard control for the same action.
Check continuous holds, right clicks, swaps, menus, and window focus.
