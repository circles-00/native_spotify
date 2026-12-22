<p align="center">
  <img src="assets/native_spotify.png" alt="Native Spotify logo" width="84" height="84">
</p>

<h1 align="center">Native Spotify</h1>

<p align="center">
  <strong>Spotify, native and lightweight.</strong><br>
  A shared C17 core with thin native clients for Windows, Linux, and Android.
</p>

<p align="center">
  <a href="#install"><strong>Install</strong></a> ·
  <a href="#start-listening">Start listening</a> ·
  <a href="docs/FEATURES.md">Features</a> ·
  <a href="docs/BUILDING.md">Build</a> ·
  <a href="android/README.md">Android</a>
</p>

<p align="center">
  <a href="https://github.com/circles-00/native_spotify/actions/workflows/build.yml"><img src="https://github.com/circles-00/native_spotify/actions/workflows/build.yml/badge.svg" alt="Builds and releases"></a>
  <a href="https://github.com/circles-00/native_spotify/releases/latest"><img src="https://img.shields.io/github/v/release/circles-00/native_spotify?label=release&color=7c5cff" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/status-beta-7c5cff" alt="Status: Beta">
  <img src="https://img.shields.io/badge/platforms-Windows%20%7C%20Linux%20%7C%20Android-2b2b36" alt="Platforms">
  <img src="https://img.shields.io/badge/core-C17-4c6ef5" alt="C17 core">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-34d399" alt="MIT license"></a>
</p>

Native Spotify uses around **20 MB of RAM on Windows** and runs on desktop **without Electron, WebView, GTK, or Qt**. It is in **public beta (`0.x`)**.

**Playback requires Spotify Premium.** Free accounts can browse and search, but cannot control or stream playback.

![Native Spotify desktop client showing Home, library, recently played and active playback](docs/screenshots/desktop-windows.png)

<details>
<summary><strong>More desktop screenshots</strong></summary>

| Playlist & queue | Artist view |
| --- | --- |
| ![Playlist view with queue sidebar](docs/screenshots/desktop-album.png) | ![Guns N' Roses artist page with popular tracks and queue](docs/screenshots/desktop-artist.png) |

| Mixtape Builder | Fullscreen synced lyrics |
| --- | --- |
| ![Desktop Mixtape Builder](docs/screenshots/desktop-mixtape.png) | ![Fullscreen synced lyrics](docs/screenshots/desktop-lyrics.png) |

</details>

<details>
<summary><strong>Android screenshots</strong></summary>

| Home | Now Playing | Identify Song (Shazam) | Mixtape Builder | Sidebar |
| :---: | :---: | :---: | :---: | :---: |
| <img src="docs/screenshots/android-home.png" alt="Android Home" width="180" /> | <img src="docs/screenshots/android-player.png" alt="Android Now Playing" width="180" /> | <img src="docs/screenshots/android-identify.png" alt="Android Identify Song" width="180" /> | <img src="docs/screenshots/android-mixtape.png" alt="Android Mixtape Builder" width="180" /> | <img src="docs/screenshots/android-sidebar.png" alt="Android Sidebar" width="180" /> |

</details>

## Features

| Feature | What you get |
| --- | --- |
| **Native desktop** | Win32/GDI on Windows, Wayland (X11 fallback) + Cairo/Pango on Linux. Media keys, HiDPI scaling, zoom, detachable mini player. Layered memory and persistent disk caching keeps artwork fast and stable across pages and restarts. |
| **Android** | Jetpack Compose with in-app audio, MediaSession controls, Now Playing and Sleep Timer. Full-screen lyrics keep the display awake. |
| **Discovery & Mixtapes** | Discover Weekly, Release Radar, Daily Mixes, Song Radio and a **Mixtape Builder** with presets and playlist export. |
| **Lyrics & Credits** | Live-synced lyrics via [LRCLIB](https://lrclib.net/) and **Song Credits**. |
| **Library** | Search, playlist editing and Spotify Connect device switching. Android remembers your scroll position when you go back. |
| **Queue** | Windows, Linux and Android use the same unlisted playlist for upcoming songs when the Spotify bridge is available. Playing a list or starting search radio updates that playlist in the background. Queue refreshes when the playing track or device changes and retries failed writes. Without the bridge, the queue stays local. Jams use Spotify’s Jam queue. |
| **Profiles** | Browse public playlists on your profile and others. Your own profile shows **Top artists this month** and **Top tracks this month**, only visible to you, with **Show all** on desktop and **See all** on Android. Playing a monthly top track queues the remaining playable tracks in rank order. The bridge uses album art for playlists without a cover, combining four distinct albums when available. With the optional Spotify bridge, profiles also show follower and following counts and previews with the same **Show all** or **See all** entry points into the full people lists. |
| **Listening Activity** | Live Friend Activity with one-click playback. |
| **Jam** *(experimental)* | Host a Jam, invite by link or QR code, and see who queued each song. |
| **Messages** *(experimental)* | Spotify conversations, shares and song previews. |
| **Identify Song** | Built-in Shazam-style recognition on Android, with a Quick Settings tile and history. |

Jam, Messages, Listening Activity and Song Credits need the optional Spotify bridge. See [docs/FEATURES.md](docs/FEATURES.md) for the full list.

## Install

On Linux (x64), run:

```sh
curl -fsSL https://raw.githubusercontent.com/circles-00/native_spotify/main/install.sh | sh
```

Add `-s -- --beta` for the newest beta, or `-s -- --uninstall` to remove it.

For Windows and Android, download from [GitHub Releases](https://github.com/circles-00/native_spotify/releases/latest):

- **Windows 10/11 (x64):** the `*-windows-x64-setup.exe` installer or the portable `.zip`. Builds are not code-signed yet, so SmartScreen may ask you to confirm (**More info**, then **Run anyway**).
- **Android 8+ (ARM64):** the `*-android-arm64.apk`.

Betas are published for every change on `main` as GitHub prereleases. See [docs/RELEASING.md](docs/RELEASING.md).

## Start listening

1. In the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard), create an app (needs Premium) with **Web API** and the redirect URI `http://127.0.0.1:43821/callback`.
2. Paste the **Client ID** into Native Spotify and choose **Continue with Spotify**. Monthly artists and tracks use the optional Spotify bridge first. If the Web API fallback reports a permission error, reconnect once to grant access to your top items.
3. **Desktop:** choose **Play on this computer** to set up [Spotify Soloist](https://developer.spotify.com/documentation/soloist), then pair **Native Spotify** from an official Spotify app on the same network.
4. **Android:** tap any song to play on **Native Spotify Phone** (needs Android System WebView with Widevine DRM).

## Guides and help

| You want to… | Read |
| --- | --- |
| See every feature on desktop and Android | [Features](docs/FEATURES.md) |
| Build from source or install Linux libraries | [Building](docs/BUILDING.md) · [Android](android/README.md) |
| Know what is stored, sent and rate-limited | [Privacy and network access](docs/PRIVACY.md) |
| Publish service announcements | [Announcements](docs/ANNOUNCEMENTS.md) |
| Make a release | [Releasing](docs/RELEASING.md) |

## License

Native Spotify is an independent project and is not affiliated with Spotify. Spotify is a trademark of Spotify AB.

Licensed under the [MIT License](LICENSE). Bundled [Inter](assets/Inter-LICENSE.txt) (OFL 1.1), [yyjson](vendor/yyjson/LICENSE) (MIT) and the optional [librespot](https://github.com/librespot-org/librespot) (MIT) bridge dependencies keep their own licenses; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
