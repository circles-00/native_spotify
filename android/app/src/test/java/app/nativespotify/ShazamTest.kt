package app.nativespotify

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

class ShazamTest {
    @Test
    fun parsesShazamDiscoveryMatchWithSpotifyUri() {
        val json = """
            {
              "track": {
                "key": "40123456",
                "title": "Duvet",
                "subtitle": "bôa",
                "images": { "coverarthq": "https://is1-ssl.mzstatic.com/image/duvet.jpg" },
                "sections": [
                  { "metadata": [ { "title": "Album", "text": "Twilight" } ] }
                ],
                "hub": {
                  "providers": [
                    {
                      "type": "SPOTIFY",
                      "actions": [ { "uri": "spotify:track:42qNWdLKCI41S4uzfamhFM" } ]
                    }
                  ]
                }
              }
            }
        """.trimIndent()

        val match = parseShazamResponse(json, nowMs = 1_700_000_000_000L)
        assertNotNull(match)
        assertEquals("Duvet", match!!.title)
        assertEquals("bôa", match.artist)
        assertEquals("Twilight", match.album)
        assertEquals("https://is1-ssl.mzstatic.com/image/duvet.jpg", match.artwork)
        assertEquals("spotify:track:42qNWdLKCI41S4uzfamhFM", match.spotifyUri)
    }

    @Test
    fun emptyResponseReturnsNull() {
        assertNull(parseShazamResponse("""{"matches":[]}"""))
    }

    @Test
    fun groupsMatchesByTodayYesterdayAndOlderDate() {
        val now = 1_765_900_000_000L
        val oneDay = 86_400_000L
        val items = listOf(
            ShazamMatch("1", "Song A", "Artist A", "", "", "", now - 10_000L),
            ShazamMatch("2", "Song B", "Artist B", "", "", "", now - oneDay),
            ShazamMatch("3", "Song C", "Artist C", "", "", "", now - 5 * oneDay),
        )

        val groups = groupShazamByDate(items, nowMs = now)
        assertEquals(3, groups.size)
        assertEquals("Today", groups[0].first)
        assertEquals("Yesterday", groups[1].first)
        assertEquals("Song C", groups[2].second.single().title)
    }
}
