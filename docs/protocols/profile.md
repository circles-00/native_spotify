# Profile

Profiles show a header with the person's name and picture, public playlists, and,
when the optional Spotify bridge is signed in, follower and following counts,
previews, and full lists. The public Web API does not list a user's followers or
who a user follows, so follower and following counts, previews, and lists only
appear while the optional Spotify bridge is signed in. The bridge uses the same
opt-in sign-in and `spclient`
tokens as Listening Activity ([listening activity](listening-activity.md)). You
can open your own profile and other people's profiles.

Code: `rust/spotify_bridge/src/profile.rs`, `src/core/spotify_bridge_profile.c`,
`src/core/app_profile_social.c`. Desktop and Android share all of it.

## Requests

All requests use the same opt-in bridge session and `spclient` tokens as Listening
Activity ([listening activity](listening-activity.md)).

| Data | Request | Response |
| --- | --- | --- |
| Profile counts and header | `GET /user-profile-view/v3/profile/<user>?market=from_token` | JSON with `name`, `image_url`, `followers_count` and `following_count` (either count can be missing or null) |
| Followers list | `GET /user-profile-view/v3/profile/<user>/followers?market=from_token` | JSON `{"profiles":[...]}` |
| Following list | `GET /user-profile-view/v3/profile/<user>/following?market=from_token` | JSON `{"profiles":[...]}` |
| Public playlists | `GET /user-profile-view/v3/profile/<user>/playlists?market=from_token` | JSON `{"public_playlists":[...],"total_public_playlists_count":...}` |

`<user>` accepts Spotify usernames and 22-character user IDs. Each profile entry
has `uri`, `name`, and optionally `image_url`. Following lists can mix artists
(`spotify:artist:<id>`) and people (`spotify:user:<user>`); playlist URIs
(`spotify:playlist:<id>`) are kept too if Spotify sends one. The
`account_id`, `color`, `followers_count`, and follow-state fields are not needed
by the app. The app keeps the returned order and caps the list at 1000 entries; that is
also the maximum spclient returns in one response (it ignores `limit` and `offset`), so
larger accounts show the first 1000 entries. All kinds are included before the cap is
applied, so artists are not dropped from the list.

The bridge returns normalized JSON:

* counts: `{"user","id","name","image","followers","following"}`
* people: `{"user","people":[{"user","name","image","kind"}]}`, where `kind` is `0`
  for a profile, `1` for an artist, and `2` for a playlist

## Counts and previews

Follower and following counts are shown only when they are known and positive.
Zero or unknown counts are hidden. Selecting a follower or following count opens
that list.

- On desktop, the profile has Followers and Following sections with grids of up to
  six cards showing a picture, name, and **Artist**, **Profile**, or **Playlist**
  label. Each section has **Show all** when previews exist. Selecting a card opens
  the artist, playlist, or profile. Without the bridge, the sections say followers
  and following are unavailable.
- On Android, connected profiles show compact Followers and Following rows with up
  to three avatars, a summary of up to three names plus "and N more" (or the total
  when no names are loaded), and **See all**. Selecting the row opens the list.
  Without the bridge, these rows are hidden and the people screen asks you to
  connect Spotify in Settings.

Profile count buttons are hidden when both counts are zero or unknown, and each
count is hidden when it is zero.

## People lists

Lists show circular avatars with names and **Artist**, **Profile**, or
**Playlist** labels. The screens show **All**, **Artists**, and **Friends**
filter pills like Spotify's following page, and only when the list contains both
artists and profiles. Filters narrow the cached list in memory without another
request, and the chosen filter is stored with the cache, restored when the list
is reopened, and kept when a refreshed list still contains both artists and
profiles; a list with only one kind falls back to **All**. Artists and playlists
open their catalog pages; profiles open their profile screen. Lists keep up to
1000 entries returned by Spotify, so larger accounts show the first 1000. Long
profile picture URLs and Facebook-linked profile pictures are supported: profile
header and avatar URLs accept Spotify and signed Facebook CDNs, with room for URLs
up to 1023 characters.

## Cache and failures

The core keeps up to four counts and four people lists in memory for five
minutes, so returning to a profile or list reuses the last answer instead of
calling spclient again. Moving back and forth reuses a fresh copy, and an older
copy stays visible while it refreshes in the background. A failed counts or
people-list request keeps the stale cached copy and backs off for 10 seconds on
a `429` response or 2 seconds on other failures, tracked per user for counts and
per user and list kind for people lists, so switching away and back still waits
it out. Reopening a failed people list during its backoff shows the cached list
and queues nothing; once the backoff expires, the next open requests immediately.
A short rate-limit message appears only when no cached copy is available. The
bridge returns `429` immediately instead of sleeping to retry, so other endpoints
and fallbacks stay responsive. A cached profile header is only drawn when its
viewed profile id matches the open profile query, so navigating between profiles
cannot show the previous account's name or picture while the new one loads.
Disconnecting the bridge clears cached counts and lists.

## Feature gating

The profile screen shows the counts and responds to clicks only when the bridge
is connected (`friends.connected` in the core and snapshot). Opening a profile
while the bridge is disconnected makes no requests and leaves the counts hidden.
Disconnecting the bridge clears the cached counts and list.

## Android behavior

Opening another person's profile on Android shows that person's name and picture,
never your own while it loads. Followers and Following pages check both the list
type and whose list it is, so moving between your own and another person's lists
or returning to a page shows the right people.

## Playlists and other profiles

Public playlists on your profile use the same list as your library when the bridge
is connected; another profile's header and public playlists come from Spotify's
profile service, with the public Web API as the fallback. If the bridge is
unavailable or a request fails, the playlist listing still falls back to the Web
API. Header and public playlist lists stay cached while moving back and forth, and
an earlier profile's header is cleared before a new one appears. Missing covers
load in the background and fill in place when ready.

Each person in either list opens their profile (name, public playlists and
counts), matching the profile screen's other-user flow. Their header and public
playlist listing come from spclient first, with the Web API as the fallback.
When spclient fails for another profile, the core records the backoff once so it
does not immediately repeat the same failing request; the last shown header is
kept when reopening that profile and cleared before a different profile renders.

## Failure handling

Any bridge error or timeout leaves the counts hidden or shows the error on an
empty list, and nothing else on the profile screen changes. The playlist
listing on the same screen still falls back to the Web API when the bridge is
unavailable.
