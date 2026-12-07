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

## 4. Air Paint theme icons (p3t-01)

The theme's own icon art was drawn on the full glass icon quad (117.13 px unfocused, 167.33 focused). Against the
Air Paint references the native icons had the same centres but spread 4-5% wider (luma-weighted second moment of
the bright strokes: house 20.58 -> 21.59, music 25.00 -> 26.29, globe 19.88 -> 20.04 x; item icons 1.04-1.05), and
the category row scored SSIM 0.89-0.92. Theme icons now draw at 0.952 of the quad, category row and item rows alike
(`themeIconScale()` in view.cpp, `XMB_THEME_ICON_SCALE` overrides it). Sweep on root / Settings / Network:

| scale | category icon row SSIM |
|---|---|
| 1.00 | 0.900 / 0.890 / 0.920 |
| 0.97 | 0.967 / 0.967 / 0.975 |
| 0.955 | 0.990 / 0.990 / 0.990 |
| 0.95 | 0.990 / 0.989 / 0.990 |
| 0.945 | 0.985 / 0.985 / 0.987 |
| 0.94 | 0.977 / 0.977 / 0.982 |

Air Paint goes from 4 of 11 to 9 of 11 (4 pass, 5 informative whose gated regions all pass). Left: the PSN column
(out of scope) and root, whose two failures are capture content rather than rendering: the top background crop holds
the console Game column's rows above the focus (a PlayStation Store bag and a theme icon) that the native Steam
column does not have, and the info bar reference reads 10:11 while the harness pins 10:03.

## 6. Gate scope: what the console frame holds that the native frame does not (owner's decision, 2026-11-30)

The owner extended the earlier "exclude the ribbon, gate the rest" call to every region where the reference differs
in content rather than rendering. The harness gained two region fields (`work/parity.ts`), validated like
`contentDiffers` (a reason is mandatory, never on the frame, printed and counted in every scorecard):

- `when: { themes?, backgrounds? }` - the region is scored only in matching cells;
- `contentDiffersWhen: { themes?, backgrounds? }` - the region is informative only in matching cells.

Applied:

| state | region | scope | why |
|---|---|---|---|
| root, column-settings, column-photo, column-network | category icon row | informative at night | the console ribbon crosses the row (section 2) |
| same | new `category icon row, ribbon clear` (x 0-450 / 0-1280 / 0-640 / 0-1280) | gated at night only | the icons left of the ribbon: 0.955 / 0.971 / passes / 0.969 |
| root | top background | informative under p3t-01 | the console's PlayStation Store row above the focus draws the blue Store bag, the native Steam Store row its white bag |
| root | info bar | informative under p3t-01 | the reference reads 10:11, the pin is 10:03 |
| page-settings-system, page-settings-theme | frame | phaseVaries, gated by `frame above ribbon` / `frame below ribbon` | the ribbon wave behind the page decides the night frame (0.848 / 0.818) with text and icons aligned |

A trial of the text measure on the Theme page rows was dropped: it failed the day page that passes on pixels
(glyph IoU 0.55 against 0.60), so the rows keep the pixel score and the night Theme page still fails on them
(0.72, the ribbon behind the rows).

## 7. Page parent arrow

`8e45416` (sweep 8 item 2) moved the parent arrow from x 430 to 410 for depth-1 item pages, and with it on every page.
The System and Theme Settings references at day and night all put its ink at x 433-450; native drew 413-431. Settings
pages (bullet rows, `qgl/icontex:23n`) now draw it at 430 again, item pages keep 410. Verified: native ink 433-450
on both pages.

## 8. Scores

| set | before (v0.3.54) | after |
|---|---|---|
| original / night | 4 of 11 | 8 of 11 under the section 6 scope. Left: root (info bar 16.65 dB against 17: the date digits are ~1 px wider each than the console's, so `25/10` starts 4 px left; the time digits match), the Theme Settings page rows (the ribbon behind them, 0.72), PSN (out of scope) |
| original / yoake, higure, day | unchanged within 0.01 SSIM on every icon row | |
| original / day, full canonical run | 19 of 23 (B pass or informative) | same verdict on every state |
| p3t-01 / day | 4 of 11 | 9 of 11 (section 4), 10 of 11 under the section 6 scope (left: PSN) |

## 9. Follow-up, 2026-12-06 (branch wt/parity)

Measured with `bun work/parity.ts --capture --score` on the dev PC (1080p, canonical pins), before and after each change.
Ink positions are luma-threshold row/column runs of the reference and native frames.

| cell / region | before | after | change |
|---|---|---|---|
| root night, info bar | 16.65 / 0.890 | **23.75 / 0.959** | clock string 26 px (was 27), box right edge 1763 |
| root night, clock text | 12.45 / 0.732 | 19.55 / 0.926 | same |
| root day, info bar | - | 22.39 / 0.942 | same |
| theme-list day, Tier A | 3 items | **4 items** (Install, Original, Classic, Air Paint) | Classic = sysconf_plugin msg_theme_classic, theme "" + background 1 |
| theme-list day, band rows | 20.69 / 0.782 | 22.90 / 0.832 | rows centre 510 (ink was 5 px high), inset 15 (2 px right), .p3t row icon 36x36 |
| page-settings-theme night, page rows | 20.23 / 0.721 | 20.57 / 0.729 | value column 19 px, y-23 (was 21 px) |
| page-settings-theme day, page rows | 24.63 / 0.865 | 25.24 / 0.874 | same |
| page-network-connection-settings, frame | 18.20 / 0.845 | **22.94 / 0.932** | the row opens the firmware's msg_internetsetting_disconnect_ask page |
| column-psn day, frame above / below ribbon | 8.09 / 0.719, 8.42 / 0.547 | **20.88 / 0.966, 22.38 / 0.965** | cinfo-bg-signup.jpg behind the Sign In row |
| column-psn day, category icon row | 8.58 / 0.730 | 18.87 / 0.939 | same (budget 20 dB) |
| user-create-page, name field | 24.12 / 0.825 | 24.24 / 0.834 | field 810 wide (right border 1364 in the reference) |

The date digits: at 27 px each date glyph advanced about 0.5 px too far (night `25/10 0:00` inked 1606..1762 against
1610..1761, both 22 px cap); at 26 px every glyph's ink matches the console's column for column.

Still open, with the reason:

- Theme page rows at night (0.729): the ribbon crosses the row block, and the console draws this page's unfocused
  labels and values dimmer than other settings pages (Font label p99 luma 80 night / 113 day against the native 126 /
  146; the Video page's unfocused rows match within 1). The source of that dimming is not traced, so it is not fitted.
- theme-list band rows (0.832 against 0.88): text and icon now land within 1 px; the console ribbon sits at y 180-450
  in the band, the native one at 450-650.
- music-playlists-page (row text 15.31 / 0.598, icons 21.70 / 0.717) and user-create-page OK button (18.56 / 0.685):
  geometry matches within a few px; the native ribbon runs through both crops where the console's page shows none.
- page-network-connection-settings: the console page is left-aligned at x 528 with an OK button and Enter/Back hints;
  the native D4 page centres the body and shows Back only (message body is an informative region).
- column-psn: the console's content-info panel (Sign Up title, body text and plate) and its icon-only lower rows.
