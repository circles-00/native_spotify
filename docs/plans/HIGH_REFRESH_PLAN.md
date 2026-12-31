<!--
  KEEP THIS FILE. Agents and automated cleanups must NOT delete, move, or rename
  this plan, even if it looks stale or unreferenced. Only the project owner may
  remove it. Update the Status section instead of deleting.
-->

# High Refresh Rate Rendering Plan (120 fps and up)

> **Do not delete.** This plan is kept on purpose by the project owner. Agents
> may update it (for example, mark steps done), but must not remove it.

## Status

Implemented in the desktop frontends and Settings: shared frame pacing rule,
Wayland frame-callback divisor pacing with output refresh detection, X11 XRandR
refresh detection and deadline pacing, Windows monitor-refresh detection with a
fixed QueryPerformanceCounter grid, high-resolution waitable timer, and
automatic extra divisor steps when draw cost exceeds the frame budget. The
persisted **Frame rate** setting lives under Settings, Appearance. Windows uses
partial dirty-region redraw for hover, equalizer, and scroll animations, GDI
blits for flat boxes and images, and raster fast paths for rounded interiors.
Opt-in frame timing logs are available through `NATIVE_RENDER_TIMING=1` on
Windows. Not done: dead supersampling present code cleanup, battery-based
default, Windows vsync-phase locking through a dedicated DWM vsync source, and
runtime verification on a high refresh desktop or 120 Hz Android device.

Research check: the approach matches common browser and game pacing practice:
target rates are whole divisors of the display refresh, frames are checked
against the display budget, sustained over-budget frames step down to the next
even divisor, and unchanged regions are not repainted. The remaining known gap
is that the Windows timer grid is a high-resolution software clock rather than
a DWM vblank callback; browsers use a dedicated DWM vsync source to phase-lock
frames, which is listed above as follow-up work.

## Goal

Render desktop UI animations (scrolling, hover fades, transitions) at the
display's refresh rate, up to a cap, instead of the current fixed 16 ms
interval. Keep the app fully idle at rest (no permanent render timer), as
required by `AGENTS.md`. Give users a low power toggle that limits rendering
to 60 fps.

## Current State

- **Linux:** `src/platform/linux_window.c` waits `poll(..., animating ? 16 : sync_timeout)`
  after each draw, so each frame takes 16 ms plus draw time (below 60 fps).
  The clock (`milliseconds()`, `CLOCK_MONOTONIC`) is fine.
- **Windows:** `src/platform/win32_window.c` uses `SetTimer(window, 1, 16, NULL)`.
  `SetTimer` is quantized to the ~15.6 ms system tick, so it can land near 32 fps.
  Animation timing uses `GetTickCount64()`, which has the same coarse
  resolution and would cause uneven steps at 120 fps.
- **Drawing is not the problem.** Both platforms draw once per frame at window
  resolution: Linux via Cairo into an image buffer, Windows via the shared
  `canvas_raster` rasterizer plus GDI text into a DIB, then one blit.
- **Animations are already time based** (`src/ui/scene.c`, elapsed time in
  `ui_controller_tick`), so higher frame rates make motion smoother, not faster.
- **Android:** Jetpack Compose already follows the display refresh rate.
  Verify on a 120 Hz device; likely no work needed.

## Frame Rate Rule

Frame rate = display refresh divided by the smallest whole number that brings
it under the cap. Whole number divisors keep frame pacing even (no judder).

Default cap: **165 fps**. Low power cap: **60 fps**.

| Monitor | Smooth (cap 165) | Low power (cap 60) |
| --- | --- | --- |
| 60 Hz | 60 | 60 |
| 120 Hz | 120 | 60 |
| 144 Hz | 144 | 48 |
| 165 Hz | 165 | 55 |
| 240 Hz | 120 | 60 |
| 320 Hz | 160 | 53 |
| 360 Hz | 120 | 60 |

If refresh detection fails, fall back to 60 Hz.

## Steps

### 1. Delete dead Windows present code

Remove the unused supersampling present path from
`src/platform/win32_canvas.c` and `src/platform/win32_canvas.h`. It has no
callers and suggests a 2x render cost that does not exist.

- `windows_canvas_present` (draws a 2x buffer down with `StretchBlt` `HALFTONE`)
- `resize_frame`
- `windows_canvas_defer_text` (verify no callers first)
- The `frame`, `frame_image`, `frame_original`, `frame_width`, `frame_height`
  fields and their cleanup in the destroy path
- Any `text_batch` / `text_target` code that becomes unreachable once the above
  is gone (verify with a build and grep before removing)

Build Windows and run tests to confirm behavior is unchanged.

### 2. Measure draw time

Add an opt-in debug measurement (flag or log) of per-frame draw time on both
desktop platforms. Check large windows (1440p, 4K). At 120 fps the budget is
about 8.3 ms per frame; at 165 fps about 6 ms. If a full-window redraw does not
fit, partial redraw (only the changed region, for example the scrolling panel)
becomes a prerequisite.

### 3. Shared frame interval

Add a frame interval to the scene or controller, computed from the display
refresh rate and the active cap using the rule above. Platform loops read it
instead of the hardcoded 16 ms.

### 4. Linux pacing

- Detect the monitor refresh rate via XRandR (`libXrandr`). Recheck when the
  window moves between monitors or the configuration changes.
- Replace the fixed `poll` timeout with a deadline: wait until the next frame
  is due (`frame_interval - draw_time`), not a flat delay after drawing.

### 5. Windows pacing

- Detect the refresh rate with `MonitorFromWindow` and `EnumDisplaySettingsW`.
  Recheck on `WM_DISPLAYCHANGE` and when the window moves to another monitor.
- Replace `SetTimer` with a high resolution waitable timer
  (`CreateWaitableTimerExW` with `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`) in
  the message loop, only armed while animating.
- Replace `GetTickCount64()` with a `QueryPerformanceCounter` based clock for
  animation timing.
- `win32_window.c` may need a split per `docs/MODULARIZATION.md`.

### 6. Low power setting

- Settings, Appearance, **Frame rate**: "Smooth" (default, cap 165) and
  "60 fps (low power)". Persist with other app settings. Same UI on Windows
  and Linux, using `dark_palette.h` tokens.
- Optional: automatic fallback to 60 fps for the session if frames
  consistently exceed the budget, with a short hint in Settings.
- Optional, later: default to low power when on battery
  (`GetSystemPowerStatus` on Windows, `/sys/class/power_supply` on Linux).

### 7. Android check

Verify Compose runs at the display rate on a 120 Hz phone. Only add frame rate
hints if it does not.

## Cost

- **Idle:** unchanged (zero), no permanent timer.
- **While animating:** roughly 2x CPU at 120 fps versus 60 fps, only for the
  duration of the motion. Exact numbers come from step 2.
- **Memory:** unchanged.
- **Battery:** somewhat higher drain during active scrolling; the low power
  toggle opts out.

## Verification

- Build and run tests from a build directory: `ctest --output-on-failure -V`.
- Confirm idle CPU stays at zero with the UI at rest.
- Measure real frame rates on 60 Hz, 120 Hz or 144 Hz, and 240 Hz displays on
  Windows and Linux before claiming high refresh support works.
