# HTPC acceptance checklist (owner at the TV)

A short, tickable list for the things only the real living-room PC can prove. Nothing below has been run on the real
hardware yet: every box starts empty, and a ticked box means you saw the pass condition yourself. It complements the
longer runbook ([RELEASE-CHECKLIST.md](RELEASE-CHECKLIST.md), [HTPC-RUN-GUIDE.md](HTPC-RUN-GUIDE.md)); it does not replace it.

Sources, so an item can be traced: [CONTROLLER-MODE.md](CONTROLLER-MODE.md), [STEAM-WORKFLOW-SPEC-2026-11-27.md](STEAM-WORKFLOW-SPEC-2026-11-27.md),
[STEAM-HTPC-SPIKES-2026-11-27.md](STEAM-HTPC-SPIKES-2026-11-27.md), [BD-REMOTE.md](BD-REMOTE.md), [HIGH-DPI.md](HIGH-DPI.md),
[FRAME-PACING.md](FRAME-PACING.md), [BOOT-TIME.md](BOOT-TIME.md), and the SteamCMD spike notes (kept outside the repository).

## How to use it

- `<install>` is the folder holding `re-ps3-native.exe`; `<data>` is `<install>\data`. The app log is `<data>\logs\xmb.log`
  (the watchdog's own log is `<install>\watchdog.log`).
- Search the log from PowerShell: `Select-String -Path <data>\logs\xmb.log -Pattern 'controller:'` (swap the pattern).
- Record the XMB version, Steam client version and Windows build once at the bottom. Never write account names, Steam ids,
  host names or addresses into this file or into anything you attach to the repository.
- Have ready: a Steam title that only accepts an Xbox pad (Black Ops 3), one other Steam game, two Steam accounts with
  "remember password" on, a DualSense, the BD remote, the TV at 4K, and a small free game for the SteamCMD items.
- A failed item is a finding, not a retry loop: note what you saw, copy the log lines, move on.

## 1. Controller Mode

Controller Mode gives Xbox-only games a virtual Xbox 360 pad that follows the DualSense. The PS button never reaches the game.

- [ ] **CM1 Driver row.** Settings > Game Settings > Controller Mode. Pass: the row detail starts `Driver: ready`. (`Steam Input status unknown` after it is expected: the app cannot read that setting.)
- [ ] **CM2 Steam Input is off.** In Steam: Settings > Controller, "Enable Steam Input for PlayStation controllers" is off, and each game under test has no per-game override that turns it on. Pass: both off. If either is on, expect double input; write down which game.
- [ ] **CM3 Black Ops 3 gets a pad.** Launch it from the XMB with the DualSense. Pass: the game shows Xbox prompts and every button, stick and trigger works. Log: `controller: launch app=311210 backend=vigem enabled=1 ... pad=1 started=1`. While the game runs, `joy.cpl` lists one Xbox 360 controller.
- [ ] **CM4 PS button stays with the XMB.** In the game, tap PS, then hold PS. Pass: the in-game XMB opens on tap and the system menu on hold; the game never sees PS (no Steam overlay, no Big Picture). While the XMB is up, the d-pad and sticks do not move the game.
- [ ] **CM5 Pad removed after exit.** Quit once with Quit Game from the in-game XMB and once from the game's own menu. Pass: log `controller: virtual pad removed (...)` each time, and `joy.cpl` no longer lists the Xbox controller. Back at the XMB, no extra pad.
- [ ] **CM6 A second game.** Repeat CM3 to CM5 with one other Steam game. Pass: same results; no double input (the game does not read both the DualSense and the virtual pad).
- [ ] **CM7 Per-title off.** On that game press Triangle > `Controller Mode: Off`, launch. Pass: log shows `enabled=0 ... pad=0`, the game still starts, and no virtual pad appears. Set it back to Default afterwards.

## 2. BD remote and DualSense

- [ ] **BD1 Pairing.** Pair the remote in Windows, then start the XMB. Pass: Windows shows it connected; the log has `pad: BD Remote` (no "refused read access" line).
- [ ] **BD2 Every button.** One press each, a second apart. Pass for all: Up/Down/Left/Right move; Enter is Cross; Return is Circle; Triangle, Circle, Cross, Square act as named; L1, R1, L2, R2, L3, R3, Select, Start act as on a controller; Pop Up/Menu opens the options; PS tap and PS hold behave as on the DualSense. With a video open: Play, Pause, Stop, Prev, Next, Scan Back/Forward (10 s), Instant Back/Forward (15 s), Display, Subtitle, Audio. Tick each key you pressed in the notes.
- [ ] **BD3 Taps and holds.** Tap each arrow as fast as you can; hold one. Pass: every tap is exactly one move; a held arrow repeats after about 0.3 s, then fast, and stops on release. A hold past 30 s stops repeating by design.
- [ ] **BD4 Unknown keys.** Pass: no `bd-remote: ... unknown key code` line for any key listed in BD2. If a key does nothing, set `"bdRemoteLog": true` in `xmb-config.json`, restart, press it, and keep the `bd-remote: report` line.
- [ ] **BD5 Reconnect after sleep.** Sleep the PC, wake it, press a remote key within 10 s. Pass: it works without restarting the XMB (the app rescans every 2 s). Repeat with the remote switched off and on.
- [ ] **DS1 DualSense, every button.** Over USB, then over Bluetooth. Pass: all face buttons, shoulders, triggers, both sticks, d-pad, Create, Options, L3, R3 and PS act as on the controller you expect; the touchpad click does nothing.
- [ ] **DS2 DualSense reconnect after sleep.** Sleep and wake, then press a button (Bluetooth: press PS to reconnect). Pass: the XMB responds with no restart. Also unplug and replug the USB cable during browsing; no stuck key.

## 3. Steam accounts and library

- [ ] **SA1 Two-account guard (R-A4).** With account A on screen, sign in as account B inside the Steam window, then press Cross on a game straight away. Pass: either the library has already followed to B, or Launch is refused with "Steam is signed in as a different account". Never a game launched from the wrong library. Log: `launch: refused for <title> - Steam is signed in as a different account than the library on screen`.
- [ ] **SA2 Switch accounts in the XMB.** Users > Steam Account, switch to the other remembered account. Pass: library, collections and recently played swap with no stale rows left over; the page names the active account and the outcome plainly. An account without remembered password shows "Needs sign-in in Steam" and no switch.
- [ ] **SA3 Hidden games.** Hide one installed and one not-installed game in Steam. Pass: neither appears in the Game column, All Games or Not Installed; both appear only inside the Hidden folder. Unhide: they return.
- [ ] **SA4 Update available.** Pick an installed game with a pending update that Steam has not applied (set it to "update only when I launch it" and wait for a publisher update). Pass: its row says "Update required" and Cross runs Update; afterwards it reads Installed. The state is only as fresh as Steam's last app-info refresh; note that if it is stale.
- [ ] **SA5 SteamCMD cached login.** Users > Steam Account > SteamCMD. Pass: the SteamCMD row shows its location and an account name, not "not signed in". Sign in once with the on-screen keyboard (approve on the phone if Steam Guard asks); the Steam window must stay signed in. Restart the XMB and then the PC: the row still shows the account and a job runs with no password prompt. Re-check after a day and a week and record when it asks again (lifetime unknown).
- [ ] **SA6 Library folder choice.** SteamCMD > Install Location: choose a Steam library on a second drive, then install a small free game you own. Pass: `<library>\steamapps\appmanifest_<id>.acf` exists directly under the chosen library root's `steamapps` folder, the files are in `<library>\steamapps\common\<Game>`, and there is no `steamapps` folder inside the game folder. The Steam window lists the game as installed with no re-download and no "update required", and the XMB row moves to Installed. SteamCMD is given the library root as its install folder; a game folder as install folder would hide the manifest from Steam.
- [ ] **SA7 No false installs.** Do not test with a game you do not own. Pass: an install only counts when download progress went above 0 bytes and the game folder has files; "Success!" with zero bytes is a failure to report.

## 4. Settings file recovery

Do this on a copy of the install folder (its own data folder), or with the app stopped and `<data>\preferences.json` backed up first.

- [ ] **SR1 Zero-filled file.** Overwrite `preferences.json` with 512 zero bytes (`[IO.File]::WriteAllBytes($p,[byte[]]::new(512))`), start the XMB. Pass: it starts on defaults; the damaged file is kept beside it as `preferences.json.corrupt-<date>-<time>`; the log says `preferences: the settings file was empty or blank - kept as ...`. Change one setting: a fresh valid `preferences.json` is written.
- [ ] **SR2 Truncated file.** Replace the file with `{"version":1,"val`. Pass: same recovery, a Settings notification says the file was damaged and names the kept copy, and the log says `damaged`.
- [ ] **SR3 Newer format is left alone.** Replace it with `{"version":99,"values":{}}`. Pass: the file is untouched, no `.corrupt-` copy appears, and Settings reports that the file has an invalid or newer format and is preserved (settings will not save). Restore your backup afterwards.

## 5. Long soak

- [ ] **LS1 Idle soak, 4 hours or more.** Start through the watchdog, then run `packaging\htpc-run.ps1 soak -Label LS1` in a second window (samples memory, handles and CPU every minute). Pass: working set and handle count settle rather than climbing steadily across the run; a remote key at the end responds at once.
- [ ] **LS2 Browse during the soak.** Once an hour browse every column, open a few pages, play music or a video for 30 minutes. Pass: no stutter that was not there at the start, no audio dropout, no freeze.
- [ ] **LS3 No restarts.** Pass: `<install>\watchdog.log` has no crash, restart or safe-mode line for the whole soak. Then end-task `re-ps3-native.exe` once on purpose: it comes back in about 3 s (`--safe` only after two crashes within five minutes).
- [ ] **LS4 Log.** Pass: no warnings in `xmb.log` beyond the known OpenGL texture and context warnings at exit.

## 6. Updater

- [ ] **UP1 Release to release.** On the older release under the watchdog: Settings > System Settings > System Update, confirm. Pass with no keyboard: the new version is offered, downloaded and hash-checked, the XMB exits, the watchdog applies it and restarts, and you are back at the XMB on the new version. `<install>.old` holds the previous install; `xmb-config.json`, preferences and playlists carried over. `watchdog.log` has an `applied` line.
- [ ] **UP2 Up to date.** Run System Update again. Pass: it says this is the latest version and offers nothing.
- [ ] **UP3 Driver install under UAC.** Only on a machine without ViGEmBus (skip and note "driver already present" on the HTPC itself; never remove a working driver to test). Settings > Game Settings > Install controller driver appears only while the driver is missing. Pass: the confirmation names the bundled file and version 1.22.0, a UAC prompt follows, the vendor installer window runs, and afterwards Controller Mode reads `Driver: ready`. Log: `controller: driver installer started (bundled, verified)`. The XMB itself stays unelevated (Task Manager, Elevated column: No). A silent install is not supported, so expect the prompt and the window.

## 7. Display

- [ ] **DP1 1080p.** TV set to 1920x1080, scale 100%. Pass: the whole XMB is visible with no crop; the log line `dpi: kiosk shown: awareness per-monitor (request 1), device ratio 1, window native 1920x1080 ... monitor 1920x1080` has window equal to monitor.
- [ ] **DP2 4K, high scale.** TV at 3840x2160 with Windows scale 100%, 200% and 300% in turn, restarting the XMB each time. Pass at each: nothing cropped at any edge, text sharp (not soft), the `dpi:` line shows window equal to monitor and awareness `per-monitor`. `request 0` means a compatibility setting forced the awareness: report it. `- corrected` is allowed once.
- [ ] **DP3 Smoothness at the TV's refresh rate.** TV in game mode, motion smoothing off. Hold Right across a column and open a page. Pass by eye: no visible hitch at the start of a move. For numbers, start once with `XMB_FRAME_TRACE=<file>` set, quit the XMB normally (the trace is written on orderly shutdown) and run `bun work/frame-report.ts <file>` (or copy the file to another PC); keep the `frame pace:` log lines. Record the display mode (Hz) the TV reports.

## 8. Boot timing

- [ ] **BT1 App start.** Start the XMB twice (the first start after an update is cold because the ribbon cache is rebuilt). Pass: the log has `boot: first frame after N ms`; record N for the second start. The development PC measured about 1 s (median 982 ms); there is no measured HTPC figure yet, so record yours and flag anything above 3 s for a profile run with `XMB_BOOT_PROFILE=1`.
- [ ] **BT2 Sign-in to XMB.** With the logon task on, restart the PC and time, from the Windows desktop appearing to the XMB showing, with a stopwatch. Record it. This has never been measured on a real sign-in boot, so it is a first number, not a pass bar.

## Record

| Field | Value |
|---|---|
| Date | |
| XMB version | |
| Steam client version | |
| Windows build | |
| TV and mode (resolution, Hz, scale) | |
| Items failed (IDs) | |
| Items skipped and why | |
