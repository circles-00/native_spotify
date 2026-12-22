package app.nativespotify

import java.time.Instant
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ShazamPlaylistTest {
    private val firstTrackId = "4uLU6hMCjMI75M1A2tKUQC"
    private val secondTrackId = "1301WleyT98MSxVHPZCA6M"
    private val playlistId = "37i9dQZF1DXcBWIGoYBM5M"

    @Test
    fun parsesPlaylistEntriesUsingAddedAtAndSkipsNonTracks() {
        val json = """
            {
              "items": [
                {
                  "added_at": "2026-12-21T10:30:00Z",
                  "item": {
                    "id": "$firstTrackId",
                    "uri": "spotify:track:$firstTrackId",
                    "type": "track",
                    "name": "Let Down",
                    "artists": [ { "name": "Radiohead" } ],
                    "album": {
                      "name": "OK Computer",
                      "images": [ { "url": "https://i.scdn.co/image/large" } ]
                    }
                  }
                },
                {
                  "added_at": "2026-12-20T09:00:00Z",
                  "track": {
                    "id": "$secondTrackId",
                    "name": "Legacy Entry",
                    "artists": [ { "name": "Artist A" }, { "name": "Artist B" } ]
                  }
                },
                {
                  "added_at": "2026-12-19T08:00:00Z",
                  "item": { "uri": "spotify:local:Artist:Album:Song:100", "name": "Local", "is_local": true }
                },
                {
                  "added_at": "2026-12-19T08:00:00Z",
                  "item": { "uri": "spotify:episode:4uLU6hMCjMI75M1A2tKUQC", "type": "episode", "name": "Podcast" }
                }
              ]
            }
        """.trimIndent()

        val entries = parseShazamPlaylistEntries(json, offset = 10)
        val addedMs = Instant.parse("2026-12-21T10:30:00Z").toEpochMilli()

        assertEquals(2, entries.size)
        assertEquals(10, entries[0].position)
        assertEquals("$firstTrackId-$addedMs-10", entries[0].match.id)
        assertEquals("Let Down", entries[0].match.title)
        assertEquals("Radiohead", entries[0].match.artist)
        assertEquals("OK Computer", entries[0].match.album)
        assertEquals("https://i.scdn.co/image/large", entries[0].match.artwork)
        assertEquals("spotify:track:$firstTrackId", entries[0].match.spotifyUri)
        assertEquals(addedMs, entries[0].match.timestampMs)

        assertEquals(11, entries[1].position)
        assertEquals("Artist A, Artist B", entries[1].match.artist)
        assertEquals("spotify:track:$secondTrackId", entries[1].match.spotifyUri)
    }

    @Test
    fun parsesOffsetTimestampsAndRejectsBadUris() {
        val utc = parseSpotifyTimestampMs("2026-12-21T10:30:00Z")
        assertEquals(utc, parseSpotifyTimestampMs("2026-12-21T12:30:00+02:00"))
        assertEquals(utc, parseSpotifyTimestampMs("2026-12-21T10:30:00.000Z"))
        assertEquals(0L, parseSpotifyTimestampMs("not a date"))
        assertEquals("$firstTrackId", spotifyTrackIdFromUri("spotify:track:$firstTrackId"))
        assertNull(spotifyTrackIdFromUri("spotify:track:short"))
        assertNull(spotifyTrackIdFromUri("spotify:album:$firstTrackId"))
    }

    @Test
    fun findsOwnedPlaylistByNameOnly() {
        val json = """
            {
              "items": [
                { "id": "1111111111111111111111", "name": "Shazam History", "owner": { "id": "someone_else" } },
                { "id": "2222222222222222222222", "name": "Another Playlist", "owner": { "id": "legacy_user-1" } },
                { "id": "$playlistId", "name": "Shazam History", "owner": { "id": "legacy_user-1" } }
              ]
            }
        """.trimIndent()

        assertEquals(SHAZAM_PLAYLIST_NAME, "Shazam History")
        assertEquals(playlistId, findOwnedPlaylistId(json, "legacy_user-1"))
        assertNull(findOwnedPlaylistId(json, "different_user"))
        assertNull(findOwnedPlaylistId("""{"items":[]}""", "legacy_user-1"))
    }

    @Test
    fun parsesCurrentUserPlaylistAndSnapshotIds() {
        assertEquals("legacy_user-1", parseCurrentUserId("""{"id":"legacy_user-1"}"""))
        assertNull(parseCurrentUserId("""{"id":"bad id"}"""))
        assertEquals(playlistId, parsePlaylistId("""{"id":"$playlistId"}"""))
        assertNull(parsePlaylistId("""{"id":"short"}"""))
        assertEquals("snapshot-123", parseSnapshotId("""{"snapshot_id":"snapshot-123"}"""))
        assertNull(parseSnapshotId("""{}"""))
    }

    @Test
    fun buildsDeterministicPrivatePlaylistAndItemBodies() {
        val create = JSONObject(shazamPlaylistCreateBody())
        assertEquals("Shazam History", create.getString("name"))
        assertFalse(create.getBoolean("public"))
        assertFalse(create.getBoolean("collaborative"))
        assertTrue(create.getString("description").isNotBlank())

        val uri = "spotify:track:$firstTrackId"
        val add = JSONObject(shazamPlaylistAddBody(uri))
        assertEquals(0, add.getInt("position"))
        assertEquals(uri, add.getJSONArray("uris").getString(0))

        // The current items endpoint removes by URI only.
        val remove = JSONObject(shazamPlaylistRemoveBody(uri, 3, "items", "snapshot-123"))
        val item = remove.getJSONArray("items").getJSONObject(0)
        assertEquals(uri, item.getString("uri"))
        assertFalse(item.has("positions"))
        assertEquals("snapshot-123", remove.getString("snapshot_id"))

        // The legacy tracks endpoint is position-aware and needs the snapshot.
        val legacy = JSONObject(shazamPlaylistRemoveBody(uri, 3, "tracks", "snapshot-123"))
        assertTrue(legacy.has("tracks"))
        assertFalse(legacy.has("items"))
        assertEquals(3, legacy.getJSONArray("tracks").getJSONObject(0).getJSONArray("positions").getInt(0))
        assertEquals("snapshot-123", legacy.getString("snapshot_id"))
    }

    @Test
    fun matchesRecognizedTrackToPlaylistEntryByUriAndTime() {
        val addedMs = Instant.parse("2026-12-22T10:00:00Z").toEpochMilli()
        val entry = ShazamMatch(
            id = "$firstTrackId-$addedMs-0",
            title = "Let Down",
            artist = "Radiohead",
            album = "",
            artwork = "",
            spotifyUri = "spotify:track:$firstTrackId",
            timestampMs = addedMs,
        )
        val recognized = entry.copy(
            id = "shazam-123",
            timestampMs = addedMs - 1_500,
        )

        assertEquals(entry, findShazamHistoryMatch(listOf(entry), recognized))
        assertNull(
            findShazamHistoryMatch(
                listOf(entry),
                recognized.copy(spotifyUri = "spotify:track:$secondTrackId"),
            ),
        )
        assertNull(findShazamHistoryMatch(listOf(entry), recognized.copy(timestampMs = addedMs - 120_000)))

        val entries = listOf(ShazamPlaylistEntry(entry, 4))
        assertEquals(4, findShazamPlaylistEntry(entries, recognized)?.position)
    }

    @Test
    fun findsOwnedPlaylistInSpclientRootlist() {
        val json = """
            {
              "user": "legacy_user-1",
              "playlists": [
                { "id": "1111111111111111111111", "name": "Shazam History", "ownerId": "someone_else", "public": false },
                { "id": "2222222222222222222222", "name": "Other", "ownerId": "legacy_user-1", "public": true },
                { "id": "$playlistId", "name": "Shazam History", "ownerId": "legacy_user-1", "public": false }
              ]
            }
        """.trimIndent()

        assertEquals(playlistId, findSpclientShazamPlaylist(json))
        assertNull(findSpclientShazamPlaylist("""{"user":"","playlists":[]}"""))
        assertNull(findSpclientShazamPlaylist("""{"user":"legacy_user-1","playlists":[]}"""))
        assertNull(findSpclientShazamPlaylist("not json"))
    }

    @Test
    fun parsesSpclientPlaylistPageWithTimestampsAndPositions() {
        val json = """
            {
              "revision": "00ab",
              "total": 3,
              "scanned": 3,
              "items": [
                {
                  "id": "$firstTrackId", "title": "Let Down", "artist": "Radiohead",
                  "album": "OK Computer", "artwork": "https://i.scdn.co/image/large",
                  "timestampMs": 1766405400000, "position": 0
                },
                {
                  "id": "$secondTrackId", "title": "Repeat", "artist": "Artist A",
                  "album": "", "artwork": "", "timestampMs": 1766319000000, "position": 2
                },
                { "id": "short", "title": "Broken", "timestampMs": 1, "position": 3 }
              ]
            }
        """.trimIndent()

        val page = parseSpclientPlaylistPage(json)

        assertEquals(3, page?.total)
        assertEquals(3, page?.scanned)
        assertEquals(2, page?.entries?.size)
        assertEquals(0, page?.entries?.get(0)?.position)
        assertEquals("Let Down", page?.entries?.get(0)?.match?.title)
        assertEquals("Radiohead", page?.entries?.get(0)?.match?.artist)
        assertEquals(1766405400000L, page?.entries?.get(0)?.match?.timestampMs)
        assertEquals("$firstTrackId-1766405400000-0", page?.entries?.get(0)?.match?.id)
        assertEquals(2, page?.entries?.get(1)?.position)
        assertNull(parseSpclientPlaylistPage("""{}"""))
    }

    @Test
    fun groupsPlaylistEntriesByAddedAtDate() {
        val now = Instant.parse("2026-12-22T12:00:00Z").toEpochMilli()
        val items = parseShazamPlaylistItems(
            """
                {
                  "items": [
                    {
                      "added_at": "2026-12-22T10:00:00Z",
                      "item": { "id": "$firstTrackId", "name": "Today Song", "type": "track" }
                    },
                    {
                      "added_at": "2026-12-21T10:00:00Z",
                      "item": { "id": "$secondTrackId", "name": "Yesterday Song", "type": "track" }
                    }
                  ]
                }
            """.trimIndent(),
        )

        val groups = groupShazamByDate(items, nowMs = now)
        assertEquals(2, groups.size)
        assertEquals("Today", groups[0].first)
        assertEquals("Today Song", groups[0].second.single().title)
        assertEquals("Yesterday", groups[1].first)
        assertEquals("Yesterday Song", groups[1].second.single().title)
    }
}
