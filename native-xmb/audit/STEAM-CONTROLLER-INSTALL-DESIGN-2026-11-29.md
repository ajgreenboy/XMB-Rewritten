# Controller-first Steam install, update and uninstall: design (2026-11-29)

Status: design, nothing built from it yet. Resolves the decision gate in
[STEAM-WORKFLOW-SPEC-2026-11-27.md](STEAM-WORKFLOW-SPEC-2026-11-27.md) section 4.5.1 using the HTPC spike results
(S1-S3 on the real SteamCMD, 2026-11-28; the client console probes in [STEAM-CLI.md](STEAM-CLI.md)). It supersedes the
"SteamCMD is the primary path" assumption in [STEAMCMD.md](STEAMCMD.md).

The goal, unchanged: press Cross on a not-installed title, watch it install with the XMB in front the whole time, play it.
No keyboard, no mouse, no second Steam window.

## 1. What the spikes settled

| Question | Answer | Evidence |
|---|---|---|
| S2: does SteamCMD with the signed-in account leave the client alone? | **No.** It replaces the client's session; the client logs off and does not reconnect. | Client `connection_log`: `RecvMsgClientLoggedOff('Session Replaced')`, `not auto reconnecting`. Process and registry still looked normal, which hid it at first. |
| S1: can the XMB sign in to SteamCMD? | Yes, with a keyboard session; piped stdin is **ignored** for commands, so an in-XMB password hand-off needs ConPTY. First login took about 42 s including the phone approval; the Guard type was "confirm in the mobile app". | `SPIKE-RESULTS.md` (not in the repo; summarised here). |
| S1c: cached login | `+@NoPromptForPassword 1 +login <acct> +quit` succeeds in about 2 s from the cache. **Lifetime unknown.** | same |
| S3: does SteamCMD install land where the client expects? | Yes if `+force_install_dir` is the **library root** (manifest at `<lib>\steamapps\appmanifest_<id>.acf`). | Spacewar into `F:\games`. **Not verified:** that the client UI adopts it without a re-download. |
| Exit codes | Unreliable. `Success!` plus exit 0 also appears for an unentitled app that downloaded 0 bytes. | `SPIKE-RESULTS.md`, finding 1 |
| S4: client-side install without a dialog | **Untested for a real owned title.** `steam.exe +app_install <id>` reaches the client's install machinery (a bogus id failed safely); `app_uninstall` and `app_start_validation` exist and were never run. | `STEAM-CLI.md` section 3.2 |

Decision-table result (spec 4.5.1): S2 failed, so SteamCMD cannot be the primary path while the client runs. S4 decides
what replaces it, so S4 is the next spike (section 7).

## 2. Decision

1. **Primary path: the running client does the work.** The XMB sends the client console commands with
   `steam.exe +app_install <id> [volumeindex]`, `+app_uninstall <id>` and `+app_start_validation <id>` (the forwarder
   process exits in 20-40 ms; output goes to `Steam\logs\console_log.txt`). No second login, no Steam Guard, no session
   conflict, and Steam's own download queue, disk checks and manifest writing stay authoritative.
2. **If S4 shows the client raises a confirmation dialog** for install or uninstall, the XMB treats that as the existing
   stall case: the stall detector raises Steam's window and the row says "Steam is asking you something". It stays
   usable, but it is no longer controller-only for that step; Candidate C (Big Picture) is then the documented fallback.
3. **SteamCMD becomes the fallback, never the first choice**, used only when:
   - the Steam client is **not running** (so there is nothing to sign out), or
   - the owner picks "Install with SteamCMD" and accepts the sign-out warning in section 5.
4. **SteamCMD stays anonymous for read-only work.** `+login anonymous +app_info_print <id>` reads the public `buildid`
   (update detection, spec S5). Anonymous is a different session from the account's, so it never kicks the client. It
   is never used with `app_update` (finding 1).

## 3. Controller flow (what the person sees)

All screens are existing XMB pages; the new part is the state-to-action mapping on the Steam title row (state model R-S1).

| Title state | Cross does | Triangle menu adds |
|---|---|---|
| Not installed | Opens **Install** sheet (below) | Install |
| Installing / Updating | Opens Download Management at that title | (none; Steam gives no pause control) |
| Update available | Opens **Update** sheet (same shape) | Update, Validate |
| Installed | Launch | Validate files, Uninstall |
| Failed / Stalled | Opens the failure sheet (section 6) | Retry, Open in Steam |

**Install sheet** (one screen, all answerable with the pad): title and art, download size (when known), free space on
the target library, the library when there is more than one (D-pad picks it; default is the library with most free
space), then **Install** and **Cancel**. Low space warns and does not block (R-I7). Confirming sends
`+app_install <id> <volumeindex>`.

**Progress and completion.** The row switches to Installing at once (optimistic, marked "waiting for Steam" until Steam's
manifest appears or 10 s pass). After that progress is read from Steam, never invented (R-I2): `appmanifest_<id>.acf`
`StateFlags`, `BytesDownloaded` / `BytesToDownload` where present, and `steamapps\downloading\<id>`, through the existing
queue reader (`steam_downloads.*`, [STEAM-DOWNLOADS.md](STEAM-DOWNLOADS.md)). Completion raises the existing toast and a
library refresh (R-I6), and the row becomes Installed.

**Uninstall.** Triangle menu, Uninstall, then the XMB's existing "this cannot be undone" confirm with the title and its
size on disk. Sends `+app_uninstall <id>`. Refused (greyed with the reason) while the title runs or Steam reports an
operation in progress for it. The folder-deletion fallback (R-I3) is only used when the client is not running, only
inside that title's own library, and needs the same confirm.

## 4. Where the SteamCMD login lives (fallback path only)

- **XMB side:** the account **name** only (`steamcmd/account` preference). Never the password.
- **SteamCMD side:** SteamCMD's own cached login under its install directory (`<steamcmd>\config\config.vdf` and
  related files, created by its first successful login; on the HTPC `C:\Users\<user>\steamcmd`). It is a credential: the
  XMB never reads, copies or logs it, the folder is not in any package or diagnostic bundle, and "Sign out of SteamCMD"
  deletes `config\config.vdf` (documented, confirmed, reversible by signing in again).
- **First sign-in:** the one-time keyboard session in a visible SteamCMD console stays the supported path (it works today,
  S1). The in-XMB sign-in through ConPTY is optional later work and keeps the credential rules R-I8 to R-I13 unchanged
  (masked on-screen keyboard, memory only, wiped after the call, never in an argument, file or log, one attempt per
  user action).
- **Cache expiry:** unknown, so the XMB never assumes it. A cached login that is rejected shows "SteamCMD needs you to
  sign in again" (R-I11), and a run that cannot log in fails closed without prompting (`+@NoPromptForPassword 1`).

## 5. Steam Guard and the session-replaced constraint

- **Guard display.** The phone-approval type (the one the owner has) needs no code, so the XMB shows **"Confirm this
  sign-in in the Steam app on your phone"** with a Cancel and a 90 s timeout, and waits for the login line. The e-mail and
  authenticator-code types need the masked on-screen keyboard. Their exact prompt strings were **not captured**
  (`console_log.txt` does not record the Guard prompt), so the parser fails closed on any prompt it does not recognise:
  "SteamCMD asked for something the XMB does not understand", with the keyboard-session fallback offered (R-I9).
- **Session-replaced rule.** Any SteamCMD login as the account the client is signed in as signs the client out. The XMB
  therefore:
  1. does not start a same-account SteamCMD login while Steam's `ActiveProcess` / the client's connection log says the
     client is online, unless the person confirms the sheet "This signs Steam out of this PC. The XMB will sign it back
     in afterwards.";
  2. after that run, restarts the client hidden through the same path the launch code uses, and confirms the client came
     back by reading `connection_log.txt` (a logon after the SteamCMD run), not by process presence, which proved
     misleading on 2026-11-28;
  3. never runs it while a game is running (it would drop Steam's cloud sync and entitlements checks mid-session).
- **Dedicated account** is not offered: the library belongs to the owner's account.

## 6. Failure, stuck and false-success handling (both paths)

| Situation | Detection | Result shown | Action |
|---|---|---|---|
| Client says nothing after `+app_install` | no manifest or downloading folder within 15 s, nothing new in `console_log.txt` | "Steam did not start the install" | Retry, Open in Steam |
| Client is waiting on a dialog | stall detector (existing, 8 s default) | "Steam is asking you something" | Raise Steam's window (existing) |
| Download stops moving | `BytesDownloaded` unchanged for 120 s while state says downloading and the network is up | "Download stalled" | Retry, Open in Steam; the XMB never kills Steam |
| Client offline / signed out | health model (existing) | the health banner, install disabled | Fix on the Steam health page |
| Not enough disk | manifest or Steam's own error | "Not enough space on <library>" | Choose another library |
| SteamCMD printed `Success!` | the XMB does not trust it: requires progress above 0 bytes, a manifest with `StateFlags` 4, and content in `common\<installdir>` | Installed only when all three hold, else "SteamCMD reported success but nothing was installed" | Remove the empty manifest the run wrote (own folder only), then Retry |
| SteamCMD hangs | no output for 60 s or total cap | "SteamCMD stopped responding" | Kill the process **tree by PID the XMB started**, never by image name; next run expects a forced update check |
| Wrong password / code / rate limit | `ERROR (Invalid Password)` and the other strings | specific message | one attempt per user action, never auto-retry (R-I10) |
| Process killed or XMB closed mid-install | manifest left with a partial `StateFlags` | row shows the real state next scan | Steam resumes; the XMB only reports |

## 7. Verification still needed (owner at the HTPC)

Do these in order; each is small and uses Spacewar (free, app 480, already in `F:\games`).

1. **S4a, read-only:** `steam.exe +app_status 480`. Does the client know the SteamCMD-installed Spacewar (installed, correct
   library and build) or show it as not installed? This answers the S3 adoption question.
2. **S4b:** `steam.exe +app_uninstall 480`, then watch: is there a confirm dialog, and does the library entry disappear?
3. **S4c:** `steam.exe +app_install 480 <volumeindex>`, then watch: does a dialog appear (install location, shortcuts),
   does it use the chosen library, and do `BytesDownloaded` and `StateFlags` move as the queue reader expects?
4. **S1b/S1c:** capture the e-mail and authenticator prompt strings if the owner can trigger them, and re-test the cached
   login after a day and a week to learn its lifetime.
5. **Session-replaced round trip:** run the fallback once with the confirm sheet, and check the client signs back in.

The 2026-11-29 attempt to run S4a over SSH could not reach the HTPC (connection timed out), so none of this is verified.

## 8. Build order after approval

1. Action layer: `SteamClientCommand` (send `+app_install` / `+app_uninstall` / `+app_start_validation`, parse the
   console log tail), with a stand-in client and tests including the "no response" and "dialog" cases.
2. Install and Update sheets, uninstall confirm, state-to-action mapping, all behind a `steam/clientInstall` preference
   that defaults on once S4 passes.
3. Progress, stall and failure rows from section 6, wired to the existing queue reader and stall detector.
4. SteamCMD fallback gating: client-online check, sign-out confirm sheet, restart-and-verify, the false-success guard, and
   the "Sign out of SteamCMD" row.
5. HTPC acceptance items added to [HTPC-ACCEPTANCE.md](HTPC-ACCEPTANCE.md).

Each step keeps the real-TV rule: nothing is called working until it has run on the HTPC.
