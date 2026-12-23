# Native C++ XMB recreation

This is the application: a native C++20 / Qt 6 rebuild of the PS3 4.93 XMB. It reads your own local
`dev_flash` read-only and ships no Sony asset. The repository-level overview is [../README.md](../README.md).

The target is complete behavior and presentation coverage. The build is feature-complete for daily HTPC use,
but fidelity to the console is partial and measured per surface
([audit/FIDELITY-VERDICT.md](audit/FIDELITY-VERDICT.md)), so this is **not a completed XMB recreation**.

## Build and run

You need Windows 10/11 x64, Visual Studio 2022 with the C++ workload and a Qt 6.8+ MSVC kit with Widgets,
OpenGLWidgets, Multimedia, Concurrent and Network ([INSTALL.md](INSTALL.md) section 1 has the full list). To
*run* it you also need a local PS3 4.93 `dev_flash`; a clone without one still builds.

From the repository root:

```powershell
& .\native-xmb\build.ps1                                   # -> out\integration\re-ps3-native.exe, xmb-manager.exe, deployed Qt
& .\run-native-xmb.ps1 -FlashRoot C:\path\to\dev_flash
```

- `build.ps1` finds Qt under `C:\Qt\<version>\msvc2022_64` (newest first) or takes `-QtRoot`; `-OutputDirectory`
  builds somewhere else. Stop a running `re-ps3-native.exe` first (the linker fails with LNK1104 otherwise).
- `run-native-xmb.ps1` rebuilds when the sources changed, then starts the app. `-FlashRoot` defaults to a sibling
  `..\rpcs3\bin\dev_flash`; `-VshModules` (or `fw493\vsh_module`) supplies the optional decrypted modules for the
  ribbon. Its data folder is `out\native-xmb\data` and its per-run logs are under `out\integration\sessions\`.
- `out/` is git-ignored. No firmware asset is copied into source control.

Font coverage also requires FreeType: CMake uses an installed FreeType package or the Qt SDK's bundled
library/header targets. The recovered glyph-load settings and remaining parity work are in
`audit/FONT-MATCHING.md`.

Keyboard: arrows navigate, Enter activates, Escape or Backspace returns, T opens the item options menu
(Triangle), F11 toggles full screen, Space pauses/resumes media; the volume media keys drive the volume HUD.
XInput D-pad and A/B share the same actions.

### Tests and the verification gate

The test runners are off by default; each has a CMake option (`XMB_STEAM_VDF_BUILD_TESTS`, `XMB_STEAM_HIDE_BUILD_TESTS`,
`XMB_SETUP_BUILD_TESTS`, `XMB_AUTOLOGON_BUILD_TESTS`, `XMB_UPDATER_BUILD_TESTS`, `XMB_FIRMWARE_BUILD_TESTS`,
`XMB_RELEASE_BUILD_TESTS`, `XMB_MANAGER_BUILD_TESTS`, `XMB_DISCORD_BUILD_TESTS`, `XMB_FOLDER_BROWSER_BUILD_TESTS`). From a Visual Studio developer prompt, configure with the option on (`cmake -S native-xmb -B out/tests -G Ninja -DCMAKE_PREFIX_PATH=<Qt kit> -DXMB_STEAM_VDF_BUILD_TESTS=ON`), build the matching
`xmb-*-tests` target and run the executable.

The render gate is a Bun script (Bun 1.x; the project uses `bun`, never Node/npm):

```powershell
bun work/ab-layers.ts --list                  # layers and crops; needs nothing local
bun work/ab-layers.ts --state <name>          # capture one named state and gate it
bun work/ab-layers.ts --all                   # the full gate: stored pair + canonical capture + every state
.\work\release-check.ps1 -SkipBuild           # secret, firmware-data, link and stale-commit scans only
```

The gate compares against stored frames and state references under **`out/native-reference/`, which is untracked
and absent on a fresh clone**. It holds RPCS3 captures of the console and baselines derived from firmware data,
neither of which can be redistributed. Without it `--state`/`--all` stop with "reference missing" or "data seed
missing" (exit 2); building, running, the unit tests, `--list` and `release-check.ps1 -SkipBuild` all still work.
To use the gate you either get a copy of `out/native-reference/` from the maintainer (a junction to one shared
copy is fine for extra worktrees), or create your own baselines deliberately with `--states --save-reference`
after an intended render, which gives a self-regression gate rather than a console comparison. The thresholds file
`work/ab-layers.thresholds.json` names the maintainer's default `exe`, `flash` and `vshModules` paths; pass
`--exe`, `--flash` and `--vsh-modules` for your own.

Local named-state captures and layer scoring: [verification harness](audit/VERIFICATION-HARNESS.md).
The harness keeps user preferences separate, checks category/page state and reports failures; repeatable native
captures are distinct from firmware-fidelity evidence.

Before tagging a release, run the two CI checks locally: `bun work/ci-guard.ts` (the CMake options and targets, `tests/` and
`.github/workflows/tests.yml` must agree; CI runs it too) and `powershell -NoProfile -ExecutionPolicy Bypass -File workci-config-build.ps1`
(builds every test target with the CI option set and runs the argument-free runners). A runner that links in a local build but not in
the CI set is otherwise only found after the tag.

### Sharing logs

`XMB_LOG=<file>` and the launcher's session logs name the Windows account, the Tailscale host and audio devices.
Scrub a log before it leaves the machine: `bun work/scrub-log.ts <in.log> <out.log>`, then read the result. The
redaction rules (drop credential lines, replace user paths and account, host and Steam identities with placeholders)
are in [audit/DIAGNOSE.md](audit/DIAGNOSE.md) section 3, and section 3.1 lists what to remove by hand. The bundle
collector designed there is not a built option yet.

## Application boundaries

| Layer | Responsibility |
|---|---|
| `Assets` / `QrcArchive` | Read-only firmware font, RCO/GIM, QRC/DDS decoding, English strings; named image cache |
| `catalog` | Bounded XMBML parsing, original file hashes and definition inventory |
| `Shell` | Stable menu IDs, navigation state, settings, service actions |
| `Preferences` / `Profiles` | Validated, versioned atomic native settings and local identity stores |
| `MediaLibrary` | Background directory enumeration, bounded results and stale-request cancellation |
| `folderbrowser` | The in-XMB folder browser behind Choose Media Folder, the empty Library rows, Choose Wallpaper and Choose Theme (file mode): drive list, natural-order listing of folders (and, in file mode, filtered files), parents, unreadable folders, path elision (`src/folder_browser.*`, `src/folder_browse_shell.cpp`; [audit/FOLDER-BROWSER.md](audit/FOLDER-BROWSER.md)) |
| `InteractionAudio` | Original RCO/VAG interaction cues and native audio output |
| `View` | OpenGL background, original icons/text, animation, keyboard/controller input |
| Qt Multimedia | Host audio/video decoding and playback; video frames return to the view |
| `main` | Composition, paths, desktop lifecycle |

The renderer has no PPU, SPU, LV2, firmware callback or guest FIFO dependency.
It redraws from application state. UI timing uses elapsed time rather than
firmware frame pacing. Source assets remain read-only.

The latest service slice includes setting values, original Latin font choices,
wallpaper, clock display formats/time zones, volume/mute/key tone, native local
profile creation/selection, async media browsing and photo decode, rotation and
slideshow. Preferences migrate legacy color/library paths to `preferences.json`;
profiles are stored in `profiles.json`. Preferences remain shared between local
profiles. These source implementations are not complete original workflows;
see the audit's feature-specific gaps and observed-evidence distinctions.

Surfaces added on 2026-10-26/27, in the same presentation:

- **Continue Watching** is the Video column's first row: remembered positions newest first (at most 20, 30 days
  back) with resume, Information and Remove, and rows kept but disabled when the file has gone
  ([audit/MEDIA-CONTROLS.md](audit/MEDIA-CONTROLS.md)).
- Local video reads **sidecar subtitles** (`<name>.srt`, `<name>.<tag>.srt`, `.vtt` beside the file) and draws
  the active cue over the picture; Triangle opens the **player panel** for subtitles, the audio tracks the
  player reports, Repeat and Shuffle ([audit/SUBTITLES.md](audit/SUBTITLES.md)).
- Triangle on a content row opens the **item options menu** - Open/Play/View, Information, Sort By (which really
  reorders the page) and Close ([audit/OPTIONS-MENU.md](audit/OPTIONS-MENU.md)).
- **Notifications** composed from `system_plugin`'s own plaque and glyphs pop up top-right for a tracked launch
  that returns and for a library rescan ([audit/NOTIFICATIONS.md](audit/NOTIFICATIONS.md)).
- The volume media keys drive the real Windows master volume (L2/R2 seek in the player), with a **volume HUD** in the band left of
  the info bar ([audit/HTPC-IDEAS.md](audit/HTPC-IDEAS.md) section 6).
- The Network column's **Download Management** row opens a real page over Steam's own download queue
  ([audit/STEAM-DOWNLOADS.md](audit/STEAM-DOWNLOADS.md) section 10), and Jellyfin **signs in on an XMB page**
  with a masked keyboard instead of a dialog ([audit/JELLYFIN-NATIVE.md](audit/JELLYFIN-NATIVE.md)).

## Original assets

The native C++ asset reader supports PS3 big-endian RCO with plain or zlib tables,
named plain/zlib image entries and the first frame of linear RGBA8888 and
DXT1/DXT3/DXT5 GIM images. RGBA channels preserve original coverage; category icon
materials tint RGB while keeping original alpha and full-colour PSN artwork.
It loads the original Latin firmware font and caches decoded icons by container
and resource name. Unknown formats are logged and remain missing; they are not
silently treated as decoded resources. Other GIM formats, RCO animation/layout
objects, model assets, other languages and RCO VAG sounds remain work; theme packages are covered
under PS3 themes below.
English strings support UTF-8/UTF-16BE/UTF-32BE tables; Settings currently binds
16 entries to the original XMBML title/description keys. The inspected QGL normal
maps supply seven main category silhouettes and fourteen Settings silhouettes.
The native normal-map light is an approximation of the original material.

Sony QGL archives support `QRCF` and zlib `QRCC`, including individually compressed
files. DDS support covers 32-bit masked RGB(A) and DXT1/3/5 first mip levels. Source
normal maps can be inspected locally without writing them into the repository:

```powershell
& .\out\integration\re-ps3-native.exe --dev-flash <local-dev_flash> --icon-sheet .\out\icon-sheet.png
```

## Controllers and installed titles

Input comes from the keyboard, media keys and remotes (WM_APPCOMMAND; [audit/INPUT.md](audit/INPUT.md)), XInput pads 0-3
(the Xbox Guide button acts as the PS button), and PlayStation controllers read directly over HID: DualShock 3 (USB),
DualShock 4 and DualSense (USB or Bluetooth). The left stick works as the D-pad. ✕ confirms and ○ goes back, as
XInput's A and B do.

On-screen keyboard: arrows or the pad move, Enter or ✕ presses a key, Backspace or □ deletes, △ is Space, Ctrl+Enter or
Start accepts, Escape or ○ cancels. **Ctrl+V or Shift+Insert pastes the Windows clipboard** into the field at the caret
(long tokens, URLs, paths; works in password fields too, and the pasted text is never logged). Without a keyboard, move
right from Enter to the Paste key in the prediction column and press ✕. A line at the foot of the keyboard confirms
("Pasted 40 characters") or says why nothing was pasted. Details: [audit/OSK-PASTE.md](audit/OSK-PASTE.md).

Titles in `dev_hdd0/game`, and disc copies in RPCS3's `config/games.yml`, start in the RPCS3 that sits next to
dev_hdd0 (`rpcs3.exe --no-gui`). A title RPCS3 lists starts by Title ID (`%RPCS3_GAMEID%:<id>`); any other starts
from its `USRDIR/EBOOT.BIN`. Both pieces follow MaXMB (MIT); see `THIRD-PARTY.md`.

## Steam games, friends and service apps

The Game column lists the games your Steam account **owns**. Installed titles sit inline, most recently played
first, and launch straight away; each row's detail carries its Steam collection labels (Multiplayer, Singleplayer,
Favorites, ...). Row artwork, title position and spacing are the installed-PKG layout, so Steam rows and original
PS3 titles share one presentation. F5 or **Refresh Game Library** rescans.

Non-Steam shortcuts of the signed-in account (`userdata/<id>/config/shortcuts.vdf`) are Game rows among the installed
titles, labelled Non-Steam and launched through Steam; they are never counted as owned games
([audit/STEAM-SHORTCUTS.md](audit/STEAM-SHORTCUTS.md)).

Below the installed titles sit a **Steam Store** row and one **All Games** folder. The All Games page lists an
**All Titles** folder, one folder per Steam collection (icon: a 2x2 mosaic of its first titles' headers), then
and **Not Installed** (every owned title that is not on disk). There is no Family Shared folder: the
owner dropped it until a real local data source for borrowed titles exists. Opening a title in **Not Installed** hands
`steam://install/<id>` to Steam, which performs the download. See "Steam play activity and actions" below.

The **Steam Store** row opens a browse page of live top sellers with prices (public,
keyless endpoint); its rows hand the same `steam://install/<id>` to Steam. Nothing is bought or downloaded inside
the XMB - the store page only lists, and Steam owns purchase, download and launch.

Two different local sources feed this without writing to Steam (the one exception is the account switch below):

- installed titles, from `libraryfolders.vdf` + `appmanifest_*.acf`;
- collections, from `userdata/<accountid>/config/cloudstorage/cloud-storage-namespace-1.json`
  (`user-collections.*` entries).

The *owned* list itself is Valve's `IPlayerService/GetOwnedGames`, which Valve requires an API key for. Give it
one of these ways (optionally with `XMB_STEAM_ID`):

- `STEAM_WEB_API_KEY` in the launch environment, or
- a one-line file at `%APPDATA%\re-ps3-native\steam_api_key` (user-only, outside the repository and git-ignored), or
- Settings > Network Settings > API Keys > Steam Web API Key > Enter Key, which writes that file (user-only ACL, atomic) and
  reloads the library at once. The same page holds the RAWG API key and the Spotify Client ID (which goes into
  `spotify.json` in the data folder); each row says Not set, Set, or Set by environment variable and never shows the key.
  Tests and scripted runs can redirect the key folder with `XMB_API_KEY_DIR` (Steam and RAWG files only).

Without a key the column keeps the installed titles and the XMB states that a key is needed instead of inventing a
library. The key is never written to preferences, reports, manifests or logs.


**Family-shared titles** are not shown. Valve's owned-games endpoint returns only your own purchases and the family
endpoint needs an OAuth access token (a Web API key is rejected with 401). The XMB used to read a hand-written
`family-shared.json`; that folder, file and the `--steam-family-report` option were removed (decision D2, see
[the Steam workflow spec](audit/STEAM-WORKFLOW-SPEC-2026-11-27.md)). A leftover file is ignored.

The Friends column lists Discord friends (see below), not Steam friends; Steam friends were replaced on 2026-11-10 (corrected 2026-11-27). The optional signed-in-client helper (build it with `-SteamworksHeaders <sdk/public/steam>`) and `--steam-friends-report` remain for diagnostics only, see [client connection](audit/STEAM-CLIENT-FRIENDS.md). The Web API key serves the owned-games provider.

Artwork overrides go in `<native-data>/artwork/`: `<appid>.png` for the wide row,
`<appid>_icon.png` for the square icon and `<appid>_bg.png` for the background (`.jpg/.jpeg/.webp` also work). The
tile and the background are separate: `<appid>.png` is never stretched behind the screen, so without a `_bg` file the
game keeps its usual hero art. Imported games take `<native-data>/artwork/<id>_bg.png` too, with the `id` from
`apps.json`. An
override wins over the cached Steam header and the manifest icon; `XMB_STEAM_ARTWORK_LOG=1` logs which files are used.
Installed games can also use the artwork Steam already downloaded, including headers and heroes stored in
`appcache/librarycache/<appid>/` or one level deeper in a hashed subfolder.

**Imported games get art without any key.** A game imported through xmb-manager that has no real artwork (none, or the
generated placeholder card the manager draws when an import found no art) is looked up by title in Steam's public store
search (`store.steampowered.com/api/storesearch`, no account, no key). Only a confident match is used: the normalised
title (case, `™ ® ©`, punctuation, "Part Two" = "Part II") must equal one result, or equal it once a leading "The",
bracketed notes and trailing edition words ("Remastered", "Definitive Edition", "Game of the Year Edition") are dropped,
or be one clearly best, very similar title with the same sequel numbers. Demos, DLC and packs are never chosen, and
ambiguous results (two games with the same name, "Prey" next to "Prey (2006)") keep the placeholder.
The matched app's public `header.jpg` becomes the row art and its `library_hero.jpg` the
focused background. Both are stored under `<native-data>\cache\imported-art\` (`<title key>.json` records the Steam app
id, its name and the match reason; `<appid>_header.image` and `<appid>_hero.image` are the pictures), fetched once and
used offline afterwards. The log says `artwork: <title> -> steam app <id> (<reason>)` or
`artwork: <title> no confident match (<why>)`. A title with no confident match is not asked again for 7 days. If the
store is unreachable the XMB retries at most once an hour, one title at a time, at most 48 titles per library scan.
**Game → Artwork Settings → Fetch Artwork** (no key needed) forgets those waits and runs matching again. Source order
for an imported game: real art in its manifest > RAWG (key set) > Steam store match > the manager's generated card >
the default Game icon. `XMB_IMPORTED_ART=0` (and `XMB_STEAM_ARTWORK=0`, which the gate sets) disables the network
lookup; the cache is still read. Safe mode fetches nothing.

Open **Game → Artwork Settings**, enter a [RAWG API key](https://rawg.io/apidocs), then choose **Fetch Artwork**. XMB looks up installed Steam games and imported games during library scans. Matched artwork supplies the game card and focused background. Explicit local overrides take priority. Games without a confident match keep their existing artwork. Cached matches work offline. The key is saved in the user's application settings directory, separate from the library and repository. You can also set `RAWG_API_KEY` before launching XMB.

**Switching Steam accounts.** **Users > Steam Account** lists the accounts this PC's Steam remembers. Choosing one asks two
questions (Close Steam, Start Steam) and then, if that account has a saved sign-in (Remember my password was ticked once),
closes Steam, selects the account for Steam's own automatic sign-in, starts Steam and reports "Signed in as <name>" once
Steam's own record names it. The account switch never handles a password, token or session file (the one place the XMB
takes a Steam password is the SteamCMD sign-in below). What it writes is exactly:
`configloginusers.vdf` (account flags only, after a timestamped `loginusers.vdf.xmb-backup-<time>` copy next to it) and
the `AutoLoginUser` / `RememberPassword` values under `HKCUSoftwareValveSteam`; a failure puts both back. An account
without a saved sign-in is not changed: Steam restarts and the page says to sign in as it once inside Steam. When Steam
comes back signed in (as the account you chose or another), the Game column is refreshed for that account: installed titles,
last-played order, play records, per-user artwork and the owned list (with an API key); the previous
account's owned list and collections are dropped first. Details,
flow and test seams: [audit/STEAM-ACCOUNT-SWITCH.md](audit/STEAM-ACCOUNT-SWITCH.md).

**Installing with SteamCMD.** Optionally, **Users > Steam Account > SteamCMD** sets up Valve's command-line Steam client
([audit/STEAMCMD.md](audit/STEAMCMD.md)): choose its folder, let the XMB look for it, or download it (only after an
on-screen confirmation that names the exact source and destination). **Sign In** takes your Steam account name, password
and Steam Guard code (or an approval on your phone) on the XMB's own keyboard and hands them to SteamCMD only; they are
kept in memory just until SteamCMD has read them and are never stored, logged or put on a command line (SteamCMD keeps
its own sign-in). With that done, Cross on a game that is not installed, and **Install / Update / Validate with
SteamCMD** on the item menu, run in the XMB with SteamCMD's own progress on the Download Management page; without it
everything is the `steam://install` hand-off above. Games still start in the Steam client. Everything against a real
SteamCMD is untested so far.

**Import Games and Apps** reads a versioned JSON manifest. The same tool is available without opening XMB:

```powershell
& .\out\integration\re-ps3-native.exe --data-dir <native-data> --import-apps <manifest.json>
& .\out\integration\re-ps3-native.exe --steam-report .\out\steam-installed.json
& .\out\integration\re-ps3-native.exe --steam-collections-report .\out\steam-collections.json
& .\out\integration\re-ps3-native.exe --owned-games-report .\out\steam-owned.json      # needs STEAM_WEB_API_KEY
& .\out\integration\re-ps3-native.exe --steam-library-report .\out\steam-library.json  # owned + collections
& .\out\integration\re-ps3-native.exe --steam-store-report .\out\steam-store.json [--steam-store-query portal]
```

**Jellyfin sets itself up from inside the XMB.** With no Jellyfin registered, TV/Video Services opens on a
`Jellyfin` row ("Set up your Jellyfin server"). Cross opens a page: type the server address on the on-screen
keyboard (or choose Look for Servers on This Network), the page checks the server and shows its name and
version, and Add Jellyfin saves the registration into `<data>\apps.json`. The normal Jellyfin row (library and
sign-in) replaces the setup row at once, with no restart. A registered Jellyfin row's item menu has Change
Server Address. See [audit/JELLYFIN-SETUP.md](audit/JELLYFIN-SETUP.md).

The manual route still works: edit `examples/jellyfin.json` (or `examples/media-apps.json` for Jellyfin, Plex,
YouTube and Spotify) for your setup and import it. This adds a TV/Video Services app: Jellyfin is a native service with library/folder
pages, direct play and server-negotiated HLS, and it signs in on an XMB page with a masked keyboard
(audit/JELLYFIN-NATIVE.md); the Plex, YouTube and Spotify entries are URL apps that still open in your browser. Spotify and Jellyfin also have native pages in the Music column (see "Spotify" and "Jellyfin Music" below); the example's Spotify entry is only a browser shortcut.
See [content schema](audit/CONTENT-REGISTRY.md) and
[Steam handoff, verification and limits](audit/STEAM-INTEGRATION.md). No firmware or installed game files are changed.

## Network services and media sources (added 2026-11-05 to 11-07)

These are modern rows in the XMB's own presentation, not firmware surfaces.

### Spotify (Music column)

Music > Spotify signs in through the browser (PKCE, no client secret; the refresh token is sealed with DPAPI), lists Liked
Songs and playlists, and plays on a Spotify Connect device (Triangle on a playlist: Play, Shuffle Play, Open). Spotify only
streams to its own clients, so the track plays on the Spotify app on this PC, a phone or a speaker; Now Playing shows it and
has Play/Pause/Next/Previous. Playback control needs Premium. Setup: create an app at the Spotify developer dashboard, add the
redirect URI `http://127.0.0.1:8888/callback`, and put the client id in `<native-data>/spotify.json`:

```json
{ "clientId": "<32 hex characters>", "redirectPort": 8888 }
```

`SPOTIFY_CLIENT_ID` / `SPOTIFY_REDIRECT_PORT` override the file. Without a client id the page shows one "Set Up Spotify" row
with these steps. Code: `src/spotify_client.*`, `src/spotify_shell.cpp`; details, limits and the real-account run:
[audit/SPOTIFY.md](audit/SPOTIFY.md).

### Media Requests through Seerr

Open **TV/Video Services → Seerr**. Enter your Seerr server address and its API key from **Settings → General**,
then choose **Test Connection** and **Save**. Search for a movie or TV series, inspect the results, and confirm your
request. For TV, choose the seasons you want first. **My Requests** shows Seerr's request and availability states.
Seerr manages approval and handles Sonarr or Radarr using its existing configuration. See [Seerr setup](audit/SEERR.md).

### Jellyfin player (home rows, Play Next Episode, watched and favourite marks, speed)

The Jellyfin libraries page starts with `Continue Watching` and `Next Up`, read from the server, so a title started on another
Jellyfin client resumes here at the server's position. Playback reports start, progress and stop, and marks a title watched at 90
percent. The Playback (Triangle) panel picks the audio track (on a transcode the server re-opens the title with that stream), lists
chapters and jumps; L1/R1 skip chapters, then items. Audio and subtitle choices are remembered per title. Details and what is not
yet verified on a real server.

During Jellyfin video playback, Left/Right or L2/R2 shows a thumbnail above the timeline after a seek when
Jellyfin has generated Trickplay images for the playing version. Titles without Trickplay still seek normally.

Phase 2 adds: `Favourites` and one `Latest in <library>` row beside Continue Watching and Next Up; Mark as Watched/Unwatched and
Add to/Remove from Favourites in a video's (or a series') Triangle menu, changing the row only after the server answered;
**Play Next Episode** - when a Jellyfin episode ends the server's Next Up for that series is shown as a ten second countdown (Cross
plays it now, Circle cancels; the Playback panel has an On/Off row); playback speed 0.5x to 2x in the Playback panel (set on the player
and read back); and embedded subtitle streams of local files in the same subtitle list, remembered per title. There is no A/V sync
offset: Qt Multimedia has no audio-delay setting. Verified against the local stand-in and local files only:
[audit/JELLYFIN-PLAYER.md](audit/JELLYFIN-PLAYER.md); the audit behind it:
[audit/MEDIA-PLAN-2026-11-15.md](audit/MEDIA-PLAN-2026-11-15.md).

### Jellyfin Music (Music column)

With a Jellyfin server registered, the Music column ends with a `Jellyfin Music` row under Spotify. It uses the one
Jellyfin session of the TV/Video Services row: signed in, Cross opens the music pages at once; a remembered session
restores silently; with no session the row (it says "Not signed in") opens the same Jellyfin sign-in page and lands on the
music pages after it. Signing out in either place signs out of both. The row stays while the server is registered and its
second line follows the session ("No music libraries" when the server has none).

The pages: Artists (album artists), Albums, Playlists (audio playlists), Songs, Recently Added, Random Albums and Search
Music, all A to Z by the server's SortName where a list has an order; an artist opens its albums, an album its tracks in disc
order, a playlist its tracks in the playlist's own order. Cross on a track plays the page's tracks as the queue in the
existing audio player (Now Playing with title, artist, album and cover, Next and Previous, the server's play, progress and
stop reports). Tracks direct-play the original file and fall back to the server's own transcode. Lists are paged 200 at a
time with a `More...` row, covers are the server's own pictures cached on disk. Music libraries no longer appear under
TV > Jellyfin, and TV search no longer returns songs. Details, stand-in runs and what is unverified:
[audit/JELLYFIN-MUSIC.md](audit/JELLYFIN-MUSIC.md).

Music phase 2 ([audit/MUSIC-PLAN-2026-11-16.md](audit/MUSIC-PLAN-2026-11-16.md)): the music root also has `Favourites` (songs and
albums you flagged), `Recently Played` and `Most Played` (with the play count on each row), read from the server. The Triangle menu
of an album, artist or playlist row has `Play` and `Shuffle Play` (the whole thing, queued without opening it; Shuffle Play turns
the Shuffle setting on), and a song or album can be added to or removed from the server's favourites there. A song never resumes
mid-song; an audiobook or podcast (20 minutes or longer) resumes from the server's position and is marked played when finished.
When the server has timed lyrics for the playing song, Now Playing shows the current line and the next one; a server or song
without them shows nothing.

### Discord friends (Friends column)

Friends > **Sign In to Discord** signs in through the browser (PKCE, no client secret; the refresh token is sealed with
DPAPI) and lists Discord friends after the Steam rows. Setup: create an application in the Discord Developer Portal, add the
redirect `http://127.0.0.1:8888/callback` and turn on **Public Client** on its OAuth2 page, then copy
[examples/discord.json](examples/discord.json) to `<native-data>/discord.json` with the application id in quotes:

```json
{ "clientId": "123456789012345678", "redirectPort": 8888 }
```

The friends list needs the `relationships.read` scope, which Discord grants only after approving the app through its Social SDK
access request; until then sign-in or the list fails with a message that says so. Each failure (wrong id, Public Client off,
redirect not registered, scope not approved, expired sign-in) has its own message. Steps, messages and limits:
[audit/DISCORD.md](audit/DISCORD.md).

### Search for Media Servers (DLNA / UPnP)

The first row of the Video, Music and Photo columns runs a native DLNA/UPnP client (`src/dlna_client.*`,
`src/dlna_shell.cpp`): SSDP discovery, then ContentDirectory browsing. Audio and video play in the normal player (resume and
controls included); photos open in the viewer. A server that multicast cannot reach (a Docker bridge, another subnet) goes in
`<native-data>/dlna.json`:

```json
{ "locations": ["http://192.168.1.10:8200/rootDesc.xml"], "unicast": ["192.168.1.10"] }
```

Only private, link-local or loopback addresses are accepted. Verified against a local mock; no real DLNA server has been tried
yet. Details: [audit/DLNA.md](audit/DLNA.md).

### Tailscale (Network column)

Network > Tailscale shows this PC's tailnet state ("Connected as <host> - <tailnet IP>", "Off", "Sign-in needed" or "Not
installed"). The page switches Tailscale on or off (off asks first), picks an exit node, lists the devices (Cross pings one) and
offers Sign In when the client needs a login. It drives the installed `tailscale.exe` CLI (`src/tailscale_client.*`,
`src/tailscale_shell.cpp`) and never logs in, out or switches accounts. Details and the run on a real tailnet:
[audit/TAILSCALE.md](audit/TAILSCALE.md).

### Steam play activity and actions

An installed Steam title's detail line shows what Steam recorded, read from `userdata/<account>/config/localconfig.vdf`
(`src/steam_activity.*`; "12 h 5 min played - Last played ..." in the date order of the Clock setting), and installed titles
are ordered by last played. Triangle on a Steam title adds Open in Steam Library, Store Page and, for installed titles,
Screenshots, Verify Game Files and Delete; each is a `steam://` hand-off, so Steam performs (and for Delete, confirms) the
action. Row icons for the Steam, Jellyfin, Tailscale and Spotify services come from `src/service_icons.*` (the installed
client's own icon, or a drawn mark). See [audit/STEAM-INTEGRATION.md](audit/STEAM-INTEGRATION.md).

**Steam background mode.** The XMB runs the full Steam client hidden behind itself (Game Settings > Steam Background Mode, default On
when Steam is installed; `XMB_STEAM_HIDE=0` turns it off for a run): before a Steam game launches, and at start in kiosk mode,
it starts `steam.exe -silent -nofriendsui -nochatui` when no client is running, shows "Starting Steam...", waits for Steam's own
`ActiveProcess` record, and keeps stray Steam windows (main window, Big Picture, News, update dialogs) off the screen. A Steam
sign-in, Steam Guard or error window is never hidden: it is brought forward and the XMB says "Steam needs you to sign in".
Sources, rules and everything not yet verified against a real Steam: [audit/STEAM-HIDDEN.md](audit/STEAM-HIDDEN.md).

**Quit Game and the Guide button.** Quit Game (PS menu or the in-game row) closes a Steam title by ending the game's own processes, never Steam itself ([audit/STEAM-QUIT.md](audit/STEAM-QUIT.md)). While a Steam game is in front and Steam Input is enabled for the controller, Steam handles the Guide tap (Big Picture or the overlay), so turn off Steam's "Guide Button Focuses Steam" and Steam Input for Xbox controllers for the XMB to see a tap; the hold already reaches the XMB.

### Playlists and Jellyfin quality

Music and Photo > Playlists are real (Create New Playlist, Add to Playlist, Add All, Move Up/Down, Delete; stored per user under
`<native-data>/playlists/`, `src/playlists.*`): [audit/FEATURE-STATUS-2026-11-04.md](audit/FEATURE-STATUS-2026-11-04.md) item 1.
Jellyfin video has a Streaming Quality ceiling (row menu and player panel) and server text subtitles:
[audit/JELLYFIN-NATIVE.md](audit/JELLYFIN-NATIVE.md).

### Wake on LAN, Home Assistant and Weather (Network column)

- **Wake on LAN** lists the machines in `<native-data>/wol.json` (`{"devices":[{"name":"Server","mac":"AA:BB:CC:DD:EE:FF","host":"192.168.1.10"}]}`)
  with Online/Offline; Cross wakes one and reports when it answers. "Add from This Network" adds a machine Windows has already
  seen. Only private LAN broadcasts are used.
- **Home Assistant** needs a long-lived access token: put `{"url":"http://<HA address>","token":"<token>"}` in
  `<native-data>/homeassistant.json`; on the next start the token moves into a DPAPI-sealed file. Rooms (or kinds) open as
  folders; scenes and scripts run, lights / switches / fans toggle, media players play/pause.
- **Weather** reads `<native-data>/weather.json` (`{"place":"Chicago, IL"}`, `"units":"metric"` for Celsius) and shows Open-Meteo's
  forecast (no key, no location lookup): current conditions on the row, five days on the page.

Details: [audit/HOME-SERVICES.md](audit/HOME-SERVICES.md), [audit/WEATHER.md](audit/WEATHER.md).

### Power, audio output, Delete and System Check

- **Users column**: Restart System and Sleep after Turn Off System, each confirmed. Turn Off the System shuts Windows down only
  with `--kiosk`; otherwise it quits the XMB. `XMB_POWER_DRY_RUN=1` logs instead of acting (`src/system_power.*`).
- **Settings > Sound Settings > Audio Output Settings** chooses the Windows default playback device; the player follows it.
  `XMB_AUDIO_DRY_RUN=1` logs instead of switching.
- **Delete** on a local media file moves it to the Recycle Bin after the firmware's confirmation, only inside the chosen
  library folders (`src/file_ops.*`). Copy offers a destination list (Video Library, Photo Library or This Folder).
- **Settings > System Settings > System Check** runs read-only checks (firmware files, fonts, data folder, free space,
  graphics, network, Jellyfin, Home Assistant, Spotify, Tailscale, Steam libraries) and lists problems first with their fix.
- **Games** launched from the XMB: rendering pauses while the game is in front, and on exit (normal, crash, Alt-F4) the XMB
  returns to the foreground fullscreen with the same row selected (`src/ps_watcher.*` TitleSession).

## PS3 themes

All built-in colours use light, opaque category materials with a theme tint. Original follows the firmware's
monthly palette; its glass shader remains available for diagnosis. Details and remaining reference work are in
`audit/CATEGORY-ICON-FIX.md`.

Settings > Theme Settings > Select Theme opens a PS3 theme file (`.p3t`). The theme is read in memory (`src/p3t.cpp`,
ported from MaXMB, MIT; see `THIRD-PARTY.md`) and nothing from it is written to disk:

- its still background (`bgimage` hd, else sd) becomes the background through the wallpaper mode, ahead of a
  wallpaper of your own, and covers the whole window;
- its icons (`icontable`, GIM) replace the category icons, the Settings, Users, Game, Network, PSN and Friends items
  and the bullets inside settings pages, in their own colours, on the quads the firmware's glass icons take. Media
  libraries and folders keep the system's pictures.

Theme Settings > Theme lists Original and the chosen theme by its own name; going back to Original with no wallpaper
of your own brings the original background back. The preference stores only the file's path.

The theme's sound effects (`setable`, VAG to WAV) replace cursor/decide/cancel/option-menu/message-accept cues;
missing or invalid cues fall back to the system's, and Original restores system sounds. Volume, mute and Key Tone
apply to theme sounds too.

Dynamic themes are **not animated**. A dynamic theme's scene (`bgimage/anim`, a RAF) is drawn once as a **still frame**
at the initial pose its file declares, with approximate lighting; its script never runs, so nothing moves and the
time of day is ignored. When that frame cannot be drawn (an unsupported mesh, texture or effect), the theme's own still
background is shown, exactly as for a static theme; `XMB_RAF_THEMES=0` always shows the still background. Status,
evidence and the remaining work are in `audit/RAF-THEMES.md`.

The firmware's own theme (`dev_flash/vsh/resource/theme/01.p3t`, "Air Paint") is a full example of a **static**
theme: measured, it carries two still backgrounds and no animated scene, so it looks the same with or without the
RAF work. To see what a theme holds, write its element tree and decoded pictures and sounds to a local folder, or
its animated scene (when it has one) as JSON:

```powershell
& .\out\integration\re-ps3-native.exe --p3t-dump <theme.p3t>@<local-folder>
& .\out\integration\re-ps3-native.exe --raf-report <theme.p3t>@<local-report.json>
```

## Cold-boot intro

The app starts with the firmware's 4.93 cold-boot intro: coldboot.raf (the PS3 logo scene and its script) with
coldboot_stereo.ac3, then the XMB at 5.5 s, as on the console. Any key or pad button skips it; `--no-intro` starts
at the XMB (scripted and measurement runs skip it too). `--kiosk` skips it as well, unless `"kioskIntro": true` is set in `xmb-config.json` (or `kioskIntro=true` under `[boot]` in `settings.ini`); `--no-intro` still wins. The kiosk start logs `boot: intro enabled/disabled (kiosk, kioskIntro=...)`. `XMB_INTRO_GRAB=<folder>@<seconds>,...` saves frames at
those intro times for comparison with an RPCS3 capture (audit/PIPELINE.md "Cold boot").

## Animation diagnostics

Animation diagnostics and measured high-refresh results are in
[ANIMATION-SMOOTHNESS.md](audit/ANIMATION-SMOOTHNESS.md). `--motion-report <file.json>` samples the actual menu
eases without opening a window. `XMB_FRAME_TRACE=<file>` records a bounded callback trace on orderly shutdown;
`bun work/frame-report.ts <file> --warmup-ms 6000 --until-ms 10000` summarizes a chosen interval.

Frame pacing (a swap-timestamp animation clock, the move-cue audio off the render thread) is in
[FRAME-PACING.md](audit/FRAME-PACING.md); the system menu's first-open prewarm is in
[PS-MENU-HITCH.md](audit/PS-MENU-HITCH.md); scaling to any window size or display scale is in
[HIGH-DPI.md](audit/HIGH-DPI.md); the kiosk intro setting is in [KIOSK-INTRO.md](audit/KIOSK-INTRO.md).

## Decrypted modules for the ribbon

dev_flash holds the VSH modules encrypted (`*.sprx`). The ribbon cloth starts from rest tables inside
custom_render_plugin. To use them, pass a local directory of decrypted modules (`*.prx`):

```powershell
& .\out\integration\re-ps3-native.exe --dev-flash <local-dev_flash> --vsh-modules <local-decrypted-vsh_module>
```

Without that directory, the cloth starts flat and settles. The modules stay local and are never committed.

## Inventory original menu definitions

```powershell
& .\out\integration\re-ps3-native.exe --dev-flash <local-dev_flash> --inventory .\out\xmbml-inventory.json
```

The current local firmware yields 28 documents, 206 views, 788 item/query
definitions and 445 attribute tables with zero parse errors. Literal query `&`
characters are adapted in memory for Qt's strict XML parser. Original file hashes
are recorded before adaptation; firmware files are never rewritten. The inventory
retains unmapped status and selector/plugin references. Definitions are not proof
that their services are implemented. The inventory is local derived output.

Format research references: [RCOMage structures](https://github.com/kakaroto/RCOMage/blob/master/src/rcofile.h),
[RCOMage reader](https://github.com/kakaroto/RCOMage/blob/master/src/rcoreader.c),
[GIMSplit format investigation](https://github.com/adeyblue/GIMSplit/blob/master/Program.cs).
The new reader is an independent implementation of the file layouts.

The procedural background is a native renderer foundation. It is not yet a
measured reproduction of the firmware wave's geometry, material or motion.
The main category/menu catalog is currently curated from the reference. A complete
XMBML/resource-driven catalog and localization are required before fidelity can
be claimed.

## Where to read next

- **Current state:** [HANDOFF-2026-11-09.md](HANDOFF-2026-11-09.md) - what ships, build/run/verify, what landed, work in flight,
  config files, open work and conventions. The install guide is [INSTALL.md](INSTALL.md).
- **Plan of record:** [audit/PHASES-2026-11-07.md](audit/PHASES-2026-11-07.md) - what is done, the ranked backlog and the
  parallel workstreams. It supersedes the "Next steps" list in [HANDOFF-PHASES.md](HANDOFF-PHASES.md) and the open-gap
  list in [audit/FEATURE-STATUS-2026-11-04.md](audit/FEATURE-STATUS-2026-11-04.md) where they disagree.
- **Completion criteria:** [ISA.md](ISA.md); per-feature status: [audit/FEATURE-CATALOG.md](audit/FEATURE-CATALOG.md);
  gate and baselines: [audit/VERIFICATION-HARNESS.md](audit/VERIFICATION-HARNESS.md); scored gap register:
  [audit/FIRMWARE-PARITY-GAPS.md](audit/FIRMWARE-PARITY-GAPS.md).
- **Everything else:** the [audit index](audit/README.md) groups the audits by type; dated handoffs and superseded
  plans are in [archive/](archive/README.md).
