# Native Spotify for Android

This is an ARM64 Android app with a Jetpack Compose UI, the shared C17 core (`src/core`), and an in-app hidden `WebView` running the Spotify Web Playback SDK inside a Foreground Service for local audio playback. No Termux, Debian, or Soloist setup is required.

## Build

Use JDK 17, Gradle 8.13, Android SDK 35, NDK 27.1.12297006, and CMake 3.22.1. Open `android/` in Android Studio or run `gradle :app:assembleDebug` from that directory. The APK is `app/build/outputs/apk/debug/app-debug.apk`.

To include **Jam**, **Messages**, **Listening Activity** and **Spotify radio**, first build `rust/spotify_bridge` for `aarch64-linux-android` (see [docs/BUILDING.md](../docs/BUILDING.md#spotify-bridge-optional)); `android/app/src/main/cpp/CMakeLists.txt` automatically links `rust/spotify_bridge/target/aarch64-linux-android/release/libspotify_bridge.a` when present.

Judge smoothness and animations with `gradle :app:assembleRelease` instead (`app/build/outputs/apk/release/app-release.apk`). Compose runs much slower in debug builds. The release build is shrunk with R8 and signed with your local debug key, so it installs over a debug install and keeps its data. It is still a local test build, not one for distribution. CI signs published APKs with the project release key instead (see [docs/RELEASING.md](../docs/RELEASING.md#android-signing-key)); to sign locally with a key, set `NATIVE_ANDROID_KEYSTORE`, `NATIVE_ANDROID_KEYSTORE_PASSWORD`, `NATIVE_ANDROID_KEY_ALIAS` and `NATIVE_ANDROID_KEY_PASSWORD`. Pass `-PreleaseVersion=1.2.3` or `-PreleaseVersion=1.2.3-beta.4` to override the version from `VERSION`.

## First run on the phone

1. Create a free app in the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard) and add `http://127.0.0.1:43821/callback` as a Redirect URI.
2. Open Native Spotify on your phone, paste your 32-character **Spotify Client ID** on the login screen (saved once and persisted), and tap **Continue with Spotify**. Approve access in your browser.
3. After sign-in, the app starts `PlaybackService`, which hosts a hidden `WebView` running the Spotify Web Playback SDK as the Spotify Connect device **"Native Spotify Phone"** (requires Spotify Premium and Widevine DRM support in Android System WebView).
4. Pick any song to play on the phone, or open the device picker from Now Playing / the mini-player to transfer playback between **"This phone"** and other Spotify Connect devices. **Quit** in the media notification or **Settings → Stop playback engine** stops the background player.

If you previously signed in on an older build before the `streaming` OAuth scope was added, log out and sign in once more so Spotify grants in-app playback access.

## How it is built

The app uses the same C core as the desktop app (`src/core`), compiled with the NDK. Compose draws the screens and sends commands. Sign-in and session, Home, Library, Search, search history, albums, playlists, Liked Songs, artist pages, discography filters, song radio, likes, saving albums, list sorting and filtering, profile, lyrics, and Listening Activity (via the optional `rust/spotify_bridge` static library) all run in the core. The Android platform adapter (`src/platform/android_system.c`, with `posix_common.c` shared with Linux) supplies HTTPS through OkHttp, Keystore-backed secrets, SHA-256, and opening the browser. The JNI bridge (`app/src/main/cpp/bridge.c`) exposes typed commands and bounded JSON snapshots, never core structs.

Local playback runs in `PlaybackService` via `WebPlaybackTransport` (`assets/web_player.html`). The hidden WebView requests fresh OAuth access tokens from the C core on demand through `NativeCore.accessToken()` (never persisted in WebView storage or logged), grants `RESOURCE_PROTECTED_MEDIA_ID` for Widevine EME, holds a partial wake lock and audio focus while playing, and reports playback state back to the core and Android `MediaSession`.

## Scope and verification

Run `gradle :app:testDebugUnitTest` from `android/` for snapshot parsing, navigation, Home rules, sleep timer, and Web Playback SDK state normalization. Core behavior is covered by the desktop CTest suite.

Successful APK assembly does not prove live playback. In-app WebView playback depends on Widevine EME support in Android System WebView, Spotify Premium, and Spotify's Web Playback SDK behavior, and must be verified on a physical Android device.
