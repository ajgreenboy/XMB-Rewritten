# Packaging: a portable HTPC release

These scripts turn a build into a self-contained folder for the living-room PC, and set it up to run the
XMB full-screen at login with a crash watchdog. They are PowerShell only; the app itself is unchanged.

## What is in a package

`build-package.ps1` copies a built output folder (default `out\integration`) into `dist\re-ps3\` and adds
the four scripts below plus `xmb-config.example.json`. The folder is the portable release shape: the
executables, the deployed Qt runtime (`Qt6*.dll`, `platforms\`, `imageformats\`, ...) and the launcher/watchdog.
The `.pdb` debug symbols are not in the package (about 100 MB); with `-Zip` they are written beside it as
`re-ps3-symbols.zip` and published as a separate release asset. **Firmware is never copied** - `dev_flash` stays on the target
and is pointed at by `xmb-config.json`.

| File | What it is |
|---|---|
| `re-ps3-native.exe`, `xmb-manager.exe` | the app and the companion manager |
| `xmb-gpu-profile.exe` | Force VSync (NVIDIA): the console helper behind Game Settings > Force VSync (NVIDIA); see `audit/FORCE-VSYNC.md` |
| `run-kiosk.ps1` | the launcher: resolves firmware/data paths and runs the app `--kiosk --display N` |
| `watchdog.ps1` | loops the kiosk app and restarts it after a crash |
| `install-autostart.ps1` | registers the logon scheduled task that runs the watchdog; optionally creates the Start-menu shortcuts; uninstalls both |
| `silence-gamebar-popup.ps1` | optional, per user: stops the "You'll need a new app to open this ms-gamebar link" popup when Game Bar is uninstalled (`-Undo` reverses; see audit/CONTROLLER-MODE.md) |
| `xmb-config.json` | (you write it) `devFlash`, `dataDir`, `vshModules` paths on the HTPC; optional `display` (screen index) and `kioskIntro` (`true` plays the cold-boot intro on a kiosk start; default off, `--no-intro` still wins; the exe reads it, the scripts need no change) |

## Build a package

```powershell
# from the repo root, after native-xmb\build.ps1 has produced out\integration
& .\native-xmb\packaging\build-package.ps1                 # -> dist\re-ps3
& .\native-xmb\packaging\build-package.ps1 -Zip            # -> dist\re-ps3.zip
```

## Install on the HTPC

The easy way is the installer (`re-ps3-setup.exe`, next section): it also downloads the PS3 system software. The manual steps
below are for the portable zip.

For the release evidence run on the HTPC, `htpc-run.ps1` (in this folder of the repository, not in the package) checks
the install and walks the checklist; see [audit/HTPC-RUN-GUIDE.md](../audit/HTPC-RUN-GUIDE.md).

1. Copy the whole `dist\re-ps3\` folder to the HTPC (keep the exe and the Qt plugins together).
2. Put a local `dev_flash` on the machine and write `xmb-config.json` next to the exe:
   ```json
   { "devFlash": "C:\\PS3\\dev_flash", "dataDir": "C:\\PS3\\xmb-data",
     "vshModules": "C:\\PS3\\vsh_module" }
   ```
   `vshModules` is optional (decrypted `*.prx`; the ribbon falls back to its approximate rest state
   without it). `dataDir` is optional (defaults to `<folder>\data`).
3. Test once by hand:
   ```powershell
   & .\run-kiosk.ps1 -Display 1
   ```
   Confirm the TV is `--display 1` (the second screen) in Windows Display settings; change `-Display` if not.
4. Register autostart and the Start-menu shortcuts:
   ```powershell
   & .\install-autostart.ps1 -Display 1               # logon task only: schedules watchdog.ps1 at sign-in
   & .\install-autostart.ps1 -Display 1 -Shortcuts    # ... plus Start menu "XMB" and "Return to XMB"
   & .\install-autostart.ps1 -Remove                  # remove the logon task only
   & .\install-autostart.ps1 -Uninstall               # remove the logon task and the shortcuts (clean uninstall)
   ```
   The task and the shortcuts are per user and need no administrator rights. "XMB" starts the kiosk through the
   watchdog; "Return to XMB" runs `re-ps3-native.exe --show` (the single-instance command that brings the
   running XMB back to the front). `-ShortcutDirectory <folder>` puts the shortcuts somewhere other than the
   Start menu (used for testing); `-NoTask` creates only the shortcuts; `-TaskName <name>` (or the environment
   variable `XMB_AUTOSTART_TASK`) renames the task, so a test never touches the real `re-ps3-native-kiosk`.

### Start at Sign-in, from the XMB

System Settings has a **Start at Sign-in** row (On/Off). It runs this same `install-autostart.ps1` (with an
argument list, never a shell string), so the row and the script agree on what "on" means: a scheduled task
named `re-ps3-native-kiosk` whose action runs the `watchdog.ps1` that sits next to the running exe. The row
reads its state back from the scheduler. In a dev build with no `watchdog.ps1` beside the exe the row is
listed as unavailable and says why. The row is this build's own (the console has no sign-in).

## Install with the installer (re-ps3-setup.exe)

Each release also has `re-ps3-setup.exe`, built by the release workflow from `installer/re-ps3.iss` around the same folder
the zip carries. It is the easy path for a first install on a new PC; the portable zip and the steps above still work, and the
in-app updater keeps using the zip either way.

- Installs per user, with no administrator prompt, into `%LOCALAPPDATA%\Programs\RE-PS3`. The updater swaps the whole folder
  for the new release (`apply-update.ps1`), which needs a folder the user can write; Program Files would not work.
- **Downloads the PS3 system software itself.** The Firmware page explains this and offers three choices: download from
  Sony now (about 200 MB, the default), "I already have a dev_flash folder" (then you point at it, with an optional
  decrypted `vsh_module` folder), or skip. After the files are installed it runs
  `re-ps3-native.exe --firmware-install <install folder>\data\dev_flash` behind a progress page: Sony's update list, the
  download, a check that the PUP is firmware 4.93, HMAC verification and unpacking into a staging folder, then a rename into
  place (a failed run leaves no half `dev_flash`; a folder that already holds a complete one is left alone). It then writes
  `xmb-config.json` with `devFlash` and `dataDir` pointing there. If the download fails the installer offers Retry or Cancel;
  Cancel (or `/FIRMWARE=skip`) leaves the XMB's own first-run Firmware page to finish it, and the launcher and watchdog start
  the XMB without firmware so that page can run. An upgrade keeps the existing `xmb-config.json` and skips the page.
- Silent installs (`/SILENT`, `/VERYSILENT`) never prompt: they download by default, or take `/FIRMWARE=skip` or
  `/DEVFLASH="C:\path\to\dev_flash"` (an existing folder, used where it is). A failed download is skipped, not retried.
- **Keys.** Unpacking needs Sony's public PUP and package keys, which are never in this repository or in the CI-built
  release. A build made with a local `native-xmb\src\firmware_keys.inc` embeds them, so an installer built from that build
  (`build-package.ps1`, then `ISCC`) downloads and unpacks on its own, but must not be published. A build without them (the CI
  release) can still read a `firmware_keys.inc` (same syntax, see [audit/FIRMWARE-EXTRACT.md](../audit/FIRMWARE-EXTRACT.md))
  placed beside `re-ps3-native.exe`, or the file named by `XMB_FIRMWARE_KEYS`; otherwise the step fails with "decryption keys
  not provided" and the installer offers Retry/Skip.
- Asks which display the TV is (saved for the next upgrade).
- Two ticked options run `install-autostart.ps1` for you: the logon task and the Start-menu shortcuts. Unticking one on an
  upgrade removes it.
- Stops a running XMB from that folder (and its watchdog) before replacing files, and can start it again at the end.
- Uninstall (Settings > Apps) removes the logon task, the shortcuts and the program files, including files a later in-app
  update added, and keeps `xmb-config.json` and `data\` (including the downloaded `data\dev_flash`, which a reinstall finds
  and does not download again) so a reinstall picks up where it left off. Delete `data\` by hand to reclaim that space. The uninstaller's own files
  live in `%LOCALAPPDATA%\RE-PS3\uninstall`, outside the folder the updater swaps.

Build it locally with [Inno Setup 6](https://jrsoftware.org/isinfo.php) after `build-package.ps1`:

```powershell
& "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" /DAppVersion=0.3.1 native-xmb\packaging\installer\re-ps3.iss   # -> dist\re-ps3-setup.exe
```

## Code signing

Unsigned executables get a Windows SmartScreen "Windows protected your PC" warning on first run. The release workflow signs
`re-ps3-native.exe`, `xmb-manager.exe`, `xmb-updater.exe` (before they are zipped) and `re-ps3-setup.exe` with
[Azure Artifact Signing](https://learn.microsoft.com/azure/artifact-signing/) (formerly Trusted Signing), and skips both
signing steps when the secrets below are missing, so an unsigned build still works.

| Repository secret | Value |
|---|---|
| `AZURE_TENANT_ID` | the Entra tenant ID |
| `AZURE_CLIENT_ID` | an app registration with the "Artifact Signing Certificate Profile Signer" role on the signing account |
| `AZURE_CLIENT_SECRET` | a client secret for that app registration |
| `ARTIFACT_SIGNING_ENDPOINT` | the account's regional endpoint, e.g. `https://eus.codesigning.azure.net/` |
| `ARTIFACT_SIGNING_ACCOUNT` | the signing account name |
| `ARTIFACT_SIGNING_PROFILE` | the certificate profile name (Public Trust) |

The uninstaller Inno Setup generates inside the installer is not signed; Windows doesn't show SmartScreen for it because it is
never downloaded. Another signing provider would replace the two `azure/artifact-signing-action` steps with its own.

## Watchdog behaviour

`watchdog.ps1` runs the app, waits for it to exit, and:

- exits cleanly itself when the app quits with code **0** (a deliberate quit);
- restarts after **3 s** when the app crashes (a non-zero exit that survived past `-MinUptimeSeconds`);
- gives up after **5** consecutive runs that exit with a usage error (code 2) or in under 5 s, so a
  bad `dev_flash` path or missing config never spins;
- starts the XMB with **`--safe`** after **2** crashes in a row within **5 minutes** (`-SafeAfterCrashes`,
  `-CrashWindowSeconds`), and goes back to normal after a safe run that lasts **60 s** or more (`-StableSeconds`; a
  normal run that long also clears the crash streak). A safe start that fails fast counts toward the same
  5-rapid-failures give-up above. See `audit/SAFE-MODE.md`.

The log is `watchdog.log` next to the exe; it rotates at 5 MB keeping 3 old copies (`.1` to `.3`), and every decision
(start mode, exit, crash count, switch to safe mode, return to normal, give-up) is a line in it. The app's own log is
pointed at `<data>\logs\xmb.log` (rotated the same way) unless `XMB_LOG` is already set.

### Safe mode and crash files

`re-ps3-native.exe --safe` skips the network clients (Spotify, Jellyfin, DLNA, Tailscale, Home Assistant, Weather, Steam
Store), the Steam/RAWG artwork and site-icon fetches, the theme and the boot intro, and says "Started in safe mode after
repeated errors" in a notification and on System Information. Nothing stored changes. A crash writes a minidump and a
short text file (time, build, exception code, faulting module and offset) to `<data>\crashes\`, newest 5 kept; nothing is
ever uploaded. Settings > System Settings > Diagnostics shows the last crash, the run mode and the log folder.

In kiosk mode "Turn Off the System" shuts Windows down, so the
watchdog never sees it - the machine powers off and the loop dies with it.

## Windows automatic sign-in (your own step)

The logon task only runs once the account is signed in. For a TV that boots straight into the XMB with no
password prompt, turn on Windows automatic sign-in for that account yourself; this package never asks for,
reads or stores a password.

- **netplwiz**: Win+R, `netplwiz`, untick "Users must enter a user name and password to use this computer",
  Apply, and enter the account's password in Windows' own dialog. (On Windows 11 the tickbox may be hidden until
  Settings > Accounts > Sign-in options > "For improved security, only allow Windows Hello sign-in for Microsoft
  accounts" is switched off.)
- **Sysinternals Autologon** (`autologon.exe` from Microsoft Sysinternals): enter the user, domain and password
  once; it stores the password as an LSA secret instead of plain text in the registry.

Both store a credential on this PC, so only the owner should do it, and only on a machine in a trusted room.

The XMB only shows the result: Settings > System Settings > Windows automatic sign-in (and a first-run step) reads
`AutoAdminLogon` and `DefaultUserName` from the Winlogon registry key, read-only. It never reads `DefaultPassword` and
never changes the setting; see [audit/AUTOLOGON.md](../audit/AUTOLOGON.md).

## Elevated windows and the controller

Windows does not let a program send keyboard or mouse input to a window that runs at a higher privilege level (UIPI). While a
window running as administrator is in front (an installer, a program started with "Run as administrator", a UAC prompt), a
normally started XMB cannot drive it with the controller, in Desktop Mode or with the in-game "Enter Text" row. A UAC consent
prompt is worse: it appears on Windows' secure desktop, which no program's input reaches, not even an elevated one.

The XMB detects this and says so instead of failing silently. It asks Windows, with no elevation of its own, whether the process
that owns the foreground window runs with an elevated token. If it does, nothing is sent (key and button releases still go out, so
nothing stays pressed), the XMB shows "Administrator window / The controller cannot drive it", and the log gets one line with the
process id and no window title: "The window in front is running as administrator, so the controller cannot drive it." If the
question cannot be answered, the window is treated as not elevated and the XMB tries as before.

There is no way around the limit from inside the XMB, and none is built: an elevated helper that injects input for the XMB would
let any program running as you drive elevated windows. Two options are left to the owner. The XMB implements neither and never
changes a Windows or UAC setting.

- **Run the XMB at highest privilege.** Register your own scheduled task with "Run with highest privileges" (needs an
  administrator once), or start it with "Run as administrator". An elevated XMB can then drive other elevated windows. Trade-offs:
  everything it launches (games, web apps, emulators) also runs elevated and can change the whole system; the Start at Sign-in
  task the XMB registers is not elevated, so you would replace it with your own; and the UAC consent prompt on the secure desktop
  is still out of reach.
- **Change the UAC prompt behaviour in Windows** (Settings, or Local Security Policy for the administrator elevation prompt, for
  example elevating without prompting). The prompt then never appears. Trade-offs: this is a machine-wide security setting; any
  program running as that administrator can elevate silently. Only the owner should decide it, on a machine in a trusted room.

For most HTPCs the better answer is to avoid elevated programs: do installs and updates that need administrator rights once, at
the keyboard.

## Boot time and the cursor

The app logs `boot: first frame after N ms` (process creation to the first buffer swap) to the Qt log; set
`XMB_LOG=<file>` to capture it. In `--kiosk` the mouse cursor hides after 3 s without movement and returns on
the next movement.

`XMB_BOOT_PROFILE=1` adds `boot-profile: <span> N ms` lines for each start-up stage, and `XMB_BOOT_PREFETCH=0` turns the worker
prefetch off for an A/B; the ribbon's settled state is cached in `<data>/cache/ribbon-settle.bin`
(see [audit/BOOT-TIME.md](../audit/BOOT-TIME.md)).

## Dry-run and safety

- The app's own dry-run switch `XMB_POWER_DRY_RUN=1` logs power actions instead of acting; the watchdog
  does not affect it.
- Test the watchdog loop safely by pointing `xmb-config.json` at a scratch `dataDir` and quitting the app
  (exit 0) to confirm it stops, or by killing the app to confirm it restarts.
### Pending Installers

Game downloads containing one supported `setup.exe`/`install.exe` candidate are kept in the durable
Pending Installers registry instead of being registered as a portable game. From **Game > Pending
Installers**, the XMB shows the exact executable and SHA-256, asks for the destination, and requires an
explicit confirmation before launching `repack-install.ps1`. The helper passes Inno Setup's documented
`/DIR`, `/LANG`, `/NORESTART`, `/SP-`, `/VERYSILENT`, and `/SUPPRESSMSGBOXES` switches, but this is still
UI automation rather than a universal silent-install contract. It does not auto-launch after download or
startup, retries, kill a timed-out installer, or delete an existing destination. The original
`KeepRamLimitOn` option is intentionally not exposed because it was only a placeholder and cannot be
truthfully promised across repack variants.

The install flow is verified against a synthetic installer fixture only; it has not been driven against
a real FitGirl/DODI repack, so real-repack behaviour is unverified.

#### Install (show installer) and the Installing panel

The Pending Installers detail page offers two install rows per library drive. **Install (show installer) in ...** is the
first one; **Install (silent) in ...** is the unattended `repack-install.ps1` path described above and is unchanged.

Show installer starts the real installer directly (no helper, no `/VERYSILENT`, no `/SUPPRESSMSGBOXES`) as a tracked child
process, so its own window is on screen and can be used. It passes `/DIR="<destination>"`, `/LANG=en`, `/NORESTART`, `/SP-`
and `/LOG="<data dir>\installer-logs\<id>-<time>.log"`. It is never started by a download finishing or by the XMB starting:
only the row, then a confirm box that names the exact executable, its SHA-256 and the destination (the hash is re-checked
after the confirmation, and a destination that already exists is refused, never reused and never deleted). Only one visible
installer runs at a time, and while it runs the idle auto-close and display idle do not act.

An **Installing** panel opens at once (and reopens from the same Pending Installers row while the installer runs). Every
value on it comes from something observable, and a value that is not known is not shown:

- elapsed time and whether the process is running, close was requested, or force closing is in progress;
- the step and current file from the tail of the installer's `/LOG` file (Inno lines such as `Starting the installation
  process.`, `-- File entry --`, `Dest filename:`, `Installation process succeeded.`, `Exception message:`), the count of
  file records, and a percentage only if a log line about extraction/progress/installing carries one (never estimated);
- "Written to destination": the destination folder's size, measured off the UI thread every 2 s ("at least" when the scan
  hit its entry cap); an unreadable or missing folder shows no size.

**Close Installer** (the first row, selected by default) sends `WM_CLOSE` to the visible top-level windows of the installer
process and its descendants. Inno usually answers with its own "Exit Setup?" box, which is then yours to answer in the
installer window. If it is still running after 5 s the XMB asks "Force close the installer?" and says a half-finished
install may be left in the destination; only Yes terminates the process tree (identified by pid plus creation time, so a
recycled pid is never touched). No leaves the installer running and Close can be used again. The destination folder is
never deleted. Closing the installer (polite or forced) returns the row to **pending** with no destination recorded.

When the installer exits, the panel classifies what it saw: exit code 0 **and** files in the destination **and** no failure
in the log is "Installer finished" and offers **Register Installed Game** (the same Verify Installation path, which looks for
exactly one game executable; nothing is registered automatically). Exit code 0 with an empty destination, or with a failure
in the log, is "finished, not verified" and is never claimed as installed. A non-zero exit shows the code and the log path
and records `nonzero`. A crash is reported as a crash. There is no retry and no automatic kill, timeout or cleanup.

Quitting the XMB while a visible installer runs ends the installer with it (the child is parented to the XMB, as for any
tracked title); the half-finished destination is left in place and the pending row stays recorded as launching until the
next Pending Installers visit finds the process gone and marks it launch-failed.

Tests: `xmb-installer-panel-tests` (option `XMB_INSTALLER_PANEL_BUILD_TESTS`) covers the log parser, status derivation,
exit classification, the close escalation state machine and the process-tree selection as pure logic, then runs them against
`xmb-installer-standin`, a synthetic Inno-like installer (window, `/LOG` file, files written to `/DIR`, modes success / fail /
nofiles / stubborn). `work/installer-panel-e2e.ts` drives the real XMB through the whole flow against that stand-in. No real
repack or game installer is ever downloaded or run by these.

Unverified: the behaviour of real DODI / FitGirl installers. In particular not observed: whether their `/LOG` carries
extraction progress (Inno itself logs no percentage, so the Progress line may simply never appear), whether their custom
decompression screen reacts to `WM_CLOSE` and how, whether a setup that requests elevation can be started this way (a
start refused for lack of elevation is reported as "could not be started"), and whether the log stays readable while the
installer writes it (it does for the stand-in, which opens it with read sharing).
