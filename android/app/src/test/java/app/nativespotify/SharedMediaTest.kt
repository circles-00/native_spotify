package app.nativespotify

import java.time.Instant
import java.time.YearMonth
import java.time.ZoneOffset
import kotlinx.coroutines.runBlocking
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test

class SharedMediaTest {
    private val id = "1234567890123456789012"
    private val song = "spotify:track:$id"

    private fun share(type: String, date: String) =
        DirectMessage(date, "user", false, Instant.parse(date).toEpochMilli(), "", "spotify:$type:$id")

    @Test
    fun groupedByLocalMonthWithFiltersAndBothSortOrders() {
        val first = share("track", "2026-01-01T00:05:00Z")
        val second = share("episode", "2026-01-20T00:00:00Z")
        val third = share("show", "2026-01-21T00:00:00Z")
        val zone = ZoneOffset.ofHours(-1)
        val messages = listOf(second, first, third, first.copy(uri = "", text = "Hello"))

        assertEquals(listOf(YearMonth.of(2026, 1), YearMonth.of(2025, 12)),
            groupedShares(messages, null, true, zone).keys.toList())
        assertEquals(listOf(first), groupedShares(messages, "Songs", true, zone).values.flatten())
        assertEquals(listOf(third, second), groupedShares(messages, "Podcasts", true, zone).values.flatten())
        assertEquals(listOf(first, second, third), groupedShares(messages, null, false, zone).values.flatten())
        assertTrue(groupedShares(messages, "Artists", false, zone).isEmpty())
    }

    @Test
    fun songCarriesRealMetadataIntoPlayback() {
        val result = JSONObject().put("uri", song).put("title", "Title").put("artist", "Artist")
            .put("artwork", "art").put("album_id", id).put("duration_ms", 1234)
        val media = requireNotNull(parsePreview(result))
        val item = requireNotNull(media.item())

        assertEquals(song, item.uri)
        assertEquals("Artist", item.detail)
        assertEquals("art", item.artwork)
        assertEquals(id, item.albumId)
        assertEquals(1234, item.durationMs)
        assertTrue(item.playable)
        assertNull(shareKind("spotify:track:invalid"))
        assertNull(shareKind("spotify:user:$id"))
    }

    @Test
    fun previewsAreRequestedOncePerUriAndClearedWhenLeaving() = runBlocking {
        var batches = 0
        val messages = Messages(2, this) { _, body ->
            when (body.getString("op")) {
                "history" -> JSONObject().put("messages", JSONArray().apply {
                    for (i in 1..2) {
                        put(JSONObject().put("id", i.toString()).put("mine", true).put("uri", song))
                    }
                })
                "previews" -> {
                    batches++
                    assertEquals(1, body.getJSONArray("uris").length())
                    JSONObject().put("items", JSONArray().put(JSONObject().put("uri", song).put("title", "Title")))
                }
                else -> error("Unexpected operation")
            }
        }

        messages.open(Conversation("chat", "Friend"))
        messages.load()
        messages.load()
        assertEquals(1, batches)
        assertEquals("Title", messages.previews[song]?.title)
        assertEquals(2, messages.history.size)
        messages.sharesVisible = true
        messages.open()
        assertTrue(messages.previews.isEmpty())
        assertFalse(messages.sharesVisible)
    }
}
