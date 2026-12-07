# TV overscan (Screen Size)

Some TVs crop a few percent off every edge of the picture, which cuts off the clock bar and the outer icons
(HTPC-IDEAS row 15). **Display Settings > Screen Size** shrinks the whole XMB toward the centre and leaves the
rest black. The console has its own screen-size step for the same purpose; this row is this build's own, INFERRED,
not a measurement of the firmware.

## Behaviour

- Values 100% (default, no change) down to 90%, in 1% steps. Stored as `display/overscan` = 0..10 (percent
  shrunk); anything else in `preferences.json` reads as 0.
- The picture is `100 - p` % of the output on each axis, so the black border is `p/2` % per side
  (5% on 1920x1080 is 48 px left/right, 27 px top/bottom). The aspect ratio is kept.
- Changes apply the moment the choice is made, and are controller-only like every other row.
- "Restore Default Settings" puts it back to 100%.

## How

- `src/overscan.h`: the pure math (`insetRect`, `clampPercent`, `screenSizePercent`).
- `src/overscan_frame.h`: `OverscanFrame`, the window's central widget. It is black and holds the `View` at
  `insetRect(window size)`. The View simply renders for its smaller size, so every page, the clock bar, dialogs,
  the OSK and the in-game bar shrink together, and mouse positions already arrive in the View's own coordinates.
  No render code changed for the normal path.
- In-game live overlay: `View::liveBridgeIssue` places the View's frame inside a black full-monitor frame, so
  the overlay's stretch to the monitor keeps the border.
- Scripted `grab=` captures the whole window (border included) when overscan is on; at 0% it grabs the View as before.

## Tests

`xmb-overscan-tests` (`XMB_OVERSCAN_BUILD_TESTS`, tests/overscan_tests.cpp): 0% is the whole output, known
rectangles at 1/5/10%, centred margins, monotonic shrink, clamping. Wired into `tests.yml`.
Screenshots: `--script "...,grab=..."` with `display/overscan` set to 0 and 5.
