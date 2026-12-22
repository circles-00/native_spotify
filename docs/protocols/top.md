# Top artists and tracks

Your own profile can show **Top artists this month** and **Top tracks this month**.
Other people's profiles do not include these sections. Only your own top items are
read, using Spotify's last-four-weeks range, in Spotify's
rank order, up to 50 entries per list. Nothing is saved to disk.

Code: `src/core/api_catalog.c`, `src/core/profile_top.c`,
`src/ui/profile_top_scene.c`, `src/ui/profile_scene.c`,
`android/app/src/main/java/app/nativespotify/ProfileScreen.kt`.

## Requests and scope

The bridge checks that its session username matches the open account. It uses
the same session credentials as spclient and sends one `userTopContent` request
to `https://api-partner.spotify.com/pathfinder/v2/query`. Both lists use
`AFFINITY`, `SHORT_TERM`, offset 0 and limit 50. The persisted query comes from
the [Spotify Web Player profile module](https://open.spotifycdn.com/cdn/build/web-player/xpui-routes-profile.9f27006e.js).
The operation can change independently of app releases.

`rust/spotify_bridge/src/profile_top.rs` maps `data.me.profile.topArtists`
and `topTracks` into catalog entries. A valid empty page is authoritative.
If the bridge is unavailable or a page is missing, only the missing data is
requested through the Web API. This fallback needs `user-top-read`. Older
sign-ins may need to reconnect to grant it.

| Data | Request | Response |
| --- | --- | --- |
| Top artists | `GET https://api.spotify.com/v1/me/top/artists?time_range=short_term&limit=<n>&offset=0` | JSON `{"items":[...]}` |
| Top tracks | `GET https://api.spotify.com/v1/me/top/tracks?time_range=short_term&limit=<n>&offset=0` | JSON `{"items":[...]}` |

`time_range=short_term` is Spotify's last four weeks. `limit` is at most 50, and
the app requests 50 entries; `offset` is 0. The endpoint path and query parameters
are built in `src/core/api_catalog.c`. A response `429` is reported as rate
limited.

## Response mapping

The Web API response must be a JSON object with an `items` array. Each item is mapped to
an app catalog entry, and entries that do not match the expected type or have an
invalid 22-character Spotify ID are skipped. Missing `type` is allowed; a type
that is present must be `artist` or `track`. Local items (`is_local`) are skipped.

- Artist item: `id` is the artist ID, `name` is the title, `images` select the
  artwork, and `type` is `artist`.
- Track item: `id` is the track ID, `name` is the title, `artists[0]` supplies the
  displayed artist and primary artist ID, further `artists` entries supply guest
  artist IDs and names, and `album.id` and `album.name` supply the album. Track
  artwork comes from `album.images`, `duration_ms` supplies the duration,
  `explicit` marks explicit content, and `is_playable` and `restrictions` affect
  playability.
- Track `liked` is read from the item when present, but the profile and top pages
  resolve hearts against your liked songs, including pending like changes, so
  they do not flicker.

The lists keep Spotify's returned order and are capped at 50 entries.

## Sign-in and usage

- On desktop, your profile shows the first six top artists and top tracks with an
  **Only visible to you** note. **Show all** opens a full page with up to 50
  artists as cards or tracks as numbered rows with like buttons.
- On Android, your profile shows horizontal Top artists this month and
  Top tracks this month shelves. **See all** opens the full list.
- Selecting an artist opens the artist page. Selecting a track plays it. Hearts on
  top tracks follow your liked songs, including pending like changes, without
  flicker.

## Cache and failures

The lists are cached in memory for five minutes. Opening a profile starts
the request. Drawing and scrolling never trigger retries. A failed refresh
keeps the last good data. With no data the profile shows one notice. A Web API
denial backs off for five minutes, a rate limit for at least ten seconds,
and other failures for two seconds. Sign-out clears both lists.
