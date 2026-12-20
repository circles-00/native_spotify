# Messages

Spotify Messages (DMs, group chats and shared songs) has no Web API scope. The
app uses the private `speechless` service through the same bridge session as
[Listening Activity](listening-activity.md). Spotify can deny this session at
any time.

Code: `rust/spotify_bridge/src/messages.rs` (operations),
`message_wire.rs` (protobuf encoding and parsing), `message_previews.rs`
(shared item cards), `src/core/app_chat.c` and `app_messages.c` (desktop),
`android/.../Messages.kt` (Android).

The request layout was first learned from the open source Orpheon client
([SpotifyMessages.kt](https://github.com/kota-zo/Orpheon/blob/26584a2d1b1f5a263b7435c9d5398d840cab81ab/base/api-spotify/src/main/kotlin/app/myspoti/spotify/SpotifyMessages.kt)).

## Transport

```
POST https://spclient.wg.spotify.com/speechless/v1/<route>
Authorization: Bearer <login5 token>
client-token: <client token>
Content-Type: application/x-protobuf
Accept: application/x-protobuf
```

Tokens come from `desktop_auth_tokens`, as described in the Listening Activity
page. Bodies are raw protobuf with no published schema, so `message_wire.rs`
builds and reads them by field number (`Fields`).

| Status | Shown to the user |
| --- | --- |
| 2xx | Success |
| 401, 403 | "Spotify denied access to Messages for this session." |
| 429 | "Too many requests. Try again later." |
| Other | "Spotify Messages is unavailable." |

Responses over 2 MiB are rejected.

## Field paths

Numbers are protobuf field numbers. Dots mean nested messages. Integers are
varints; IDs, usernames, text and URIs are strings.

## Requests

The C core and Android call `spotify_bridge_messages` with a JSON request
`{"op": ..., "id": chatId, "text": ..., ...}`. Each `op` maps to one route:

| `op` | Route | Body |
| --- | --- | --- |
| `inbox` | `retrieve/chats-share-set/latest` | `1=2` (newest first), `2=50` (limit) |
| `history` | `retrieve/hierarchy` | `1=chatId`, `3=100` (limit), `5=2` |
| `direct` (lookup) | `can-message-users` | `1=username`, `2=1` |
| `direct` (create) | `submit/request` | `1.1.8.1=1`, `1.1.8.2=username` |
| `group` | `group/create` | repeated `2=username` (2 to 9 people), optional `3=name` |
| `send` (text) | `submit/request` | `1.2.1.1=chatId`, `1.2.1.2.1.1=text` |
| `send` (share) | `submit/request` | `1.2.1.1=chatId`, `1.2.1.2.2.1=spotifyUri` |
| `seen` | `submit/request` | `1.3.2.1=chatId`, `1.3.2.2.3=1` |
| `accept`, `decline` | `submit/request` | `1.1.4.1=chatId`, `1.1.4.2=2` (accept) or `4` (decline) |
| `previews` | none | Loads catalog details for shared URIs (below) |

`direct` first looks for an existing one-to-one chat with that user and only
creates one when none exists. Usernames are rejected if they are empty, longer
than 128 bytes, or contain `/ ? # \ : %` or control characters. Text is limited
to 4096 bytes; a share must be a `spotify:` URI.

## Responses

Creating a chat or group returns the new chat ID at `1.1.1`.

### `can-message-users`

Repeated field `2` holds one entry per user: `1=username`, and under `2`, a
repeated `1` of chats. A chat with `2=1` is the direct chat; its ID is at `1.1`.

### Inbox

Repeated field `1`, one row per conversation:

| Path in row | Meaning |
| --- | --- |
| `1.1.1` | Chat ID |
| `1.3.2` | `1` when everything is seen; anything else is unread |
| `1.4.2` | Values 3 to 6 are hidden (not real conversations) |
| `1.4.3` | Values 6 and 7 are hidden |
| `1.4.5` | `2` for a group |
| `1.4.9.1` | Message request state |
| `1.5.1` | Group name |
| `1.5.2` (repeated) | Group members, username at `1` |
| `1.2.2` (repeated) | Members as plain strings, used when `1.5.2` is empty |
| `2` | Latest message, same layout as a history message |

The current user is removed from the member list. For one-to-one chats the
bridge adds the other person's name and avatar from the profile cache, waiting
at most 2 seconds per profile.

### History

Repeated field `2`, one message per node:

| Path in node | Meaning |
| --- | --- |
| `1.1` | Message ID |
| `5.2` to `5.5` | Moderation or receipt flags. A node with any of these is skipped. |
| `6.1` | Author username |
| `6.2.1.1`, `6.2.1.2` | Sent time in seconds and nanoseconds |
| `8.1.1.1` | Text |
| `8.1.2.1` or `8.1.3.1` | Shared Spotify URI (query string removed) |
| `8.1.5` | Present for system events (member joined, and so on) |

Messages are deduplicated by ID and sorted oldest first.

## Shared item previews

For `previews`, each catalog URI loads through the existing `spclient` metadata
endpoints, not `speechless`: tracks via the track resolver,
`/metadata/4/<album|artist|show|episode>/<hex gid>`, and
`/playlist/v2/playlist/<id>?from=0&length=1`. Only Spotify image hosts are
accepted for artwork.

## Refresh

There is no push channel for Messages. No verified Dealer topic exists, so the
app polls:

* Desktop: the inbox every 30 seconds while the Messages panel is visible, and
  the open conversation every 5 seconds (`CHAT_INBOX_INTERVAL_MS`,
  `CHAT_HISTORY_INTERVAL_MS`). Nothing polls while the panel is hidden.
* Android: the inbox when the account drawer opens, and the open conversation
  every 5 seconds while it is on screen.

There are no background notifications. Message text is held only in memory.
