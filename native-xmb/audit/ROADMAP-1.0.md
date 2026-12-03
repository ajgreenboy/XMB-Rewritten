# Road to 1.0

Version 0.9.x is the release-candidate line. 1.0 ships when every box below is checked on the HTPC (not just in tests),
then survives a week of daily use with only blocker fixes.

The target: boot the HTPC, pick up a controller, and never need a keyboard or mouse.

## 1. Feel of the XMB

- [x] Parity harness run on the HTPC (2026-12-02, 0.9.3, TV at 2160p/200% scaling, frames box-filtered to 1080p with PARITY_DOWNSCALE_2X=1): same result as the dev PC cell for cell (1/38 pass A+B+C, the same Tier A/C failures: options-panel Tier C, the network pages row count, theme-list, column-friends); the canonical layer gate passes (5 layers + 1 informative). Named-state gates score 34 to 63 dB / SSIM 0.984+ against the dev baselines (a 4K frame scaled down cannot reach their tight floors) except the Auto-Off idle state (20.7 dB, SSIM 0.935): idle dimming at 70 s renders differently on the HTPC, not yet explained
- [ ] Parity harness green on every shipped state and theme (known leftovers: night root date digits, Theme page rows at night)
- [ ] Photo, Music and Game columns checked under Air Paint after the theme-icon fallback
- [ ] No frame hitches on the HTPC in menus, boot, or while a download runs
- [ ] Sound cues and transitions consistent everywhere, trophies and notifications included

- [ ] Visual gate drift: on the dev PC (2026-12-02) 12 of 37 named gate states fail at ~53 dB / SSIM 1.0000, in the dimmed unfocused category icons only; v0.3.56 built from its tag fails identically, so it is the host or date, not a code regression. Cause not found (month texture and the pinned clock ruled out, driver is from July). Re-baseline only after the cause is known
- [ ] PSN column: the console shows a lavender backdrop with the PSN promo photo and logo; the native shows the plain background (parity column-psn, A passes, B informative)

## 2. Steam

- [ ] Sign-in, library, install, update, uninstall, launch, quit and the downloads queue, all from the pad
- [ ] Steam dialogs (Cloud sync, update prompts, Guard) handled without losing focus; text via on-screen keyboard or phone remote
- [ ] Trophies verified on real accounts: grades, notifications, Platinum
- [ ] Steam closed, updating, offline and signed out each have a defined behaviour
- [ ] Steam download keeps the XMB in front (0.3.57): verified on the dev PC with a signed-in client (window hidden, XMB foreground back in under 1 s); confirmed on the HTPC 2026-12-02 on 0.9.3 (a real new install, Steam window hidden, XMB in front for the whole run)

## 3. Launch and return

- [ ] The XMB never takes focus from a game it did not launch (0.3.58): verified on the dev PC with a stand-in full-screen game; still to confirm on the HTPC
- [x] A Steam launch that stops on an EULA or update prompt keeps Steam's window in front for the owner (0.9.3): found on the dev PC with a real Steam title (Spacewar, EULA pending); the kiosk boot focus guard used to take the foreground back from that prompt for its first 45 s
- [x] PS button brings the XMB over a running game: verified on the dev PC with a real Steam title (Counter-Strike 2, launched from the kiosk XMB with pad keys): the game kept the foreground for 48 s untouched, a PS tap put the in-game XMB in front with the Quit Game row; HTPC repeat done 2026-12-02 on 0.9.3 (scripted --kiosk run, real Steam title, exclusive fullscreen 4K): the game took the foreground 2.6 s after launch and kept it for about 40 s untouched, a PS tap put the in-game XMB in front
- [ ] Launch, return and quit tested for: Steam game, non-Steam executable, RPCS3 title, emulator
- [ ] Watchdog restart does not fight a running game
- [ ] Update and install swap only at idle, never mid-game

## 4. RPCS3 / PS3 side

- [ ] Game list, launch, return and quit from the pad (dev PC 2026-12-02: no PS3 title installed here, games.yml empty, so the shared launch/track/return path is covered by CS2 and the stand-in game. A dummy title (PARAM.SFO plus EBOOT.BIN under a scratch dev_hdd0, with a stand-in rpcs3.exe beside it) was also run in a scripted --kiosk session: it lists in the Game column, launches with --no-gui <EBOOT>, the stand-in takes the foreground, and a PS tap puts the in-game XMB with Quit Game in front. A real RPCS3 title still needs a run)
- [ ] Trophy sets read and shown with the Steam sets in one collection
- [ ] Settings changes never alter RPCS3's global config without the owner's say-so

## 5. No keyboard or mouse

- [ ] First boot and setup, Wi-Fi, Steam sign-in, settings, updates and recovery all pad-only
- [ ] Every text field has a pad route
- [x] Import Games and Apps and Artwork Settings open mouse-and-keyboard windows; in kiosk mode they no longer trap the pad (0.9.1). Import Games and Apps now imports every manifest left in <data>/import with the validated writer (0.9.2; verified in a scripted --kiosk run: 4 apps imported, file renamed, no modal window); Artwork Settings just says it needs a keyboard
- [ ] Known pad gaps from the 0.9.1 code audit (each hands the owner to a window that needs a mouse or keyboard): Discord sign-in (opens the browser, discord_client.cpp), Open Folder rows (Explorer, release_jobs.cpp), controller-driver install (UAC prompt, controller_mode.cpp), Steam sign-in and Guard windows the XMB raises (Desktop Mode's controller mouse covers these; needs a pad-only check on the HTPC)
- [x] Pad walk, dev PC 2026-12-02 (scripted --kiosk run, isolated data dir, keys only): 41 pages and rows across Settings, Network, PSN, Friends, User, Photo, Music and Video each opened and backed out with Circle; no crash, no modal window, no stuck page. Not walked: anything that launches, powers off, signs in elsewhere or opens a browser (Game column, Power rows, Discord rows)
- [ ] Cold-boot check: the pad works without a click
- [ ] Every error has a visible, pad-only way out

## Not in 1.0

Cross-store library merge, cross-store save backup, deals and wishlists, streaming, RetroArch, screenshots gallery.
