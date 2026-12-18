# Third-Party Notices

Native Spotify is licensed under the [MIT License](LICENSE). It bundles or links against the following third-party open-source components, which retain their respective licenses:

## Bundled in repository

- **Inter** — SIL Open Font License 1.1 (`assets/Inter-LICENSE.txt`).
- **yyjson** — MIT License (`vendor/yyjson/LICENSE`).

## Optional Listening Activity bridge (`rust/friends_bridge`)

When built with `HAVE_FRIENDS_BRIDGE=1`, Native Spotify statically links a Rust FFI bridge that depends on the following crates (and their transitive dependencies, pinned in `rust/friends_bridge/Cargo.lock`):

- **librespot** (`librespot-core`, `librespot-protocol`) — MIT License, Copyright (c) 2015–2025 librespot contributors (<https://github.com/librespot-org/librespot>).
- **tokio** — MIT License.
- **reqwest** — MIT OR Apache-2.0 License.
- **rustls** / **webpki-roots** — Apache-2.0 OR ISC OR MIT / MPL-2.0 License.
- **serde** / **serde_json** — MIT OR Apache-2.0 License.
- **sha2** / **base64** / **rand** / **chrono** / **url** — MIT OR Apache-2.0 License.

## Android dependencies (`android/app/build.gradle.kts`)

- **AndroidX / Jetpack Compose / Material 3** — Apache-2.0 License.
- **OkHttp** — Apache-2.0 License.
- **Coil** — Apache-2.0 License.
- **Kotlin Standard Library & Coroutines** — Apache-2.0 License.

## External services

- **LRCLIB** (<https://lrclib.net/>) — used for optional synced lyrics lookup.
- **Spotify Web API / Spotify Soloist / Spotify Web Playback SDK** — Spotify's APIs and trademarks belong to Spotify AB. Native Spotify is an independent project and is not affiliated with or endorsed by Spotify.
