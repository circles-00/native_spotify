# Playlists

Lists the user's playlists and reads a playlist's header and songs through Spotify's
`spclient` service. The public Web API has the same data but shares its rate limit with
the rest of the app, so the bridge answers first while it is signed in and the Web API
is the fallback.

Code: `rust/spotify_bridge/src/playlists.rs` (network and protobuf), `src/core/spotify_bridge_playlists.c`
(FFI and JSON parsing), `src/core/playlist_source_spclient.c` and `src/core/playlist_source_webapi.c`
(source order and fallback). Desktop and Android share all of it.

## Sign-in and tokens

The playlists use the same opt-in bridge session and `spclient` request tokens as Listening
Activity ([listening activity](listening-activity.md)). No separate sign-in is stored.

## Rootlist

```
GET https://spclient.wg.spotify.com/playlist/v2/user/<username>/rootlist?decorate=revision,attributes,length,owner&from=0&length=500
Accept: application/x-protobuf
```

The response is a `SelectedListContent` protobuf. Its `contents.items` mixes folders and
playlists; only `spotify:playlist:<id>` items are kept, folders are flattened, and the
library order is preserved. The 500-item window leaves room for folder markers around the
app's 250-playlist limit. `contents.meta_items` carries the decorated metadata either one
entry per item or one entry per playlist. A playlist without a name is read from
`GET /playlist/v2/playlist/<id>?from=0&length=1`. Each playlist's `public` flag comes from
its item attributes. Other owners' display names are resolved through the profile cache.
Coverless playlists get their 2x2 mosaic from `playlist_mosaic.rs`, which reads their first
tracks through the playlist endpoint in the background, one playlist and one track request at a
time with at most four covers pending and a short pause between requests, and caches the result
until the playlist revision changes (profile playlist covers use a stable key because that
listing has no revision). The rootlist response does not wait for covers. When a background
cover finishes, the bridge wakes the core, which fills cached cover URLs into the open library or
profile playlist list and the cached rootlist in place, without refetching the list; a finished
cover does not force a spclient request. Failed covers are not cached, so a later refresh can
retry them.

The bridge returns JSON `{"revision","user","playlists":[{"id","name","description","image","owner_id","owner_name","public","collaborative","tracks"}]}`.
`user` is the signed-in username. The core caches the parsed list for one minute after
the first page and serves both the sidebar library (`BROWSE_PLAYLISTS`) and the signed-in
account's profile listing (`BROWSE_PROFILE_PLAYLISTS` with an empty query).

The signed-in account's own profile listing keeps only playlists that are both public and
owned by the signed-in account, matching what the profile screen showed from the Web API.
Another user's profile listing is read through spclient instead:
`GET /user-profile-view/v3/profile/<user>/playlists?market=from_token` returns JSON
`{"public_playlists":[...],"total_public_playlists_count":...}`. Each entry supplies the
playlist URI, name, `image_url` and `owner_uri` (`spotify:user:<id>`). The bridge
returns the list with available images and queues missing covers in the background.
The core caches up to four profile playlist lists for one minute and pages them like the
library source; any failure hands the page to the Web API source.

The same `user-profile-view/v3/profile/<user>` response also supplies another user's profile
header (name and image) and follower/following counts, with spclient tried first and the Web API
profile lookup as the fallback. The header is drawn only when its viewed profile id matches the
open profile query. If both header lookups fail, playlist loading still proceeds.

## Playlist

```
GET https://spclient.wg.spotify.com/playlist/v2/playlist/<id>?from=<offset>&length=<count>
Accept: application/x-protobuf
```

Also a `SelectedListContent` protobuf. The bridge keeps its revision (hex) as a snapshot
token, prefixed `sp:` in the core so it never matches a Web API `snapshot_id`, and reads
the header (`attributes.name`, `attributes.description`, `attributes.picture` or sized
picture URLs, `owner_username`, `length`) and the item URIs in the requested window.
Episodes and local files have no track ID. Track details are resolved from metadata four
at a time (`RESOLVE_CONCURRENCY` is 12 overall with the metadata cache). A server that
ignores `from` and returns the whole list has the requested window cut locally.

Output JSON is `{"revision","name","image","owner_id","total","scanned","track_ids","items":[...],"tracks":[...]}`.
`total` is the playlist length, `scanned` is how many playlist entries the window covered
and `track_ids` counts the playable track IDs it produced. `tracks` has the same shape as
the track metadata call. `items` carries every window entry in order as
`{"uri","timestamp_ms"}` (the time the item was added, in milliseconds), so callers can
keep true positions and dates for songs the metadata lookup skipped.

## Playlist edits (Shazam History)

Android's Shazam History playlist is edited through spclient first, with the Web API as the
fallback: create (`POST /playlist/v2/playlist` with an `UPDATE_LIST_ATTRIBUTES` op, then an
`ADD` first op on the rootlist that lists it hidden from the profile), add at the start
(`ADD` with `add_first` on `/playlist/v2/playlist/{id}/changes`), and remove one copy at a
position (`REM` with `from_index` and `length` 1). Every change is a protobuf `ListChanges`
based on the list's current revision (playlist `revision`, rootlist `revision`) with a
`ChangeInfo` naming the signed-in user, sent once and never retried because a change is not
idempotent. Because spclient carries no playlist visibility flag, a playlist created this
way is also confirmed private through the Web API (`PUT /playlists/{id}` with
`{"public": false}`) on a best-effort basis. Removing a song from a playlist
screen also goes through spclient first (the playlist is scanned for the song's
position, then one `REM` is sent) with the Web API as the fallback. Other playlist
edits in the app (create, rename, add songs) still use the Web API.

## Failure handling

Any bridge error, timeout, missing login or malformed protobuf returns a failure to the
core, which asks the Web API source for the same page. A `429` is returned at once instead of
sleeping to retry, so fallback pages and cached library/profile views stay responsive. The
profile screen only falls back when the spclient listing is unavailable or fails. The
Shazam History edits and song removal above are spclient-first with the Web API fallback;
other playlist edits still use the Web API.
