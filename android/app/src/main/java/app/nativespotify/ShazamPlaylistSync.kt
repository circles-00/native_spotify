package app.nativespotify

import android.content.Context
import android.util.Log
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import okhttp3.ConnectionPool
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONObject

internal object ShazamPlaylist {
    private const val API = "https://api.spotify.com/v1"
    private const val PLAYLIST_PAGE_LIMIT = 50
    private const val TRACK_PAGE_LIMIT = 100
    private const val MAX_PAGES = 50
    private const val SPCLIENT_PAGE_SIZE = 50
    private const val MAX_SPCLIENT_PAGES = 100
    private val JSON_MEDIA_TYPE = "application/json; charset=utf-8".toMediaType()

    private data class ApiResponse(val code: Int, val body: String)
    private data class PlaylistSearch(val id: String?, val failed: Boolean)
    private data class PlaylistRef(val id: String? = null, val failed: Boolean = false)

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val mutex = Mutex()
    private val client = OkHttpClient.Builder()
        .connectionPool(ConnectionPool(2, 3, TimeUnit.MINUTES))
        .connectTimeout(5, TimeUnit.SECONDS)
        .readTimeout(10, TimeUnit.SECONDS)
        .callTimeout(15, TimeUnit.SECONDS)
        .build()

    @Volatile private var cachedTokenHash: Int = 0
    @Volatile private var cachedUserId: String? = null
    @Volatile private var cachedPlaylistId: String? = null

    fun refresh(context: Context) {
        val appContext = context.applicationContext

        scope.launch {
            mutex.withLock { refreshLocked(appContext) }
        }
    }

    fun record(context: Context, match: ShazamMatch) {
        val appContext = context.applicationContext

        scope.launch {
            mutex.withLock {
                val resolved = ShazamRecognizer.resolveSpotifyTrack(match)
                if (resolved.spotifyUri != match.spotifyUri || resolved.artwork != match.artwork) {
                    ShazamController.updateMatchIfCurrent(resolved)
                }

                val trackId = spotifyTrackIdFromUri(resolved.spotifyUri)
                if (trackId == null) {
                    Log.w("Shazam", "No Spotify track for ${resolved.title}; history playlist not updated")
                    return@withLock
                }

                addTrackToHistory(accessToken(), trackId)
                refreshLocked(appContext)
            }
        }
    }

    fun remove(context: Context, match: ShazamMatch) {
        val appContext = context.applicationContext

        scope.launch {
            mutex.withLock {
                val token = accessToken()
                val playlist = ensurePlaylist(token, create = false)
                if (playlist.failed || playlist.id == null) {
                    return@withLock
                }

                val entries = fetchEntries(token, playlist.id) ?: return@withLock
                val target = findShazamPlaylistEntry(entries, match)
                if (target == null) {
                    refreshLocked(appContext)
                    return@withLock
                }

                val removedBySpclient = spclientAvailable() && runCatching {
                    NativeCore.spclientRemoveAt(playlist.id, target.match.spotifyUri, target.position)
                }.getOrDefault(false)
                var removed = removedBySpclient

                if (!removedBySpclient) {
                    if (token == null) {
                        Log.w("Shazam", "Not signed in; history playlist not updated")
                        return@withLock
                    }

                    val code = deleteItem(token, playlist.id, entries, target)
                    removed = code != null && code in 200..299
                    if (!removed) {
                        Log.w("Shazam", "Could not remove song from history playlist (HTTP $code)")
                        if (code == 404) {
                            cachedPlaylistId = null
                        }
                    }
                }

                if (removed) {
                    invalidatePlaylistCache(playlist.id)
                }

                refreshLocked(appContext)
            }
        }
    }

    fun restore(context: Context, match: ShazamMatch) {
        val appContext = context.applicationContext

        scope.launch {
            mutex.withLock {
                val trackId = spotifyTrackIdFromUri(match.spotifyUri) ?: return@withLock

                addTrackToHistory(accessToken(), trackId)
                refreshLocked(appContext)
            }
        }
    }

    private suspend fun refreshLocked(context: Context) {
        val token = accessToken()
        val playlist = ensurePlaylist(token, create = false)
        if (playlist.failed) {
            return
        }

        if (playlist.id == null) {
            ShazamStore.replace(context, emptyList())
            return
        }

        var entries = fetchEntries(token, playlist.id)
        if (entries == null && cachedPlaylistId != null) {
            cachedPlaylistId = null
            val retried = ensurePlaylist(token, create = false)
            if (retried.failed) {
                return
            }

            if (retried.id == null) {
                ShazamStore.replace(context, emptyList())
                return
            }

            entries = fetchEntries(token, retried.id)
        }

        if (entries == null) {
            return
        }

        ShazamStore.replace(context, entries.map { it.match })
    }

    private fun accessToken(): String? =
        runCatching { NativeCore.accessToken()?.decodeToString()?.trim().orEmpty() }
            .getOrDefault("")
            .takeIf(String::isNotEmpty)

    private fun syncCache(token: String) {
        val fingerprint = token.hashCode()

        if (cachedTokenHash != fingerprint) {
            cachedTokenHash = fingerprint
            cachedUserId = null
            cachedPlaylistId = null
        }
    }

    private fun ensurePlaylist(token: String?, create: Boolean): PlaylistRef {
        if (token != null) {
            syncCache(token)
            cachedPlaylistId?.let { return PlaylistRef(id = it) }
        }

        findSpclientPlaylist()?.let {
            cachedPlaylistId = it
            return PlaylistRef(id = it)
        }

        if (token == null) {
            return PlaylistRef(failed = true)
        }

        val userId = cachedUserId ?: fetchUserId(token)
        if (userId == null) {
            return PlaylistRef(failed = true)
        }

        cachedUserId = userId
        val search = findOwnedPlaylist(token, userId)
        if (search.failed) {
            return PlaylistRef(failed = true)
        }

        if (search.id != null) {
            cachedPlaylistId = search.id
            return PlaylistRef(id = search.id)
        }

        if (!create) {
            return PlaylistRef()
        }

        createSpclientPlaylist(token)?.let {
            cachedPlaylistId = it
            return PlaylistRef(id = it)
        }

        val created = createPlaylist(token)
        if (created == null) {
            return PlaylistRef(failed = true)
        }

        cachedPlaylistId = created
        return PlaylistRef(id = created)
    }

    private fun spclientAvailable(): Boolean =
        runCatching { NativeCore.spclientAvailable() }.getOrDefault(false)

    private fun findSpclientPlaylist(): String? {
        if (!spclientAvailable()) {
            return null
        }

        val json = runCatching { NativeCore.spclientRootlist() }.getOrNull() ?: return null

        return findSpclientShazamPlaylist(json)
    }

    private fun createSpclientPlaylist(token: String): String? {
        if (!spclientAvailable()) {
            return null
        }

        val id = runCatching {
            NativeCore.spclientCreatePlaylist(SHAZAM_PLAYLIST_NAME, SHAZAM_PLAYLIST_DESCRIPTION)
        }.getOrNull()?.trim().takeIf { validPlaylistId(it) } ?: return null

        val listed = runCatching {
            NativeCore.spclientRootlistAddFirst("spotify:playlist:$id")
        }.getOrDefault(false)
        if (!listed) {
            Log.w("Shazam", "Created history playlist over spclient but could not list it in the library yet")
        }

        // NOTE: spclient has no playlist visibility flag, so keep the playlist private
        // through the Web API as well. Best effort only; the playlist is usable either way.
        val code = request(token, "PUT", "$API/playlists/$id", """{"public":false}""")?.code
        if (code == null || code !in 200..299) {
            Log.w("Shazam", "Could not confirm history playlist is private (HTTP $code)")
        }

        return id
    }

    private fun validPlaylistId(id: String?): Boolean =
        id != null && id.length == 22 && id.all { it in 'a'..'z' || it in 'A'..'Z' || it in '0'..'9' }

    private fun fetchEntries(token: String?, playlistId: String): List<ShazamPlaylistEntry>? {
        fetchSnapshotSpclient(playlistId)?.let { return it }
        if (token == null) {
            return null
        }

        return fetchSnapshot(token, playlistId)
    }

    private fun fetchSnapshotSpclient(playlistId: String): List<ShazamPlaylistEntry>? {
        if (!spclientAvailable()) {
            return null
        }

        val entries = mutableListOf<ShazamPlaylistEntry>()
        var offset = 0
        var pages = 0

        while (pages < MAX_SPCLIENT_PAGES) {
            val json = runCatching {
                NativeCore.spclientPlaylistPage(playlistId, offset, SPCLIENT_PAGE_SIZE)
            }.getOrNull() ?: return null
            val page = parseSpclientPlaylistPage(json) ?: return null

            entries.addAll(page.entries)
            offset += page.scanned
            pages++

            if (page.scanned == 0) {
                return if (offset >= page.total) entries else null
            }

            if (offset >= page.total) {
                return entries
            }
        }

        return null
    }

    private fun fetchUserId(token: String): String? {
        val response = request(token, "GET", "$API/me") ?: return null
        if (response.code !in 200..299) {
            return null
        }

        return parseCurrentUserId(response.body)
    }

    private fun findOwnedPlaylist(token: String, userId: String): PlaylistSearch {
        var offset = 0
        var pages = 0

        while (pages < MAX_PAGES) {
            val response = request(
                token,
                "GET",
                "$API/me/playlists?limit=$PLAYLIST_PAGE_LIMIT&offset=$offset",
            ) ?: return PlaylistSearch(null, failed = true)
            if (response.code !in 200..299) {
                return PlaylistSearch(null, failed = true)
            }

            findOwnedPlaylistId(response.body, userId)?.let { return PlaylistSearch(it, failed = false) }

            val root = runCatching { JSONObject(response.body) }.getOrNull()
                ?: return PlaylistSearch(null, failed = true)
            val items = root.optJSONArray("items") ?: return PlaylistSearch(null, failed = true)
            offset += items.length()
            pages++

            if (lastPage(root, items.length(), offset)) {
                return PlaylistSearch(null, failed = false)
            }
        }

        return PlaylistSearch(null, failed = true)
    }

    private fun createPlaylist(token: String): String? {
        val response = request(token, "POST", "$API/me/playlists", shazamPlaylistCreateBody()) ?: return null
        if (response.code !in 200..299) {
            Log.w("Shazam", "Could not create history playlist (HTTP ${response.code})")
            return null
        }

        return parsePlaylistId(response.body)
    }

    private fun fetchSnapshot(token: String, playlistId: String): List<ShazamPlaylistEntry>? {
        val entries = mutableListOf<ShazamPlaylistEntry>()
        var offset = 0
        var pages = 0

        while (pages < MAX_PAGES) {
            val page = itemsPage(token, playlistId, offset) ?: return null
            if (page.code !in 200..299) {
                return null
            }

            entries.addAll(parseShazamPlaylistEntries(page.body, offset))
            val root = runCatching { JSONObject(page.body) }.getOrNull() ?: return null
            val items = root.optJSONArray("items") ?: return null
            offset += items.length()
            pages++

            if (lastPage(root, items.length(), offset)) {
                return entries
            }
        }

        return null
    }

    private fun fetchPlaylistSnapshotId(token: String, playlistId: String): String? {
        val response = request(token, "GET", "$API/playlists/$playlistId") ?: return null
        if (response.code !in 200..299) {
            return null
        }

        return parseSnapshotId(response.body)
    }

    private fun lastPage(root: JSONObject, pageSize: Int, offset: Int): Boolean {
        val total = root.optInt("total", -1)
        val hasNext = root.has("next") && !root.isNull("next") && root.optString("next").isNotEmpty()
        return pageSize == 0 || !hasNext || (total >= 0 && offset >= total)
    }

    private fun itemsPage(token: String, playlistId: String, offset: Int): ApiResponse? {
        val query = "?limit=$TRACK_PAGE_LIMIT&offset=$offset"
        val items = request(token, "GET", "$API/playlists/$playlistId/items$query")

        if (items != null && items.code != 404 && items.code != 405) {
            return items
        }

        return request(token, "GET", "$API/playlists/$playlistId/tracks$query") ?: items
    }

    private fun addTrack(token: String, playlistId: String, trackId: String): Int? {
        val body = shazamPlaylistAddBody("spotify:track:$trackId")
        val items = request(token, "POST", "$API/playlists/$playlistId/items", body) ?: return null

        if (items.code != 404 && items.code != 405) {
            return items.code
        }

        val legacy = request(token, "POST", "$API/playlists/$playlistId/tracks", body)
        return legacy?.code ?: items.code
    }

    private fun addTrackToHistory(token: String?, trackId: String) {
        val playlist = ensurePlaylist(token, create = true)
        if (playlist.failed || playlist.id == null) {
            Log.w("Shazam", "Could not open history playlist")
            return
        }

        val trackUri = "spotify:track:$trackId"
        val addedBySpclient = spclientAvailable() && runCatching {
            NativeCore.spclientAddFirst(playlist.id, trackUri)
        }.getOrDefault(false)
        if (addedBySpclient) {
            invalidatePlaylistCache(playlist.id)
            return
        }

        if (token == null) {
            Log.w("Shazam", "Could not add song to history playlist over spclient and not signed in to the Web API")
            return
        }

        var code = addTrack(token, playlist.id, trackId)
        if (code == 404) {
            cachedPlaylistId = null
            val retried = ensurePlaylist(token, create = true)
            if (retried.failed || retried.id == null) {
                Log.w("Shazam", "Could not open history playlist")
                return
            }

            code = addTrack(token, retried.id, trackId)
        }

        if (code == null || code !in 200..299) {
            Log.w("Shazam", "Could not add song to history playlist (HTTP $code)")
            if (code == 404) {
                cachedPlaylistId = null
            }
        } else {
            invalidatePlaylistCache(playlist.id)
        }
    }

    // The history playlist is also shown in the app's normal playlist views; drop their cached
    // copy so they fetch the edit made here.
    private fun invalidatePlaylistCache(playlistId: String) {
        runCatching { NativeCore.playlistInvalidate(playlistId) }
            .onFailure { Log.w("Shazam", "Could not invalidate history playlist cache: ${it.message}") }
    }

    private fun deleteItem(
        token: String,
        playlistId: String,
        entries: List<ShazamPlaylistEntry>,
        target: ShazamPlaylistEntry,
    ): Int? {
        val trackUri = target.match.spotifyUri
        val duplicates = entries.count { it.match.spotifyUri == trackUri }

        // The current items endpoint removes by URI, which would take every
        // copy of a repeated song. For duplicates, first try the legacy
        // position-aware endpoint; fall back to removal by URI.
        if (duplicates > 1) {
            val snapshotId = fetchPlaylistSnapshotId(token, playlistId)
            if (snapshotId != null) {
                val legacyBody = shazamPlaylistRemoveBody(trackUri, target.position, "tracks", snapshotId)
                val legacy = request(token, "DELETE", "$API/playlists/$playlistId/tracks", legacyBody)
                if (legacy != null && legacy.code in 200..299) {
                    return legacy.code
                }
            }
        }

        val body = shazamPlaylistRemoveBody(trackUri, null, "items")
        val items = request(token, "DELETE", "$API/playlists/$playlistId/items", body) ?: return null

        if (items.code != 404 && items.code != 405) {
            return items.code
        }

        val snapshotId = fetchPlaylistSnapshotId(token, playlistId)
        val legacyBody = shazamPlaylistRemoveBody(
            trackUri,
            target.position.takeIf { snapshotId != null },
            "tracks",
            snapshotId,
        )
        val legacy = request(token, "DELETE", "$API/playlists/$playlistId/tracks", legacyBody)
        return legacy?.code ?: items.code
    }

    private fun request(
        token: String,
        method: String,
        url: String,
        body: String? = null,
    ): ApiResponse? {
        val request = Request.Builder()
            .url(url)
            .header("Authorization", "Bearer $token")
            .method(method, body?.toRequestBody(JSON_MEDIA_TYPE))
            .build()

        return runCatching {
            client.newCall(request).execute().use { response ->
                ApiResponse(response.code, response.body?.string().orEmpty())
            }
        }.onFailure {
            Log.w("Shazam", "History playlist request failed: ${it.message}")
        }.getOrNull()
    }
}
