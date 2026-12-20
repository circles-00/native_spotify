package app.nativespotify

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class JamInfoTest {
    @Test
    fun jamQueueLabelsContextOnceWithOrWithoutAddedSongs() {
        val context = QueueInfo(total = 3)
        assertEquals("Next up", context.firstHeading)
        assertFalse(context.startsContext(0))

        val mixed = context.copy(added = 2)
        assertEquals("Next in queue", mixed.firstHeading)
        assertFalse(mixed.startsContext(1))
        assertTrue(mixed.startsContext(2))
        assertTrue(mixed.copy(first = 1).startsContext(1))
    }

    private fun guestJam(queueOnly: Boolean = true) = JSONObject()
        .put("active", true)
        .put("owner", false)
        .put("queueOnly", queueOnly)
        .put("volumeAvailable", true)
        .put("volumeAllowed", false)
        .put("members", JSONArray()
            .put(JSONObject().put("name", "Ana").put("image", "https://i/a").put("host", true))
            .put(JSONObject().put("name", "Bo").put("image", "").put("host", false)))
        .put("queuedBy", JSONArray().put(2).put(0).put(9))
        .put("qrSize", 2)
        .put("qr", "1001")

    @Test
    fun guestJamParsesPeopleAndPermissions() {
        val jam = guestJam().jam()

        assertEquals("Ana\u2019s Jam", jam.title)
        assertFalse(jam.canSteer)
        assertFalse(jam.canChangeVolume)
        assertEquals("Bo", jam.queuedByAt(0)?.name)
        assertNull(jam.queuedByAt(1))
        assertNull(jam.queuedByAt(2))
        assertNull(jam.queuedByAt(5))
        assertEquals(2, jam.qrSize)
    }

    @Test
    fun hostAlwaysControlsPlayback() {
        val jam = guestJam().put("owner", true).jam()

        assertEquals("Your Jam", jam.title)
        assertTrue(jam.canSteer)
        assertTrue(jam.canChangeVolume)
    }

    @Test
    fun malformedQrIsDropped() {
        val jam = guestJam().put("qr", "101").jam()

        assertEquals(0, jam.qrSize)
        assertEquals("", jam.qr)
    }

    @Test
    fun noJamLeavesControlsAlone() {
        val jam = JSONObject().jam()

        assertTrue(jam.canSteer && jam.canChangeVolume)
        assertEquals("Jam", jam.title)
    }
}
