# Themes and plugins

Research proposal only. Start with selectable, bundled accent palettes. Let users share
small JSON presets once switching and recovery work on all three platforms. Keep executable
extensions out of the first release.

## What the app already supports

* [The desktop palette](../../src/ui/dark_palette.h) defines 39 compile-time colors, including
  translucent overlays. Switching just the shared scene would miss the Windows caption,
  Wayland decorations and Linux mini player. See [win32_frame.c](../../src/platform/win32_frame.c),
  [linux_wl_csd.c](../../src/platform/linux_wl_csd.c) and [linux_mini.c](../../src/platform/linux_mini.c).
* [Android Gradle](../../android/app/build.gradle.kts) extracts 30 opaque roles by matching
  literal definitions. [Compose colors](../../android/app/src/main/java/app/nativespotify/Onboarding.kt)
  read the generated constants. Replacing those macros with expressions would break the build.
* [RecProvider](../../src/core/rec_provider.h) demonstrates a useful pattern for trusted modules.
  Providers gather candidates and the app retains ranking and fallback. The callback receives
  a Spotify client pointer, so exposing it to downloaded code would give that code access
  beyond its task. Keep this interface private.

## First experiment

Offer the current violet theme and one higher contrast variant in Settings. This adds a
control to the layout. Keep geometry, typography, motion, artwork, danger colors and overlays
fixed. Cover accent, hover, both accent tints, brand, brand hover and progress as a group.
Include a control with text on an accent background in the prototype. A color that works as
a foreground can make a button label illegible.

1. Capture current draw colors in [scene tests](../../tests/scene_draw_tests.c). Keep the
   literal header as the default and source of approved color tokens. Build an immutable
   palette per selection. Pass it through desktop drawing and platform frame paths.
   Supply the same resolved roles through Compose state, with generated defaults for startup.
2. Apply a selection immediately, invalidate affected cached paints and redraw visible windows
   once. No periodic file checks or idle animation. Persist only a stable ID in
   [settings.json handling](../../src/core/app_settings.c). Use the existing worker and atomic
   write path. Missing or unknown IDs resolve to violet.
3. Verify default draw parity, live switching through hover and selection, restart, corrupt
   settings, and switching back. Check Windows first, then Linux including Wayland and the
   mini player, then Android recomposition and activity recreation. Record runtime checks
   separately from successful builds.

## Shareable themes

[VS Code color themes](https://code.visualstudio.com/api/extension-guides/color-theme)
provide a precedent for named color roles in JSON. Use a single local file with a version
and approved token references. For example, a minimal preset could reuse an existing hover
token for progress.

```json
{
  "version": 1,
  "name": "Bright progress",
  "roles": { "progress": "ACCENT_HOVER" }
}
```

The first format permits curated combinations only. Arbitrary RGB values would require a
decision about the project's palette and Spotify green rules. No archives, paths, URLs,
fonts, scripts or layout definitions.

* Read at most 16 KiB in a worker via app_submit. Parse with the existing yyjson dependency.
  Reject unsupported versions, duplicate keys, invalid names, unknown roles and disallowed
  token mappings. Resolve omitted roles from the default, never from the previous theme.
* Validate actual foreground and background pairs, including hover and selected states.
  Use [WCAG text contrast](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum.html)
  as a benchmark of 4.5 to 1 for normal text and 3 to 1 for large text. Test the baseline
  separately so a pre-existing issue cannot prevent recovery to the default.
* Preview only validated data. Ignore stale worker results after another selection.
  On acceptance, atomically store a normalized copy under an app-generated ID before
  saving the selection. Preserve the previous selection on import failure. Offer a built-in
  reset and require confirmation before deleting a preset.

## Where plugins would help

| User goal | Smallest useful interface | Decision |
| --- | --- | --- |
| Share a look | Local JSON theme | First public format |
| Share mix preferences | Named preset for existing recommendation sliders | Consider if requested, validate against current bounds |
| Add a recommendation source | Reviewed, compiled provider with availability and fallback tests | Keep internal |
| Run third-party logic | Versioned, restricted host calls | Defer until a use case needs code |

Avoid loading third-party DLLs or shared objects into the player. A crash could take down
playback and the module would share process privileges. Android also
[discourages dynamic code loading](https://developer.android.com/privacy-and-security/risks/dynamic-code-loading),
especially from remote sources. Keep the playback WebView dedicated to audio.

If a concrete desktop use case requires code, prototype a local WebAssembly module with
synthetic inputs first. [Wasmtime's security model](https://docs.wasmtime.dev/security.html)
makes host imports explicit. Start without WASI, network, filesystem, Spotify data, credentials,
audio or UI pointers. Bound memory, execution and output size, and test traps, timeouts and
incompatible versions. A worker protects responsiveness but provides no process isolation.
Measure package size and startup impact before adopting a runtime. No new dependency is
needed for themes.

Before public distribution, review [Spotify Developer Policy](https://developer.spotify.com/policy),
particularly the prior written permission requirement for replicating core experiences,
limits on transferring data to other services and restrictions on integrating external
content. These affect the host as well as potential extensions. A plugin permission prompt
cannot establish Spotify authorization.
