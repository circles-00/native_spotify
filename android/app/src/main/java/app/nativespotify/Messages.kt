package app.nativespotify

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONArray
import org.json.JSONObject

internal data class DirectMessage(
    val id: String,
    val author: String,
    val mine: Boolean,
    val time: Long,
    val text: String,
    val uri: String,
    val event: Boolean = false,
) {
    val label: String get() = when {
        text.isNotBlank() -> text
        event -> "Group update"
        uri.startsWith("spotify:track:") -> "Shared a song"
        uri.startsWith("spotify:album:") -> "Shared an album"
        uri.startsWith("spotify:playlist:") -> "Shared a playlist"
        uri.startsWith("spotify:episode:") -> "Shared an episode"
        uri.isNotBlank() -> "Shared Spotify content"
        else -> "View attachment in Spotify"
    }
}

internal data class Conversation(
    val id: String,
    val name: String,
    val image: String = "",
    val users: List<String> = emptyList(),
    val group: Boolean = false,
    val unread: Boolean = false,
    val request: Int = 0,
    val last: DirectMessage? = null,
) {
    fun activity(friends: List<FriendActivityInfo>): FriendActivityInfo? {
        if (group) return null
        val user = users.singleOrNull() ?: return null

        return friends.firstOrNull { it.userId == user || it.userUri == "spotify:user:$user" }
    }

    val preview: String get() = when {
        request == 2 -> "Message request"
        request == 3 -> "Request sent"
        last == null -> "Conversation"
        last.mine -> "Sent"
        else -> last.label
    }
}

private fun JSONObject.message() = DirectMessage(
    getString("id"), optString("author"), optBoolean("mine"), optLong("time"),
    optString("text"), optString("uri"), optBoolean("event"),
)

internal fun parseConversations(data: JSONObject): List<Conversation> {
    val rows = data.getJSONArray("chats")

    return List(rows.length()) { index ->
        val row = rows.getJSONObject(index)
        val members = row.getJSONArray("users")
        val users = List(members.length()) { members.getString(it) }

        Conversation(
            row.getString("id"),
            row.optString("name").ifBlank { users.joinToString().ifBlank { "Conversation" } },
            row.optString("image"), users, row.optBoolean("group"),
            row.optBoolean("unread"), row.optInt("request"), row.optJSONObject("last")?.message(),
        )
    }
}

internal data class ShareTarget(
    val chatId: String,
    val user: String,
    val name: String,
    val image: String = "",
    val group: Boolean = false,
) {
    fun matches(query: String) = name.contains(query, true) || user.contains(query, true)
}

// Conversations first (groups included, pending requests excluded), then friends without a chat.
internal fun shareTargets(chats: List<Conversation>, friends: List<FriendActivityInfo>): List<ShareTarget> {
    val targets = mutableListOf<ShareTarget>()
    val people = mutableSetOf<String>()

    for (chat in chats) {
        if (chat.request == 2) continue
        val user = if (chat.group) "" else chat.users.singleOrNull().orEmpty()

        if (user.isNotEmpty() && !people.add(user)) continue
        targets += ShareTarget(chat.id, user, chat.name, chat.image, chat.group)
    }

    for (person in messageRecipients(emptyList(), friends)) {
        if (people.add(person.id)) {
            targets += ShareTarget("", person.id, person.name, person.image)
        }
    }

    return targets
}

private val messageLock = Mutex()

private suspend fun exchange(session: Int, request: JSONObject): JSONObject = withContext(Dispatchers.IO) {
    messageLock.withLock {
        val ticket = NativeCore.messagesSubmit(session, request.toString().encodeToByteArray())
        check(ticket != 0)

        val bytes = withTimeoutOrNull(60_000L) {
            var result = NativeCore.messagesTake(ticket)

            while (result == null) {
                delay(60)
                result = NativeCore.messagesTake(ticket)
            }

            result
        }

        check(bytes != null && bytes.isNotEmpty())
        JSONObject(bytes.decodeToString())
    }
}

internal class Messages(
    private val session: Int,
    private val scope: CoroutineScope,
    private val transport: suspend (Int, JSONObject) -> JSONObject = ::exchange,
) {
    var chats by mutableStateOf<List<Conversation>>(emptyList())
        private set
    var chat by mutableStateOf<Conversation?>(null)
        private set
    var history by mutableStateOf<List<DirectMessage>>(emptyList())
        private set
    var previews by mutableStateOf<Map<String, SharedMedia>>(emptyMap())
        private set
    var sharesVisible by mutableStateOf(false)
    var composer by mutableStateOf<String?>(null)
        private set
    var error by mutableStateOf("")
        private set
    var busy by mutableStateOf(false)
        private set
    var loaded by mutableStateOf(false)
        private set
    var pending by mutableStateOf<DirectMessage?>(null)
        private set
    var draft by mutableStateOf("")
    var refresh by mutableStateOf(0)
        private set

    private var generation = 0
    private var seen = ""
    private var beforeSend = emptySet<String>()
    private var checkCount = 0

    fun open(target: Conversation? = null, compose: String? = null) {
        generation++
        chat = target
        composer = compose
        history = emptyList()
        previews = emptyMap()
        sharesVisible = false
        error = ""
        draft = ""
        pending = null
        beforeSend = emptySet()
        busy = false
        loaded = false
        seen = ""
        refresh++
    }

    fun retry() {
        error = ""
        refresh++
    }

    private suspend fun request(body: JSONObject): JSONObject? {
        val token = generation

        try {
            val result = transport(session, body)

            if (generation != token) return null

            error = result.optString("error")
            return result.takeIf { error.isEmpty() }
        } catch (cancel: CancellationException) {
            throw cancel
        } catch (_: Exception) {
            if (generation == token) {
                error = "Couldn’t reach Spotify Messages."
            }
            return null
        }
    }

    private fun reconcileSend() {
        val outgoing = pending ?: return
        val delivered = history.any {
            it.mine && it.id !in beforeSend && it.text == outgoing.text && it.uri == outgoing.uri
        }

        if (delivered) {
            pending = null
            beforeSend = emptySet()
        } else if (++checkCount >= 3) {
            error = "Delivery unconfirmed. Refresh the conversation before sending again."
            pending = null
            beforeSend = emptySet()
            if (draft.isEmpty()) draft = outgoing.uri.ifBlank { outgoing.text }
        }
    }

    // Render the message list immediately. Missing artwork must never fail a chat.
    private suspend fun loadPreviews(token: Int) {
        val missing = history.asReversed().map { it.uri }.distinct()
            .filter { it !in previews && shareKind(it) != null }

        for (batch in missing.chunked(8)) {
            if (token != generation) return
            val body = JSONObject().put("op", "previews").put("uris", JSONArray(batch))
            val result = try {
                transport(session, body).optJSONArray("items")
            } catch (cancel: CancellationException) {
                throw cancel
            } catch (_: Exception) {
                null
            }

            if (token != generation) return
            val resolved = (0 until (result?.length() ?: 0)).mapNotNull { index ->
                result?.optJSONObject(index)?.let(::parsePreview)
            }.associateBy { it.uri }

            previews = previews + batch.associateWith { uri ->
                resolved[uri] ?: SharedMedia(uri, requireNotNull(shareKind(uri)))
            }
        }
    }

    suspend fun load() {
        if (busy || (composer != null && chats.isNotEmpty()) || error.isNotEmpty()) return
        val active = chat
        val token = generation

        try {
            if (active == null) {
                val result = request(JSONObject().put("op", "inbox")) ?: return
                chats = parseConversations(result)
            } else {
                val result = request(JSONObject().put("op", "history").put("id", active.id)) ?: return
                val nodes = result.getJSONArray("messages")
                history = List(nodes.length()) { nodes.getJSONObject(it).message() }
                val last = history.lastOrNull()
                reconcileSend()

                if (error.isEmpty() && last != null && !last.mine && last.id != seen && active.request != 2 && !sharesVisible) {
                    val receipt = JSONObject().put("op", "seen").put("id", active.id)

                    if (request(receipt) != null) {
                        seen = last.id
                        chats = chats.map { if (it.id == active.id) it.copy(unread = false) else it }
                    }
                }

                if (token == generation) {
                    loaded = true
                    loadPreviews(token)
                }
            }
        } catch (_: org.json.JSONException) {
            error = "Unexpected response from Spotify Messages."
        } finally {
            if (token == generation) loaded = true
        }
    }

    private fun submit(body: JSONObject, success: (JSONObject) -> Unit) {
        if (busy) return

        busy = true
        error = ""
        val token = ++generation

        scope.launch {
            val response = request(body)

            if (token != generation) return@launch
            busy = false

            if (response == null) {
                pending = null
                beforeSend = emptySet()
            } else {
                success(response)
                refresh++
            }
        }
    }

    fun start(users: List<String>, name: String, image: String) {
        val group = composer == "Create group"
        val body = JSONObject().put("op", if (group) "group" else "direct")
            .put("text", if (group) name else users.single()).put("users", JSONArray(users))

        submit(body) { response ->
            val id = response.optString("id")

            if (id.isBlank()) {
                error = "Couldn’t open this conversation."
            } else {
                open(chats.find { it.id == id } ?: Conversation(id, name.ifBlank { users.joinToString() },
                    image = image, users = users, group = group))
            }
        }
    }

    // Loads the inbox for the share sheet without touching the open conversation.
    suspend fun loadShareTargets() {
        if (chats.isNotEmpty()) return

        try {
            val result = transport(session, JSONObject().put("op", "inbox"))

            if (result.optString("error").isEmpty()) {
                chats = parseConversations(result)
            }
        } catch (cancel: CancellationException) {
            throw cancel
        } catch (_: Exception) {
        }
    }

    // Sends a Spotify URI as a share. Returns the message to show the user.
    suspend fun shareTo(target: ShareTarget, uri: String): String {
        try {
            var id = target.chatId

            if (id.isEmpty()) {
                val direct = transport(session, JSONObject().put("op", "direct").put("text", target.user))
                id = direct.optString("id")

                if (id.isEmpty()) {
                    return direct.optString("error").ifEmpty { "Couldn’t open this conversation." }
                }
            }

            val body = JSONObject().put("op", "send").put("id", id).put("text", uri).put("share", true)
            val result = transport(session, body)
            val problem = result.optString("error")

            if (problem.isNotEmpty()) return problem
            if (chat?.id == id) refresh++
            return "Shared with ${target.name.ifBlank { target.user }}"
        } catch (cancel: CancellationException) {
            throw cancel
        } catch (_: Exception) {
            return "Couldn’t reach Spotify Messages."
        }
    }

    fun answer(accept: Boolean) {
        val active = chat ?: return
        val body = JSONObject().put("op", if (accept) "accept" else "decline").put("id", active.id)

        submit(body) {
            open(if (accept) active.copy(request = 0) else null)
        }
    }

    fun send(uri: String?) {
        val active = chat ?: return
        val text = draft.trim()
        if (busy || pending != null || error.isNotEmpty() || text.isEmpty()) return

        beforeSend = history.mapTo(mutableSetOf()) { it.id }
        checkCount = 0

        pending = DirectMessage("pending", "", true, System.currentTimeMillis(),
            if (uri == null) text else "", uri.orEmpty())
        val body = JSONObject().put("op", "send").put("id", active.id)
            .put("text", uri ?: text).put("share", uri != null)

        submit(body) {
            draft = ""
        }
    }
}
