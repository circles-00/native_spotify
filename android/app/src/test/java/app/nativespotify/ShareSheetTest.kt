package app.nativespotify

import kotlinx.coroutines.runBlocking
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class ShareSheetTest {
    @Test
    fun targetsListConversationsGroupsThenFriendsWithoutDuplicates() {
        val chats = listOf(
            Conversation("1", "Ana", users = listOf("ana")),
            Conversation("2", "Crew", users = listOf("bo", "cy"), group = true),
            Conversation("3", "Dee", users = listOf("dee"), request = 2),
        )
        val friends = listOf(
            FriendActivityInfo(userId = "ana", userName = "Ana"),
            FriendActivityInfo(userId = "zed", userName = "Zed"),
        )

        val targets = shareTargets(chats, friends)
        assertEquals(listOf("1", "2", ""), targets.map { it.chatId })
        assertEquals("zed", targets[2].user)
        assertTrue(targets[1].group)
        assertTrue(targets[2].matches("ZE"))
    }

    @Test
    fun sharingWithAFriendOpensTheChatThenSendsTheUri() = runBlocking {
        val sent = mutableListOf<JSONObject>()
        val messages = Messages(1, this) { _, body ->
            sent += body
            when (body.getString("op")) {
                "direct" -> JSONObject().put("id", "new-chat")
                "send" -> JSONObject().put("ok", true)
                else -> error("Unexpected operation")
            }
        }

        val status = messages.shareTo(ShareTarget("", "zed", "Zed"), "spotify:track:abc")
        assertEquals("Shared with Zed", status)
        assertEquals(listOf("direct", "send"), sent.map { it.getString("op") })
        assertEquals("new-chat", sent[1].getString("id"))
        assertTrue(sent[1].getBoolean("share"))
        assertEquals("spotify:track:abc", sent[1].getString("text"))
    }

    @Test
    fun aRejectedShareReportsSpotifysReason() = runBlocking {
        val messages = Messages(1, this) { _, _ -> JSONObject().put("error", "Too many requests. Try again later.") }

        assertEquals("Too many requests. Try again later.", messages.shareTo(ShareTarget("c", "", "Crew", group = true), "spotify:album:x"))
    }
}
