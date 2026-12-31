# Building and testing

[Back to README](../README.md)

Desktop builds require CMake 3.20+ and a C17 compiler. The Inter fonts and
application icon are embedded directly into the executable at build time, so no
external `assets/` directory is needed at runtime.

## Automated releases

The [GitHub Actions workflow](../.github/workflows/build.yml) builds Windows x64
on Windows Server 2022 and Linux x64 on Ubuntu 22.04. Both jobs run CTest and
native window smoke checks before uploading ZIP artifacts containing the
standalone executable, documentation and third-party licenses.

Successful pushes to `main` publish both ZIPs under [GitHub Releases](https://github.com/circles-00/native_spotify/releases).
The first release uses the CMake project version; later releases increment the
latest release tag's minor version, unless CMake specifies a newer version.
Release notes list commits since the previous version tag. Versions are tracked
by Git tags; the workflow does not commit version bumps back to the repository.
Rerunning an already released commit does not create another release.

Pull requests only build, test and upload artifacts. Use **Actions → Desktop
builds and releases → Run workflow** on `main` to build and publish manually.
Artifacts are retained for 14 days; published release assets remain available.
Publishing uses the built-in `GITHUB_TOKEN` with `contents: write` in the release
job only. Repository policy must allow that permission; no personal token or
Spotify credentials are needed.

### Prebuilt Linux packages

The Linux ZIP is not an AppImage or a fully static bundle. It targets Ubuntu
22.04 x64 (glibc 2.35+) and compatible systems with these runtime dependencies:

```sh
sudo apt-get install ca-certificates libwayland-client0 libwayland-cursor0 libxkbcommon0 \
  libx11-6 libxext6 libxrandr2 libcairo2 libpango-1.0-0 libpangocairo-1.0-0 \
  libfontconfig1 libjpeg-turbo8 libpng16-16 libwebp7 libcurl4 libssl3 libglib2.0-0
```

Package names vary by distribution. A Wayland or X11 session is required (Wayland is preferred automatically when `WAYLAND_DISPLAY` is set; override with `NATIVE_SPOTIFY_BACKEND=wayland` or `NATIVE_SPOTIFY_BACKEND=x11`). Windows packages use the static MSVC
runtime and require Windows 10/11. Soloist is downloaded at runtime on both platforms.

## Windows

Install CMake and Visual Studio 2022 Build Tools with **Desktop development with
C++**, including the Windows SDK. Run from the repository root in a developer
PowerShell:

```powershell
cmake -S . -B build
cmake --build build --config Release

Push-Location build
ctest -C Release --output-on-failure -V
Pop-Location

.\build\Release\native_spotify.exe
```

Create a ZIP containing the executable, documentation and licenses:

```powershell
cmake --build build --config Release --target package
```

Set `NATIVE_CONTROLLER_SMOKE=1` for a window smoke check that opens, paints and
closes without network access or credentials. Unset it before normal use.

## Linux

On Debian/Ubuntu:

```sh
sudo apt-get install build-essential cmake pkg-config libwayland-dev libxkbcommon-dev \
  libx11-dev libxext-dev libxrandr-dev libcairo2-dev libpango1.0-dev libfontconfig1-dev \
  libjpeg-dev libpng-dev libcurl4-openssl-dev libssl-dev libglib2.0-dev

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
(cd build && ctest --output-on-failure -V)

./build/native_spotify
```

A Wayland or X11 session is required (`ENABLE_WAYLAND=ON` by default when Wayland client libraries and `wayland-scanner` are present; Wayland protocol XMLs are bundled in `vendor/wayland-protocols/` so Ubuntu 22.04 and newer distributions build identically). Credentials are stored as owner-only
(`0600`) files under `$XDG_CACHE_HOME/native-spotify/credentials`, so no keyring
is required. `libwebp-dev` is optional and enables WebP decoding when available.

Address/undefined behavior sanitizers:

```sh
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DENABLE_SANITIZERS=ON
cmake --build build-asan --parallel
(cd build-asan && ctest --output-on-failure -V)
```

### Cross-build Windows from Linux

Use Zig 0.14.1 and LLVM ar/ranlib:

```sh
cmake -S . -B build-windows -DCMAKE_TOOLCHAIN_FILE=cmake/zig-windows.cmake \
  -DZIG_EXECUTABLE=/absolute/path/to/zig -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build-windows --parallel
cmake --build build-windows --target package
```

Build the Windows bridge first (see [Spotify bridge](#spotify-bridge-optional)). Without MinGW, Zig can
compile its C code: point `CC_x86_64_pc_windows_gnu` and `CARGO_TARGET_X86_64_PC_WINDOWS_GNU_LINKER` at a
small wrapper that drops cc-rs's `--target=...` argument and runs `zig cc -target x86_64-windows-gnu`, set
`AR_x86_64_pc_windows_gnu=llvm-ar`, and put `llvm-dlltool` on `PATH` as `x86_64-w64-mingw32-dlltool`. The
Rust toolchain must be an official one with the `x86_64-pc-windows-gnu` standard library, not a
distribution build. Keep Zig and the toolchain outside `/tmp`, which is cleared on reboot.

Cross-compilation checks the build, not Windows runtime behavior or performance.

## Spotify bridge (optional)

Listening Activity and Spotify radio (stations, Daily Mixes, Spotify-owned playlists) are powered by a small Rust FFI static library in `rust/spotify_bridge/` (`librespot-core`, `librespot-protocol`, `tokio`, `reqwest` with `rustls-tls-webpki-roots`). Linux builds it automatically. The Windows and Android CMake builds detect and link the compiled static library when present (`HAVE_SPOTIFY_BRIDGE=1`). A Windows configure fails when the library is missing, unless you pass `-DENABLE_SPOTIFY_BRIDGE=OFF`. Without the bridge, Listening Activity and Messages are unavailable, and radio and mixes always use the built-in engine. The CMake option is `ENABLE_SPOTIFY_BRIDGE` (renamed from `ENABLE_FRIENDS_BRIDGE`); rebuild the library after pulling, since its file name changed to `libspotify_bridge.a`.

Build the bridge for your target before running CMake/Gradle:

```sh
# Linux (x64)
(cd rust/spotify_bridge && cargo build --release)

# Windows (x64, MSVC or GNU)
(cd rust/spotify_bridge && cargo build --release --target x86_64-pc-windows-gnu)

# Android (ARM64, using Android NDK 27 clang)
(cd rust/spotify_bridge && \
  CC_aarch64_linux_android=$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android26-clang \
  CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER=$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android26-clang \
  cargo build --release --target aarch64-linux-android)
```

Distribution builds of `rustc` (for example Arch's `rust` package) cannot use the official
`aarch64-linux-android` standard library, even at the same version: rustc rejects crates whose embedded
version label differs. Use `rustup target add aarch64-linux-android`, or install the official standalone
toolchain (`rustc`, `cargo`, `rust-std` for the host and for `aarch64-linux-android` from
static.rust-lang.org, each via its `install.sh --prefix=...`) and run that toolchain's `cargo` for the
Android build. Keep it outside `/tmp`, which is cleared on reboot.

The bridge uses a separate Spotify OAuth session (redirect URI `http://127.0.0.1:8898/login`) serialized in memory and persisted through the platform's credential store (`platform_secret_save`/`platform_secret_load`), never as plaintext on Windows or Android.

## Android

Use the separate [Android build and setup guide](../android/README.md).
It covers the SDK/NDK versions, Gradle commands, in-app Web Playback SDK audio, and Android unit tests. The root CMake build targets desktop only.

## Testing and previews

Run CTest **from a build directory**, not the repository root. Seven desktop
suites cover authentication primitives, parsers, playback requests, artwork,
engine process handling, layout, rendering and interaction. They run without
Spotify account consent or writing user credentials.

The [CI workflow](../.github/workflows/build.yml) builds and tests on Windows and
Linux and runs native window smoke checks. A successful build or test run is not
proof of authenticated playback, audible output or successful Soloist pairing.

For disconnected Linux measurements, install Python 3, Xvfb and ImageMagick:

```sh
python3 tests/measure_linux.py build/native_spotify /tmp/opencode/native-login.png
```

This measures startup, RSS and idle CPU without account data or artwork; it
excludes the X server and shared-library disk footprint. For a login hover video,
also install ffmpeg and libXtst:

```sh
python3 tests/preview_linux.py build/native_spotify /tmp/opencode/native-preview.mp4
```

Both helpers use `NATIVE_CONTROLLER_OFFLINE=1` to avoid restoring credentials.
Use `NATIVE_RENDER_OUTPUT` when running CTest to save Linux renderer fixtures to
an existing directory.

## Authentication notes

No Spotify Client ID is hardcoded in the build. On first launch, enter your own
32-character Client ID from the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard)
(see Spotify's [App Setup Guide](https://developer.spotify.com/documentation/web-api/concepts/apps))
in the login screen. It is saved once in `settings.json` and reused automatically
on future launches. Add `http://127.0.0.1:43821/callback` as the Redirect URI
in your Spotify app settings.

If an older session lacks a permission, reauthorize using the relevant in-app
prompt. Refreshing a token cannot add permissions, and reconnecting does not
remove Spotify account, Premium, quota or endpoint restrictions.
