package app.nativespotify

import java.time.Instant
import java.time.OffsetDateTime
import kotlin.math.abs
import org.json.JSONArray
import org.json.JSONObject

internal const val SHAZAM_PLAYLIST_NAME = "Shazam History"
internal const val SHAZAM_PLAYLIST_DESCRIPTION = "Songs identified with Shazam"

internal data class ShazamPlaylistEntry(
    val match: ShazamMatch,
    val position: Int,
)

private fun validSpotifyId(id: String): Boolean =
    id.length == 22 && id.all { it in 'a'..'z' || it in 'A'..'Z' || it in '0'..'9' }

private fun validSpotifyUserId(id: String): Boolean =
    id.isNotEmpty() && id.length < 64 && id != "." && id != ".." &&
        id.all { it in 'a'..'z' || it in 'A'..'Z' || it in '0'..'9' || it == '.' || it == '_' || it == '-' }

internal fun spotifyTrackIdFromUri(uri: String): String? {
    val prefix = "spotify:track:"
    if (!uri.startsWith(prefix)) {
        return null
    }

    return uri.removePrefix(prefix).takeIf(::validSpotifyId)
}

internal fun parseSpotifyTimestampMs(value: String?): Long {
    val text = value?.trim().orEmpty()
    if (text.isEmpty()) {
        return 0L
    }

    return runCatching { OffsetDateTime.parse(text).toInstant().toEpochMilli() }
        .recoverCatching { Instant.parse(text).toEpochMilli() }
        .getOrDefault(0L)
}

private fun firstArtworkUrl(album: JSONObject?): String {
    val images = album?.optJSONArray("images") ?: return ""

    for (index in 0 until images.length()) {
        val url = images.optJSONObject(index)?.optString("url").orEmpty().trim()

        if (url.isNotEmpty()) {
            return url
        }
    }

    return ""
}

private fun artistNames(track: JSONObject): String {
    val artists = track.optJSONArray("artists") ?: return ""

    return buildList {
        for (index in 0 until artists.length()) {
            val name = artists.optJSONObject(index)?.optString("name").orEmpty().trim()

            if (name.isNotEmpty()) {
                add(name)
            }
        }
    }.joinToString(", ")
}

private fun parseShazamPlaylistEntry(obj: JSONObject, position: Int): ShazamMatch? {
    val track = obj.optJSONObject("item") ?: obj.optJSONObject("track") ?: return null

    if (obj.optBoolean("is_local") || track.optBoolean("is_local")) {
        return null
    }

    val type = track.optString("type").trim()
    if (type.isNotEmpty() && type != "track") {
        return null
    }

    val trackId = spotifyTrackIdFromUri(track.optString("uri").trim())
        ?: track.optString("id").trim().takeIf(::validSpotifyId)
        ?: return null
    val title = track.optString("name").trim()

    if (title.isEmpty()) {
        return null
    }

    val album = track.optJSONObject("album")
    val addedAtMs = parseSpotifyTimestampMs(obj.optString("added_at"))

    return ShazamMatch(
        id = "$trackId-$addedAtMs-$position",
        title = title,
        artist = artistNames(track),
        album = album?.optString("name").orEmpty().trim(),
        artwork = firstArtworkUrl(album),
        spotifyUri = "spotify:track:$trackId",
        timestampMs = addedAtMs,
    )
}

internal fun parseShazamPlaylistEntries(json: String, offset: Int = 0): List<ShazamPlaylistEntry> {
    val root = runCatching { JSONObject(json) }.getOrNull() ?: return emptyList()
    val items = root.optJSONArray("items") ?: return emptyList()

    return (0 until items.length()).mapNotNull { index ->
        val obj = items.optJSONObject(index) ?: return@mapNotNull null
        val position = offset + index
        val match = parseShazamPlaylistEntry(obj, position) ?: return@mapNotNull null

        ShazamPlaylistEntry(match, position)
    }
}

internal fun parseShazamPlaylistItems(json: String, offset: Int = 0): List<ShazamMatch> =
    parseShazamPlaylistEntries(json, offset).map { it.match }

internal fun findShazamHistoryMatch(
    history: List<ShazamMatch>,
    match: ShazamMatch,
    maxTimeDeltaMs: Long = 60_000L,
): ShazamMatch? {
    history.firstOrNull { it.id == match.id }?.let { return it }
    if (spotifyTrackIdFromUri(match.spotifyUri) == null) {
        return null
    }

    return history
        .filter { it.spotifyUri == match.spotifyUri }
        .map { it to abs(it.timestampMs - match.timestampMs) }
        .filter { it.second <= maxTimeDeltaMs }
        .minByOrNull { it.second }
        ?.first
}

internal fun findShazamPlaylistEntry(
    entries: List<ShazamPlaylistEntry>,
    match: ShazamMatch,
): ShazamPlaylistEntry? {
    val found = findShazamHistoryMatch(entries.map { it.match }, match) ?: return null

    return entries.firstOrNull { it.match.id == found.id }
}

internal fun parseCurrentUserId(json: String): String? =
    runCatching { JSONObject(json).optString("id").trim() }.getOrNull()?.takeIf(::validSpotifyUserId)

internal fun findOwnedPlaylistId(
    json: String,
    ownerId: String,
    name: String = SHAZAM_PLAYLIST_NAME,
): String? {
    val root = runCatching { JSONObject(json) }.getOrNull() ?: return null
    val items = root.optJSONArray("items") ?: return null

    for (index in 0 until items.length()) {
        val item = items.optJSONObject(index) ?: continue

        if (item.optString("name").trim() != name) {
            continue
        }

        if (item.optJSONObject("owner")?.optString("id") != ownerId) {
            continue
        }

        val id = item.optString("id").trim()
        if (validSpotifyId(id)) {
            return id
        }
    }

    return null
}

internal fun parsePlaylistId(json: String): String? =
    runCatching { JSONObject(json).optString("id").trim() }.getOrNull()?.takeIf(::validSpotifyId)

internal fun parseSnapshotId(json: String): String? =
    runCatching { JSONObject(json).optString("snapshot_id").trim() }.getOrNull()?.takeIf(String::isNotEmpty)

internal fun shazamPlaylistCreateBody(): String =
    JSONObject()
        .put("name", SHAZAM_PLAYLIST_NAME)
        .put("description", SHAZAM_PLAYLIST_DESCRIPTION)
        .put("public", false)
        .put("collaborative", false)
        .toString()

internal fun shazamPlaylistAddBody(trackUri: String): String =
    JSONObject()
        .put("uris", JSONArray().put(trackUri))
        .put("position", 0)
        .toString()

internal fun shazamPlaylistRemoveBody(
    trackUri: String,
    position: Int?,
    field: String = "items",
    snapshotId: String? = null,
): String {
    val item = JSONObject().put("uri", trackUri)

    // Only the legacy tracks endpoint accepts positions (with a snapshot).
    // The current items endpoint removes by URI alone.
    if (field == "tracks" && position != null && position >= 0) {
        item.put("positions", JSONArray().put(position))
    }

    val body = JSONObject().put(field, JSONArray().put(item))

    if (!snapshotId.isNullOrBlank()) {
        body.put("snapshot_id", snapshotId)
    }

    return body.toString()
}

internal data class SpclientPlaylistPage(
    val entries: List<ShazamPlaylistEntry>,
    val total: Int,
    val scanned: Int,
)

// NOTE: The spclient rootlist is owned by the bridge account, named in its "user" field.
internal fun findSpclientShazamPlaylist(
    json: String,
    name: String = SHAZAM_PLAYLIST_NAME,
): String? {
    val root = runCatching { JSONObject(json) }.getOrNull() ?: return null
    val user = root.optString("user").trim()

    if (!validSpotifyUserId(user)) {
        return null
    }

    val items = root.optJSONArray("playlists") ?: return null

    for (index in 0 until items.length()) {
        val item = items.optJSONObject(index) ?: continue

        if (item.optString("name").trim() != name || item.optString("ownerId").trim() != user) {
            continue
        }

        val id = item.optString("id").trim()
        if (validSpotifyId(id)) {
            return id
        }
    }

    return null
}

internal fun parseSpclientPlaylistPage(json: String): SpclientPlaylistPage? {
    val root = runCatching { JSONObject(json) }.getOrNull() ?: return null
    val items = root.optJSONArray("items") ?: return null

    val entries = (0 until items.length()).mapNotNull { index ->
        val item = items.optJSONObject(index) ?: return@mapNotNull null
        val trackId = spotifyTrackIdFromUri(item.optString("uri").trim())
            ?: item.optString("id").trim().takeIf(::validSpotifyId)
            ?: return@mapNotNull null
        val title = item.optString("title").trim()

        if (title.isEmpty()) {
            return@mapNotNull null
        }

        val position = item.optInt("position", -1)
        if (position < 0) {
            return@mapNotNull null
        }

        val match = ShazamMatch(
            id = "$trackId-${item.optLong("timestampMs", 0L)}-$position",
            title = title,
            artist = item.optString("artist").trim(),
            album = item.optString("album").trim(),
            artwork = item.optString("artwork").trim(),
            spotifyUri = "spotify:track:$trackId",
            timestampMs = item.optLong("timestampMs", 0L),
        )

        ShazamPlaylistEntry(match, position)
    }

    return SpclientPlaylistPage(
        entries = entries,
        total = root.optInt("total", 0),
        scanned = root.optInt("scanned", 0),
    )
}
