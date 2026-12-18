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
