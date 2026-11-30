# Fidelity baseline on v0.3.47 (2026-11-29)

First step of [PHASE-FIDELITY-SWEEP-SCOPE-2026-11-29.md](PHASE-FIDELITY-SWEEP-SCOPE-2026-11-29.md): re-measure before
setting a target. Build: v0.3.47 (`6fc85cf`), Release, built locally from the tree.

## 1. What could be measured

| instrument | result | firmware reference? |
|---|---|---|
| `ab-layers.ts --all`, stored pair (console root frame vs stored native frame) | 6/6 layers pass | yes, one frame |
| `ab-layers.ts --all`, canonical capture vs the console root frame | frame **20.32 dB / SSIM 0.8640**; top background 23.56 / 0.960; category icon row 23.56 / 0.926; item label row 12.61 / 0.640 (content differs); clock text 11.47 / 0.471; info bar 15.18 / 0.776 | yes, one frame |
| `ab-layers.ts --all`, named states | 37/37 pass | no: deterministic self-baselines |
| `parity.ts --capture --score` (synthetic Steam root) | 36 states captured; Tier A 30 pass, Tier C 9 pass; **Tier B unscored: 0/31 firmware references present** | references missing |
| `fidelity-sweep.ts score` | 36 pairs, every one "missing console frame" | references missing |

## 2. The finding that blocks a numeric target

The firmware reference frames the 10-29 verdict measured against are no longer on this machine: neither the parity
reference root (`out/parity-references`) nor the RPCS3 all-graphics capture batch (`rpcs3-allgraphics-2026-10-28`)
exists. The only console frame left is the root/Game-column pair used by `ab-layers.ts`. Every other stored frame is the
build's own self-baseline, which proves repeatability, not fidelity.

So the 10-29 numbers (mean 18.74 dB, 10 of 62 comparisons clearing PSNR and SSIM) cannot be re-measured, and a target
over "graded surfaces" has nothing to grade against until references exist again.

## 3. Harness fixes made during the run

- `parity-catalogue.json`: `page-game-all-games` and `page-steam-store-sections` routed straight to rows that moved
  under the Game column's Steam hub; both now go `steam-hub` then the row index (All Games 1, Steam Store 0), depth 2.
- `parity.ts` reads the host's own Steam library unless `--steam-root` is given; the baseline used the synthetic root
  from `work/steam-fixture.ts` so no personal library reaches a frame.

## 4. Tier A failures seen (catalogue drift, not rendering)

`column-friends`, `page-settings-network`, `page-network-status-list`, `page-network-test-error`,
`page-network-connection-settings`, `theme-list` (row-count expectations, for example theme list expected 2 rows, got 3),
and Tier C on `options-panel` (its trace expects a five-row Sort/Open/Copy/Delete/Information panel).

## 5. Recaptured references (same day)

The owner chose to recapture. One RPCS3 session of the 4.93 XMB (local build v0.0.43-0b0fa082, Vulkan, 1920x1080,
exclusive fullscreen off, console time offset to 2026-10-28 10:00 so the day preset matches the native pin). The global
pad file was swapped to a keyboard map for the session and restored byte for byte (sha256 `e624da0d...` before and
after). The frames and their `.state.json` provenance stay private under `out/`; nothing firmware-derived is committed.

22 canonical cells (original / day / 1080p) were captured on matched routes: root, nine columns, the Settings pages
(System, Network and its status list, connection settings and connection test, Theme and its four lists, Video), the
controller indicator and the PS-button menu. Not capturable on this console: `column-tv` (the console shows no TV/Video
column), and the states that need content the console does not have (OSK over Jellyfin sign-in, Continue Watching
dialogs, Video Library options and player panel, notification, volume HUD). `psn-signin` has no native frame.

## 6. Baseline (v0.3.47 against the recaptured references)

22 graded cells: whole-frame mean **21.98 dB / SSIM 0.8787**; **11 of 22 frames clear their class budget**; Tier B (every
gating region) **4 pass, 5 informative** (content-differs annotations), 13 fail.

| state | frame dB | frame SSIM | Tier B | failing gating regions |
|---|---:|---:|---|---|
| root | 20.93 | 0.8673 | fail | frame, info bar |
| column-user | 22.18 | 0.8742 | fail | frame |
| column-settings | 22.18 | 0.8757 | fail | frame, item label row |
| column-photo | 21.31 | 0.8739 | fail | frame |
| column-music | 21.68 | 0.8801 | fail | frame, category icon row |
| column-video | 21.26 | 0.8678 | fail | frame, category icon row |
| column-network | 22.84 | 0.8857 | fail | frame, item label row |
| column-psn | 7.74 | 0.5808 | fail | frame, category icon row (console draws its PSN promo backdrop) |
| column-friends | 21.04 | 0.8741 | fail | frame |
| page-settings-system | 22.68 | 0.9153 | pass | |
| page-settings-network | 25.31 | 0.9338 | pass | |
| page-network-status-list | 20.30 | 0.8974 | informative | |
| page-network-test-error | 18.55 | 0.8604 | informative | |
| page-network-connection-settings | 18.20 | 0.8447 | fail | frame |
| page-settings-theme | 24.89 | 0.9055 | pass | |
| theme-list | 24.24 | 0.9039 | fail | band rows (console list has Install, Original, Classic, Air Paint) |
| color-list | 26.21 | 0.9146 | informative | |
| background-list | 24.59 | 0.9053 | informative | |
| font-list | 24.29 | 0.9071 | informative | |
| page-settings-video | 24.57 | 0.9241 | pass | |
| info-indicator | 20.25 | 0.8486 | fail | frame, controller indicator |
| ps-menu | 28.20 | 0.9908 | fail | PS menu controller panel |

Reading: the pages are close; the daily root and column frames sit at SSIM 0.867-0.886 against a 0.90 budget, which is
the shared background, ribbon and icon-row residue the scope document ranks first.

## 7. Target (confirmed by the owner 2026-11-29)

Raise the 22 graded cells from 4 Tier B passes (plus 5 informative) to **at least 16 passes**, with **root and all nine
columns except PSN clearing frame SSIM 0.90**; mean frame SSIM from 0.879 to at least 0.90. Budgets are not widened to
get there (parity-reference.json dated-change rule).

## 8. Ribbon phase and the revised frame gate (2026-11-29, owner's choice)

Two console frames of the same Game column, 4 minutes apart, score **frame SSIM 0.8655 against each other**; band by
band the loss sits at y 480-840 (0.713 / 0.660 / 0.753), the ribbon's band. The native build against the console scores
0.867-0.886 on the same states. So a whole-frame SSIM 0.90 on root and the columns was unreachable by construction: the
ribbon is a live cloth simulation whose phase never matches between two captures.

The owner chose to exclude the ribbon band and gate the rest. In `work/parity-catalogue.json` the root and column states'
`frame` region carries `phaseVaries` (measured and printed, informative, gated again by `--strict`), and two new required
regions gate the picture outside the band: `frame above ribbon` (y 0-360) and `frame below ribbon` (y 840-1080).
`parity.ts` accepts `phaseVaries` only on the frame, only with a reason, and only when both of those regions are required.

Rescored (same run, same references): Tier B 4 pass, 8 informative, 10 fail. A cell "passes" for the target when no
gating region fails (pass or informative): **12 of 22** today.

Failing gating regions, and what each is:

| state | region | dB / SSIM | kind |
|---|---|---|---|
| root | info bar | 14.57 / 0.768 | capture mismatch: console clock DD/MM 24-hour, native 12-hour MM/DD |
| column-settings | item label row | 17.20 / 0.659 | rendering: same label (System Update), text differs |
| column-network | item label row | 16.35 / 0.565 | rendering: same label (Online Instruction Manuals) |
| column-music, column-video | category icon row | 20.03 / 0.876, 20.28 / 0.895 | capture mismatch: native draws a TV/Video column this console has not got |
| column-psn | above/below ribbon, icon row | ~8 dB | out of scope (PSN): the console draws its PSN promo backdrop |
| page-network-connection-settings | frame | 18.20 / 0.845 | rendering, just under 0.85 |
| theme-list | band rows | 20.82 / 0.782 | content: the console lists Install, Original, Classic, Air Paint |
| info-indicator | frame, controller indicator | 20.25 / 0.849, 23.43 / 0.806 | rendering |
| ps-menu | controller panel | 13.78 / 0.799 | rendering |

## 9. Sweep round 1 (2026-11-29): 12 -> 17 of 22

| change | evidence | effect |
|---|---|---|
| Parity pins match the console: `appearance/tvColumn` off, `clock/dateFormat` DD/MM, `clock/hourFormat` 24-hour, UI clock 10/28 10:03; discovery applies the canonical theme's preferences; a hidden column's cell is skipped | the console has no TV/Video column and shows `28/10 10:0x` | root info bar and the music/video icon rows pass |
| Column item icons (RCO art) are multiplied by the icon material's `_ChangingColor` (`IconRenderer::itemTint`, `View::drawTintedItemGlyph`; `XMB_ITEM_TINT=0` turns it off) | console/native per channel 0.89-0.93, 0.83-0.87, 0.66-0.78 on three columns; the material colour at 10/28 10:00 is 0.896, 0.844, 0.664 | icon crop PSNR +1 dB per column; SSIM held by the ribbon behind them |
| PS menu panel: Controller and Charge Level at size 23, x 310, both white; the charge dash white; slot numbers 179 | per-label shift search (best 0.955 / 0.982 at size 23, x 310); ink peaks 255 / 255 / 179 | panel 13.5 dB / 0.800 -> 23.7 / 0.947: **ps-menu passes** |
| Controller indicator: digit at x 1236; plate antialiased, half a pixel lower, with a 1 px darker inner rim (44,43,41) | edge profile 89 / 59 / 48 / 53 down the console's top edge | indicator 23.4 / 0.806 -> 28.2 / 0.918 |
| `info-indicator` frame gated outside the ribbon band (`phaseVaries`), as root and the columns | it is the root frame | **info-indicator passes** (informative) |

Score: **17 of 22** with no gating failure (target 16). Still failing: the Settings and Network item label rows (the console scores 0.745 against itself on that row because the ribbon crosses it; the text itself aligns within 3 px and needs a background-insensitive text measure), column-psn (out of scope), page-network-connection-settings (a different page: this build shows the adapters' live settings, the console its setup wizard), theme-list (the console lists a Classic theme this build has no asset for).

The 37 named-state self-baselines were rebaselined for the icon tint and the PS panel after checking that every changed pixel sits in the item-icon column (x 240-720), the PS panel, or the compositor title bar of the two in-game states; backup kept outside the repository.

## 10. Correction, and the text measure (2026-11-30)

**Correction.** The "same column 4 minutes apart" pair in section 8 was not the same state: `back-game2.png` is the Video
column (BD Data Utility focused), `at-game.png` the Game column. The genuine pair is `root` and `back-game` (Game column,
Corrupted Data focused, about a minute apart): **frame SSIM 0.892**, bands 360-480 / 480-600 / 600-720 at 0.801 / 0.743 /
0.704, every other band 0.93-0.99. The conclusion stands (the whole frame cannot reach 0.90 even console against console,
and the loss is the ribbon band), only the number changes; the item label row is 18.58 dB / 0.780 console against console,
not 0.745.

**Text measure** (`work/text-metric.ts`, owner's go-ahead). A region with `"metric": "text"` is scored on the high-passed
text (luma minus a 19 px box blur, which keeps glyphs and glow and drops the cloth): `textPsnr` over the reference's glyph
cores dilated 3 px, and `glyphIoU` of the two frames' glyph cores (high-pass above 40, specks under 24 px dropped as
particles). Console against console on the Game label: textPsnr 19.21, glyphIoU 0.743. The column label regions on
Settings, TV and Network are now `item label text` (crop 560,440 640x70) at textPsnr >= 17.0 and glyphIoU >= 0.60, just
under that variation.

**Finding.** Every column's focused label sat **3 px left** of the console's (best shift +3, 0 rows, on Settings, Network,
Users and Music: textPsnr 12-13 -> 18-20, glyphIoU 0.17-0.25 -> 0.62-0.75). The top-level label origin moves from icon
centre +113 to +116.
