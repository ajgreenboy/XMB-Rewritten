# Force VSync (NVIDIA)

Game Settings > **Force VSync (NVIDIA)** lets the owner force VSync on in NVIDIA's driver for every game, and put the
earlier setting back, without any third-party tool.

## The helper: `xmb-gpu-profile.exe`

A small console program built from `src/gpu_profile_cli.cpp`. It uses NVIDIA's Driver Settings (DRS) API, reached by
loading `nvapi64.dll` from System32 at run time (`nvapi_QueryInterface`); no import library and no NVIDIA binary is
built in or shipped. Provenance of the headers: `third_party/nvapi/README.md`, `THIRD-PARTY.md`.

```
xmb-gpu-profile get                    # NVIDIA global profile VSync: On | Application default | Force off | Other | Not available
xmb-gpu-profile status [--json]        # value, profile, driver, elevation, whether a restore record waits
xmb-gpu-profile set-vsync on           # force VSync on (administrator)
xmb-gpu-profile set-vsync default      # put back what was there before (administrator)
  --data-dir <folder>                  # restore record folder; default %ProgramData%\XMB\gpu-profile
```

Exit codes: 0 ok, 1 usage, 2 no NVIDIA driver (nothing touched), 3 driver error, 4 administrator rights needed,
5 restore record error. From a normal prompt:
`powershell -Command "Start-Process xmb-gpu-profile.exe 'set-vsync on' -Verb RunAs -Wait"`.

### Setting and values (NVIDIA's `NvApiDriverSettings.h`)

| Name | Id / value |
|------|-----------|
| `VSYNCMODE_ID` ("Vertical Sync") | `0x00A879CF` |
| `VSYNCMODE_PASSIVE` (application-controlled, the driver default) | `0x60925292` |
| `VSYNCMODE_FORCEOFF` | `0x08416747` |
| `VSYNCMODE_FORCEON` | `0x47814940` |
| `FLIPINTERVAL2`, `3`, `4`, `VIRTUAL` | `0x32610244`, `0x71271021`, `0x13245256`, `0x18888888` |

The tests compare every one of these with the vendored header at compile time.

### Rules

- Only the driver's **current global profile** is opened (`NvAPI_DRS_GetCurrentGlobalProfile`; "Base Profile" on a stock
  install). No other profile and no per-game profile is read or written.
- **Fail closed.** No `nvapi64.dll`, no NVIDIA GPU, a driver without DRS, or any NVAPI error: a clear message, a non-zero
  exit, nothing written. `nvapi64.dll` is loaded from System32 only.
- **Administrator.** `get` and `status` need none. `set-vsync` checks for an elevated token before it writes the restore
  record or the driver, and exits 4 with the way to elevate if it is not.
- **Reversible.** Before the driver is changed, the previous reading goes to `restore.json` (written first, atomically; if
  it cannot be written the driver is left alone). `set-vsync default` puts back exactly that: a user value that was stored
  is written back, and if the driver's own predefined value was in effect the user value is deleted instead. If something
  else changed the setting in between, that value is left alone and the record dropped. A record that names any value the
  driver does not define, or a different setting, is refused.
- `set-vsync on` when VSync is already forced on writes nothing and records nothing (so `default` will not later undo a
  choice this tool did not make).

## The XMB row

`Force VSync (NVIDIA)` sits after Controller Mode on Game Settings (`src/settings_menu.cpp`). Its value is the driver's
reading, kept by `gpu_vsync_host.cpp` from a background `status --json` (started when the page is built, never blocking
it): **On**, **Application default**, **Force off**, **Other**, or **Not available** (no NVIDIA driver, helper missing,
`XMB_GPU_VSYNC=0`); "Checking..." before the first answer. Cross opens a confirmation (`src/gpu_vsync_shell.cpp`) that names
the profile and the value that will be recorded; only after Yes is the helper started with `ShellExecuteEx` `runas`, hidden,
on a worker thread. A declined prompt, a helper that did not start and every non-zero exit code each produce a message and
change nothing. Nothing is changed until the owner confirms, and the row never writes at start-up.

Like the controller driver install, the Windows prompt needs a keyboard or mouse once (the controller cannot reach UAC's
secure desktop). Unlike it, the elevated file is this build's own helper beside the app, not a pinned vendor installer:
under Program Files it is writable only by administrators; in a portable folder it is as trustworthy as that folder.

## Tests

`tests/gpu_vsync_tests.cpp` (`xmb-gpu-vsync-tests`, wired in CMake and `.github/workflows/tests.yml`): argument parsing,
state mapping, the restore record and its refusals, restore/apply plans, the flat-JSON reader and the status document, every
function id against `nvapi_interface.h`, and the built helper's exit codes and `status --json` (exit 0 with a driver, 2
without, JSON agreeing with the exit code; a record is reported as pending; an unreadable one is not trusted and never
modified). The tests never write a driver setting.
