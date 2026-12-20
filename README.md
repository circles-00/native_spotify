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

Native Spotify uses around **20 MB of RAM on Windows** and runs on desktop **without Electron, WebView, GTK, or Qt**. Currently in **public beta (`0.x`)** with **Windows, Linux, and Android** supported. Messages is experimental on desktop and Android.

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

## Highlights

| Area | What you get |
| --- | --- |
| **Native desktop** | Win32/GDI on Windows and native Wayland (with X11 fallback) + Cairo/Pango on Linux with embedded Inter fonts, event-driven rendering, resizable panels, detachable mini player, SMTC / MPRIS media keys, fractional HiDPI scaling, and saved `Ctrl+=` / `Ctrl+-` / `Ctrl+0` zoom. |
| **Android** | Jetpack Compose + shared C17 core with self-contained in-app audio (`Native Spotify Phone`), MediaSession controls, swipeable MiniPlayer, pull-down Now Playing, and Sleep Timer. |
| **Discovery & Mixtapes** | Home sections with more than five items offer **See all** to open a card grid. Use the layout icons to switch between cards and rows. **Discover Weekly**, **Release Radar**, Daily & Discover Mixes, Song Radio, and a full **Mixtape Builder** with presets, sliders, live preview, Home pinning, and playlist export. |
| **Built-in Shazam** | Pure C17 audio fingerprinter on Android with background recognition, notification-bar Quick Settings tile, vibration & push notifications, direct Spotify actions, and date-grouped history. |
| **Messages (experimental)** | On Android, open the account drawer for recent conversations and the inbox. Uses the optional Spotify connection and private Speechless service for text, playable song previews, a Shares tab and groups. Pick recipients from recent chats and friends with profile photos. On desktop, the chat button beside Listening Activity opens a side panel with the inbox, conversations, a Shares tab and New message. **Share** on a song (and, on desktop, albums, playlists and artists) sends it to a conversation or friend. Availability depends on your session. |
| **Listening Activity** | Live Friend Activity on Windows, Linux, and Android via Spotify's listening-activity feed & real-time Dealer updates (powered by `librespot-core`), with one-click playback, links to albums/artists/playlists, and a Spotify-style mobile drawer carousel. |
| **Lyrics, Credits & Library** | Live-synced lyrics via [LRCLIB](https://lrclib.net/), **Song Credits** (performers, writers, producers, and source via the Spotify bridge), full search with history & URL paste, playlist editing, queue management, and Spotify Connect device switching. |

See [docs/FEATURES.md](docs/FEATURES.md) for the complete breakdown across Desktop and Android.

## Install

### Linux (x64)

```sh
curl -fsSL https://raw.githubusercontent.com/circles-00/native_spotify/main/install.sh | sh
```

Installs the latest release binary into `~/.local/share/native-spotify`, links `native-spotify` into `~/.local/bin`, and creates a desktop launcher entry. To uninstall: `curl -fsSL https://raw.githubusercontent.com/circles-00/native_spotify/main/install.sh | sh -s -- --uninstall`.

### Windows (x64) & Android (ARM64)

Download the latest binaries directly from [GitHub Releases](https://github.com/circles-00/native_spotify/releases/latest):

- **Windows:** `native-spotify-*-windows-x64.zip`. Extract and run `native_spotify.exe` (fonts and icons are embedded).
- **Android (8+):** `native-spotify-*-android-arm64.apk`. Install the APK directly on your phone.
- **Linux (manual):** `native-spotify-*-linux-x64.zip`. See [docs/BUILDING.md](docs/BUILDING.md#prebuilt-linux-packages) for required system libraries.

## Start listening

1. Create a free app in the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard) and add `http://127.0.0.1:43821/callback` as a Redirect URI.
2. Open Native Spotify, paste your 32-character **Spotify Client ID** (saved locally, never hardcoded), and choose **Continue with Spotify**.
3. **On Desktop:** Choose **Play on this computer** to set up [Spotify Soloist](https://developer.spotify.com/documentation/soloist) once, then pair **Native Spotify** from an official Spotify app on the same network.
4. **On Android:** Tap any song to play directly on **Native Spotify Phone** (requires Spotify Premium and Android System WebView Widevine DRM), or switch devices from the player bar.

## Platforms

| Platform | Status | Frontend & Audio |
| --- | --- | --- |
| Windows 10/11 | Beta (primary platform) | Win32 / GDI + Spotify Soloist |
| Linux (x64) | Beta (Wayland & X11) | Wayland / X11 + Cairo / Pango + Spotify Soloist |
| Android 8+ (ARM64) | Beta (on par with desktop) | Jetpack Compose + C17 core + hidden WebView audio |
| macOS | Not implemented | N/A |

## Privacy & scope

Independent hobby project, not affiliated with Spotify. No offline downloads. On Linux, Native Spotify connects natively to Wayland when `WAYLAND_DISPLAY` is set (with fractional scaling, cursor shapes, clipboard, detachable mini player, and built-in dark client-side titlebar fallback when server-side decorations are absent) and falls back to X11 automatically; set `NATIVE_SPOTIFY_BACKEND=wayland` or `NATIVE_SPOTIFY_BACKEND=x11` to force a backend. Under X11/XWayland, set `Xft.dpi` (or use `Ctrl+=` zoom) so the interface matches the monitor scale.

OAuth PKCE tokens (including the separate opt-in Listening Activity session) use Windows Credential Manager and Android Keystore (no plaintext fallback); Linux stores them as mode `0600` files under `$XDG_CACHE_HOME/native-spotify/credentials`. When Listening Activity is connected, the app restores that session at startup, and it caches friends' display names and avatar URLs in `friend_profiles.json` in the app data folder (entries expire after 7 days, or sooner when a signed picture link expires; the file is deleted on disconnect). Artwork loads only from Spotify's image CDNs, except friends' Facebook-linked profile pictures, which load from Facebook's CDNs (`fbcdn.net`, `fbsbx.com`). Lyrics lookup sends track metadata to LRCLIB, and Android's Identify Song sends audio fingerprint hashes (never raw audio or Spotify credentials) to Shazam discovery.

### Service announcements

Signed-in clients fetch a public JSON file from `raw.githubusercontent.com` when active and every 30 minutes thereafter. The HTTP user agent includes the app version. The app matches banners locally without sending Spotify credentials and caches the feed and dismissals in the app data directory. See [how to publish, target and clear announcements](docs/ANNOUNCEMENTS.md).

### Experimental song recognition on Android

**Identify Song** can check for a match after 1.15 seconds of audio. It makes up to three requests per listen, honors server retry delays, and stops on a rate limit. The last check can use the full 13.2 seconds of audio.

It uses an undocumented Shazam endpoint. This unofficial integration has no affiliation with Apple or Shazam. Requests may be rate-limited or blocked, and recognition may stop working without notice.

If a match lacks a Spotify track link and you're signed in, the app may automatically search Spotify using the song title and artist. The project's MIT license covers its code and grants no rights to use third-party services. See the [Apple Media Services terms](https://www.apple.com/legal/internet-services/itunes/ww/) and [Spotify Developer Policy](https://developer.spotify.com/policy).

## Development & License

Portable C17 core in `src/core/`, shared desktop UI in `src/ui/`, OS adapters in `src/platform/`, optional Rust Spotify bridge (Listening Activity, Spotify radio, Song Credits) in `rust/spotify_bridge/`, and Android in `android/`. See [docs/BUILDING.md](docs/BUILDING.md) and [android/README.md](android/README.md).

Licensed under the [MIT License](LICENSE). Bundled [Inter](assets/Inter-LICENSE.txt) (OFL 1.1), [yyjson](vendor/yyjson/LICENSE) (MIT), and the optional [librespot](https://github.com/librespot-org/librespot) (MIT) Rust bridge dependencies retain their respective licenses; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
