package app.nativespotify

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LikeHeartTest {
    @Test
    fun unknownLikeStateIsReadAndKeptWithTheItem() {
        val json = JSONObject().put("kind", BuildConfig.ITEM_TRACK).put("id", "0000000000000000phoneB")
            .put("title", "Song").put("liked", false).put("likeUnknown", true).toString()
        val item = itemFromJson(json)!!

        assertTrue(item.likeUnknown)
        assertTrue(itemFromJson(item.json)!!.likeUnknown)
    }

    @Test
    fun olderSnapshotsWithoutTheFieldAreKnown() {
        val json = JSONObject().put("kind", BuildConfig.ITEM_TRACK).put("id", "0000000000000000phoneB")
            .put("title", "Song").put("liked", true).toString()

        assertFalse(itemFromJson(json)!!.likeUnknown)
    }

    @Test
    fun labelsAndTintsFollowTheThreeStates() {
        assertEquals("Checking Liked Songs", likeLabel(liked = true, unknown = true))
        assertEquals("Remove from Liked Songs", likeLabel(liked = true, unknown = false))
        assertEquals("Save to Liked Songs", likeLabel(liked = false, unknown = false))
        assertEquals(Palette.disabled, likeTint(liked = true, unknown = true))
        assertEquals(Palette.accent, likeTint(liked = true, unknown = false))
    }
}
