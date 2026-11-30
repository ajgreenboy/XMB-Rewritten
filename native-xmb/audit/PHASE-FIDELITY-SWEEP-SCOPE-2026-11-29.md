# Fidelity sweep: scope definition (2026-11-29)

Status: scope agreed in an interview with the owner; nothing built from it yet. Plan of record for the next phase once
the owner approves. Baseline release: v0.3.47.

## 1. Goal

Raise measured PS3 4.93 fidelity across the whole XMB, balanced across surface classes (look, motion, behaviour, page
breadth), and ship each win to the HTPC as a release.

## 2. Decisions from the interview

| Question | Decision |
|---|---|
| Phase theme | PS3 fidelity (not HTPC reliability, new services or public release) |
| Kind of fidelity | Balanced sweep: work down the ranked gap list across look, breadth and behaviour |
| Done means | Measured gate targets: re-measure first, then set a target for graded surfaces clearing PSNR and SSIM budgets |
| Out of scope | PSN, Store and online surfaces (no real backend; only truthful offline look-alikes that already exist) |
| Working mode | Autonomous: re-measure, fix, gate, merge, release, install on the HTPC, repeat; the owner reviews on the TV |
| Ordering | Daily surfaces first (root bar, Game column, Steam pages, in-game XMB, used settings), then rarer pages by measured gap |

## 3. In scope

- Shared render levers that lift every frame: background luma (+10..21 high), ribbon crest and brightness, hollow row
  glyphs and wrong Game-row textures (from [FIDELITY-VERDICT.md](FIDELITY-VERDICT.md) section 4A).
- Daily surfaces: root bar, category icons, Game column rows, item label row, info bar, options panel, dialogs, Steam pages
  and the in-game XMB.
- Behaviour and timing gaps from [FIDELITY-BEHAVIOUR.md](FIDELITY-BEHAVIOUR.md) (26 differ, 21 absent).
- Missing firmware surfaces outside PSN/Store/online, ranked by use, using [FIDELITY-SURFACES-MAP.md](FIDELITY-SURFACES-MAP.md).
- Network settings pages, Photo Gallery areas and third-party dynamic themes are in scope but rank last (not excluded).

## 4. Out of scope

- PSN sign-in, store, messaging, trophy sync and every other online surface beyond the existing truthful offline pages.
- HTPC reliability work, new services, Linux verification and public-release polish. They continue as side items only
  when a regression blocks the sweep (for example the unexplained boot preferences message).

## 5. Method

1. Re-measure: the 10-29 numbers are stale (10 of 62 comparisons cleared both PSNR and SSIM). Run the parity and layer gate
   (`bun work/ab-layers.ts --all`, `bun work/parity.ts`) on v0.3.47 and record a fresh baseline table in this folder.
2. Set the numeric target from that baseline (proposed form: N of the graded surfaces clear PSNR and SSIM, owner confirms N).
3. Per fix: change, build, visual gate, and only then merge, bump, CI, tag, release, install on the HTPC.
4. Standing rules apply: the private visual corpus is never uploaded or rebaselined without a check and a backup; no AI
   attribution on GitHub; no personal data in the repo; the other session works in `C:\dev\xmb`, so work stays in worktrees.

## 6. Risks and open points

- SSIM is the binding gate; PSNR gains alone will not clear a budget.
- 72 of 125 surfaces were never captured on the console, so they cannot be graded until references exist.
- The in-game XMB gate states need an unlocked interactive desktop (not the locked session).
- Backdrop art quality for five Steam titles is a data limit, not a fidelity bug.

## 7. First step on approval

Re-measure on v0.3.47 and publish the baseline and a proposed target for the owner to confirm.
