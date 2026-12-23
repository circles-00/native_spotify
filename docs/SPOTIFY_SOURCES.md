# Spotify data sources

Every Spotify-facing feature follows the same order:

1. **spclient first**, through the librespot bridge (`rust/spotify_bridge`). It does not spend
   the Web API rate limit and can reach data the public Web API hides or refuses.
2. **Web API second**, as the fallback for builds or sessions without the bridge, or when the
   spclient call fails.

This applies to reads (browsing, search, profiles, playlist contents) and writes (creating and
editing playlists, adding and removing songs, following and unfollowing).

## Rules

- Route every call through the source abstraction (`playlist_source_*` in
  `src/core/playlist_source.h`, `bridge_search` and the Web API search, and so on). The UI and
  the job handlers never pick a source themselves.
- Try spclient only when it is available (the bridge is built and signed in), and fall back on
  any failure, not only on specific HTTP statuses.
- Report an error only when every source failed. Keep the last meaningful message so the user
  sees why nothing happened.
- Writes that edit a list go through spclient's revision-based change API and are sent once.
  When one fails, refetch the revision before retrying instead of resending a stale change.
- Keep both paths covered by shared parsers and by tests (see `tests/playlist_cache_tests.c` for
  the source fallback pattern).
- If a feature can only work through one source, say so in the code and the docs instead of
  pretending both exist.
- A new Spotify feature adds its fallback with its first implementation, not later.
