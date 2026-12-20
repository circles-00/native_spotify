# Listening Activity

Shows what the people you follow are playing, using the same private feed as
the official desktop client. The Web API has no equivalent.

Code: `rust/spotify_bridge/src/lib.rs` (network), `src/core/spotify_bridge.c`
(sign-in and stored session), `src/core/friends.c` (parsing),
`src/core/app_poll.c` (refresh timing). Desktop and Android share all of it.

## Sign-in

The bridge holds its own librespot session, separate from the Web API login.

1. `connect_oauth` starts a listener on `127.0.0.1:8898` and opens
   `https://accounts.spotify.com/authorize` in the browser with PKCE (S256),
   `scope=streaming`, a random `state`, and the client ID in `OAUTH_CLIENT_ID`.
2. The browser returns to `http://127.0.0.1:8898/login?code=...`. The bridge
   checks `state`, then exchanges the code at `https://accounts.spotify.com/api/token`.
   It gives up after 120 seconds or when the user cancels.
3. The access token connects a librespot `Session`. The bridge then keeps the
   session's reusable stored credentials (username plus `auth_data`), not the
   OAuth token.
4. `src/core/spotify_bridge.c` saves those credentials under the secret name
   `native-spotify-friends-session` through `platform_secret_save`. On the next
   start, `spotify_bridge_connect_stored` reconnects from them without a browser.

Sign-out (`bridge_logout`) unsubscribes, drops the session and deletes the
stored secret.

## Request tokens

Every `spclient` call carries two tokens, cached until they expire
(`desktop_auth_tokens`):

| Header | Source |
| --- | --- |
| `Authorization: Bearer ...` | `POST https://login5.spotify.com/v3/login` with the stored credential (protobuf). Solves the hashcash challenge when Spotify asks for one. |
| `client-token` | `POST https://clienttoken.spotify.com/v1/clienttoken` (protobuf) with client version, client ID, device ID and desktop platform data. |

## Feed

```
POST https://spclient.wg.spotify.com/listening-activity/v1/feed
Content-Type: application/json
Accept: application/json

{"unused":true,"resultLimit":100}
```

The response has an `entities` array. Each element wraps a `followEntity` or
`userEntity` with:

* `uri`: `spotify:user:<username>`
* `activity.entityUri`: the track
* `activity.contextUri`: playlist, album or artist being played, if any
* `activity.isPlaying`, `activity.timestamp` (ISO 8601)

The feed only has URIs, so the bridge fills in the rest before returning:

| Data | Request | Cache |
| --- | --- | --- |
| Friend name and avatar | `GET /user-profile-view/v3/profile/<user>?market=from_token` (JSON) | `friend_profiles.json`, 7 days, or until a signed avatar link expires |
| Track, artist, album, cover | `GET /metadata/4/track/<hex gid>` (protobuf) | In memory |
| Playlist name | `GET /playlist/v2/playlist/<id>` (protobuf) | In memory |

Up to 8 entries resolve at once, and the feed order is kept. The bridge hands
the core a simplified JSON document,
`{"friends":[{"timestamp","isPlaying","user":{...},"track":{...}}]}`, which
`friends_parse` reads into at most 64 entries, newest first.

## Live updates

After a successful feed fetch, the bridge subscribes to push updates for the
users it just saw (`spawn_subscription_sync`). This runs in the background so it
never delays the feed.

1. `GET https://apresolve.spotify.com/?type=dealer` returns a Dealer host.
2. Connect to `wss://<dealer>/?access_token=<token>`. Send `{"type":"ping"}`
   every 30 seconds.
3. The first message with a URI under `hm://pusher/v1/connections/` carries the
   connection ID (header `Spotify-Connection-Id`). The bridge waits up to
   5 seconds for it.
4. Subscribe with that ID:

   ```
   POST https://spclient.wg.spotify.com/listening-activity/v1/subscribe
   {"subscriptions":[{"username":"<user>","pusher":{"connectionId":"<id>"}}]}
   ```

   When the user list changes, the old list is sent to `.../unsubscribe` first.
5. A message with a URI under `hm://presence2/user/` or
   `hm://listening-activity/` sets a dirty flag and calls the core's notify
   callback. It does not carry data the app uses: the core refetches the feed.

Closing the panel calls `spotify_bridge_unsubscribe`, which bumps a generation
counter so an in-flight subscribe is undone instead of left active.

## Refresh timing

While the panel is visible and connected, the core fetches the feed when the
bridge reports an update or 60 seconds after the last fetch, whichever comes
first. Nothing polls while the panel is hidden.

## Failure handling

* No stored session, or Spotify rejects it: the panel shows the sign-in state.
* Other errors: the panel shows an error and tries again 60 seconds later.
* A failed profile or metadata lookup leaves that field empty; the entry still shows.
* Builds without the bridge (`HAVE_SPOTIFY_BRIDGE` unset) report the feature as unavailable.
