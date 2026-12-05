# Agent handoff: PS3 XMB on Windows (native recreation)

Written for an agent picking this repository up cold. The active project is the native C++/Qt
recreation of the PS3 4.93 XMB under `native-xmb/`. The earlier firmware-recompilation track has been
removed; this repository is native-only.

## 1. Goal

Reproduce the PS3 XMB's look, feel, navigation and local services as a native Windows application,
using the user's own local firmware assets (read-only) and modern content backends (Steam, Jellyfin,
Spotify, DLNA, Home Assistant, Weather, Tailscale) behind the console's presentation. The XMB is a
living-room HTPC front end. Behaviour and appearance should match the console; the internals are a
from-scratch native renderer and services, not an emulator.

## 2. Start here, in this order

1. [ROADMAP-1.0.md](native-xmb/audit/ROADMAP-1.0.md) - the active 1.0 release-candidate checklist (`main` is on the `0.9.x` line, `v0.9.8` at `46d9b60`): open parity, Steam, launch/return, RPCS3, and pad-only items remaining before 1.0.
2. [HANDOFF-2026-11-25.md](native-xmb/HANDOFF-2026-11-25.md) - historical handoff covering the Linux port, Rust Phases 1-3 untrusted-edge workspace, animated RAF theme playback, and TV column setting; see [HANDOFF-2026-11-17.md](native-xmb/HANDOFF-2026-11-17.md) and [HANDOFF-2026-11-13.md](native-xmb/HANDOFF-2026-11-13.md) for earlier build/run mechanics.
3. [PHASES-2026-11-07.md](native-xmb/audit/PHASES-2026-11-07.md) - historical plan of record, backlog, and parallel workstream structure.
4. [ISA.md](native-xmb/ISA.md) - the completion checklist. An unchecked box stays open until the behaviour has actually been observed; a checked box has runtime evidence.
5. [native-xmb/README.md](native-xmb/README.md) - build, run, controls, architecture boundaries and every service's setup.
6. [audit/README.md](native-xmb/audit/README.md) - the audit index; [FIDELITY-SURFACES-MAP.md](native-xmb/audit/FIDELITY-SURFACES-MAP.md), [FIDELITY-VERDICT.md](native-xmb/audit/FIDELITY-VERDICT.md), and [FIDELITY-NIGHT-2026-11-30.md](native-xmb/audit/FIDELITY-NIGHT-2026-11-30.md) for the per-surface fidelity picture.

## 3. Build and run

From `C:\dev\xmb` in PowerShell:

```powershell
# build into out\integration (exit 255 is normal; look for "Built")
$env:PATH="C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
& .\native-xmb\build.ps1 -OutputDirectory C:/dev/xmb/out/native-xmb

# launcher: rebuilds when stale (-Build forces), runs out\integration, session logs in out\integration\sessions
& .\run-native-xmb.ps1 -Build
```

- **Toolchain:** VS 2022 Build Tools (MSVC), bundled CMake/Ninja, Qt 6.8+ MSVC 64-bit, C++20,
  OpenGL 3.3, FreeType.
- **Assets:** read read-only from `C:\dev\rpcs3\bin\dev_flash` by default (`--dev-flash` overrides).
  Decrypted VSH modules (`fw493/vsh_module`) feed the ribbon rest tables via `--vsh-modules`; without
  them the ribbon uses its approximate fallback.
- **Before relinking:** close the running native executable (LNK1104 otherwise).
- **Gates:** `bun work/ab-layers.ts --all --exe <exe>` (6 fidelity layers + 12 named states),
  `.\work\release-check.ps1 -SkipBuild` (secrets/data/link/commit hygiene),
  `bun work/parity.ts --references-missing` (which states still owe a firmware reference frame).

## 4. Rules that are easy to break

- **Firmware stays private.** Firmware, decrypted modules, extracted assets, recordings, console
  identity and API keys never go into Git or anywhere public. Only source, docs and approved UI
  screenshots are committed. The remote is the public `origin`; still ask before pushing.
- **Use only the firmware already on this machine.** Don't download any other.
- **Other agents work here too.** Run `git status` before editing and commit only your own files.
- **Report only what you observed.** A successful build, a surviving window or a logged FPS is not a
  feature or fidelity claim. Don't invent results, and don't add formal test suites unless asked.
- **Tooling:** Bun/TypeScript for scripts (`~/.bun/bin/bun.exe`; never npm, no Python without
  approval) and C++ for application code.
- **Online features must never fake anything:** no sign-in, purchases, trophies or messages.

## 5. Current state (at `v0.9.8`, `46d9b60`)

Release-candidate line (`0.9.x`) for `1.0`: category navigation, pages/options/dialogs/settings/OSK/PS menu,
themes (animated RAF and still `.p3t` themes, blurred backdrops, Air Paint icon scaling), firmware-read UI wording
(`xmb::firmwareText`), the music player page and visualizer, local media (video with sidecar/PGS/VobSub subtitles,
music, photos, playlists), Jellyfin (direct play, HLS, text and image subtitles), Spotify (PKCE sign-in, Connect
control including `This PC`), DLNA, Steam (library, downloads with `+app_install` start/resume, accounts, actions,
artwork, achievements merged into Trophy Collection), Discord Friends, Seerr requests, Linux AppImage/`.desktop`
support, users (icons, log-out, auto-login), power (restart/sleep/shutdown in kiosk), audio output switching, System
Check, Tailscale, Wake on LAN, Home Assistant, Weather, cold-boot intro, Rust untrusted-edge decoders (Phases 1-9 in
Windows and Linux CI), and input from keyboard, XInput, PlayStation pads, remotes and media keys.

Gates (`v0.9.7`/`v0.9.8`): `bun work/ab-layers.ts --all --exe <exe>` = 37/37 named states PASS plus canonical layer gate;
`work/release-check.ps1 -SkipBuild` PASS; HTPC 4K/60 Hz menu frame pacing, launch/return, and Steam download focus
verified.

What `1.0` still needs is tracked in [ROADMAP-1.0.md](native-xmb/audit/ROADMAP-1.0.md): clearing remaining parity
harness cells (including night and Air Paint checks), closing remaining pad-only kiosk gaps and sound/transition cues,
controller-first Steam install/update/uninstall (`STEAM-CONTROLLER-INSTALL-DESIGN-2026-11-29.md`), and completing the
remaining real-HTPC checks (boot/download frame trace, non-Steam/emulator/RPCS3 launch & trophies, Auto-Off re-check,
and cold-boot pad test).

## 6. When you finish a phase

1. Update [HANDOFF-2026-11-25.md](native-xmb/HANDOFF-2026-11-25.md) (or create a newer dated handoff) and
   [ISA.md](native-xmb/ISA.md) with what was observed and what remains open.
2. Commit only your own files, with author `-c user.name=Al -c user.email=<author email>`.
   No AI attribution in commits, PRs or files.
3. Keep this file's section 2 pointing at the newest handoff.
