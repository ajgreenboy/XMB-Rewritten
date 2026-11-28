# Steam launch stall

## The problem

`steam -applaunch <id>` sometimes does not start the title. Steam puts up a modal dialog of its own (observed: Steam Cloud
"sync failed"; Steam's console log says `LaunchApp waiting for user response to SynchronizingCloud`) and waits for the owner.
The XMB covers the screen at that moment: the black launch cover (`launch_cover.h`, no-window timeout 45 s for Steam) is over
the monitor and the XMB itself is fullscreen. Nobody can see or answer the dialog, Steam's registry `RunningAppID` stays 0,
and the title never starts.

## What happens now

A Steam launch is watched by a small state machine (`src/steam_stall.h`, pure, unit-tested) fed from the shell's existing
one-second Steam poll (`Shell::pollSteamGame`).

1. `launchSteamApp` sends the command and starts the stall clock (`steam-stall: command sent`).
2. Each poll gathers: Steam's registry says the app is running (RunningAppID / Running flag), a process of the title runs from
   its install folder (or the shortcut's exe), that process has a window, and whether the title is updating.
   Any of the first three means the title is starting: the stall handling never fires. An update before the title runs
   (`Updating`) pins the clock, as the launch wait already does, because an update is progress and not a stall.
3. If none of them is seen within the threshold (default **8 s**, `XMB_STEAM_STALL_MS`, 500..600000, `0` turns the feature off)
   the launch is **stalled on Steam**:
   - the black launch cover is dismissed at once, without a fade (`LaunchCover::dismiss`);
   - Steam's windows are looked for by owning process (steam.exe, steamwebhelper.exe under it: `steamhide::clientProcesses`);
   - the XMB window is taken out of the topmost band if it was in it (`steamstall::lowerXmb`), and the Steam windows are
     brought forward with the documented foreground-lock route (thread-input attach, nothing injected), the dialog on top
     and holding the foreground, so the owner can answer with the controller or keyboard;
   - while this holds, Steam background mode's window sweep stops hiding Steam windows (`Shell::sweepSteamWindows`); the
     handles the sweep hid earlier in this launch are kept and used as a last resort when no visible window qualifies.
4. If no Steam window can be found at all, one notification is shown: "Steam is waiting for a response" (the same
   `notify()` style as "Steam is showing a message").
5. Release, which puts the XMB's topmost state back, asks for its foreground (`foregroundRequested` ->
   `bringWindowForward`, which also gives its view the input focus) and logs `XMB foreground=` 400 ms later:
   - the dialog (the first window raised) was answered or closed (`Steam's window was answered or closed`);
   - the owner came back to the XMB themselves (XMB foreground for 2 s after the raise);
   - the launch ended (wait expired, title stopped);
   - the title started: only the stall's own state is released; the foreground and the topmost band are left to the
     code that already manages a running title.

Non-Steam launches (RPCS3, imported games, web apps) never reach this code. Non-Steam *shortcuts* launched through Steam
do, since they can raise the same dialogs.

### Which windows

`steamstall::selectWindows` (pure): owned by one of Steam's pids, not DWM-cloaked, not Windows/Chromium plumbing (IME,
message windows, tooltips), at least 120x80, titled (an untitled window only if it is an owned dialog). Ranked: titled owned
dialogs, then titled top-level windows, then untitled owned dialogs; windows that are not visible are used only when the
sweep hid them and nothing visible qualifies. The first-ranked window ends up on top.

## Log lines (all `steam-stall:` and on one epoch clock with `launch-cover:`)

```
steam-stall: command sent app=<id> stallAfterMs=<n> at=<ms>
steam-stall: Steam registry app id seen app=<id> after=<ms> ms at=<ms>
steam-stall: game process seen after=<ms> ms at=<ms>
steam-stall: game window seen after=<ms> ms at=<ms>
steam-stall: stall detected app=<id> after=<ms> ms (...) at=<ms>
launch-cover: dismissed (Steam is waiting for a response) at=<ms>
steam-stall: Steam window raised count=<n> foreground=<0|1> xmbWasTopmost=<0|1> windows="<title>" [<class>], ... after=<ms> ms at=<ms>
steam-stall: no Steam window found to bring forward; telling the owner at=<ms>
steam-stall: released (<reason>) at=<ms>
steam-stall: XMB foreground=<0|1> after release at=<ms>
```

## Tests

- `xmb-steam-stall-tests` (`tests/steam_stall_tests.cpp`, wired in CMake `XMB_STEAM_STALL_BUILD_TESTS` and
  `.github/workflows/tests.yml`): the pure machine on a fake clock (threshold, no fire on a normal start, update pins the
  clock, toast only without a window, every release reason, restart, disabled), window selection, and, with
  `xmb-steam-stall-standin.exe` and a scratch directory as arguments, the Win32 part: a dialog owned by **another process**
  is found by pid next to its plumbing windows, a fullscreen **topmost** XMB-like window covers it, and the real
  `lowerXmb` / `raiseWindows` / `restoreXmb` bring it over the XMB (z-order, hit test, foreground) and put the XMB back.
- `work/steam-stall-e2e.ts`: the real XMB, a fake Steam library, and the stand-in playing Steam's client (`stall`: dialog up,
  cover dropped, dialog raised and in front per the stand-in's 100 ms probe, released after it closes; `normal`: the
  title starts at once and nothing fires; `nowindow`: toast). It takes the monitor for about 30 s per case.

Test seams: `XMB_STEAM_STALL_MS`; `XMB_STEAM_STALL_FAKE_STEAM=<image name>` names the stand-in that plays Steam's client
under `XMB_STEAM_FAKE=1` (without it the stall handling is off in fake runs, so existing fake-Steam runs are unchanged).

## Not verified here

- The real Steam Cloud dialog on the HTPC: its window class, whether it is owned or top-level, which process owns it
  (steam.exe or steamwebhelper.exe), and whether Steam's own foreground handling lets it keep the foreground. The selection
  rules are conservative guesses from Steam's windows seen elsewhere (`steam_hidden.cpp`); the `windows=` field of the raised
  line records the real title and class for the next investigation.
- Answering the dialog with a **controller**: whether Steam Input / the XMB's pad handling delivers the pad to Steam's window
  while it is in front. Keyboard and mouse are ordinary window input.
- That the stall threshold (8 s) is long enough on the HTPC's slowest legitimate launches (a launcher splash that never shows
  a window and never sets the registry). A false stall only costs a raised Steam window, and the launch continues.
