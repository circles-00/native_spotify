package app.nativespotify

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WebPlaybackStateTest {
    private fun sampleState(
        paused: Boolean = false,
        loading: Boolean = false,
        position: Int = 12_000,
        duration: Int = 240_000,
        repeatMode: Int = 0,
    ): JSONObject = JSONObject()
        .put("paused", paused)
        .put("loading", loading)
        .put("position", position)
        .put("duration", duration)
        .put("timestamp", 1_000_000L)
        .put("shuffle", true)
        .put("repeat_mode", repeatMode)
        .put("volume", 85)
        .put("context_uri", "spotify:album:1234567890123456789012")
        .put(
            "track",
            JSONObject()
                .put("uri", "spotify:track:1111111111111111111111")
                .put("type", "track")
                .put("name", "Arriving Somewhere")
                .put("duration_ms", duration)
                .put(
                    "album",
                    JSONObject()
                        .put("uri", "spotify:album:2222222222222222222222")
                        .put("name", "Deadwing")
                        .put("images", JSONArray().put(JSONObject().put("url", "https://i.scdn.co/image/abc"))),
                )
                .put(
                    "artists",
                    JSONArray().put(
                        JSONObject()
                            .put("uri", "spotify:artist:3333333333333333333333")
                            .put("name", "Porcupine Tree"),
                    ),
                ),
        )
        .put(
            "disallows",
            JSONObject()
                .put("seeking", false)
                .put("skipping_next", true)
                .put("skipping_prev", false),
        )

    @Test
    fun normalizesPlayingTrackAndAdvancesPosition() {
        val state = WebPlaybackState()
        state.accept(sampleState(paused = false, position = 10_000, duration = 60_000, repeatMode = 2), now = 1_000L)

        assertTrue(state.matchesTrack("spotify:track:1111111111111111111111"))
        assertFalse(state.matchesTrack("spotify:track:9999999999999999999999"))

        val json = state.snapshot("device-abc", now = 3_500L)
        assertNotNull(json)
        assertTrue(json!!.getBoolean("is_playing"))
        assertEquals(12_500, json.getInt("progress_ms"))
        assertEquals("track", json.getString("repeat_state"))
        assertTrue(json.getBoolean("shuffle_state"))
        assertEquals("device-abc", json.getJSONObject("device").getString("id"))
        assertEquals("Native Spotify Phone", json.getJSONObject("device").getString("name"))
        assertEquals(85, json.getJSONObject("device").getInt("volume_percent"))
        assertEquals("Arriving Somewhere", json.getJSONObject("item").getString("name"))
        assertEquals("Deadwing", json.getJSONObject("item").getJSONObject("album").getString("name"))
        assertEquals(
            "Porcupine Tree",
            json.getJSONObject("item").getJSONArray("artists").getJSONObject(0).getString("name"),
        )
        assertTrue(json.getJSONObject("actions").getJSONObject("disallows").getBoolean("skipping_next"))
        assertFalse(json.getJSONObject("actions").getJSONObject("disallows").getBoolean("seeking"))
    }

    @Test
    fun repeatTrackWrapsBetweenSdkEvents() {
        val state = WebPlaybackState()
        state.accept(sampleState(paused = false, position = 59_900, duration = 60_000, repeatMode = 2), now = 1_000L)

        val snapshot = requireNotNull(state.snapshot("device-abc", now = 1_250L))
        assertEquals(150, snapshot.getInt("progress_ms"))

        val anchor = snapshot.getJSONObject("soloist_position")
        assertEquals(59_900, anchor.getInt("position_ms"))
        assertEquals(1_000L, anchor.getLong("timestamp_ms"))
    }

    @Test
    fun pausedTrackDoesNotAdvancePosition() {
        val state = WebPlaybackState()
        state.accept(sampleState(paused = true, position = 15_000, repeatMode = 1), now = 1_000L)

        val json = state.snapshot("device-abc", now = 9_000L)
        assertNotNull(json)
        assertFalse(json!!.getBoolean("is_playing"))
        assertEquals(15_000, json.getInt("progress_ms"))
        assertEquals("context", json.getString("repeat_state"))
    }

    @Test
    fun clearDropsSnapshot() {
        val state = WebPlaybackState()
        state.accept(sampleState(), now = 1_000L)
        state.clear()
        assertNull(state.snapshot("device-abc", now = 2_000L))
    }

    @Test
    fun authErrorMarksReLoginRequired() {
        Engine.failed("authentication_error", "Invalid scope")
        assertEquals(EngineStep.Failed, Engine.state.value.step)
        assertTrue(Engine.state.value.error)
        assertTrue(Engine.state.value.reLoginRequired)

        Engine.ready()
        assertEquals(EngineStep.Ready, Engine.state.value.step)
        assertFalse(Engine.state.value.error)
        assertFalse(Engine.state.value.reLoginRequired)
    }
}
