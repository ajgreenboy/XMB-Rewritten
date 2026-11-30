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

## 5. Options for the target

1. Recapture the firmware references in RPCS3 with the existing capture rig, then measure and set the target.
2. Use only the one console root frame as the numeric gate (frame SSIM 0.864 today) plus self-baselines for regressions.
