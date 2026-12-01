# Night theme fidelity, 2026-11-30

Follow-up to `FIDELITY-WIDER-REFS-2026-11-30.md`, which left night at 4 of 11 with the category icon row failing
(SSIM 0.81-0.88). References are the recaptured RPCS3 night set (console clock 25/10 0:00-0:02).

## 1. Unfocused icon level and colour

Mean icon-pixel level (pixels above luma 40 in both images, y 250-335, the unfocused icons of Column Settings), native
over console:

| time | before | after |
|---|---|---|
| night 00:00 | 1.09-1.26, too red (R 116 vs 97) | 0.92-1.02 |
| yoake 05:00 | 0.93-0.99 | 0.97-1.01 |
| higure 17:00 | 0.92-0.96 | 0.95-0.99 |
| day 10:00 | 1.04-1.08 | 1.03-1.04 |

`_ChangingColor` cannot carry this alone: the ambient palette gives the same colour at 00:00 and 05:00
(0.803, 0.693, 0.360), yet the console's unfocused icons are about 20% darker at night than at dawn. What differs is
the ICONS.mnu preset (GLASS 0.062 / 0.095 / 0.138, TIME COLOR MIX 0.62 / 0.56 / 0.50), whose glass terms the opaque
stand-in has no counterpart for. The stand-in now multiplies its time light by a fitted RGB factor per preset,
blended on the firmware's own preset schedule (`IconRenderer::scheduled`, shared with `value()`):

| preset | R | G | B |
|---|---|---|---|
| night | 0.78 | 0.84 | 0.79 |
| yoake | 1.04 | 1.09 | 1.09 |
| day | 0.93 | 0.95 | 0.96 |
| higure | 1.05 | 1.09 | 1.13 |

`XMB_ICON_PRESET_FIT=0` drops the factor; `XMB_ICON_TIMELIGHT=0` still drops the whole clock term.

## 2. Why the night icon row still fails: the ribbon

In all four night references whose icon row fails (root, Settings, Photo, Network) the console's ribbon swings up
through y 280-360 on the right of the row; in no dawn, dusk or day reference does it reach the row. The native ribbon
sits lower. The same crops scored outside the ribbon pass:

| cell | full row (0,240,1920,120) | outside the ribbon |
|---|---|---|
| column-settings | 27.14 dB / 0.8149 | 31.32 / 0.9707 (x 0-1280) |
| column-network | 27.23 / 0.8633 | 30.51 / 0.9690 (x 0-1280) |
| root | 30.20 / 0.8145 | 32.94 / 0.9548 (x 0-450) |
| column-photo | 28.72 / 0.8856 | the ribbon's faint arc crosses x 640-1900 |

The ribbon is excluded from the gate (`FIDELITY-BASELINE-2026-11-29.md`, the owner's decision), so the remaining night
icon-row failures are ribbon phase or ribbon placement, not icon rendering. Whether the night ribbon really rides
higher on the console or these four frames caught it at a high swing needs a second console night capture.

## 3. Clock

The console's 24-hour clock has no leading zero on the hour: the night references read `25/10 0:01`, the native drew
`25/10 00:00`. `clockTime` (settings_menu.cpp) is now `H:mm`. Root night info bar 15.05 dB / 0.857 -> 16.65 / 0.890
(budget 17.00 / 0.75); the rest is the minute (the references span 0:00-0:02, the harness pins 0:00).

## 4. Scores

| set | before (v0.3.54) | after |
|---|---|---|
| original / night | 4 of 11 | 4 of 11 (icon row is the ribbon, section 2) |
| original / yoake, higure, day | unchanged within 0.01 SSIM on every icon row | |
