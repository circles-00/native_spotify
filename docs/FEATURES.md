# Features

[Back to README](../README.md)

Native Spotify shares a single C17 core (`src/core/`) across **Windows**, **Linux**, and **Android**, giving every platform the same catalog, recommendations, playback state, and synced lyrics.

---

## Shared across Desktop and Android (C17 Core)

- **Search & direct links:** Search songs, artists, albums, and playlists with category filters, persistent search history, and direct Spotify URL/URI paste.
- **Library & playlists:** Browse Liked Songs, playlists, saved albums, followed artists, artist pages (with discography filters and liked-songs-by-artist), and albums. Sort and filter playlists, create or rename playlists you own, and add or remove tracks.
- **Home & discovery:**
  - **Made for you:** Spotify's official **Discover Weekly** and **Release Radar** playlists.
  - **Daily Mixes & Discover Mixes:** With Spotify radio (see below), your real Daily Mixes and top genre and mood mixes; otherwise generated locally from your recent listening.
  - **Recommended Songs & Suggested Playlists:** Refreshed individually or all at once in place from Home or Settings (without clearing existing shelves while loading).
- **Mixtape Builder:** Pick up to 10 seed songs from search or recent/recommended tracks, choose style presets (*Balanced*, *Familiar*, *Explorer*, *Deep Cuts*), tune Discovery, Artist variety, Popularity, and Era sliders, apply advanced filters, preview tracks live, pin mixtapes to Home, or save them as Spotify playlists.
- **Song Radio:** Generate song mixes using the shared C17 recommendation engine (`RecEngine`).
- **Radio & mix sources:** Song radio, Daily/Discover mixes, Mixtapes and recommended songs gather candidates from a pluggable provider (`src/core/rec_provider.h`), then share one ranker, so sliders, artist caps and same-song limits behave the same everywhere. **Settings → Radio & mixes** chooses *Automatic* (default), *Built-in* or *Spotify*:
  - *Built-in* stays on the public Web API only (no Spotify bridge `spclient` calls for recommendations, mixes, or playlists) and rebuilds Spotify's playlist co-occurrence signal on demand from public playlists, skipping incoherent (keyword-stuffed) playlists and matching artists by ID, never by song title.
  - *Spotify* (and *Automatic* when connected) routes Spotify-generated content through the optional bridge (`spclient`, same sign-in as Listening Activity): Spotify's own personalized radio stations, Daily Mixes, top mixes, Discover Weekly, Release Radar, and Spotify-owned playlists that the public Web API refuses, with automatic fallback when unavailable.
- **Playback, queue & synced lyrics:** Play/pause, skip, shuffle, repeat, seeking, volume, queue management, Spotify Connect device switching, and synced lyrics via [LRCLIB](https://lrclib.net/).
- **Song Credits:** Right-click any track on Desktop (or open the 3-dots track menu on Android) and choose **Show credits** to view performers, songwriters, producers, subroles, and source attribution in a popup modal (or bottom sheet on Android), with clickable artist links. Uses Spotify's `track-credits-view` service through the shared Spotify bridge connection (same sign-in as Listening Activity and Spotify radio), and prompts to sign in when not yet connected.
- **Listening Activity (Friend Activity):** See what your friends are playing in real time via Spotify's `listening-activity/v1` feed and Dealer push subscriptions (automatically subscribed when opened and unsubscribed when closed), backed by an optional Rust FFI bridge (`rust/spotify_bridge`, using `librespot-core`). Supports direct playback, opening albums, playlists, artists, and profiles, a separate opt-in Spotify sign-in stored in the OS credential store (shared with Spotify radio), and disconnecting with confirmation in **Settings → Spotify connection**. The session and its auth tokens are restored at startup, friends' names and avatars are cached on disk for 7 days, or until a signed avatar link expires (`friend_profiles.json` in the app data folder, removed on disconnect); Facebook-linked profile pictures load from Facebook's CDNs so only new or expired profiles are requested, and track and playlist details are looked up in parallel over pooled connections, so the first open does not wait on dozens of sequential requests.
- **OAuth PKCE sign-in:** Browser-based login with your own Spotify Client ID and no client secret. Windows and Android use the OS credential store; Linux uses mode `0600` owner-only files.

---

## Desktop (Windows & Linux)

- **Pure native UI:** Win32 / GDI on Windows and native Wayland (`wayland-client`, `xdg-shell`, `wl_shm`, `xkbcommon`, with automatic X11 fallback) + Cairo / Pango on Linux with embedded **Inter** fonts and event-driven rendering (no permanent animation loop at rest, ~20 MB RAM on Windows). Supports server-side decorations (Hyprland, Sway, KDE) with an automatic dark client-side titlebar fallback on compositors without SSD (such as GNOME), `cursor-shape-v1` (with `wayland-cursor` fallback), `xdg-activation-v1` for MPRIS raise, and `xdg-toplevel-icon-v1`. Set `NATIVE_SPOTIFY_BACKEND=wayland` or `NATIVE_SPOTIFY_BACKEND=x11` to force a specific Linux backend.
- **Flexible workspace:** Resizable side panels (Queue, Lyrics, and Listening Activity with hover play controls and skeleton loading), collapsible library with persisted layout, and a detachable mini player.
- **Local audio playback:** Plays locally via [Spotify Soloist](https://developer.spotify.com/documentation/soloist) (downloaded on demand, no official Spotify app needed open).
- **System integration & shortcuts:** Windows SMTC and Linux MPRIS media controls, plus keyboard navigation (`Ctrl+L` search, `Space` play/pause, `Tab`/`Shift+Tab` focus, `Escape` dismiss).
- **Display scaling & zoom:** The interface follows the display scale (per-monitor DPI on Windows; native `fractional-scale-v1` + `viewporter` or integer `wl_output` scale on Wayland; `Xft.dpi` and `GDK_SCALE` on X11) and does not grow with the window size. `Ctrl+=` / `Ctrl+-` / `Ctrl+0` (or `Ctrl` + mouse wheel) zoom from 50% to 300% in the same steps as Spotify's desktop app. Zoom in stops when the window would drop below a 720 × 520 logical viewport. The zoom is saved as `zoom_percent` in `settings.json`.

---

## Android

- **Self-contained in-app audio:** Hidden Android `WebView` hosting the Spotify Web Playback SDK inside a Foreground Service as **"Native Spotify Phone"** (no Termux, Debian, or Soloist setup required), with Android `MediaSession` lockscreen/notification controls, album art, and pop-free track switching.
- **Modern Spotify-style Compose UI:** Uses the exact dark violet palette from `src/ui/dark_palette.h` and bundled **Inter** fonts, 4-tab bottom navigation with a `+ Create` sheet, push-over profile sidebar (tap avatar to open, swipe left to close) with a horizontal **Listening Activity** carousel and friend detail bottom sheet, Spotify-style 3-dots track menus, skeleton loaders, and a Sleep Timer bottom sheet.
- **Fluid player gestures:** Swipe left/right on the MiniPlayer to preview and switch to the next or previous song (or restart when at the end of the queue), and pull down on Now Playing to dismiss. Includes an inline lyrics preview card under Now Playing and fullscreen live-synced lyrics.
- **Built-in Song Identification (Shazam):** Pure C17 audio fingerprinter (`src/core/shazam.c`) running in the foreground or background via a microphone Foreground Service, plus an **Identify song** Quick Settings tile in the Android notification bar. Vibrates and delivers a deep-linked push notification (when outside the app) or clickable in-app toast (when browsing), resolves matches directly to Spotify (Play now, Like, Add to playlist, Queue, Song radio, Share Spotify link), and stores history grouped by date with swipeable Undo delete.
