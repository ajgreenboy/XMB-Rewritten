# Fidelity: wider reference set (2026-11-30)

Phase 2 of the sweep ([PHASE-FIDELITY-SWEEP-SCOPE-2026-11-29.md](PHASE-FIDELITY-SWEEP-SCOPE-2026-11-29.md)): the
22 daytime references ([FIDELITY-BASELINE-2026-11-29.md](FIDELITY-BASELINE-2026-11-29.md)) graded one condition only,
so the console was captured again under the other conditions the parity matrix already knows.

## 1. Captures

RPCS3 4.93 sessions as on 2026-11-29 (scratch config, console time offset to the background pin, global pad file swapped
to the keyboard map and restored byte for byte, sha256 `e624da0d...` after each session). Every route was checked on a
contact sheet; frames whose focus differed from the native cell's were retaken. Frames and provenance stay private
under `out/`.

| condition | console setting | cells |
|---|---|---|
| night | clock 25/10 0:00 | root, 8 columns, System Settings, Theme Settings |
| dawn (yoake) | clock 25/10 5:00 | same 11 |
| dusk (higure) | clock 25/10 17:00 | same 11 |
| classic | day clock, Background: Classic | same 11 |
| p3t-01 | day clock, Theme: Air Paint | same 11 |
| extra pages | day clock | Users > Create New User page, Music > Playlists page |

The console was restored to theme Original, background Original after the theme sessions. One navigation slip opened
Sound > Audio Output Settings; it was cancelled with Circle > Yes (discard) and nothing was saved.

## 2. Findings and fixes

**Unfocused category icons ignored the time of day.** Focused icons matched at every time; unfocused ones did not:
console unfocused/focused 0.68 (night), 0.83 (dawn), 0.88 (dusk), 0.89 (day); native up to 1.29 at night. The console
draws a dimmed icon at state brightness 0.698 over the frame (alpha, the firmware's `_Ambiant.w` semantics), and its
material darkens with the clock (material ~172 by day, ~132 at night). The opaque stand-in (`icons.cpp`) now dims
through alpha and scales its surface by 0.93 x the luminance of the material's `_ChangingColor`
(`XMB_ICON_TIMELIGHT=0` reverts the clock term). Icon row, column-settings: day 0.92 -> 0.98, dawn/dusk pass, night
PSNR 23 -> 27-30 dB (SSIM 0.81-0.86, still under 0.90).

**Pages blur a theme's or wallpaper's picture.** Fitted on the Air Paint System Settings frame: no scale, a Gaussian
of about 12.5 px at 1080p, and none of the column view's 35/255 veil (gain 1.14 = 1/0.86). `page_blur.*` blurs the
backdrop on the GPU (quarter-size separable Gaussian) by the page depth ease; the veil fades by the same amount
(`XMB_PAGE_BLUR=0` turns it off). The Theme Settings page and its lists stay sharp, as on the console, so the theme
being chosen is visible. Air Paint System Settings 0.73 -> 0.953, Theme Settings 0.75 -> 0.977.

**Background value under a theme.** With the theme's own picture showing, the Background row names the theme ("Air
Paint"), as the console does, instead of "Wallpaper".

**Air Paint's two pictures.** The theme carries a still (`bgimage`: the rainbow) and an animated scene (the heart).
The console showed the rainbow once, right after the theme was applied for the first time, and the heart on every later
boot (four boots, eight minutes, a re-apply, Background Classic then the theme again). The heart is the scene, which this
build draws; the p3t-01 references were retaken in that state. The rule for the rainbow frame is open (probably the
still shown while the scene loads).

## 3. Harness

- The displayed clock follows the cell's background unless `--ui-clock` is given (`uiClockFor` in `work/parity.ts`):
  night/dawn/dusk references read 25/10 0:0x / 5:0x / 17:0x.
- New state `user-create-page` (Users > Create New User), firmware-referenced, with a sidecar field `userCreateOpen`
  (`View::userCreateOpen`) as its state oracle. Its `prompt` region uses the text measure.

**Which of a theme's pictures shows.** This build picked `hour % count` of the wall clock, so a capture at 11:xx drew the
heart and one at 12:xx the rainbow. It now shows the theme's last picture (`Shell::themeBackground`), the console's
steady state above, and captures no longer depend on when they run.

**The user-name page** (Users > Create New User) takes the modal page class's backdrop dim (the reference reads 79
outside the field where the undimmed page reads 116), its field texture draws at 0.35 (interior at the dimmed backdrop,
border ~90-110 as on the console) and the prefilled name sits 4 px further left. Name field 13.8 dB / 0.687 ->
24.1 / 0.825; the OK button (18.6 / 0.685) is still off and stays open.

## 4. Score on the widened set (same build, `fid-next2`/`fid-next3`)

| condition | before | after |
|---|---|---|
| original / day (23 cells, incl. user-create-page) | 19 of 22 | 19 of 23 (user-create-page added, still failing on the field and OK) |
| original / night | 3 of 11 | 4 of 11 (icon row PSNR 23 -> 27-30 dB, SSIM 0.81-0.88) |
| original / yoake | 7 of 11 | 7 of 11 |
| original / higure | 8 of 11 | 8 of 11 |
| classic / day | 10 of 11 | 10 of 11 |
| p3t-01 / day | 0 of 11 | 4 of 11 (pages pass; the theme icon row 0.86-0.89, softer resampling than the console) |

Open: night icon row SSIM, the theme icon resampling, the user-name page OK button, the Settings label text at dawn and
dusk (0.54-0.58 overlap against 0.60), and the PSN column (out of scope).

## 5. Motion (phase 2, first pass)

Console bursts (`rpcs3-ref` rig `tools/burst.ps1`: key-down, then BitBlt frames with millisecond stamps, 60-190 fps)
of a category move (Right from Game), an item move (Down in Settings), and a page open and close (System Settings).

- **Category move**, tracked on the PSN icon (the only saturated blue object in the row): 200 px of travel; 10 % at 45 ms,
  50 % at 75 ms, 90 % at 179 ms, 99 % at 312 ms after the key-down (the first ~40 ms is input latency). The native ease
  from its own motion log (`XMB_MOTION_LOG`, every frame): 10 % at 8 ms, 50 % at 49 ms, 90 % at 159 ms, 99 % at 309 ms
  after its first moving frame. Allowing for the console's input latency the native tail is 15-40 ms slower, inside this
  rig's resolution; no change made (the eases are traced from vsh.elf, audit/PAGE-MOVE.md).
- **Item move and page open/close**: whole-profile tracking is not usable on these (labels appear and icons rescale
  mid-move), and the native `burst=` grabs are too coarse (first gaps of 35-90 ms while grabFramebuffer runs). Open: a
  per-object tracker for those moves, and a native capture path that does not stall the render loop.

## 6. Pages graded (phase 3)

The 10-29 audit counted 62 firmware page classes as absent. Two that now exist natively were captured and put under the
gate rather than rebuilt: Users > Create New User (`user-create-page`, section 2) and Music > Playlists
(`music-playlists-page`: frame 24.8 dB / 0.931; the row's icons 21.7 / 0.717 with the ribbon crossing the crop, and its
text 15.3 / 0.598 against the 17 / 0.60 text budget - the console's label glow is a little wider). The rest of the
absent classes need console content this rig does not have (saved data, trophies, store) or are out of scope (PSN).
