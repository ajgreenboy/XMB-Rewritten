# Kiosk start-up focus guard

Status: implemented (`main.cpp`, `Shell::steamSignInRaised`). Verified locally against a stand-in foreground window;
**not yet verified on the HTPC** (the reported failure was seen there at boot, 2026-11-29).

## The failure

At boot the HTPC showed the XMB with a connected DualSense that did nothing. Clicking the screen made it work. Pad and key
input is only delivered while the XMB is the foreground window, and a kiosk started from the logon task or the watchdog is
not the foreground process. Steam's own start-up window (the hidden client creates a "Steam" window before it signs in), or a
Windows popup, can take the foreground first. The XMB log at that boot shows Steam being hidden but no line about who held the
foreground, and the XMB never asked for it back because nothing had told it to.

A restart of the XMB by the watchdog did not help for the same reason: a process started in the background does not
automatically get the foreground either.

## What the guard does

- Kiosk mode only (`--kiosk`), Windows only.
- Starts when the kiosk window is shown and ticks once a second for 45 s.
- Each tick: if another process holds the foreground (or nothing does), call `bringWindowForward` (the existing recipe:
  raise, activate, attach to the foreground thread's input queue for one `SetForegroundWindow`, focus the view).
- Stops early when a game is running (`Shell::titleRunning`), or when the XMB has deliberately raised a Steam sign-in
  window for the owner to answer (`Shell::steamSignInRaised`), so it never fights a sign-in the owner has to do.
- Logs a `kiosk: focus guard:` line whenever the holder changes and every time it takes the foreground back, naming the
  holder's process id and window title, and `kiosk: focus guard done after N s` at the end. That is the evidence to read
  on the HTPC if the pad is dead at boot again.

## Not covered

- A holder that keeps taking the foreground back after 45 s (Steam's update dialog, a Windows prompt) is not fought; the
  existing Steam hide sweep and the title session still return focus in their own situations.
- If Windows' foreground lock refuses `SetForegroundWindow` for the whole 45 s, the log says "could not take it yet" with
  the holder; the next step would be a different recipe, chosen from that evidence.
