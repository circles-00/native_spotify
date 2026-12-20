# Pluggable recommendation providers

Status: implemented (phases 0 to 6). Live-checked on Linux with a signed-in account: song radio,
Made for you, opening Daily Mix, and a 3-seed Mixtape on both providers. Not yet verified: Windows
runtime, Android runtime (the Android bridge library must be rebuilt for the renamed crate), and
playback of Spotify-owned playlist contexts.

Code map: `src/core/rec_provider.h` (interface and selection), `rec_provider_crawl.c` and
`rec_crawl_playlists.c` (built-in), `rec_provider_station.c` (Spotify), `spotify_bridge.c` (C side of
the bridge), `rust/spotify_bridge/src/stations.rs` (stations, playlist contexts, Made for you).

## Goals

- Song radio, Daily/Discover mixes, mixtapes, home suggestions and search autoplay can get their
  candidate tracks from either our own engine or Spotify's own stations (through librespot).
- The librespot provider is an isolated plug-in: the core builds, runs and passes tests without it,
  and removing it means deleting its files and one build flag.
- Users choose the provider in Settings, and every Spotify-provider call falls back to our engine.
- The Settings page is split into sections so it can grow.

## Baseline (measured live, 10 seed songs, after this session's fixes)

| Metric | Before | Now |
| --- | --- | --- |
| Mean song radio time | over 4 s | 1.3 s (max 2.0 s) |
| Requests in a row per radio | about 16 | 3 parallel rounds |
| Playlist page size | 340 KB | 70 KB (`fields=` projection) |
| Wrong artist by title match | yes (R.E.M.) | none |
| Seed song repeated / cover floods | yes | none / at most 1 cover |

Quality is strong for niche and coherent genres (trip-hop, jazz, post-rock, electronic), acceptable
for mainstream seeds, and weakest for iconic songs that live in giant "hits" playlists (Nirvana gets
classic-rock hits). That last case is what Spotify's own stations would fix.

The probe used for these numbers is `radio_eval.c` (kept out of the repo; it needs a signed-in
account). If useful, it can move to `tools/` as an opt-in, never-in-CI script.

## Architecture

Three layers, with the plug-in point in the middle:

1. **Consumers** describe what they want: seeds plus a mode.
2. **Providers** turn that into a pool of candidate tracks (`RecCandidate`).
3. **The shared ranker** (`rec_rank_candidates`) picks the final list. Sliders (discovery, variety,
   popularity, era), per-artist caps and the new same-song limits apply to every provider.

Because ranking stays shared, a provider only has to answer "which tracks are plausible for these
seeds", and switching providers never changes how mixes feel to tune.

### Provider interface (core, portable C)

```c
typedef enum { REC_MODE_RADIO, REC_MODE_DISCOVER, REC_MODE_MIX } RecMode;

typedef struct {
    RecMode mode;
    const RecSeed *seeds;       // tracks, artists, albums, playlists (up to REC_SEED_LIMIT)
    unsigned seed_count;
    unsigned want;              // candidates wanted before ranking
} RecRequest;

typedef struct {
    const char *name;           // "crawl", "station"
    bool (*available)(void);
    bool (*gather)(Spotify *spotify, const RecRequest *request, RecCandidate *pool, unsigned *count);
} RecProvider;
```

- `rec_provider_crawl`: today's playlist crawl and artist search, moved behind the interface. Always
  available.
- `rec_provider_station`: Spotify stations through the bridge. Available only when the bridge is
  built (`HAVE_FRIENDS_BRIDGE`) and its Spotify session is connected. Without the bridge it compiles
  to a stub whose `available()` returns false.
- `rec_provider_select(setting)` picks one per call. Each seed's candidates keep its `seed_bit`, so
  the ranker's multi-seed bonus works the same for both providers.

### Fallback rules

- Setting "Automatic": station when available, otherwise crawl.
- If the station call fails, times out, or returns fewer than about 15 usable tracks, the same request
  runs through crawl. Status text notes the fallback; it is never an error dialog.
- Setting "Built-in engine" never touches the bridge.

## Station provider (librespot)

- Lives in its own files: `src/core/rec_provider_station.c` (C side) and a `stations.rs` module in
  the bridge exposing a small C ABI, for example
  `bridge_station_tracks(const char *seed_uri, unsigned count, char **json_out, char *error, size_t cap)`.
- Uses librespot-core 0.8 calls that already exist: `get_apollo_station` (`radio-apollo`, one seed
  of type track, artist, album or playlist, 50 tracks by default) with `get_radio_for_track`
  (`inspiredby-mix`) as a second option. The spike decides which one gives better lists.
- One seed per call. Multi-seed consumers fan out one station per seed concurrently inside the
  bridge (tokio), then hand all candidates to the ranker. Tracks found in several seeds' stations
  rank first, which is the blend a mixtape wants.
- Stations return track IDs. The ranker needs artist, popularity and release year, so the bridge
  batch-resolves metadata. Preferred: Web API `GET /v1/tracks?ids=` (50 per call) if our app still
  has access; otherwise librespot extended metadata. The spike confirms which works.
- The bridge is renamed from `friends_bridge` to `spotify_bridge` (decided) since it now serves more
  than Listening Activity. The rename lands with Phase 3, as its own mechanical commit.
- Sign-in: reuses the bridge's existing opt-in Spotify session (today used by Listening Activity).
  One sign-in serves both features. Settings explains this.
- Tokens never leave the bridge or appear in logs, same as today.

## Consumer mapping

| Consumer | Station seeds | Mode |
| --- | --- | --- |
| Song radio, search autoplay | the song | radio |
| Daily Mix N | none: load the user's real Daily Mix playlists (see below) | as-is |
| Discover / Fresh Finds / Deep Cuts | the seed song; ranker drops the seed artist | discover |
| Mixtape (custom engine) | each seed (up to 10); "recent" and "liked" sources sample 2 to 3 seeds | mix |
| Home "recommended songs" | top 3 recent artists | mix |

Daily mixes follow Spotify: they are personal playlists built from genre clusters of the user's
listening, not single-artist radios. With the station provider, the bridge loads the user's actual
"Made for you" playlists (Daily Mix 1 to 6, Discover Weekly, Release Radar) through its session; the
Web API blocks these for new apps. The spike confirms access. Without the provider, or if access
fails, Daily mixes keep today's seed-song radios.

User-owned sources in mixtapes (my playlists, my albums, liked songs) keep reading the user's own
content through the Web API: they are inputs, not recommendations.

## Setting

- New field `rec_provider` in `AppSettings` and `settings.json`: `auto` (default, decided),
  `builtin`, `spotify`.
- Settings shows a three-way choice: "Automatic", "Built-in engine", "Spotify radio". When the bridge
  is not built, "Spotify radio" is shown disabled with a one-line reason. When it is built but not
  signed in, choosing it offers the existing sign-in.
- Android mirrors the same setting in its Compose settings screen through the JNI snapshot.

## Settings page sections

Today `settings_scene.c` places every card at a hard-coded vertical offset. Plan:

1. Replace offsets with a small table of rows (section header, toggle card, action row, choice row)
   and one layout pass that assigns rects and hit areas from it. Drawing reads the same table.
2. Sections, in order:
   - **Playback**: autoplay song radio from search.
   - **Recommendations**: provider choice, refresh Daily mixes / playlists / songs / all.
   - **Lyrics**: auto-hide player bar in fullscreen lyrics.
   - **Spotify connections**: Listening activity and the bridge sign-in (shared by Spotify radio).
3. Section headers use existing typography and palette tokens only; no new colors, no new timers.
4. Interaction and draw tests cover the new layout (hit areas, scroll extent, sections visible).
5. Android: group the Compose settings into the same four sections.

## Phases

| Phase | Work | Exit check |
| --- | --- | --- |
| 0 | Engine fixes (done) | Live probe: 1.3 s mean, no repeats |
| 1 | Move crawl behind `RecProvider`, no behavior change | Characterization tests first, then identical ranked output for fixed pools |
| 2 | Settings sections plus `rec_provider` setting (only built-in selectable) | Draw and interaction tests; Android parity |
| 3 | Rename bridge to `spotify_bridge`; station spike; check access to "Made for you" playlists | Same 10 seeds: time and quality vs Phase 0; go or no-go |
| 4 | Station provider for song radio, autoplay, Daily/Discover mixes, with fallback | Probe with provider on, off, and bridge missing |
| 5 | Mixtape and home suggestions via per-seed stations | 3-seed mix compared against crawl |
| 6 | Android wiring and docs (`FEATURES.md`, `BUILDING.md`) | Android build and snapshot tests |

Phase 1 follows `docs/MODULARIZATION.md`: tests first, behavior-preserving move second. It also gives
`api_radio.c` (now about 660 lines) a natural split: crawl code moves into the crawl provider file.

## Risks

- **Terms of service**: stations use Spotify's internal API, a gray area. Same category as Listening
  Activity, which the project already ships behind an opt-in.
- **Breakage**: Spotify can change internal endpoints without notice. Fallback keeps radio working.
- **Reach**: only users who build the bridge and sign in get stations. The built-in engine must stay
  good, so its improvements continue (next: penalize giant generic "hits" playlists, catch translated
  titles like "Claro de luna").
- **Testing**: no live calls in CI. Parsers get fixture JSON tests; live checks use the opt-in probe.

## Decisions

1. Default provider: Automatic.
2. Daily mixes: do what Spotify does (the user's real "Made for you" playlists when available).
3. Rename the bridge to `spotify_bridge`.
