# Spotify Messages feasibility

[Spotify Messages](https://support.spotify.com/us/article/messages/) supports mobile conversations, group chats and sharing. Spotify's [published scopes](https://developer.spotify.com/documentation/web-api/concepts/scopes) expose no inbox or messaging permission. A public [Orpheon implementation](https://github.com/kota-zo/Orpheon/pull/126) reports successful reads and writes with a Web Player session. Our bridge uses a different session and has not been tested against this service.

## Private HTTP protocol

The [request implementation](https://github.com/kota-zo/Orpheon/blob/26584a2d1b1f5a263b7435c9d5398d840cab81ab/base/api-spotify/src/main/kotlin/app/myspoti/spotify/SpotifyMessages.kt#L183-L314) uses POST under `https://spclient.wg.spotify.com/speechless/v1/`. Two iOS reports also contain the inbox path ([186](https://github.com/SideloadLabs/EeveeSpotifyReincarnated/issues/186), [194](https://github.com/SideloadLabs/EeveeSpotifyReincarnated/issues/194)). These are unofficial routes.

The [HTTP client](https://github.com/kota-zo/Orpheon/blob/26584a2d1b1f5a263b7435c9d5398d840cab81ab/base/api-spotify/src/main/kotlin/app/myspoti/spotify/gql/Gql.kt#L298-L313) sends `application/x-protobuf` for both Content-Type and Accept, bearer authorization, a client token and Web Player metadata. Which headers are mandatory is unknown. Our `post_spclient_json` hardcodes JSON. A protobuf POST would need a separate content type and binary response handling.

Numbers below are protobuf field paths. Dots indicate nested messages. Integer values are varints. IDs, usernames, text and URIs are strings.

| Operation | Relative POST path | Request fields |
| --- | --- | --- |
| Recent conversations | `retrieve/chats-share-set/latest` | `1=2` newest first, `2=50` limit. Encoded bytes `08 02 10 32` in hex |
| Conversation history | `retrieve/hierarchy` | `1=chatId`, `3=limit`, `5=2` |
| Look up existing DM | `can-message-users` | `1=username`, `2=1` |
| Start direct conversation | `submit/request` | `1.1.8.1=1`, `1.1.8.2=username` |
| Send text | `submit/request` | `1.2.1.1=chatId`, `1.2.1.2.1.1=text` |
| Share Spotify content | `submit/request` | `1.2.1.1=chatId`, `1.2.1.2.2.1=spotifyUri` |
| Mark seen | `submit/request` | `1.3.2.1=chatId`, `1.3.2.2.3=1` |
| Create group | `group/create` | Repeated `2=username`, optional `3=name` |

The [response parser](https://github.com/kota-zo/Orpheon/blob/26584a2d1b1f5a263b7435c9d5398d840cab81ab/base/api-spotify/src/main/kotlin/app/myspoti/spotify/SpotifyMessages.kt#L47-L146) reads repeated inbox entries from field 1. Each entry holds a conversation in field 1 and an optional latest message in field 2. Within the conversation, `1.1` identifies the chat, `3.2=1` indicates all seen and `4.5=2` indicates a group. History returns repeated message nodes in field 2. Within each node, `1.1` identifies the message, `6.1` the author, `8.1.1.1` the text and `8.1.2.1` or `8.1.3.1` the shared URI. Filter moderation flags and receipts before displaying previews. Resolve profile names and images separately.

The reference implementation polls the open conversation every five seconds. No verified Dealer subscription or event URI was found. Keep the socket integration below conditional on confirming that protocol.

## Runtime validation checklist

Use an authorized test account with Messages enabled and a consenting second account. Start with an approved service description or sanitized fixtures. Keep methods, route templates, encoding, field names or protobuf tags, and synthetic values. Exclude credentials, connection IDs, real user identifiers, private text and raw traffic from logs and commits.

| Capability | Evidence required | Acceptance check |
| --- | --- | --- |
| Inbox | List operation, pagination, conversation and participant identifiers, last message, unread state | The existing bridge session can retrieve a known test conversation and distinguish an empty inbox from denied access. |
| History | Thread operation, stable message IDs, ordering, sender and attachment type | Fetch two pages and reconcile overlap without duplicates. Verify whether reading changes server read state. |
| Live updates | Confirmed event type and any required subscription for this connection | With Listening Activity closed, receive a test message, match it to a refreshed inbox, reconnect and repeat. Presence changes alone must leave the inbox unchanged. |
| Sending | Supported recipients, request format, acknowledgement and retry semantics | A consenting recipient receives one test reply. Reconcile an ambiguous timeout before retrying. Verify new threads, shares and groups separately. |

The Android client sends these requests through the friends worker lane. Conversation lists and history are limited to the latest page. Open threads refresh while the activity is resumed. The client does not register a Dealer topic for Messages.
