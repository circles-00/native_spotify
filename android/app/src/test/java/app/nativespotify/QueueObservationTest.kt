package app.nativespotify

import org.junit.Assert.assertEquals
import org.junit.Test

class QueueObservationTest {
    @Test
    fun closingQueueKeepsMiniPlayerSubscribed() {
        val core = CoreState(playback = PlaybackInfo(uri = "spotify:track:a"))

        assertEquals(QueueObservation(true, true), queueObservation(core, "Home", true, "Queue"))
        assertEquals(QueueObservation(true, false), queueObservation(core, "Home", false, "Queue"))
        assertEquals(QueueObservation(true, false), queueObservation(core, "Home", true, "Lyrics"))
    }

    @Test
    fun queueCanOpenWithoutMiniPlayerAndJamUsesItsOwnRefresh() {
        val idle = CoreState()
        val jam = idle.copy(jam = idle.jam.copy(active = true))

        assertEquals(QueueObservation(false, false), queueObservation(idle, "Home", false, ""))
        assertEquals(QueueObservation(true, true), queueObservation(idle, "Queue", false, ""))
        assertEquals(QueueObservation(true, false), queueObservation(jam, "Queue", false, ""))
    }
}
