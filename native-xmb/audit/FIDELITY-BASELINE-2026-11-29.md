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

## 7. Proposed target

Raise the 22 graded cells from 4 Tier B passes (plus 5 informative) to **at least 16 passes**, with **root and all nine
columns except PSN clearing frame SSIM 0.90**; mean frame SSIM from 0.879 to at least 0.90. Budgets are not widened to
get there (parity-reference.json dated-change rule).
