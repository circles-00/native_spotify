package app.nativespotify

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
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
        assertEquals("spotify:track:42qNWdLKCI41S4uzfamhFM", match.spotifyUri)
    }

    @Test
    fun emptyResponseParsesRetryMetadata() {
        val outcome = parseShazamOutcome("""{"matches":[],"tagid":"abc-123","retryms":5000}""")
        assertNull(outcome.match)
        assertEquals("abc-123", outcome.tagId)
        assertEquals(5000, outcome.retryMs)
    }

    @Test
    fun firstCheckpointFiresEarlyWhenPeaksReadyAndFallsBackToForceMs() {
        val first = shazamCheckpoints.first()
        assertFalse(isCheckpointReady(first, processedMs = 1_050, peakCount = 30))
        assertFalse(isCheckpointReady(first, processedMs = 1_150, peakCount = 5))
        assertTrue(isCheckpointReady(first, processedMs = 1_150, peakCount = 10))
        assertTrue(isCheckpointReady(first, processedMs = 1_350, peakCount = 0))
    }

    @Test
    fun notificationArtworkDownsizesMzStaticThumbnails() {
        assertEquals(
            "https://is1-ssl.mzstatic.com/image/thumb/Music/1234/256x256bb.jpg",
            notificationArtworkUrl("https://is1-ssl.mzstatic.com/image/thumb/Music/1234/1400x1400bb.jpg"),
        )
        assertEquals(
            "https://i.scdn.co/image/ab67616d0000b273abcdef",
            notificationArtworkUrl("https://i.scdn.co/image/ab67616d0000b273abcdef"),
        )
        assertEquals("", notificationArtworkUrl(""))
    }

    @Test
    fun lateCheckpointsUseTrailingWindows() {
        assertTrue(shazamCheckpoints.last().windowMs in 8_000..11_000)
        assertEquals(0, shazamCheckpoints.first().windowMs)
    }

    @Test
    fun parsesPackedNativeSignature() {
        val packed = "2000|data:audio/vnd.shazam.sig;base64,AAAA"
        val parsed = parsePackedSignature(packed)
        assertNotNull(parsed)
        assertEquals(2000, parsed!!.first)
        assertEquals("data:audio/vnd.shazam.sig;base64,AAAA", parsed.second)

        assertNull(parsePackedSignature(null))
        assertNull(parsePackedSignature("0|data:audio/vnd.shazam.sig;base64,AAAA"))
        assertNull(parsePackedSignature("2000|invalid"))
    }

    @Test
    fun upsertReplacesExistingMatchInPlaceWithoutDuplicating() {
        val initial = ShazamMatch("k-1", "Duvet", "bôa", "Twilight", "", "", 1000L)
        val other = ShazamMatch("k-2", "Other", "Artist", "", "", "", 900L)
        val resolved = initial.copy(spotifyUri = "spotify:track:42qNWdLKCI41S4uzfamhFM")

        val updated = upsertShazamHistory(listOf(initial, other), resolved)
        assertEquals(2, updated.size)
        assertEquals("spotify:track:42qNWdLKCI41S4uzfamhFM", updated[0].spotifyUri)
        assertEquals("k-2", updated[1].id)
    }

    @Test
    fun resultDeliveryAvoidsDoubleHapticsInBackground() {
        assertEquals(
            ShazamResultAction.BackgroundMatchNotification,
            planShazamResultDelivery(
                matched = true,
                appForeground = false,
                identifyScreenVisible = false,
                canPostNotifications = true,
            ),
        )
        assertEquals(
            ShazamResultAction.BackgroundNoMatchNotification,
            planShazamResultDelivery(
                matched = false,
                appForeground = false,
                identifyScreenVisible = false,
                canPostNotifications = true,
            ),
        )
        assertEquals(
            ShazamResultAction.None,
            planShazamResultDelivery(
                matched = true,
                appForeground = false,
                identifyScreenVisible = false,
                canPostNotifications = false,
            ),
        )
        assertEquals(
            ShazamResultAction.ForegroundBannerWithHaptic,
            planShazamResultDelivery(
                matched = true,
                appForeground = true,
                identifyScreenVisible = false,
                canPostNotifications = true,
            ),
        )
        assertEquals(
            ShazamResultAction.ForegroundHapticOnly,
            planShazamResultDelivery(
                matched = true,
                appForeground = true,
                identifyScreenVisible = true,
                canPostNotifications = true,
            ),
        )
        assertEquals(
            ShazamResultAction.ForegroundHapticOnly,
            planShazamResultDelivery(
                matched = false,
                appForeground = true,
                identifyScreenVisible = false,
                canPostNotifications = true,
            ),
        )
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
