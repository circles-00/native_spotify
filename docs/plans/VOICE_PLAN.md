<!--
  KEEP THIS FILE. Agents and automated cleanups must NOT delete, move, or rename
  this plan, even if it looks stale or unreferenced. Only the project owner may
  remove it. Update the Status section instead of deleting.
-->

# Android Voice Control Plan (no LLM)

> **Do not delete.** This plan is kept on purpose by the project owner. Agents
> may update it (for example, mark steps done), but must not remove it.

## Status

Not started. Planned, not scheduled. Android only; desktop and iOS are out of
scope for now (see "Later" at the end).

## Goal

Hands-free control while driving: search and play songs, playlists, albums and
artists, plus transport commands, with spoken confirmations. No LLM and no
bundled speech models. Speech-to-text and text-to-speech come from Android
system services or from the car/assistant; intent parsing is a deterministic
rule parser in the shared C core.

## Research and Decisions

### Why no LLM is needed

A driving command set is small and predictable. Speech-to-text, a rule-based
parser with fuzzy name matching against the user's library, a Spotify search
fallback, and a short spoken confirmation cover it.

### Speech engines considered

| Option | Size added | Verdict |
|---|---|---|
| Android system `SpeechRecognizer` + `TextToSpeech` | ~0 | **Chosen** for in-app push-to-talk |
| Google Assistant / Android Auto via `onPlayFromSearch` | ~0 | **Chosen** for the car (wheel button, no app mic) |
| sherpa-onnx (offline STT, keyword spotting, Piper/Kokoro TTS, C API) | 20 to 100 MB models, similar RAM while active | Rejected: too large |
| Vosk (Kaldi based, offline) | tens of MB | Rejected: size, lower accuracy |
| PocketSphinx + grammar | 5 to 30 MB | Kept as a desktop (Linux) option only |
| Windows SAPI 5 (STT with grammar + TTS) | ~0 | Kept as a desktop (Windows) option only |

RAM figures are estimates, not measured. Models could be loaded only during
push-to-talk and freed afterwards.

### Steering-wheel buttons

- Next/previous/play buttons arrive over Bluetooth (AVRCP) as media button
  events and already reach the existing `MediaSession` callbacks.
- The voice button opens the phone assistant (Google Assistant/Gemini, or via
  Android Auto). The assistant does the listening and hands the query text to
  the app through `onPlayFromSearch`. Behavior on plain Bluetooth varies by car.

### iOS (parked)

- Kotlin Multiplatform plus Compose Multiplatform could share UI and logic, and
  can call `SFSpeechRecognizer` (with `contextualStrings`) and
  `AVSpeechSynthesizer` directly. iOS 26 `SpeechAnalyzer` is a newer option
  (availability unverified).
- Blocker is playback, not voice. Spotify docs list iOS Safari as supported by
  the Web Playback SDK, but developer reports show WKWebView playback stopping
  in the background and device/version specific failures.
- Fallbacks: Spotify iOS SDK (App Remote, controls the installed Spotify app,
  physical device only) or Web API Connect control of another device.
- First step if revisited: a one-day WKWebView background-audio test.

### Sources

- [Android Auto: support voice actions](https://developer.android.com/training/cars/media/voice-actions)
- [Google Assistant and media apps](https://developer.android.com/media/implement/assistant)
- [SpeechRecognizer reference](https://developer.android.com/reference/android/speech/SpeechRecognizer)
- [sherpa-onnx docs](https://k2-fsa.github.io/sherpa/onnx/)
- [Web Playback SDK docs](https://developer.spotify.com/documentation/web-playback-sdk)
- [Web Playback SDK inside WKWebView on iOS](https://community.spotify.com/t5/Spotify-for-Developers/Web-Playback-SDK-behavior-inside-WKWebView-on-iOS/td-p/7456028)
- [Spotify iOS SDK](https://developer.spotify.com/documentation/ios)

## Input Paths

| Path | Who listens | What reaches the app |
|---|---|---|
| Car steering-wheel next/prev/play buttons (Bluetooth AVRCP) | car | `MediaSession` transport callbacks (already work) |
| Car steering-wheel voice button, "Hey Google, play X on <app>" | Google Assistant / Gemini | `onPlayFromSearch(query, extras)` |
| Android Auto voice and browse UI | Android Auto + Assistant | `onPlayFromSearch`, `onPlayFromMediaId`, `onSearch` |
| In-app push-to-talk (mic button, Quick Settings tile) | on-device `SpeechRecognizer` | raw text into the same core command |

Every path ends in one core entry point, so behavior is identical.

## Current State

- `PlaybackService.kt` (406 LOC) owns a framework `android.media.session.MediaSession`
  with play/pause/next/previous/seek callbacks. No `MediaBrowserService`, no
  search callbacks, no `ACTION_PLAY_FROM_SEARCH` in the playback state.
- No `androidx.media` or Media3 dependency.
- `RECORD_AUDIO` and a `microphone` foreground service already exist for Shazam
  (`ShazamService.kt`, `ShazamTileService`), a working model for mic handling and
  for starting `Core` from a service.
- `app_search()` (`src/core/app_navigation.c`) drives the visible search screen.
  Voice needs a headless resolve that does not clobber the UI.
- Known hazard: `PlaybackService.kt` notes that Chromium WebView manages audio
  focus and requesting focus pauses playback. TTS also takes audio focus.

## Phase 0: Spikes (answer before building)

1. **Assistant routing.** Does Google Assistant or Gemini on the owner's phone
   route "play X on <app>" to a sideloaded app that declares
   `MEDIA_PLAY_FROM_SEARCH`? Throwaway build that logs the query.
2. **Audio focus.** Speak with `TextToSpeech` while the WebView plays. Does
   playback pause, duck, or stop for good? Decides the pause/speak/resume policy.
3. **On-device recognizer.** `SpeechRecognizer.isOnDeviceRecognitionAvailable()`
   and `checkRecognitionSupport()` for the owner's language on the owner's phone.
   Check whether biasing strings are supported on the installed recognizer.
4. **Background mic start.** Can a mic session start from a Quick Settings tile or
   a media button event while the app is in the background on Android 14+?

## Phase 1: Core Intent Parser (`src/core/voice_intent.c/.h`)

Pure function, no I/O: normalized text in, `VoiceIntent` out.

- Normalize: lowercase, strip punctuation, collapse spaces, drop fillers
  ("please", "can you", "hey", "i want to", "put on").
- Commands (first version):
  - Transport: `play`, `pause`, `stop`, `resume`, `next|skip`, `previous|go back`,
    `restart song`, `shuffle on|off`, `repeat on|off`, `volume up|down|<n>`.
  - Info: `what's playing|what song is this` (reply only).
  - Library: `like this song`, `add this to <playlist>`.
  - Play: `play [the] playlist <name>`, `play [the] album <name> [by <artist>]`,
    `play [songs|music] by <artist>`, `play <track> by <artist>`,
    `play [my] liked songs`, `play radio for this song|<artist>`,
    `play something|play music` (empty query), `play <anything>`.
  - Queue: `queue|add to queue <track> [by <artist>]`.
- Not supported by voice: remove, delete, sign out, disconnect (they require a
  confirmation dialog per `AGENTS.md`).
- Output: kind, slots (`name`, `artist`, `number`), and the original text.
- Tests: table-driven `ctest` cases, phrase in, intent out, including mis-hearings
  and Android Auto style queries plus extras (`EXTRA_MEDIA_FOCUS`,
  `EXTRA_MEDIA_ARTIST`, `EXTRA_MEDIA_ALBUM`, `EXTRA_MEDIA_PLAYLIST`).

## Phase 2: Core Resolver and Command (`src/core/app_voice.c`)

`bool app_voice_command(const char *text, const VoiceHints *hints)`

1. Parse with Phase 1. Transport intents map to existing `app_action()` values.
2. Resolve names locally first: playlists, liked songs, followed artists, saved
   albums, recent history. Fuzzy score with token-set similarity plus
   Jaro-Winkler; accept above a threshold, prefer exact type when the intent
   names one.
3. Fall back to a headless Spotify search on a worker lane (reuse
   `api_catalog.c`, do not touch the visible search view). Take the top result
   of the requested type.
4. Play via the existing play paths (`app_play_track`, `app_open_item` + play,
   `app_play_collection`, `app_start_radio`).
5. Publish a `VoiceReply` in the snapshot: text to speak ("Playing Chill Vibes",
   "Couldn't find Foo, playing Food by Bar instead", "Nothing found for Foo"),
   plus success flag. Never include tokens or raw API errors.
6. Empty query: resume last context, else liked songs shuffled.

Tests: resolver against a fake library and fake search results.

## Phase 3: Android Bridge

- `NativeCore.voiceCommand(text, focus, artist, album, playlist): Boolean` in
  `bridge_playback.c` (or a new `bridge_voice.c` if it grows).
- `VoiceReply` exposed through the snapshot (`bridge_snapshot.c`, `Core.kt`).
- `CoreSnapshotTest.kt` coverage for the new field.

## Phase 4: MediaSession Search (wheel voice button, Assistant)

New `MediaCallbacks.kt` (keep `PlaybackService.kt` under 500 LOC):

- `onPlayFromSearch(query, extras)`: set state `STATE_CONNECTING`, call
  `Core.voiceCommand`, then reply via TTS (Phase 6).
- `onPlayFromMediaId(id, extras)`: play a browse-tree item (Phase 5).
- `onSetShuffleMode`, `onSetRepeatMode`, `onCustomAction` (like, radio).
- Advertise `ACTION_PLAY_FROM_SEARCH`, `ACTION_PLAY_FROM_MEDIA_ID`,
  `ACTION_PREPARE_FROM_SEARCH`, shuffle and repeat in `PlaybackState`.
- Manifest: `MEDIA_PLAY_FROM_SEARCH` intent filter (a small trampoline activity
  or the service) that forwards to the same command.
- Cold start: if the process is cold, `Core.start`, connect, start the playback
  engine, then run the command once the engine reports ready.

## Phase 5: Android Auto (`MediaBrowserService`)

- Turn `PlaybackService` into, or pair it with, a framework
  `android.service.media.MediaBrowserService` exposing the session token. Decide
  in Phase 0 whether to stay on framework APIs (no new dependency) or adopt
  `androidx.media` / Media3; framework APIs are preferred.
- Browse tree: Recent, Playlists, Liked Songs, Made For You / custom mixes.
  Small pages, artwork via content URIs or bitmaps.
- `onSearch` for the Auto search screen, backed by the headless search.
- `res/xml/automotive_app_desc.xml` and the `com.google.android.gms.car.application`
  meta-data.
- Caller validation in `onGetRoot` (Android Auto, Assistant, system UI, self).
- Sideloaded builds require Android Auto developer settings with "Unknown
  sources" enabled.

## Phase 6: Spoken Replies (`VoiceSpeaker.kt`)

- System `TextToSpeech`, lazily created, released after idle.
- Audio attributes `USAGE_ASSISTANT` (or navigation guidance) so it routes to the
  car over Bluetooth.
- Focus policy from spike 2. Default: pause, speak, resume only if it was playing.
- Speak only short, fixed templates from `VoiceReply`.
- Settings: "Spoken confirmations" on/off, "Announce track on voice commands only".

## Phase 7: In-app Push-to-talk (`VoiceListener.kt`)

- On-device `SpeechRecognizer` when available, else the default recognizer
  (warn that it may use the network), behind a setting "Offline only".
- Pass playlist and artist names as biasing strings where supported.
- Flow: pause playback, short earcon, listen, show partial text, send final text
  to `Core.voiceCommand`, speak reply, resume.
- Triggers: mic button on Now Playing and mini player (palette tokens only, no
  hardcoded colors), a "Voice command" Quick Settings tile modeled on
  `ShazamTileService`, and a launcher shortcut.
- Use the existing `microphone` foreground service pattern if listening must
  continue after the UI goes to background.

## Phase 8: Verification

- `ctest --output-on-failure -V` for parser and resolver.
- Kotlin unit tests for extras mapping and snapshot reply.
- Manual checklist on a real phone and car, recorded separately from build
  evidence: wheel next/prev, wheel voice button, Assistant phrase, Android Auto
  browse and search, push-to-talk, TTS over Bluetooth, cold start from Auto,
  no-network behavior. Do not mark live behavior verified without this.

## Suggested Order

Phase 0 spikes, then 1 and 2 (core, fully testable), 3, 4 (biggest driving win),
6, 5, 7.

## Later

- Desktop: same core parser; platform speech adapters (Windows SAPI, Linux
  PocketSphinx + speech-dispatcher).
- iOS: blocked on playback approach (WKWebView background audio is unreliable;
  Spotify iOS App Remote is the fallback). Voice would use `SFSpeechRecognizer`,
  `AVSpeechSynthesizer`, CarPlay and Siri media intents.
