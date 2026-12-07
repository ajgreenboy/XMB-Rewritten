# Road to 1.0

Version 0.9.x is the release-candidate line. 1.0 ships when every box below is checked on the HTPC (not just in tests),
then survives a week of daily use with only blocker fixes.

The target: boot the HTPC, pick up a controller, and never need a keyboard or mouse.

## 1. Feel of the XMB

- [x] Parity harness run on the HTPC (2026-12-02, 0.9.3, TV at 2160p/200% scaling, frames box-filtered to 1080p with PARITY_DOWNSCALE_2X=1): same result as the dev PC cell for cell (1/38 pass A+B+C, the same Tier A/C failures: options-panel Tier C, the network pages row count, theme-list, column-friends); the canonical layer gate passes (5 layers + 1 informative). Named-state gates score 34 to 63 dB / SSIM 0.984+ against the dev baselines (a 4K frame scaled down cannot reach their tight floors) except the Auto-Off idle state (20.7 dB, SSIM 0.935): explained 2026-12-02: with a game title focused on the Game root, the "Options" hint showed through the semi-transparent Auto-Off guide plate (the dev baseline focuses Steam, which has no hint). Fixed in 0.9.7 (the hint is hidden while the guide is up); a dev-PC repro scored 22.9 dB before and matches without the hint after. Not yet re-run on the HTPC
- [x] Parity catalogue Tier A/C drift fixed (2026-12-04): updated `column-friends`, `page-settings-network`..`connection-settings`, `theme-list`, and `options-panel` routes/assertions -> **35/35 Tier A PASS, 9/9 Tier C PASS** on canonical day run (`scorecard-20261204-172417.md`)
- [ ] Parity harness green on every shipped state and theme. 2026-12-06 (FIDELITY-NIGHT-2026-11-30.md section 9): night root info bar `16.65 -> 23.75 dB / 0.959` (clock 26 px), `theme-list` now 4 items as the console (Classic added; band rows `20.69/0.782 -> 22.90/0.832`), `network-connection-settings` frame `18.20/0.845 -> 22.94/0.932` PASS. Known leftovers: Theme page rows at night `20.57/0.729` (ribbon behind the rows, and the console draws this page's unfocused rows dimmer than every other settings page - cause not traced), `theme-list` band rows `0.832/0.88` (ribbon crosses the crop), `music-playlists-page` row text/icons and `user-create-page` field/OK button (ribbon behind the page; `user-create` field `0.834/0.85`, OK `0.685`)
- [x] Photo, Music and Game columns checked under Air Paint after the theme-icon fallback (2026-12-04, `p3t-01 / day`, `scorecard-20261204-172550.md`: **3/3 Tier A PASS, 0 Tier B gating failures**; category icon rows `30.53 dB / 0.9902`, `28.57 / 0.9884`, `30.30 / 0.9902` visually inspected)
- [ ] No frame hitches on the HTPC in menus, boot, or while a download runs. Menus done (2026-12-02, 0.9.6, kiosk on the TV, 60 Hz, XMB_FRAME_TRACE=1, 13 columns RIGHT with DOWN/UP in each, then 13 LEFT): after the idle prewarm, frame gap p50 16.7 ms, p95 17.8 ms, CPU p95 2.7 ms, one dropped frame (39 ms, page prewarm slice at t=11 s, before input), none during the scroll. Boot and a running download still to measure
- [ ] Sound cues and transitions consistent everywhere, trophies and notifications included

- [x] Visual gate drift: resolved 2026-12-03, 37/37 named states pass on 0.9.7 (was 24/37). All 13 failures traced to intended changes made after their references were saved: 10 were the 0.3.55 unfocused-icon tint (each passes with XMB_ICON_PRESET_FIT=0), trophy-collection the 0.3.57 removal of the format badge from trophy rows, jellyfin-signin the 0.3.56 parent arrow at x 430 on settings-style pages, steam-download-page the 0.9.5 firmware row status (its dump assertion now expects "43% Downloading..."). Those 13 references were re-saved from the 0.9.7 build; the previous set is kept outside the repo
- [ ] PSN column: the console shows a lavender backdrop with the PSN promo photo and logo. 2026-12-06: the Sign In row now draws the firmware's own `explore/icon/cinfo-bg-signup.jpg` (paired with msg_signup in explore_category_psn.prx): frame above ribbon `8.09/0.719 -> 20.88/0.966` PASS, below ribbon `8.42/0.547 -> 22.38/0.965` PASS, category icon row `8.58/0.730 -> 18.87/0.939` (budget 20 dB). Left: the console's content-info text panel (title, body, plate) over the backdrop and its icon-only lower rows

## 2. Steam

- [ ] Sign-in, library, install, update, uninstall, launch, quit and the downloads queue, all from the pad
- [ ] Steam dialogs (Cloud sync, update prompts, Guard) handled without losing focus; text via on-screen keyboard or phone remote
- [ ] Trophies verified on real accounts: grades, notifications, Platinum
- [ ] Steam closed, updating, offline and signed out each have a defined behaviour
- [ ] Steam download keeps the XMB in front (0.3.57): verified on the dev PC with a signed-in client (window hidden, XMB foreground back in under 1 s); confirmed on the HTPC 2026-12-02 on 0.9.3 (a real new install, Steam window hidden, XMB in front for the whole run)

## 3. Launch and return

- [x] The XMB never takes focus from a game it did not launch (0.3.58): dev PC with a stand-in game; HTPC 2026-12-02 with a real Steam title (Ultimate Marvel vs. Capcom 3 started from steam://, not from the XMB): the restarted XMB left it in front for 60 s
- [x] A Steam launch that stops on an EULA or update prompt keeps Steam's window in front for the owner (0.9.3): found on the dev PC with a real Steam title (Spacewar, EULA pending); the kiosk boot focus guard used to take the foreground back from that prompt for its first 45 s
- [x] PS button brings the XMB over a running game: verified on the dev PC with a real Steam title (Counter-Strike 2, launched from the kiosk XMB with pad keys): the game kept the foreground for 48 s untouched, a PS tap put the in-game XMB in front with the Quit Game row; HTPC repeat done 2026-12-02 on 0.9.3 (scripted --kiosk run, real Steam title, exclusive fullscreen 4K): the game took the foreground 2.6 s after launch and kept it for about 40 s untouched, a PS tap put the in-game XMB in front
- [ ] Launch, return and quit tested for: Steam game (HTPC 2026-12-02, 0.9.6: Cross on the Game row launched UMvC3 in 14 s, the game held the foreground, titleRunning true; when the game exited the XMB was in front within 1 s with titleRunning false), non-Steam executable, RPCS3 title (RPCS3 is not installed on the HTPC), emulator
- [x] Watchdog restart does not fight a running game (HTPC 2026-12-02, 0.9.4 kiosk): with UMvC3 in front the XMB process was killed; the watchdog restarted it within 3 s, the game kept the foreground for all 60 s logged, and once the game closed the restarted XMB took the foreground within 1 s
- [x] Update and install swap only at idle, never mid-game: the swap only follows two explicit confirmations in System Update (nothing is automatic), and from 0.9.7 the apply step refuses while a title runs with the console's own ask (sysconf msg_need_quit_game_to_operate_ask; Yes quits the title)

## 4. RPCS3 / PS3 side

- [ ] Game list, launch, return and quit from the pad (dev PC 2026-12-02: no PS3 title installed here, games.yml empty, so the shared launch/track/return path is covered by CS2 and the stand-in game. A dummy title (PARAM.SFO plus EBOOT.BIN under a scratch dev_hdd0, with a stand-in rpcs3.exe beside it) was also run in a scripted --kiosk session: it lists in the Game column, launches with --no-gui <EBOOT>, the stand-in takes the foreground, and a PS tap puts the in-game XMB with Quit Game in front. A real RPCS3 title still needs a run)
- [ ] Trophy sets read and shown with the Steam sets in one collection
- [ ] Settings changes never alter RPCS3's global config without the owner's say-so

## 5. No keyboard or mouse

- [ ] First boot and setup, Wi-Fi, Steam sign-in, settings, updates and recovery all pad-only
- [ ] Every text field has a pad route
- [x] Import Games and Apps and Artwork Settings open mouse-and-keyboard windows; in kiosk mode they no longer trap the pad (0.9.1). Import Games and Apps now imports every manifest left in <data>/import with the validated writer (0.9.2; verified in a scripted --kiosk run: 4 apps imported, file renamed, no modal window); Artwork Settings just says it needs a keyboard
- [ ] Known pad gaps from the 0.9.1 code audit: in `0.9.9`, `--kiosk` now keeps Discord OAuth sign-in (`refreshDiscordFriends`), Download `Open Folder` (`release_jobs.cpp`), controller-driver UAC (`controller_mode_shell.cpp`), Service installers (`setup_shell.cpp`), Tailscale browser sign-in (`tailscale_shell.cpp`), and unmanaged `http(s)` `OpenUrl`/`FriendProfile` links inside in-XMB pages so nothing steals focus to Explorer/browser/UAC; only Steam client sign-in/Guard prompts rely on Desktop Mode's controller mouse (needs HTPC verification)
- [x] Pad walk, dev PC 2026-12-02 (scripted --kiosk run, isolated data dir, keys only): 41 pages and rows across Settings, Network, PSN, Friends, User, Photo, Music and Video each opened and backed out with Circle; no crash, no modal window, no stuck page. Not walked: anything that launches, powers off, signs in elsewhere or opens a browser (Game column, Power rows, Discord rows)
- [x] Pad-only gap audit 2026-12-06 ([audit/PAD-ONLY-GAPS.md](PAD-ONLY-GAPS.md)): Circle now leaves a busy page stalled for 30 s, Wi-Fi Networks joins a WPA2-PSK network from the pad (masked passphrase on the XMB keyboard), and Spotify sign-in no longer opens a browser in `--kiosk`. Still open: Steam client sign-in/Guard needs an HTPC run, Wi-Fi for open/hidden/enterprise networks and a Wi-Fi step in first-run setup
- [ ] Cold-boot check: the pad works without a click
- [ ] Every error has a visible, pad-only way out

## Not in 1.0

Cross-store library merge, cross-store save backup, deals and wishlists, streaming, RetroArch, screenshots gallery.
