# Project conventions

- C17 shared core, with thin native OS frontends and platform-service adapters.
- Windows is the primary platform; keep portable code free of OS/UI headers.
- No desktop browser UI/runtime, GTK, Qt or application OpenGL dependency.
  Android uses Jetpack Compose for UI and a hidden Android WebView (Spotify Web
  Playback SDK) inside a Foreground Service solely as its in-app audio backend.
- Native does NOT mean classic-looking OS buttons/list boxes. The UI must follow
  Spotify's modern desktop look: see `design/REFERENCES.md`. Keep shared visuals
  and event-driven animations consistent on Windows and Linux. No permanent
  animation/render timer when the interface is at rest.
- Never use Spotify green or hardcoded hex colors in the UI. Always use the
  palette tokens from `src/ui/dark_palette.h`.
- Disconnect, sign-out, credential revocation, and destructive remove/delete
  actions must require a confirmation dialog before executing.
- Code must be readable, not dense. Blank lines between logical steps are
  required, including inside functions and control-flow blocks.
- Expand error branches and avoid compressed multi-statement lines. Follow
  `.clang-format`; do not format vendored code.
- Follow `docs/MODULARIZATION.md` when organizing or splitting C, Kotlin, and
  Rust files (300 to 500 LOC soft target, 800 LOC review trigger, two-pass
  behavior-preserving splits, and characterization tests before refactoring).
- Never use em-dashes or double-dashes (`--`) as prose punctuation in code,
  comments, README, or markdown files (use commas, colons, or parentheses
  instead; CLI flags and language operators like `i--` are fine).
- Never log tokens. Windows and Android use the OS credential store with no
  plaintext fallback; Linux intentionally stores credentials as 0600 plain text
  files under `$XDG_CACHE_HOME/native-spotify/credentials` (owner's choice).
- Run tests from a build directory: `ctest --output-on-failure -V`.
- Separate cross-build evidence from runtime verification. Do not claim live
  Spotify functionality has been verified without a configured account/device.

## Scope and architecture

- Do not broaden a task into adjacent features or a general refactor. Preserve
  existing user behavior unless the task explicitly changes it.
- Never block the UI thread on network, playback, or disk I/O. Submit that
  work as a `Job` through `app_submit` (`src/core/app_workers.c`); each
  `Action` is routed to its lane by `app_lane_for`
  (`src/core/app_worker_lanes.c`).
- A fix for one platform must keep Windows, Linux, and Android building.
- Settings, cache, and state files must stay backward compatible and be
  written atomically (write a temp file, then rename over the original).
- Prefer existing dependencies. Any new one needs a stated reason and an entry
  in `THIRD_PARTY_NOTICES.md`.
- Do not advertise or build a Spotify-facing feature the Web API, Web Playback
  SDK, or bridge cannot actually serve; say so instead of faking it.
- Every Spotify-facing feature tries spclient (the bridge) first and falls back
  to the Web API: follow `docs/SPOTIFY_SOURCES.md`.

## Interface behavior

- The UI is optimistic: a control shows its result the moment it is used
  (`app_optimistic`). A server response that predates the user's action is
  stale; keep the shown state and refresh instead of letting it flicker back.
- Distinguish an internal UI refactor from a redesign. Moving controls,
  regrouping menus, or changing layout, spacing, sizing, or visual hierarchy
  is a redesign: call it out explicitly in the summary of the change.

## Definition of done

- Add focused regression tests for changed behavior.
- Update `README.md` and `docs/FEATURES.md` when user-visible behavior,
  settings, stored files, or network access change.
- Do not weaken a warning, delete a test, or suppress a check just to make the
  build green without explaining why the rule does not apply.

## OpenCode Go workers

When the user requests a swarm or OpenCode workers, follow [the swarm rules](docs/SWARM.md).

# Repository Search
- Use CodeGraph as the primary tool for exploring, searching, and understanding the repository.
- Prefer CodeGraph for locating symbols, tracing dependencies, identifying references, and understanding relationships between files.
- Fall back to direct file inspection or text-based search only when CodeGraph is unavailable or provides insufficient results.
