package app.nativespotify

import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.yield
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test

class MessageRecipientsTest {
    @Test
    fun recentPeopleKeepTheirPhotosAndFriendsFillMissingDetails() {
        val chats = listOf(
            Conversation("1", "Zoe Lee", "chat-photo", listOf("zoe")),
            Conversation("2", "user2", users = listOf("user2")),
            Conversation("3", "Group", users = listOf("group-member"), group = true),
        )
        val friends = listOf(
            FriendActivityInfo(userId = "zoe", userName = "zoe"),
            FriendActivityInfo(userUri = "spotify:user:user2", userName = "Jo", userImage = "friend-photo"),
            FriendActivityInfo(userId = "d", userName = "Dana"),
            FriendActivityInfo(userId = "a", userName = "alice"),
        )

        val rows = messageRecipients(chats, friends)
        assertEquals(listOf("zoe", "user2", "a", "d"), rows.map { it.id })
        assertEquals("chat-photo", rows[0].image)
        assertEquals("ZL", rows[0].initials)
        assertEquals("friend-photo", rows[1].image)
        assertTrue(rows[1].matches("JO"))
        assertTrue(rows[1].matches("USER2"))
        assertEquals(listOf(true, true, false, false), rows.map { it.recent })
    }

    @Test
    fun composerCanLoadBeforeInboxAndKeepsTheChosenPhoto() = runBlocking {
        val messages = Messages(1, this) { _, body ->
            when (body.getString("op")) {
                "inbox" -> JSONObject("""{"chats":[{"id":"old","users":["existing"]}]}""")
                "direct" -> JSONObject().put("id", "new")
                else -> error("Unexpected operation")
            }
        }

        messages.open(compose = "New message")
        messages.load()
        assertEquals("old", messages.chats.single().id)
        messages.start(listOf("friend"), "Friend", "friend-photo")
        yield()
        assertEquals("friend-photo", messages.chat?.image)
    }
}
