# Native application captures

## 2026-12-03: root README gallery (v0.9.7, living-room PC)

The eight JPEGs in `screenshots/readme/` illustrate the repository root `README.md`. They replace the v0.3.29 gallery of
synthetic fixtures (below). These are frames from the XMB running on a real living-room PC, on a 4K TV at 200% scaling,
with that machine's real Steam library, Jellyfin server and theme.

- **Build.** `re-ps3-native.exe` 0.9.7 (source revision c91d120), the release build installed on that PC.
- **Method.** The app's own framebuffer grab (`--kiosk --display 0 --script "...,grab=<file>.png,quit"`), 3840x2160, run as a
  second instance with the kiosk stopped and a copy of the PC's data folder (the firmware excluded), through
  `work/htpc-remote.ts exec`. Live clocks: the date and time drawn are the capture time. Each frame is scaled to 1920 wide
  (Lanczos) and saved as JPEG (ffmpeg `-q:v 3`); nothing else is edited.
- **Content.** Game titles, artwork, films, episodes and albums belong to their owners and are shown as the XMB draws them.
- **Privacy.** Checked frame by frame: no account, persona or friend names, avatars, server addresses, host names or user
  paths. A frame of the Steam collections list (personal collection names) and Jellyfin track lists with explicit titles
  were captured and left out.

| File | Shows |
|---|---|
| `01-game-column.jpg` | Game column, Ultimate Marvel vs. Capcom 3 focused, its art as the backdrop |
| `02-game-backdrop.jpg` | Game column, Horizon Zero Dawn Remastered focused |
| `03-jellyfin-movies.jpg` | Jellyfin Movies library, posters, the focused film's backdrop |
| `04-jellyfin-player.jpg` | The video player's control panel over a Jellyfin film, resumed at the server's saved position |
| `05-continue-watching.jpg` | Jellyfin Continue Watching |
| `06-music.jpg` | The music page playing a Jellyfin Music album track |
| `07-options-menu.jpg` | The Triangle options menu on a Steam game |
| `08-settings.jpg` | The Settings column |

## 2026-11-23: earlier root README gallery (v0.3.29, removed)

Ten 1920x1080 PNGs from synthetic fixtures (a stand-in Jellyfin server, a generated photo library, a stand-in installer),
removed on 2026-12-03. `bun work/readme-shots.ts --exe <re-ps3-native.exe> --out <folder>` still regenerates that set.

## 2026-11-21: earlier root README gallery (removed)

The v0.3.21 gallery (`screenshots/v0.3.21/`) was removed on 2026-11-23.

## Earlier captures

October23,2026. Captures are unmodified application screenshots from Computer Use.

| Capture | Observed state |
|---|---|
| [Before decoding correction](screenshots/01-before-colour-fix.jpg) | Incorrect opaque cyan boxes from RGBA reversal |
| [Original Game icons](screenshots/02-original-icons-game.jpg) | RGBA transparency and DXT decoding corrected |
| [Original Settings icons](screenshots/03-original-icons-settings.jpg) | Settings textures decoded from local RCO/GIM |
| [Opaque theme icons](screenshots/04-opaque-theme-icons.jpg) | Green theme, tinted opaque category artwork, revised layout and procedural wave |
| [Original QGL Settings](screenshots/05-original-qgl-settings.jpg) | Original briefcase and embossed Settings shapes; first row-spacing revision |
| [Parent column](screenshots/06-theme-submenu-parent-column.jpg) | Theme submenu retains its parent; first row-spacing revision |
| [Restored selection](screenshots/07-submenu-selection-restored.jpg) | Color remains selected after returning from nested choices; first row-spacing revision |
| [Latest native Video](screenshots/08-original-qgl-video-final-spacing.jpg) | Original category normal maps, final recorded-spacing revision, persisted Green theme |
| [Corrected icon orientation](screenshots/09-icon-orientation-corrected.jpg) | October24: QGL maps normalized vertically; Game grips now point downward; Green theme preserved |
| [User-supplied RPCS3 reference](screenshots/reference-rpcs3-game.png) | Original VSH Game menu, gold theme,19:28 |
| [Current Game column](screenshots/10-game-column.png) | November 11: current build, default theme, fullscreen 1920x1080, Game column with corrected icon orientation |

The reference was attached by the user; it was not captured through automation.
The native catalog and background remain incomplete. Captures do not establish
full visual/functional parity, motion timing, audio or long-run stability.
