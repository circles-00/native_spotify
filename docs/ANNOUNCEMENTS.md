# Publishing an announcement

[Back to README](../README.md)

Edit [announcements.json](../announcements.json) on `main`. The app reads the public file directly from GitHub. A push changing only that file runs validation and skips the release workflow. Clients need a build with banner support once.

## Publish a warning

1. Open [the feed on GitHub](https://github.com/circles-00/native_spotify/edit/main/announcements.json). For a new incident, add an object to the array and keep any other active announcements.
2. Give it a unique ID, a short message, the affected builds and a UTC expiry. Replace the example dates and versions before publishing.
3. Run `python3 scripts/check_announcements.py` from the repository root or open a pull request and wait for **Validate announcements**. A direct push to `main` makes the file public before the check finishes.
4. Merge or commit the feed change by itself. Check the [raw file](https://raw.githubusercontent.com/circles-00/native_spotify/main/announcements.json). Allow time for GitHub caching and the app's next refresh.

```json
{
  "schema_version": 1,
  "announcements": [
    {
      "id": "lyrics-outage",
      "revision": 1,
      "severity": "warning",
      "title": "Lyrics temporarily unavailable",
      "message": "Lyrics may fail to load. Playback still works.",
      "target": {
        "platforms": ["windows", "linux"],
        "architectures": ["x86_64"],
        "min_version": "0.30.0",
        "max_version_exclusive": "0.31.0"
      },
      "starts_at": "2026-12-20T12:00:00Z",
      "expires_at": "2026-12-27T12:00:00Z",
      "dismissible": true
    }
  ]
}
```

This example targets Windows and Linux x64 builds from 0.30.0 inclusive to 0.31.0 exclusive. Android and older versions skip it.

## Targeting and display

- Omit `target` for everyone. Within a target, every supplied condition must match. Each list accepts any one of its values. Unknown target keys cause the app to skip that entry.
- Use `windows`, `linux`, or `android` in `platforms`. Use `x86_64`, `arm64`, or `other` in `architectures`. Architecture refers to the app binary.
- Both version bounds are optional. Use three numeric components without a leading `v`. The client compares numbers, so 0.10.0 follows 0.9.0.
- `starts_at` is optional and defaults to immediate display. `expires_at` is required. Use UTC timestamps in the exact format shown above. Expiry also applies offline.
- Use `info`, `warning`, or `critical`. The highest severity wins, with file order breaking ties. Only one banner appears at a time. Keep titles within 80 UTF-8 bytes and messages within 200. Use single-line plain text. The feed allows 32 entries and 64 KiB total.
- Choose an ID of 1 to 60 ASCII letters, digits, periods, underscores or hyphens. Start with revision 1. Dismissal defaults to enabled. Reserve `"dismissible": false` for urgent, time-limited notices.
- Everyone can read the feed. Keep secrets, account details and personal data out of it.

## Revise or clear

Keep the same ID and revision for a typo fix. Increment the revision to show an important update even to people who dismissed the previous message. Remove the entry when resolved. To clear everything, publish the following file.

```json
{"schema_version": 1, "announcements": []}
```

Keep the file in place. A missing file, network failure or invalid document leaves the last valid cache in effect until individual notices expire.

## Delivery and release versions

The shared core checks on the first active signed-in tick and every 30 minutes while active. It uses a public HTTPS GET without Spotify credentials. The HTTP user agent includes the app version. Platform, architecture and version matching run locally. The app data directory stores the last valid feed in `announcements.json` and the last 64 dismissed ID and revision pairs in `announcement-dismissals.txt`. These files are shared across accounts on that installation.

The build workflow computes one version from Git tags and the [VERSION](../VERSION) file before building. An existing release tag on the commit wins. Otherwise the workflow uses the file as a minimum and advances the latest release by one minor version when needed. The same number drives targeting, CMake and package metadata, Windows file and product versions, the Android version name, HTTP user agents and the release tag and asset names. Android's upgrade code is major × 1,000,000 + minor × 1,000 + patch. Keep minor and patch below 1,000.

Local builds default to `VERSION`. To reproduce a release, pass `-DNATIVE_VERSION=0.30.0` to CMake or `-PreleaseVersion=0.30.0` to Gradle. For forks, set the CMake cache variable `ANNOUNCEMENT_URL` to the fork's raw GitHub URL. Android restricts public feed requests to `raw.githubusercontent.com`.
