# Steam launch overlapped with the game-boot animation

HTPC logs showed the order `gameboot: anim_gameboot started` ... `gameboot: Finished event at 2.8 s; launching` and only then
`steam -applaunch <id>`. The title takes ~40 s to appear, so the 2.8 s animation was a pure sequential add-on to the wait.

## What changed

For a **Steam title on Windows with the launch cover in use and a game-boot animation available**, the launch command runs at the
moment Open is committed, while the animation plays. Everything else keeps the old order (RPCS3 titles, imported game apps, the
steam:// hand-off on Linux, `XMB_NO_GAMEBOOT=1`, `XMB_LAUNCH_COVER=0`, a pinned `XMB_GAMEBOOT_AT` capture).

| | Before | Overlap |
|---|---|---|
| t = 0 | Open; animation starts | Open; animation starts; controller pad created, `steam -applaunch` issued |
| t = 2.8 s | Finished: cover opaque, pad created, command issued | Finished: the armed cover goes opaque |
| Steam stall timer | from the command (t = 2.8 s) | from the command (t = 0); `steam-stall: command sent` is logged at launch, as before |
| Cover no-window timeout / hard cap | from the cover's start (t = 2.8 s) | from the cover's start (t = 0, the command) |

The pure decisions live in `src/launch_plan.h` (`xmb-launch-plan-tests`): `choose()` picks the order, `Sequence` guarantees one
launch per Open, `revealEarly()` and `Timeline` (the `launch-timing:` line).

## The armed cover

`LaunchCover::begin(..., armed=true)` puts the state machine straight into Hold (so the title starts at once through the same
`takeLaunchDue()` path) but keeps the window at opacity 0. The controller pad is still created before the launch inside
`launchSteamApp` (`controllerLaunch`), exactly as today. The cover goes opaque (`reveal()`, repaint, two `DwmFlush`) at the first of:

1. the animation ended or was skipped (`GameBoot::beginOverlapped`'s `atEnd` callback);
2. a window of the title was seen while armed (sampled every 50 ms; the opaque log line says "a title window showed before the
   animation ended"). Worst case the cover lags that window by one sample plus two compositor frames; the e2e measures it.

From the moment it is opaque it behaves as before: Hold, window sampling, settle, fade, hand-off, watchdog. Until then an armed
cover ignores presses (`armed()` makes `Shell::launchCoverPress` return false, so the press is not consumed there), the settle
logic is not fed, and a Steam window that needs the owner (stall dismissal, sweep withdrawal) still works because those go
through `dismiss()` / `withdraw()`, which end an armed cover too.

If the launch had to wait (Steam background mode signing the client in) and only runs after the animation, `coverLaunch` sees
`GameBoot::active() == false` and takes the old fade-to-black path.

## Presses, repeats and cancel

There is **no cancel**: once `steam -applaunch` ran the title belongs to Steam, so nothing during the animation withdraws it. Back,
Enter or any key during the animation reaches `Coldboot::skip()` (the game boot holds the GUI), exactly as before:

- before 0.4 s: ignored (the press that chose the title, or a held key repeating);
- from 0.4 s: skips the animation. In Overlap this only ends the animation and reveals the cover; it cannot launch (the one launch
  already ran). In the old order it launches, as before.
- A second Open while the animation plays is refused twice over: `Shell::commitSteamLaunch` ignores it while
  `GameBoot::active()`, and `launchplan::Sequence::commit` refuses a commit while busy. (The old `GameBoot::begin` ran the launch
  immediately for a begin during an active sequence; Steam titles no longer reach it that way.)

After the animation, presses reach the cover as before (a press while it holds fades it out in 150 ms).

## A/B and logs

`XMB_LAUNCH_AFTER_BOOT_ANIM=1` (any non-zero integer) restores the old sequential order. Each milestone logs one cumulative line
(`at` = ms since the Unix epoch of that line; offsets are ms from the press that committed the title, `-` = not reached):

```
launch-timing: mode=overlap press=0 launchCommand=41 animationEnd=2800 coverOpaque=2826 windowSeen=- launchLeadMs=2759 at=...
```

`launch: order=overlap|after-animation ...` precedes it. `launchLeadMs` is how much earlier than the animation's end the command
ran (0 in the old order). In the old order `coverOpaque` precedes `launchCommand` (the cover is opaque before the process exists);
in Overlap `launchCommand` precedes `coverOpaque` and the guarantee is "opaque before any window of the title is visible", not
"before the process exists".

## Trade-offs

- The title's process now starts while the XMB is still on screen. A very fast window (< 2.8 s) is covered within ~50 ms plus two
  compositor frames, not before it exists. Steam titles start a launcher, run redistributables or sit behind a Cloud sync, so
  this is the rare case; the old order's cost was 2.8 s on every launch.
- A display-mode switch some titles apply at start now happens while the animation is still drawing (the cover follows the monitor
  rect once visible; the animation is rendered by the XMB's own window, which follows the same switch).
- The launch command and the controller-pad creation run synchronously inside the press handler; the animation clock starts before
  them, so a slow command shortens the first frames' timeline rather than delaying the end.

## Verification

- `xmb-launch-plan-tests` (CI): mode choice, env switch, one launch per commit in both orders, repeated commits refused, skip
  rules, no launch ever from a press in Overlap, the timing line.
- `bun work/launch-overlap-e2e.ts` (real shell, fake Steam, real game boot; takes the monitor; hold the gate lock): cases `late`
  (window after the animation), `early` (window during it), `repeat` (four presses, one launch, a skip), `after` (A/B switch),
  `stall` (Steam dialog: stall measured from the command).
- Not verified: a real `steam -applaunch` on the HTPC (the e2e uses the fake Steam seam), a real display-mode switch, Steam's
  background-mode sign-in wait followed by an overlapped start.

## Activating the game window

HTPC evidence: Black Ops 3 opened windowed although its config says fullscreen, and went fullscreen only once it had focus; the XMB
log showed Windows Search as the foreground window just before `steam-stall: game window seen`. Nothing activated the game after the
XMB / cover yielded. Now, when the launched title's own top-level window is first seen (the cover's window sampler, every 50-100 ms,
or the stall watcher's 1 s poll, whichever sees it first) the shell activates it:

- `launchplan::Activation` (pure, unit-tested) decides: an attempt at once, then every 500 ms, at most 10 attempts / 5 s from the
  first sighting; it stops when the game's process owns the foreground (success), when the in-game XMB is up (the owner returned on
  purpose), when the window or the title is gone, or when it gave up.
- It never takes the foreground from a Steam dialog the stall logic raised: while `steamStall_.holding()` nothing is attempted and
  the held time does not count against the 5 s.
- An attempt is `steamstall::activateWindow`: restore if minimised, `SetWindowPos(HWND_TOP)`, `SetForegroundWindow` through the
  `AttachThreadInput` workaround (the same code the stall raise uses). A topmost launch cover stays over the window until it fades,
  so activation never shows the window early; it only gives it the foreground (and so its fullscreen switch).
- Each attempt logs `launch-timing: activate game window attempt=N hwnd=... pid=... foregroundBefore=<pid> "<title>" foregroundAfter=<pid>
  "<title>" ok=<0|1>` and the end logs `... done (<why>) attempts=N foreground=<pid> "<title>"`.
- Steam titles only (the watcher is the Steam one). `XMB_ACTIVATE_GAME_WINDOW=0` turns it off.

A repeated Open on the title that is already launching or running (a key held past the game boot) is now ignored with a log line
instead of issuing a second `steam -applaunch`.

## 2026-12-06: the animation is no longer cut off by an early window

Screen recordings of stand-in launches showed the boot animation was never seen: the title window appeared 0.9-1.6 s in, the armed
cover went opaque at once and the XMB stopped drawing because it lost the foreground, so the screen was black for 0.6-4 s instead.
Now (`launch_plan.h earlyWindow`):
- a non-exclusive title window that shows before the animation ends holds the XMB's own window topmost (never activated), and the
  XMB keeps drawing while `GameBoot::active()` (`TitleSession` hook `keepRendering`). The cover goes opaque when the animation
  ends, as without an early window; the XMB then drops straight behind the title's window, so the fade reveals the game.
- an exclusive-fullscreen window still makes the cover opaque at once (nothing can sit above it).
- a title that settles in a window smaller than its monitor keeps the cover as a black backdrop right behind its window until that
  window goes away or grows to cover the monitor (vkcube had shown in a corner over a stale frame and the taskbar).
- Open while a launch waits for the Steam client is ignored too (each repeated Cross had replayed the animation).
Verified with gdigrab recordings of the stand-in (borderless, late fullscreen) and vkcube; NOT verified with real Steam games.
