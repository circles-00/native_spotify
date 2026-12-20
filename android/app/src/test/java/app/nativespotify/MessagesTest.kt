package app.nativespotify

import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.yield
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test

class MessagesTest {
    @Test
    fun drawerPreviewUsesExactAccountAndKeepsGroupsSeparate() {
        val data = JSONObject("""{"chats":[{"id":"d","users":["a"],"unread":true,
            "last":{"id":"x","text":"Hello 🎧"}},{"id":"g","users":["a"],"group":true,
            "name":"Mix","last":{"id":"y","mine":true}}]}""")
        val chats = parseConversations(data)
        val friends = listOf(FriendActivityInfo(userUri = "spotify:user:a", trackName = "Track"))

        assertEquals("Hello 🎧", chats.first().preview)
        assertTrue(chats.first().unread)
        assertEquals("Track", chats.first().activity(friends)?.trackName)
        assertEquals("Sent", chats.last().preview)
        assertNull(chats.last().activity(friends))
    }

    @Test
    fun oldThreadCannotReplaceCurrentThreadOrMarkItRead() = runBlocking {
        val delayed = CompletableDeferred<JSONObject>()
        val messages = Messages(1, this) { _, request ->
            assertEquals("history", request.getString("op"))
            delayed.await()
        }
        messages.open(Conversation("first", "A"))
        val task = launch { messages.load() }
        yield()
        messages.open(Conversation("second", "B"))
        delayed.complete(JSONObject("""{"messages":[{"id":"old"}]}"""))
        task.join()

        assertTrue(messages.history.isEmpty())
        assertFalse(messages.loaded)
    }

    @Test
    fun sendIsOptimisticAndReconcilesOnlyANewEcho() = runBlocking {
        val nodes = JSONArray("""[{"id":"old","mine":true,"text":"hello"}]""")
        val messages = Messages(1, this) { _, request ->
            if (request.getString("op") == "history") {
                JSONObject().put("messages", nodes)
            } else {
                JSONObject().put("ok", true)
            }
        }
        messages.open(Conversation("thread", "A"))
        messages.load()
        messages.draft = "hello"
        messages.send(null)
        assertEquals("hello", messages.pending?.text)
        yield()
        messages.load()
        assertNotNull(messages.pending)
        nodes.put(JSONObject("""{"id":"new","mine":true,"text":"hello"}"""))
        messages.load()
        assertNull(messages.pending)
        assertEquals(2, messages.history.size)
    }

    @Test
    fun deniedSendRetainsDraftAndDoesNotRetry() = runBlocking {
        var attempts = 0
        val messages = Messages(42, this) { session, request ->
            assertEquals(42, session)
            assertEquals("send", request.getString("op"))
            attempts++
            JSONObject().put("error", "Denied")
        }
        messages.open(Conversation("thread", "A"))
        messages.draft = "Hi"
        messages.send(null)
        yield()
        messages.load()
        assertEquals("Denied", messages.error)
        assertEquals("Hi", messages.draft)
        assertEquals(1, attempts)
        assertNull(messages.pending)
    }
}
