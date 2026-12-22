# Privacy, network access and limits

Native Spotify is an independent hobby project, not affiliated with Spotify. It has no offline downloads.

## Credentials

OAuth PKCE tokens (including the separate opt-in Listening Activity session) use Windows Credential Manager and Android Keystore (no plaintext fallback). Linux stores them as mode `0600` files under `$XDG_CACHE_HOME/native-spotify/credentials`.

## Stored files

All of these live in the app data folder.

- `friend_profiles.json`: when Listening Activity is connected, the app restores that session at startup and caches friends' display names and avatar URLs here. Entries expire after 7 days, or sooner when a signed picture link expires. The file is deleted on disconnect.
- `liked_songs.json`: the account's Liked Songs as track IDs and ISRCs, used to show which songs are liked. The first sync reads every Liked Songs page. Later syncs (at most every 15 minutes, started by app activity) read only the newest page unless the counts disagree, and a full re-scan runs weekly.
- `startup_cache.json` and `playlist_tracks/`: the sidebar playlist list and Home, and the songs of up to 32 recently opened playlists. They are shown without asking Spotify for one hour after it last confirmed them, replaced at once by playlist edits or **Refresh**, and cleared on sign-out.
- `shazam-history.json`: on Android, the last fetched copy of the **Shazam History** playlist so the Identify history opens immediately. The playlist is the source of truth and opening Identify refreshes the cache.
- `artwork-v1/`: on desktop, up to 512 encoded cover and profile images, each at most 256 KiB. Files contain image bytes and a SHA-256 image URL identifier, not the URL itself. This bounded cache persists across restarts and sign-outs, like Android's image cache, and entries are replaced as new artwork needs their slots.
- The service announcement feed and dismissed banners (see below).

## Network access

- While the Spotify bridge is signed in, playlists (including your profile's public playlists) are listed and read through Spotify's `spclient` service instead of the Web API. Profile follower and following counts and people lists also use `spclient` and stay hidden without the bridge connection.
- Your private monthly artists and tracks use the matching Spotify bridge account and Spotify's Pathfinder service (`api-partner.spotify.com`). The public Web API (`/v1/me/top/artists` and `/v1/me/top/tracks`) is a fallback and requires `user-top-read`. Results are cached in memory and cleared on sign-out.
- Artwork loads only from Spotify's image CDNs (including `mosaic.scdn.co` for playlist covers built from album art), except friends' Facebook-linked profile pictures, which load from Facebook's CDNs (`fbcdn.net`, `fbsbx.com`).
- Lyrics lookup sends track metadata to [LRCLIB](https://lrclib.net/).
- Android's Identify Song sends audio fingerprint hashes (never raw audio or Spotify credentials) to Shazam discovery. When signed in, it also reads and updates the private **Shazam History** playlist through the Spotify Web API and searches Spotify when a match lacks a track link.
- Jam uses Spotify's private social-connect and URL dispenser services for session controls and invite links. Messages uses the private Speechless service.

### Service announcements

Signed-in clients fetch a public JSON file from `raw.githubusercontent.com` when active and every 30 minutes thereafter. The HTTP user agent includes the app version. The app matches banners locally without sending Spotify credentials and caches the feed and dismissals in the app data directory. See [how to publish, target and clear announcements](ANNOUNCEMENTS.md).

## Spotify requests and limits

With a connected bridge, Spotify Connect events update playback and the queue. The app reuses known Jam track details and fetches missing ones from Spotify. Remote playback keeps a one-minute safety check while the connection is healthy. The local player still reports changes immediately.

Spotify can limit a burst of requests or exhaust a quota. The app shows which response it received and shares the wait time across workers in the running app. A quota response pauses the affected endpoint. A burst limit pauses Web API calls for that client. [Spotify's Personal tier](https://developer.spotify.com/personal/documentation/web-api/concepts/rate-limits-personal) shares quota across apps on the same developer account.

## Song recognition on Android (experimental)

**Identify Song** can check for a match after 1.15 seconds of audio. It can retry as early as 4.15 and 7.15 seconds, with up to four requests per listen. It waits at least three seconds after each miss, honors longer server delays, and stops on a rate limit. The last check can use the full 13.2 seconds of audio.

It uses an undocumented Shazam endpoint. This unofficial integration has no affiliation with Apple or Shazam. Requests may be rate-limited or blocked, and recognition may stop working without notice.

If a match lacks a Spotify track link and you're signed in, the app may automatically search Spotify using the song title and artist. The project's MIT license covers its code and grants no rights to use third-party services. See the [Apple Media Services terms](https://www.apple.com/legal/internet-services/itunes/ww/) and [Spotify Developer Policy](https://developer.spotify.com/policy).
