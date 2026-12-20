# Protocols

How the app talks to services that have no public, documented API. Each page
describes what the code does today, with pointers to the source files. Update
the page in the same change when the code changes.

| Page | Service | Client code |
| --- | --- | --- |
| [Listening Activity](listening-activity.md) | Spotify `spclient` and Dealer websocket | `rust/spotify_bridge/src/lib.rs`, `src/core/friends.c` |
| [Messages](messages.md) | Spotify `speechless` (protobuf over HTTP) | `rust/spotify_bridge/src/messages.rs`, `message_wire.rs` |
| [Song identification](shazam.md) | Shazam `amp.shazam.com` tag endpoint | `src/core/shazam.c`, `android/.../Shazam.kt` |

All three are private endpoints. They can change or start refusing requests
without notice, so every feature built on them must fail quietly and keep the
rest of the app working.

Never put tokens, connection IDs, real usernames, message text or raw traffic
captures in these pages, in logs or in test fixtures. Use synthetic values.
