# Spotify Jam protocol research

Source: installed Spotify Linux desktop package `1:1.2.82.428-1`.
The request reference comes from static inspection. Live Spotify operation
is unverified. Native Spotify implements start, status, invite links,
leave and end in `rust/spotify_bridge/src/jam.rs` and `src/core/app_jam.c`.
The other routes below are research only.

The desktop dialog (`src/ui/create_dialog.c`) and Android sheet
(`JamSheet.kt`) start a Jam on explicit selection and refresh a known
session on reopening. The bridge uses the active playback device ID for
status, falling back to the engine device ID. Session details stay in
memory and are cleared on disconnect or account reset.

The UTF-16LE JavaScript in `/opt/spotify/v8_context_snapshot.bin` contains
the REST client. Search for `current_or_new?activate=true`,
`handleJamSessionResponse` and `getShortInviteLink`. The request builder
initializes `_method` to `GET` and the body to null. The desktop resolver
uses `https://spclient.wg.spotify.com` as the fallback for `@webgate`.

The same build can switch to Pathfinder, with operations including
`createJamSession`, `jamStatus` and `joinJamSession`. Its create mutation
includes a local device ID. REST create omits it. Static inspection cannot
establish which backend an account uses or whether Spotify accepts the
bridge's credentials for these operations.

## REST requests

Paths are relative to `@webgate/social-connect`. The client requests JSON,
sets JSON content type, omits market and supplies no body for these calls.
Encode each variable path segment separately.

| Action | Method | Path |
| --- | --- | --- |
| Read status | GET | `/v2/devices/{device}/jam_status` |
| Start or activate | GET | `/v2/sessions/current_or_new?activate=true` |
| Preview invite | GET | `/v2/sessions/info/{token}` |
| Join | POST | `/v2/sessions/join/{token}` with query below |
| Leave as guest | POST | `/v3/sessions/{id}/leave` |
| End as host | DELETE | `/v3/sessions/{id}` |
| Remove one guest | POST | `/v3/sessions/{id}/member/{memberId}/kick` |
| Remove all guests | POST | `/v3/sessions/{id}/participant/all/kick` |
| Restrict guests to queue changes | PUT | `/v2/sessions/current/queue_only_mode/{enabled or disabled}` |
| Set guest volume control | PUT | `/v2/sessions/current/volume_control/{ENABLED or DISABLED}` |

Use the active device's `connectStateId`, falling back to the local
device's. For join, send `playback_control=listen_and_control` for remote
listening or `playback_control=control` for in-person participation.
Use `join_type=deeplinking` for an invite or `join_type=discovered_device`
for device discovery. Include `local_device_id` when available. The join
dialog in `Apps/xpui.spa` (`xpui-root-dialogs.js`) selects the join type.

Status and preview treat 404 as absent. Leave and end treat 404 as
already gone. Create can change state despite its GET method. Never use
it to refresh status, prefetch the menu or retry a timed-out start blindly.

## Session state and sharing

REST status wraps the session in `session`. Create, preview, join, kick
and control responses pass the session directly to the parser. Fields
include `timestamp`, `session_id`, `active`, `is_session_owner`,
`session_owner_id`, `session_members`, `join_session_token`,
`join_session_uri`, `queue_only_mode`, `participantVolumeControl`,
`hostActiveDeviceId`, `host_device_info` and `wifi_broadcast`.
Member fields include `id`, `username`, `display_name`, `image_url` and
`large_image_url`. Use the member ID for removal.

Desktop requires both the join token and URI to retain a create or join
response. It requests a short link separately via
`POST @webgate/url-dispenser/v1/generate-url`. The JSON body for a
regular link has this shape, with placeholders for private values.

```json
{
  "spotify_uri": "<join_session_uri>",
  "custom_data": [
    {"key": "ssp", "value": "1"},
    {"key": "app_destination", "value": "socialsession"}
  ],
  "link_preview": {
    "title": "<localized invite title>",
    "image_url": "https://shareables.scdn.co/publish/socialsession/<join_session_token>"
  },
  "utm_parameters": {
    "utm_campaign": null,
    "utm_term": null,
    "utm_medium": "share-link",
    "utm_content": null,
    "utm_source": "share-options-sheet"
  }
}
```

For QR sharing, change `utm_medium` to `qr`. Desktop expects HTTP 201 and
reads `shareable_url`. If shortening fails, preserve the active session
and retry just the invite. Keep invite URLs, tokens and request URLs
out of logs, including HTTP error strings.

Desktop subscribes to `social-connect/v2/session_update` via PubSub
and parses JSON containing `session` and `reason`. It compares timestamps
numerically and clears state on `YOU_LEFT`, `YOU_WERE_KICKED` or
`SESSION_DELETED`. It refreshes status after reconnect. Verify the raw
Dealer envelope before wiring this into the bridge. The older
`social_connect_v2.proto` lacks several control fields used here.

## Playback UI in Native Spotify

* **QR code.** Spotify's desktop invite card renders `joinSessionShortLinkQR`
  client side at 100 px beside **Copy link**. That link only differs in its
  `utm_medium`, so Native Spotify encodes the regular invite link with the
  vendored qrcodegen library in the shared C core (`src/core/qr.c`). Desktop
  and Android draw the same pattern, dark on a light card with a four module
  quiet zone.
* **Connect observer.** After the dealer reports its connection ID, the bridge
  registers a hidden observer device, `PUT /connect-state/v1/devices/hobs_<id>`
  with header `X-Spotify-Connection-Id` and a protobuf `PutStateRequest`
  (`member_type: CONNECT_STATE`, capabilities `hidden`,
  `needs_full_player_state`, `can_be_player: false`). The reply is the current
  `Cluster`, and every change is pushed as `hm://connect-state/v1/cluster`.
  This works with or without a Jam and feeds the queue panel.
* **Queue sections.** `next_tracks` entries with `provider: "queue"` are songs
  people added ("Next in queue"); the rest is the playing context ("Next up").
  The Web API queue keeps supplying titles and artwork; the core matches it row
  by row against Connect and stops where Connect's list ends, which removes
  the Web API's padding of short contexts. Without Connect data, a tail that
  cycles through the playing song three times or more is dropped instead.
* **Clear queue.** `POST /connect-state/v1/player/command/from/<observer>/to/<active device>`
  with `{"command": {"endpoint": "set_queue", "next_tracks": [...],
  "prev_tracks": [...], "queue_revision": "...", "logging_params":
  {"command_id": "..."}}}`. `next_tracks` is the current list without
  `provider: "queue"` entries, with each track's `uri`, `uid`, `metadata` and
  `provider` unchanged, and `queue_revision` must match the latest cluster or
  Spotify rejects it (`QUEUE_REVISION_MISMATCH`). The desktop client's own
  "Clear queue" goes through the same Connect `set_queue` call
  (`es_set_queue_request.proto`, `disallow_set_queue_reasons`). Both apps ask
  for confirmation first and hide the cleared rows at once; a failure brings
  them back on the next refresh.
* **Empty answers.** Right after a queue change the Web API can briefly answer
  with an empty queue. If the same song is still playing, the shown queue stays
  and the app asks again after 1.2 seconds.
* **Who queued a song.** The Web API queue has no attribution. The bridge
  reads `queued_by` from `next_tracks` metadata in the Dealer
  `hm://connect-state/v1/cluster` update (gzip, protobuf `ClusterUpdate`),
  drops delimiters and ads, and keeps the active device ID. The core maps a
  username to a member only when the shown row comes from Spotify's queue at
  the same position, with the same track, while the same song is playing.
* **Shared queue.** The host's Web API queue (`GET /v1/me/player/queue`) is
  the Jam queue, so during a Jam the app composes the queue from it alone and
  skips its own play order. Songs added in the app use
  `POST /v1/me/player/queue`; songs the app held locally move there in batches
  of eight when a Jam starts, because the player lane holds 16 jobs.
* **Invite fallbacks.** When `jam_status` has no `join_session_token`, the
  bridge reads `GET /v2/sessions/current` (same `session_id`) for it. When the
  URL dispenser gives no short link, it uses
  `https://open.spotify.com/socialsession/<token>`, the web player's own
  `/socialsession/:id` route, for both Copy link and the QR code.
* **Removing guests.** `POST /v3/sessions/{id}/member/{memberId}/kick` uses
  the member `id` from `session_members`; the bridge keeps it out of the UI and
  the core asks by member index and Jam revision, so a list that changed in
  between is refused. `participant/all/kick` removes every guest. Both are
  followed by an immediate status read.
* **Updates.** Session changes from any device are pushed over the dealer
  as `social-connect/v2/session_update` (note: no `hm://` prefix), about 65 ms
  after the change, with a JSON payload `{"reason": "...", "session": {...}}`
  holding the full session (reasons seen include
  `VOLUME_CONTROL_PERMISSIONS_CHANGED`; `YOU_LEFT`, `YOU_WERE_KICKED` and
  `SESSION_DELETED` end it locally). The bridge converts the pushed session
  and the core applies it at once, like Spotify's desktop client, without a
  REST read. Queue changes (`connect-state/v1/cluster`) carry the ordered
  tracks, providers and attribution. The app reuses metadata from the current
  queue when possible. Revision and history changes alone do not fetch the queue.
  Device changes and reconnects trigger a session check. Without a working
  observer, status checks run every 30 seconds during a Jam and 90 seconds
  otherwise. Pending invites and queue transfers can need an earlier check.
* **Bodiless writes need a length.** The guest-control `PUT`s and the
  leave and kick `POST`s carry no body, but spclient answers
  `411 Length Required` unless `Content-Length: 0` is sent. With it, the
  guest-control calls return the full updated session.
* **Guest permissions.** `queue_only_mode` disables playback controls for
  guests and `participantVolumeControl: DISABLED` disables volume. A missing
  volume field is treated as unrestricted. The core enforces the same rules
  (`jam_can_control`) so keyboard shortcuts and the mini player follow them.
* **Strings** follow Spotify's own: "Invite friends to your Jam", "In this
  Jam", "Let others change what's playing", "Let others change the volume".

## Native Spotify integration and live checks

* Keep Playlist available independently. Gate Jam on the same bridge
  availability and connection checks as Messages in `src/core/app_chat.c`
  and Android's `AppDrawer.kt`. [Spotify's Jam guide](https://support.spotify.com/us/article/jam/)
  requires Premium to host. A bridge connection alone cannot establish that.
* Use a worker job for network requests. The bridge's `get_spclient` in
  `rust/spotify_bridge/src/lib.rs` shows the existing authorization and
  client-token headers. Verify device ID mapping and status with an active
  Connect device before testing activation.
* With consenting test accounts, check start, invite generation, preview,
  join, guest updates and reconnect. Confirm that an older status response
  cannot restore a session after leaving. Require confirmation before
  removing guests or ending the Jam.
* Verify remote audio and queue synchronization separately. A successful
  join response alone cannot establish that playback works.

## TODO for joining a Jam in Native Spotify

* Verify that the bridge can preview and join a Jam with a consenting
  test account and an active playback device.
* Register `nativespotify://jam/<token>` on Windows, Linux and Android.
  Open the invite preview on cold launch or in the running app and wait
  for the user to choose **Join** before sending the join request.
* Accept pasted Spotify Jam links in the same preview so people can use
  ordinary invites even when the OS opens them in Spotify. Validate the
  destination and keep invite links and tokens out of logs.
