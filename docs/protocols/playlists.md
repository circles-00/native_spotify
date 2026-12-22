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

Output JSON is `{"revision","name","image","owner_id","total","scanned","track_ids","tracks":[...]}`.
`total` is the playlist length, `scanned` is how many playlist entries the window covered
and `track_ids` counts the playable track IDs it produced. `tracks` has the same shape as
the track metadata call.

## Shared queue

The shared queue is one unlisted playlist named
`Native Queue (do not edit)` (`QUEUE_PLAYLIST_NAME` in `src/core/app_internal.h`,
`src/core/app_queue_playlist.c`). At sign-in the app looks for the first unlisted playlist
with that name owned by the signed-in user. It creates one if the rootlist lookup succeeds
without a match. The app hides it from playlist lists.

Reads and writes use the same authenticated spclient HTTP client in the bridge. The rootlist finds the playlist, and
`GET /playlist/v2/playlist/<id>?from=0&length=50` reads its songs into the app queue. The bridge
is the gate for the feature: without a signed-in bridge session the queue stays in local state.

Writes are `ListChanges` protobufs (`playlist4_external.proto`):

```
POST https://spclient.wg.spotify.com/playlist/v2/playlist/<id>/changes
POST https://spclient.wg.spotify.com/playlist/v2/user/<username>/rootlist/changes
Content-Type: application/x-protobuf
```

The current revision comes from the playlist read and goes in `ListChanges.base_revision`.
An `Add` specifies only `from_index`, using the current length for an append. Combining
`from_index` and `add_last` causes Spotify to reject the change with HTTP 400.
Each `Rem` removes a matching occurrence by index,
working backwards so earlier indices remain valid. A replacement removes the entire range
and inserts the new songs at index zero. A new playlist gets
a random 16-byte GID as its ID, its name and description are set with an
`UpdateListAttributes` op, and it is then added to the rootlist so every device finds it by name.
The queue playlist ID and a "synced" marker are saved in `session-playback.json`, next to the
queue itself.

Clients request a refresh when Queue opens or the playing track or device changes.
They also check about every two seconds while Queue is visible and every five seconds
otherwise. An empty playlist is authoritative. A saved queue never seeds it on startup.
After three consecutive discovery or read failures the app falls back to local playback
and retries discovery. A rejected write keeps the pending changes and retries after one,
three and then 15 seconds. A new replacement supersedes any older edits.

A dedicated queue worker serializes edits independently of playback and library requests.
It writes additions, removals, clears and radio results. For a search pick with radio enabled,
it holds the initial clear for up to ten seconds so the station can replace the old queue
in one request. Starting a list plays its first track
and replaces the queue with the following tracks. When a handed-off track starts playing,
the worker removes it from the playlist. A generation counter
incremented by each edit makes an in-flight read drop its answer when the local queue changed
while it was fetching, so a slow response can never revert a newer action. Pending writes go to
the playlist before the next read.

## Failure handling

Any bridge error, timeout, missing login or malformed protobuf returns a failure to the
core, which asks the Web API source for the same page. A `429` is returned at once instead of
sleeping to retry, so fallback pages and cached library/profile views stay responsive. The
profile screen only falls back when the spclient listing is unavailable or fails. Edits made from
the playlist screens still use the Web API; only the shared queue writes go through spclient.
