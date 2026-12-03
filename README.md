# XMB-Rewritten

**The PlayStation 3 XMB, rebuilt natively for a Windows living-room PC.**

![The Game column: Ultimate Marvel vs. Capcom 3 focused, with its art as the backdrop](native-xmb/screenshots/readme/01-game-column.jpg)

XMB-Rewritten is a from-scratch C++/Qt front end that looks, moves and sounds like the PS3's 4.93 XMB. It draws the interface from **your own copy** of the PS3 system software, and runs your Steam library, Jellyfin server and local media from the couch with a controller. It is not an emulator, and it is not affiliated with Sony.

Every screenshot on this page is a frame from the XMB running on a real living-room PC, on a 4K TV, with a real Steam library and Jellyfin server.

## Screenshots

| | |
|---|---|
| ![Game column](native-xmb/screenshots/readme/02-game-backdrop.jpg) | ![Jellyfin movies](native-xmb/screenshots/readme/03-jellyfin-movies.jpg) |
| Steam games as Game column rows, each with its own backdrop | Your Jellyfin movie library |
| ![Jellyfin video player](native-xmb/screenshots/readme/04-jellyfin-player.jpg) | ![Continue Watching](native-xmb/screenshots/readme/05-continue-watching.jpg) |
| The video player's control panel over a Jellyfin film | Continue Watching, resumed where you left off |
| ![Music](native-xmb/screenshots/readme/06-music.jpg) | ![Options menu](native-xmb/screenshots/readme/07-options-menu.jpg) |
| Music from Jellyfin | The Triangle options menu on a game |
| ![Settings](native-xmb/screenshots/readme/08-settings.jpg) | |
| The Settings column, in the firmware's own wording | |

## What you get

- **The XMB itself:** the columns, wave, sounds, options menus, dialogs, themes and on-screen keyboard, read from the firmware.
- **Steam:** your library as Game column rows; launch, return, updates and downloads without touching the Steam window.
- **Jellyfin:** movies, shows and music with resume, subtitles, audio tracks and chapters.
- **Local media:** photos, music and video from your own folders.
- **Made for the TV:** kiosk mode, a crash watchdog, start at sign-in, and every screen reachable with a controller.

## Get it

1. Download `re-ps3-setup.exe` from [Releases](https://github.com/ajgreenboy/XMB-Rewritten/releases).
2. Run it. It needs no admin rights, can fetch the PS3 firmware from Sony for you, and asks which display is the TV.
3. The XMB updates itself from the same releases.

You need Windows 10 or 11 with OpenGL 3.3, and your own PS3 4.93 system software. Steam and a Jellyfin server are optional.

## Documentation

| Topic | Where |
|---|---|
| Installing, the command line, the data folder | [INSTALL.md](native-xmb/INSTALL.md), [packaging](native-xmb/packaging/README.md) |
| Running it on a TV PC | [HTPC run guide](native-xmb/audit/HTPC-RUN-GUIDE.md) |
| Steam | [Steam integration](native-xmb/audit/STEAM-INTEGRATION.md) |
| Jellyfin | [Setup](native-xmb/audit/JELLYFIN-SETUP.md), [player](native-xmb/audit/JELLYFIN-PLAYER.md) |
| Emulators and imported games | [XMB Manager](native-xmb/MANAGER.md) |
| Every feature and setting | [Application README](native-xmb/README.md) |
| Building from source and testing | [Application README](native-xmb/README.md#build-and-run), [INSTALL.md](native-xmb/INSTALL.md) |
| How close it is to the console | [Fidelity verdict](native-xmb/audit/FIDELITY-VERDICT.md), [audit index](native-xmb/audit/README.md) |
| What's left for 1.0 | [Road to 1.0](native-xmb/audit/ROADMAP-1.0.md) |

## Legal

No Sony firmware or extracted assets are in this repository; the XMB reads them from system software you supply ([why and how](native-xmb/audit/FIRMWARE-FETCH.md)). "PlayStation" and "PS3" are trademarks of Sony Interactive Entertainment. Game titles, artwork and media in the screenshots belong to their owners. Third-party components are listed in [THIRD-PARTY.md](native-xmb/THIRD-PARTY.md).
