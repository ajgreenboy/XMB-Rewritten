# Backdrop Dimming: a legibility aid for bright game backdrops

This is an optional aid. It is **not** the console's behaviour.

## What it is

With a game focused, the XMB fades the game's full-screen artwork (PIC1, or a Steam hero) in behind the columns after a short dwell
(`artwork_backdrop.h`, timed in BOOT-AND-BACKDROP-2026-11-22.md section B). The console draws that picture at full brightness
under the same white text it uses everywhere else. With a bright picture (heavy white lights, snow, a sky) the white game
title, the info line and the column labels lose most of their contrast.

Backdrop Dimming adds two things on top of the backdrop, and only while a game backdrop is showing:

1. a constant darkening of the whole backdrop (black laid over it at a fixed alpha), and
2. a soft scrim, a smooth-edged darkening behind the text areas: the column labels under the category icons and the focused
   row's title and info line (design space x 120..1640, y 150..870, eased out with a smoothstep over 420 px sideways and 280 px vertically, so it reads as a soft vignette, not a box; full strength from x 540..1220 and y 430..590, which holds the focused row).

The setting is **Settings > Display Settings > Backdrop Dimming**, with the values Off, Low and Medium. It sits at the end of
Display Settings with the other rows this build adds (the firmware has none).

| Level | Stored | Constant dim | Scrim peak | Black over a pure-white backdrop, behind the row |
|---|---|---|---|---|
| Off | 0 | 0 % | 0 % | 0 % (the console's pixels, bit for bit) |
| Low (default) | 1 | 12 % | 16 % | 26 % (0.88 x 0.84 of the level) |
| Medium | 2 | 25 % | 30 % | 48 % (0.75 x 0.70 of the level) |

Both layers are blended as black in the display-encoded values, exactly as the rest of the frame is composited.

## Why it is a deliberate deviation

The console does **not** dim PIC1. I have no evidence that the real firmware does, and this document does not claim it. The
reference captures this project scores itself against (`work/ab-layers.ts`, the RPCS3 recordings) show undimmed backdrops. The aid
exists because this build also runs on a living-room TV, with games whose art the console's designers never saw. It is a user
preference, not a measurement of the firmware.

Because of that the default is **Low**, a small change that helps most bright art without making the XMB look like a different
product, and **Off** is one click away.

## How to match the original

Set **Display Settings > Backdrop Dimming > Off**, or put `"appearance/backdropDimming": 0` in the `values` of `preferences.json`.
Off returns before the draw path touches the painter: nothing is drawn, nothing is allocated, and the frame is the pre-feature
frame (the gate proves it, below).

## Where it applies, and where it does not

- **Applies:** the focused row's backdrop in the slot `View::drawBackdrops` draws (PIC1 for PS3 game data, and the Steam or imported game
  art `Shell::focusedBackgroundPath` returns), including the departing backdrop while it fades out.
- **Does not apply:** the plain wave background (no backdrop is showing, so `drawLegibilityAid` returns first); the user
  wallpaper (Background > Wallpaper), which is the user's own picture and already carries a fixed 14 % (35/255) veil. The backdrop is not drawn while a media player or the PS menu is open (`showArtwork`), and the aid follows it.
- **The Jellyfin page backdrop** rides the same slot but is **excluded on purpose**: it is a film still behind readable rows and
  already carries a flat black 0.4 veil (`focusedBackgroundIsPage_`), which is stronger than Medium's 25 %. Adding the aid on top
  would double-darken it. Backdrop Dimming therefore never changes the Jellyfin look.
- **Animation:** both layers are drawn at the larger of the focused and departing backdrop opacities, so they follow the existing
  200 ms fade in and the 33 ms cut out of `artwork_backdrop.h`. There is no pop, and no new timer.
- **Cost:** Off is one comparison per frame. Low and Medium add one `fillRect` and one `drawImage` of a 192 x 108 texture
  (built once per level change from `legibility::scrimAlpha`).

A text shadow was not added or strengthened: the text renderer already draws the firmware's measured soft shadow, changing it
would move every label in the frame (and every gate state), and the dim plus scrim gets the contrast without it.

## Where the pieces are

| Piece | File |
|---|---|
| Level -> factor mapping, scrim shape, contrast heuristic (pure) | `native-xmb/src/backdrop_legibility.h` |
| The draw path (`drawLegibilityAid`, called from `drawBackdrops`) | `native-xmb/src/view.cpp` |
| Preference `appearance/backdropDimming` (default 1, valid 0..2, per profile) | `native-xmb/src/preferences.cpp`, `shell.h` |
| The Display Settings row and its choices | `native-xmb/src/settings_menu.cpp` |
| Unit test (synthetic near-white PIC1, Off reproduces the old pixels) | `native-xmb/tests/backdrop_legibility_tests.cpp`, CMake target `xmb-backdrop-legibility-tests`, `.github/workflows/tests.yml` |
| Preference default, validation, old-file loading | `native-xmb/tests/raf_tests.cpp` (`backdropDimmingPreferenceTests`) |
| Gate: every state pinned to Off; three dedicated states | `work/ab-layers.ts` (`backdropDimming`), `work/ab-layers.thresholds.json`, `work/hdd-fixture.ts` (`synthetic-bright`) |
| Side-by-side sheet and region luma | `work/legibility-sheet.ts` |

### Preferences compatibility

The value is a plain integer under the existing `appearance/` namespace; `preferences.json` keeps `"version": 1`/`2` and its
format. A file written before the setting has no key, loads without a warning, and reads the default (Low). A file written by
this build and opened by an older one carries an unknown key, which the older build's validation drops on load as it does for any
unknown key. Restore Default Settings sets it back to Low. The setting is per profile, like the other appearance settings.

## Heuristic

`backdrop_legibility.h` computes the contrast of white text (luminance 1) over the effective backdrop with the WCAG ratio
`(1.05) / (L + 0.05)`, where `L` is the relative luminance of the backdrop after the dim and the scrim. For a near-white
backdrop (display-encoded 0.95) behind the focused row:

| Level | Luminance behind the text | WCAG ratio, white text |
|---|---|---|
| Off | 0.890 | 1.12 |
| Low | 0.451 | 2.10 |
| Medium | 0.213 | 3.99 |

(`backdrop_legibility_tests` prints these and asserts them against the constants.) White text over white art is never going to be
comfortable at Low; Low is a nudge, Medium is the one for genuinely bright art.

## Verification

Captured with the gate's own pinned recipe (`work/ab-layers.ts`, state `game-data-utility-bright-{off,low,medium}`: Game Data
Utility on the synthetic dev_hdd0 with a near-white synthetic PIC1, `hddFixture: "synthetic-bright"`), the three frames side by side
by `work/legibility-sheet.ts`. Mean luma (0..255, display-encoded) of a text-free strip just above the focused title
(x 760..1140, y 430..470), inside the scrim:

| Level | Mean luma | Of Off |
|---|---|---|
| Off | 240.2 | 100 % |
| Low | 177.2 | 73.8 % |
| Medium | 125.9 | 52.4 % |

At Off the white title and info line are nearly invisible; at Low they read; at Medium they read clearly. The scrim has no visible
edge (it is a soft vignette), the ICON0 tile, category icons, clock and the PS3 badge are unchanged, and the area outside the text
region gets only the constant dim. Viewed as frames, not only measured. Sheets (not committed, they are captures):
`C:devoutlegiblesheet-frames.png` (whole frame, 40 %) and `sheet-text.png` (text region, 60 %).

Checks run on the final tree:

- `xmb-backdrop-legibility-tests` and `xmb-raf-tests` (preference default, validation, old-file load and round trip) pass;
  `bun work/ci-guard.ts` ok; `work/ci-config-build.ps1` builds all 69 CI targets and runs its runners (MSVC /W4 clean for the new
  target; the only warnings in the log are the existing `steamcmd_standin.cpp` ones).
- The gate, `bun work/ab-layers.ts --all`: 37 of 37 named states pass, including every pre-existing state at PSNR inf / SSIM 1.0
  against its **unchanged** reference. No reference was rebaselined. The harness pins `appearance/backdropDimming` to 0 in every
  capture's own copy of the seed (`pinBackdropDimming`), so the references keep measuring fidelity to the console and the app's
  Low default does not leak in. That includes `game-data-utility` (a dark PIC1), the only existing state with a backdrop.
- Three new self-baseline states (`game-data-utility-bright-off`, `-low`, `-medium`) have references written by
  `--state <name> --save-reference` under `out/native-reference/layers/` (private, never committed; a checkout without them
  reports "reference missing" for these three until the same command is run). `-off` matched its first capture exactly after the
  scrim was retuned, which is the "Off reproduces the old pixels" proof at frame level.
- `work/release-check.ps1 -GateExe <copied exe>`: RESULT PASS (7 passed, 0 failed).
- Reference backup taken before any write: `C:devoutef-backup-legible`.

## Not verified

- A real HTPC display. Everything above was captured offscreen of the pipeline on a development PC; Low and Medium were judged
  on that frame, not on a television at viewing distance, where a 12 % step reads differently.
- Real game art. The fixture is a synthetic near-white gradient, not a photograph with local highlights; a picture with a bright
  patch only under the title is helped, one with a bright patch far from the text region is darkened only by the constant dim.
- Long titles and the Steam column's info lines that run past x 1560 leave the scrim's right edge (x 1640); they get the constant dim only.
