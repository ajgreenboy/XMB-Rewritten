# Pad-only gaps (ROADMAP-1.0 section 5)

Audit date 2026-12-06, source of 0.9.11. Question for every surface: with only a game controller, can the owner
(a) enter the text it needs through the XMB keyboard and (b) dismiss or leave it?

Text entry is not a gap in general: every in-XMB field goes through `requestJellyfinFieldEdit` (or the
name/playlist/PSN variants) into the XMB's own on-screen keyboard (`View::openOsk`, tested by
`osk_pad_input_tests`, `osk_composition_tests`). Message, error and confirm pages are dismissed by Cross or Circle
(`Shell::activate` / `Shell::back`). The gaps are the places that leave the XMB, or that wait with no way out.

| Surface | File | Pad route today | Gap | Fixed? |
|---|---|---|---|---|
| In-XMB text fields (server, user, password, search, API keys, paths, game name, launch options, collections, system name, playlist, PSN, Steam name/password/Guard code via SteamCMD) | `view.cpp` (`openOsk`), `*_shell.cpp` | XMB keyboard, masked where secret | none | n/a |
| Message / error / confirm pages | `shell.cpp` `activate`, `back`, `showErrorPage` | Cross or Circle dismisses; a box answers Yes/No with the d-pad | none | n/a |
| Busy page (settings write, source import, Hydra source/feed/genre/search loads) | `shell.cpp` `Shell::back` | Circle refused while the page is up (console behaviour) | A network call that never returns traps the pad for good | Yes: after 30 s Circle abandons the wait (`busy_escape.h`) |
| Network > Wi-Fi Networks | `wifi_shell.cpp`, `wifi_client.cpp` | List only; rows were information | Could not join a network without a keyboard (no passphrase prompt although `connect()` existed) | Yes: Cross on a WPA2-PSK row opens the masked keyboard and joins; 8 to 63 characters checked first |
| Spotify sign-in | `spotify_shell.cpp`, `spotify_client.cpp` | Opened the default browser in `--kiosk` | Browser window with nobody able to answer it | Yes: kiosk shows the same "needs a keyboard and mouse once, Exit to Desktop" page as Discord |
| Discord sign-in, Tailscale sign-in, Download Open Folder, Service installers, controller-driver UAC, `http(s)` links | various | Already guarded in `--kiosk` (0.9.9) | none | n/a |
| Import Games and Apps, Artwork Settings | `app_editor.cpp`, `artwork_settings.cpp` | Kiosk: import from `<data>/import`, or a "needs a keyboard" page | Windowed (non-kiosk) runs still open Qt dialogs; kiosk is the pad-only mode | No (by design) |
| Steam client sign-in and Steam Guard window | `shell.cpp` (focus guard, `steamSignInRaised`) | Steam's own window; Desktop Mode's controller mouse and on-screen keyboard (`desktop_pad_win.cpp`) | Needs a run on the HTPC with a real Steam sign-in; no in-XMB replacement for Steam's own login UI | Open |
| Wi-Fi: open, hidden, WPA3 and enterprise networks | `wifi_client.cpp` | Listed, not joinable | `connect()` only builds a WPA2-PSK profile; the others need profile variants and, for hidden networks, an SSID prompt | Open |
| First-boot Wi-Fi inside the setup wizard | `setup_shell.cpp` | Setup pages use the XMB keyboard; Wi-Fi is reachable from Network afterwards | Wizard has no Wi-Fi step; a machine with no network cannot reach the first-run downloads until the owner opens Network | Open |
| Cold-boot pad without a click | `main.cpp` | Not verified | Needs an HTPC cold boot | Open |

## Tests

`tests/pad_only_tests.cpp` (`-DXMB_PAD_ONLY_BUILD_TESTS=ON`, `xmb-pad-only-tests`): busy-escape timing (not before
30 s, not under a message page, not with an unstarted clock) and the Wi-Fi rules (which networks are joinable, the
8 to 63 character passphrase check).
