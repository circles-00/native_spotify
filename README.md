# Native Spotify

[![Builds and releases](https://github.com/circles-00/native_spotify/actions/workflows/build.yml/badge.svg)](https://github.com/circles-00/native_spotify/actions/workflows/build.yml)
[![Latest release](https://img.shields.io/github/v/release/circles-00/native_spotify?label=release&color=7c5cff)](https://github.com/circles-00/native_spotify/releases/latest)
![Platforms](https://img.shields.io/badge/platforms-Windows%20%7C%20Linux%20%7C%20Android-2b2b36)
![Core](https://img.shields.io/badge/core-C17-4c6ef5)
[![License: MIT](https://img.shields.io/badge/license-MIT-34d399)](LICENSE)

A fast, lightweight Spotify client built around a shared C17 core with thin native
frontends for **Windows**, **Linux**, and **Android**.

I built this because I was fed up with the official Spotify client's RAM usage
and wanted something lighter. The desktop client uses around **20 MB of RAM in my
Windows setup** (no Electron, WebView, GTK, or Qt; usage varies with platform and
workload, and Soloist runs separately).

**Desktop (Windows & Linux) and Android are both working and at feature parity.**

[Get started](#get-started) · [Features](#features) · [Build](docs/BUILDING.md) · [Android](android/README.md) · [Screenshots](docs/screenshots/README.md)

![Native Spotify desktop client showing Home, library, recently played and active playback](docs/screenshots/desktop-windows.png)

*Desktop client showing Home, library sidebar, recently played tracks and live playback bar.*

<details>
<summary>More desktop screenshots</summary>

| Playlist & queue | Artist view |
| --- | --- |
| ![Playlist view with queue sidebar](docs/screenshots/desktop-album.png) | ![Guns N' Roses artist page with popular tracks and queue](docs/screenshots/desktop-artist.png) |

| Mixtape Builder | Fullscreen synced lyrics |
| --- | --- |
| ![Desktop Mixtape Builder](docs/screenshots/desktop-mixtape.png) | ![Fullscreen synced lyrics](docs/screenshots/desktop-lyrics.png) |

</details>

<details>
<summary>Android screenshots</summary>

| Home | Now Playing | Identify Song (Shazam) | Mixtape Builder | Sidebar |
| :---: | :---: | :---: | :---: | :---: |
| <img src="docs/screenshots/android-home.png" alt="Android Home" width="180" /> | <img src="docs/screenshots/android-player.png" alt="Android Now Playing" width="180" /> | <img src="docs/screenshots/android-identify.png" alt="Android Identify Song" width="180" /> | <img src="docs/screenshots/android-mixtape.png" alt="Android Mixtape Builder" width="180" /> | <img src="docs/screenshots/android-sidebar.png" alt="Android Sidebar" width="180" /> |

</details>

## Platforms

| Platform | Status | Frontend & Audio |
| --- | --- | --- |
| Windows 10/11 | Usable; primary platform | Win32 / GDI + Spotify Soloist |
| Linux | Usable; X11 or XWayland required | Xlib / Cairo / Pango + Spotify Soloist |
| Android 8+ (ARM64) | Usable; on par with desktop | Jetpack Compose + shared C17 core + hidden WebView audio |
| macOS | Not implemented | — |

## Features

### Shared across Desktop and Android (C17 Core)

- **Search & links:** Search songs, artists, albums, and playlists with category
  filters, persistent search history, and direct Spotify URL/URI paste.
- **Library & playlists:** Browse Liked Songs, playlists, saved albums, followed
  artists, artist pages (with discography filters and liked-songs-by-artist), and
  albums. Sort and filter playlists, create or rename playlists you own, and add or
  remove tracks.
- **Home & discovery:** Daily Mixes, Discover Mixes, Recommended Songs, Suggested
  Playlists, and Recently Played, with individual or full in-place refresh from
  Home or Settings.
- **Mixtape Builder:** Pick seed songs from search or recent/recommended tracks,
  choose presets or tune discovery, artist variety, popularity, and era sliders,
  apply advanced filters, preview tracks, pin mixtapes to Home, or save them as
  Spotify playlists.
- **Song Radio:** Generate song mixes using the shared C17 recommendation engine.
- **Playback, queue & lyrics:** Play/pause, skip, shuffle, repeat, seeking, volume,
  queue management, Spotify Connect device switching, and synced lyrics via
  [LRCLIB](https://lrclib.net/).
- **Browser OAuth PKCE sign-in:** No client secret or hardcoded Client ID.
  Windows and Android store credentials in the OS credential store; Linux uses
  mode `0600` owner-only files.

### Desktop (Windows & Linux)

- **Pure native UI:** Win32/GDI on Windows and Xlib/Cairo/Pango on Linux with
  bundled Inter fonts and event-driven rendering (no permanent animation loop at
  rest).
- **Flexible workspace:** Resizable side panels, collapsible library with saved
  layout, and a detachable mini player.
- **Local playback:** Plays locally through
  [Spotify Soloist](https://developer.spotify.com/documentation/soloist) without
  needing the official Spotify app open.
- **System integration:** Windows SMTC and Linux MPRIS media controls, plus full
  keyboard navigation (`Ctrl+L` search, `Space` play/pause, `Tab`/`Shift+Tab`
  focus, `Escape` dismiss).

### Android

- **Self-contained in-app audio:** Runs a hidden Android `WebView` hosting the
  Spotify Web Playback SDK inside a Foreground Service as **"Native Spotify Phone"**
  (no Termux, Debian, or Soloist setup required), with Android `MediaSession`
  lockscreen/notification controls, album art, and pop-free track switching.
- **Modern Spotify-style Compose UI:** Shares the exact dark violet palette from
  `src/ui/dark_palette.h`, 4-tab bottom navigation with a `+ Create` sheet,
  push-over profile sidebar (tap avatar to open, swipe left to close), Spotify-style
  3-dots track menus, skeleton loaders, and a Sleep Timer bottom sheet.
- **Fluid player gestures:** Swipe left/right on the MiniPlayer to preview and
  switch to the next or previous song (or restart when at the end of the queue),
  and pull down on Now Playing to dismiss. Includes an inline lyrics preview card
  under Now Playing and a fullscreen live-synced lyrics view.
- **Built-in Song Identification (Shazam):** Pure C17 audio fingerprinter
  (`src/core/shazam.c`) that works in the foreground or background via a microphone
  Foreground Service, plus an Android **Identify song** Quick Settings tile in the
  notification shade. Vibrates and delivers a deep-linked push notification (when
  outside the app) or clickable in-app toast (when browsing), resolves matches
  directly to Spotify (Play now, Like, Add to playlist, Queue, Song radio, Share
  Spotify link), and keeps a date-grouped library with swipeable Undo delete.

## Get started

### Desktop (Windows & Linux)

Download the Windows or Linux x64 ZIP from
[Releases](https://github.com/circles-00/native_spotify/releases/latest), or
[build from source](docs/BUILDING.md). Extract and run the executable—fonts and
icons are embedded directly in the binary, so no `assets/` directory is needed.
Linux packages require [system libraries](docs/BUILDING.md#prebuilt-linux-packages).

1. Create a free app in the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard)
   (see Spotify's [App Setup Guide](https://developer.spotify.com/documentation/web-api/concepts/apps))
   and add `http://127.0.0.1:43821/callback` as a Redirect URI.
2. Open the app, paste your 32-character **Spotify Client ID** on the login screen
   (saved once and persisted across launches), and choose **Continue with Spotify**.
   Approve access in your browser.
3. Pick a track. For local audio, **Play on this computer** guides you through
   creating and pasting your own Soloist key. **Spotify Premium is required.**
4. Pair once from an official Spotify app on the same network: select
   **Native Spotify** in its device list. After pairing, the client manages the player.

### Android

Download the Android ARM64 APK from
[Releases](https://github.com/circles-00/native_spotify/releases/latest), or
build it from `android/` (`gradle :app:assembleRelease`) and install
`android/app/build/outputs/apk/release/app-release.apk` (see the
[Android guide](android/README.md)).

1. Use the same Spotify Developer app with `http://127.0.0.1:43821/callback` as a
   Redirect URI.
2. Paste your 32-character **Spotify Client ID** on the login screen and sign in.
3. Tap any song to play directly on **"Native Spotify Phone"** (**Spotify Premium**
   and Widevine DRM in Android System WebView are required), or switch between
   Spotify Connect devices from the player bar.
4. *(Optional)* Pull down your Android Quick Settings shade, tap edit, and add the
   **Identify song** tile for one-tap background song recognition from anywhere.

No Spotify Client ID is hardcoded in the repository or release binaries; each
listener supplies their own Client ID once on first launch. Soloist is downloaded
from Spotify at runtime on desktop, not bundled or redistributed.

## Scope and privacy

This is an independent project, not an official Spotify client or a complete
replacement. No offline downloads, live Friend Activity, full accessibility,
direct Wayland support, or exact parity with Spotify's private recommendations.
Spotify API permissions, account restrictions, and device capabilities still apply.

Sign-in uses OAuth PKCE in your browser. Refresh tokens and Soloist keys use
Credential Manager on Windows and Keystore-backed storage on Android. On Linux
they are stored as plain text files (mode `0600`) in
`$XDG_CACHE_HOME/native-spotify/credentials`, so no keyring is required. Lyrics
lookup sends track metadata to LRCLIB, and Android's Identify Song sends audio
fingerprint hashes (never raw audio or Spotify credentials) to Shazam discovery.
On desktop, Soloist receives its key as a process argument; Linux users should
consider `/proc` visibility.

Spotify's [Developer Policy](https://developer.spotify.com/policy) also applies.

## Development

The portable C17 core lives in `src/core/`, shared desktop presentation in `src/ui/`,
OS adapters in `src/platform/`, and the Android frontend in `android/`.

See [building and testing](docs/BUILDING.md), [Android development](android/README.md)
and the [visual references](design/REFERENCES.md). Follow `.clang-format` and keep
OS/UI dependencies out of the shared core.

## Project status

This is a hobby project, maintained for my own needs. Updates, fixes and support
are not guaranteed. It comes with no warranty or security guarantees; use it at
your own risk.

## License

[MIT](LICENSE). Bundled dependencies and embedded fonts retain their respective
licenses: [Inter](assets/Inter-LICENSE.txt) (SIL Open Font License 1.1) and
[yyjson](vendor/yyjson/LICENSE) (MIT); both license texts are included in
`licenses/` in release packages. Spotify artwork, trademarks and other
third-party content are not covered by this license.
