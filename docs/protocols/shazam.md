# Song identification (Shazam)

The app records a few seconds of audio, turns it into a Shazam signature
locally, and asks Shazam's private tag endpoint for a match. No audio leaves
the device, only the signature.

Code: `src/core/shazam.c` and `shazam_dsp.c` (signature, portable C),
`android/.../Shazam.kt` (capture, requests, history), `ShazamTiming.kt`
(checkpoints and rate limits), `ShazamService.kt` (foreground service).
Recognition runs on Android only.

## Audio capture

`openCapture` tries mono PCM16 sources in this order and uses the first that
opens:

1. `UNPROCESSED`, if the device supports it, with 4x gain. If it gives only
   silence for 450 ms the app falls back to the next source.
2. `VOICE_RECOGNITION`
3. `MIC`

Each source is tried at 48 kHz, then 16 kHz. Capture runs in a microphone
foreground service so it continues when the screen is off.

## Signature

The fingerprinter works at 16 kHz. 48 kHz input is decimated by 3 after a
31-tap Blackman-windowed low-pass at 6.5 kHz.

1. **Filter:** 120 Hz second-order high-pass to remove rumble.
2. **Spectrum:** 2048-sample Hann window, hop of 128 samples (8 ms), real FFT,
   power per bin.
3. **Spreading:** each bin takes the maximum of itself and the next two bins,
   then the maximum is carried back 1, 3 and 6 frames in time.
4. **Peaks:** a bin between 242 Hz and 5547 Hz is a peak when it is above
   1/64 and louder than its spread neighbours at frequency offsets 2, 3, 6, 9
   and time offsets 4 to 42 frames. Peaks are taken 45 frames behind the
   newest frame, so they need context on both sides.
5. **Refine:** magnitude is `ln(power) * 1477.3 + 6144`. The bin position is
   refined to 1/64 of a bin with a parabola through the two neighbours.
6. **Bands:** each peak goes into one of four bands: 250 to 519 Hz,
   520 to 1449 Hz, 1450 to 3499 Hz, 3500 to 5500 Hz.

When exporting, frames 44 down to 14 behind the newest are also scanned (into a
copy), so the last quarter second is not wasted. Each band keeps its newest
1024 peaks.

### Binary layout

All integers are little-endian.

| Offset | Size | Value |
| --- | --- | --- |
| 0 | 4 | Magic `0xcafe2580` |
| 4 | 4 | CRC-32 (IEEE) of everything from offset 8 |
| 8 | 4 | Body size + 8 |
| 12 | 4 | Magic `0x94119c00` |
| 16 | 12 | Zero |
| 28 | 4 | `3 << 27` (16 kHz) |
| 32 | 8 | Zero |
| 40 | 4 | Sample count + 0.24 s worth of samples |
| 44 | 4 | `(15 << 19) + 0x40000` |
| 48 | 4 | `0x40000000` |
| 52 | 4 | Body size + 8 |
| 56 | | Body: one chunk per non-empty band |

Each band chunk is a tag `0x60030040 + band`, a byte length, the peaks, and
zero padding to 4 bytes. A peak is 5 bytes: frame delta from the previous peak
(`u8`), magnitude (`u16`), refined bin (`u16`). A delta of 255 or more is
written as `0xff` followed by the absolute frame number (`u32`), then a delta
of 0.

The result is sent as a data URI:
`data:audio/vnd.shazam.sig;base64,<signature>`.

## Request

```
POST https://amp.shazam.com/discovery/v5/en/US/android/-/tag/<sessionUuid>/<requestUuid>
     ?sync=true&webv3=true&sampling=true&connected=&shazamapiversion=v3
     &sharehub=true&hubv5minorversion=v5.1&hidelb=true&video=v3
User-Agent: Dalvik/2.1.0 (Linux; U; Android 14; ...)
Content-Language: en_US
Content-Type: application/json

{
  "timestamp": <unix ms>,
  "context": {},
  "geolocation": {},
  "signature": {"uri": "data:audio/vnd.shazam.sig;base64,...", "samplems": <audio length ms>}
}
```

`sessionUuid` stays the same for one listen; `requestUuid` is new for each
attempt. Both are upper-case. No location is sent.

## Response

| Field | Use |
| --- | --- |
| `track.title`, `track.subtitle` | Song and artist. No `track` or an empty title means no match. |
| `track.images.coverarthq` (or `coverart`) | Artwork |
| `track.sections[].metadata[]` with `title` "Album" | Album name |
| `track.hub.providers[].actions[].uri` | First `spotify:track:` URI, if any |
| `track.key` | History entry ID |
| `retryms` | How long Shazam wants us to wait before the next attempt |
| `tagid` | Logged only |

When the match has no Spotify URI, the app searches the Web API
(`/v1/search?type=track&limit=1`) for "title artist" in the background and
fills it in.

## Timing

One listen lasts up to 13.2 seconds. The fingerprint keeps growing while
requests are sent at up to four checkpoints:

| Checkpoint | Sent when | Audio sent |
| --- | --- | --- |
| 1 | 1.15 s with at least 10 peaks, or 1.35 s | Everything so far |
| 2 | 4.15 s with at least 1 peak, or 4.35 s | Newest 8 s |
| 3 | 7.15 s with at least 1 peak, or 7.35 s | Newest 8 s |
| 4 | 13.2 s, or capture ended | Everything |

The first match stops capture. A checkpoint is skipped when no new peaks
arrived since the last request. Requests are one at a time, with a gap of at
least 3 seconds after a miss, or longer if `retryms` or `Retry-After` says so.
If capture is still running and more than 10.2 seconds of audio have accumulated
when checkpoint 3 can send, the app skips it to leave time for the final check.
HTTP 429 blocks requests for at least 30 seconds and ends the listen. Nothing
is sent after 18 seconds.

## Storage

Matches are saved to `shazam-history.json` in the app's private files
directory, newest first, at most 200 entries.
