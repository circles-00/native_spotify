package app.nativespotify

import org.json.JSONObject
import java.time.Instant
import java.time.YearMonth
import java.time.ZoneId

internal enum class ShareKind(val path: String, val label: String, val filter: String, val itemKind: Int?) {
    SONG("track", "Song", "Songs", BuildConfig.ITEM_TRACK),
    EPISODE("episode", "Episode", "Podcasts", BuildConfig.ITEM_EPISODE),
    SHOW("show", "Podcast", "Podcasts", null),
    ALBUM("album", "Album", "Albums", BuildConfig.ITEM_ALBUM),
    ARTIST("artist", "Artist", "Artists", BuildConfig.ITEM_ARTIST),
    PLAYLIST("playlist", "Playlist", "Playlists", BuildConfig.ITEM_PLAYLIST),
}

private val sharePattern = Regex("""spotify:([a-z]+):([a-zA-Z0-9]{22})""")

internal fun shareKind(uri: String): ShareKind? {
    val match = sharePattern.matchEntire(uri) ?: return null
    return ShareKind.entries.find { it.path == match.groupValues[1] }
}

internal data class SharedMedia(
    val uri: String,
    val kind: ShareKind,
    val title: String = "",
    val detail: String = "",
    val artwork: String = "",
    val artistId: String = "",
    val albumId: String = "",
    val album: String = "",
    val duration: Int = 0,
    val explicit: Boolean = false,
) {
    val playable get() = kind == ShareKind.SONG || kind == ShareKind.EPISODE
    val link get() = "https://open.spotify.com/${kind.path}/${uri.substringAfterLast(':')}"
    val caption get() = listOf(kind.label, detail).filter(String::isNotBlank).joinToString(" • ")

    fun item(): Item? {
        val type = kind.itemKind ?: return null
        val data = JSONObject()
            .put("kind", type).put("id", uri.substringAfterLast(':')).put("title", title)
            .put("detail", detail).put("artwork", artwork).put("playable", playable)
            .put("artistId", artistId).put("albumId", albumId).put("albumTitle", album)
            .put("durationMs", duration).put("explicit", explicit)

        return itemFromJson(data.toString())
    }
}

internal fun parsePreview(data: JSONObject): SharedMedia? {
    val uri = data.optString("uri")
    val kind = shareKind(uri) ?: return null

    return SharedMedia(
        uri, kind, data.optString("title"), data.optString("artist"), data.optString("artwork"),
        data.optString("artist_id"), data.optString("album_id"), data.optString("album"),
        data.optInt("duration_ms"), data.optBoolean("explicit"),
    )
}

internal fun groupedShares(
    history: List<DirectMessage>,
    filter: String?,
    recent: Boolean,
    zone: ZoneId = ZoneId.systemDefault(),
): Map<YearMonth?, List<DirectMessage>> {
    val shares = history.filter {
        val kind = shareKind(it.uri) ?: return@filter false
        filter == null || kind.filter == filter
    }

    val sorted = if (recent) shares.sortedByDescending { it.time } else shares.sortedBy { it.time }

    return sorted.groupBy {
        if (it.time > 0) YearMonth.from(Instant.ofEpochMilli(it.time).atZone(zone)) else null
    }
}
