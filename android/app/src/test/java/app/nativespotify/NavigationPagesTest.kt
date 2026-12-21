package app.nativespotify

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class NavigationPagesTest {
    @Test
    fun keepAwakeOnlyForVisibleFullLyrics() {
        assertTrue(showingLyrics("Lyrics", false, ""))
        assertTrue(showingLyrics("Home", true, "Lyrics"))
        assertFalse(showingLyrics("Home", false, "Lyrics"))
        assertFalse(showingLyrics("Home", true, ""))
        assertFalse(showingLyrics("Lyrics", true, "Queue"))
    }

    @Test
    fun navigationKeysSurviveBackAndSeparateNewEntriesAtTheSameDepth() {
        val album = Destination("Collection", "open", "album", entry = 1)
        val artist = Destination("Artist", "open", "artist", entry = 2)
        val stack = listOf(album, artist)
        val restored = decodeStacks(encodeStacks(mapOf("Library" to stack))).getValue("Library")
        val key = Nav("Library", 1, album).stateKey

        assertEquals(key, Nav("Library", 1, restored.dropLast(1).last()).stateKey)
        assertNotEquals(key, Nav("Library", 2, artist).stateKey)
        assertNotEquals(key, Nav("Library", 1, album.copy(entry = 3)).stateKey)
        assertNotEquals(Nav("Library", 0, null).stateKey, Nav("Home", 0, null).stateKey)
    }

    @Test
    fun oldStacksKeepDistinctPositions() {
        val stack = decodeStacks("""{"Home":[{"screen":"Collection"},{"screen":"Collection"}]}""").getValue("Home")
        assertNotEquals(Nav("Home", 1, stack.first()).stateKey, Nav("Home", 2, stack.last()).stateKey)
    }

    @Test
    fun restoreWaitsForMatchingRowsAndLoadsOnlyMissingPages() {
        val first = ListState(loaded = true, more = true, count = 50)

        assertEquals(RestoreStep.Wait, restoreStep(74, first, current = false, paged = true))
        assertEquals(RestoreStep.Wait, restoreStep(74, ListState(loading = true), true, true))
        assertEquals(RestoreStep.LoadMore, restoreStep(74, first, true, true))
        assertEquals(RestoreStep.Wait, restoreStep(74, first.copy(loading = true), true, true))
        assertEquals(RestoreStep.Show, restoreStep(74, first.copy(count = 100), true, true))
        assertEquals(RestoreStep.Show, restoreStep(74, first, true, false))
    }

    @Test
    fun failedPageOrShortenedListDoesNotLoop() {
        val page = ListState(loaded = true, more = true, count = 50)

        assertEquals(RestoreStep.Show, restoreStep(88, page, true, true, requestedCount = 50))
        assertEquals(RestoreStep.Show, restoreStep(88, page.copy(more = false), true, true))
    }
}
