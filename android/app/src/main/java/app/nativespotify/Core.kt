package app.nativespotify

import android.content.Context
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONArray
import org.json.JSONObject

internal object NativeCore {
    init { System.loadLibrary("native_spotify_android") }

    external fun start(directory: String): Boolean
    external fun connect()
    external fun setClientId(clientId: String): Boolean
    external fun accessToken(): ByteArray?
    external fun disconnect()
    external fun dismissAnnouncement(key: String)
    external fun refresh()
    external fun search(query: String, filter: Int): Boolean
    external fun browse(kind: Int): Boolean
    external fun browseProfile(user: String): Boolean
    external fun browseProfilePeople(kind: Int, user: String): Boolean
    external fun profilePeopleFilter(filter: Int): Boolean
    external fun profileTopRequest()
    external fun profileTopOpen(kind: Int): Boolean
    external fun profilePreviewsRequest(user: String): Boolean
    external fun open(item: String): Boolean
    external fun toggleLike(item: String): Boolean
    external fun artistLikes(item: String): Boolean
    external fun songRadio(item: String): Boolean
    external fun historyAdd(item: String)
    external fun historyRemove(id: String)
    external fun toggleSaved(): Boolean
    external fun discography(group: String): Boolean
    external fun sort(sort: Int, descending: Boolean): Boolean
    external fun filter(query: String): Boolean
    external fun loadMore(): Boolean
    external fun viewport(first: Int)
    external fun libraryViewport(first: Int)
    external fun libraryFilter(query: String)
    external fun librarySort(sort: Int)
    external fun libraryByYou(enabled: Boolean)
    external fun regenerateHome(mask: Int): Boolean
    external fun openCustomMix(index: Int): Boolean
    external fun removeCustomMix(id: String, title: String): Boolean
    external fun customMixRemoveTrack(mixId: String, mixTitle: String, trackId: String): Boolean
    external fun playlistCreate(name: String, trackId: String): Boolean
    external fun playlistUpdate(id: String, name: String, makePublic: Int): Boolean
    external fun playlistRemove(id: String): Boolean
    external fun playlistAddTrack(playlistId: String, trackId: String): Boolean
    external fun playlistRemoveTrack(playlistId: String, trackId: String): Boolean
    external fun playlistInvalidate(id: String)
    external fun spclientAvailable(): Boolean
    external fun spclientRootlist(): String?
    external fun spclientPlaylistPage(playlistId: String, from: Int, length: Int): String?
    external fun spclientCreatePlaylist(name: String, description: String): String?
    external fun spclientRootlistAddFirst(playlistUri: String): Boolean
    external fun spclientAddFirst(playlistId: String, trackUri: String): Boolean
    external fun spclientRemoveAt(playlistId: String, trackUri: String, position: Int): Boolean
    external fun recSeedSearch(query: String, filter: Int): Boolean
    external fun recSeedOpen(itemJson: String): Boolean
    external fun recGenerate(configJson: String): Boolean
    external fun recPlayPreview(startIndex: Int): Boolean
    external fun recRemovePreviewTrack(index: Int): Boolean
    external fun recPinHome(title: String): Boolean
    external fun recSavePlaylist(name: String): Boolean
    external fun shazamSignature(pcm: ShortArray): String?
    external fun shazamSessionCreate(sampleRate: Int, inputGain: Float): Long
    external fun shazamSessionFeed(handle: Long, pcm: ShortArray, count: Int): Float
    external fun shazamSessionSampleMs(handle: Long): Int
    external fun shazamSessionPeakCount(handle: Long): Int
    external fun shazamSessionSignature(handle: Long, maxWindowMs: Int): String?
    external fun shazamSessionDestroy(handle: Long)
    external fun setSearchRadio(enabled: Boolean): Boolean
    external fun setRecProvider(choice: Int): Boolean
    external fun play(item: String): Boolean
    external fun playHistory(item: String): Boolean
    external fun playUpcoming(item: String): Boolean
    external fun startRadio(item: String): Boolean
    external fun enqueue(item: String): Boolean
    external fun dequeue(id: String): Boolean
    external fun playQueued(id: String): Boolean
    external fun clearQueue(): Boolean
    external fun queueViewport(first: Int)
    external fun queueVisible(visible: Boolean)
    external fun lyricsVisible(visible: Boolean)
    external fun messagesSubmit(session: Int, request: ByteArray): Int
    external fun messagesTake(ticket: Int): ByteArray?
    external fun friendsVisible(visible: Boolean)
    external fun jam(action: Int)
    external fun jamRemove(member: Int, revision: Int)
    external fun friendsLogin()
    external fun friendsCancelLogin()
    external fun friendsRefresh()
    external fun friendsLogout()
    external fun friendsPlay(index: Int): Boolean
    external fun creditsOpen(item: String): Boolean
    external fun creditsRetry()
    external fun creditsLogin()
    external fun creditsCancelLogin()
    external fun creditsClose()
    external fun playCollection(): Boolean
    external fun playList(): Boolean
    external fun playPopular(index: Int): Boolean
    external fun action(action: Int)
    external fun seek(fraction: Int): Boolean
    external fun seekLyric(uri: String, position: Int): Boolean
    external fun tick(visible: Boolean): Int
    external fun enginePlaybackChanged()
    external fun devicesVisible(visible: Boolean)
    external fun transferTo(id: String): Boolean
    external fun transferHere(): Boolean
    external fun volume(percent: Int): Boolean
    external fun engineStop()
    external fun engineRestart()
    external fun engineExited(id: Int, code: Int)
    external fun snapshot(): ByteArray?
}

internal data class Item(
    val kind: Int, val id: String, val title: String, val detail: String, val guests: String, val artwork: String,
    val playable: Boolean, val durationMs: Int, val explicit: Boolean, val liked: Boolean, val trackNumber: Int,
    val discNumber: Int, val artistId: String, val albumId: String, val albumTitle: String,
    val releaseDate: String, val albumType: String, val ownerId: String, val json: String,
    val likeUnknown: Boolean = false, val lyricsMatch: Boolean = false,
) {
    val uri: String get() = "spotify:${kindName(kind)}:$id"

}

internal fun kindName(kind: Int) = when (kind) {
    BuildConfig.ITEM_TRACK -> "track"
    BuildConfig.ITEM_ALBUM -> "album"
    BuildConfig.ITEM_PLAYLIST -> "playlist"
    BuildConfig.ITEM_EPISODE -> "episode"
    else -> "artist"
}

internal data class ListState(
    val kind: Int = -1, val searchFilter: Int = 0, val query: String = "", val id: String = "", val title: String = "",
    val artwork: String = "", val first: Int = 0, val count: Int = 0, val total: Int = 0, val durationMs: Long = 0,
    val sort: Int = 0, val descending: Boolean = false, val filter: String = "", val loaded: Boolean = false,
    val more: Boolean = false, val loading: Boolean = false, val revision: Int = 0, val arrangeable: Boolean = false,
    val rows: List<Item> = emptyList(),
    val owner: String = "",
) {
    fun row(index: Int): Item? = rows.getOrNull(index - first)
}

internal data class Page(val total: Int = 0, val loaded: Boolean = false, val items: List<Item> = emptyList())

internal data class Details(
    val item: Item? = null, val artist: Item? = null, val popular: List<Item> = emptyList(), val release: String = "",
    val duration: String = "", val label: String = "", val copyrights: String = "", val totalTracks: Int = 0,
    val followers: Long = 0, val followersKnown: Boolean = false, val popularLoaded: Boolean = false,
    val loaded: Boolean = false, val saved: Boolean = false, val savedKnown: Boolean = false, val saving: Boolean = false,
    val permissionRequired: Boolean = false,
)

internal data class PlaybackInfo(
    val playing: Boolean = false, val shuffle: Boolean = false, val repeat: Int = 0, val uri: String = "",
    val contextUri: String = "", val title: String = "", val artist: String = "", val artistId: String = "",
    val album: String = "", val albumId: String = "", val artwork: String = "", val device: String = "",
    val positionMs: Int = 0, val durationMs: Int = 0, val hasDevice: Boolean = false, val canSeek: Boolean = false,
    val canPrevious: Boolean = true, val canNext: Boolean = true, val liked: Boolean = false, val revision: Int = 0,
    val receivedAt: Long = 0, val deviceId: String = "", val volume: Int = -1, val canVolume: Boolean = false,
    val changingTrack: Boolean = false,
    val seeking: Boolean = false,
    val likeUnknown: Boolean = false,
) {
    fun position(now: Long = clock()): Int {
        val advancing = playing && !changingTrack && !seeking
        val moved = if (advancing) (now - receivedAt).coerceAtLeast(0) else 0

        if (advancing && repeat == BuildConfig.REPEAT_TRACK && durationMs > 0) {
            return ((positionMs + moved) % durationMs).toInt()
        }

        return (positionMs + moved).coerceIn(0, durationMs.toLong().coerceAtLeast(0)).toInt()
    }

    fun item(): Item? {
        val id = uri.removePrefix("spotify:track:").takeIf { uri.startsWith("spotify:track:") } ?: return null
        return itemFromJson(JSONObject().put("kind", BuildConfig.ITEM_TRACK).put("id", id).put("title", title)
            .put("detail", artist).put("artistId", artistId).put("albumId", albumId).put("albumTitle", album)
            .put("artwork", artwork).put("playable", true).put("liked", liked).put("likeUnknown", likeUnknown)
            .put("durationMs", durationMs).toString())
    }
}

internal fun clock(): Long = System.nanoTime() / 1_000_000

internal data class DeviceInfo(val id: String, val name: String, val type: String, val active: Boolean,
                               val restricted: Boolean, val canTransfer: Boolean, val here: Boolean)

internal data class DevicesInfo(val engineId: String = "", val remoteSelected: Boolean = false,
                                val items: List<DeviceInfo> = emptyList())

internal data class QueueInfo(val first: Int = 0, val total: Int = 0, val queued: Int = 0, val current: Item? = null,
                              val items: List<Item> = emptyList(), val added: Int = 0) {
    // Songs queued in the app or by people come first, then the playing context ("Next up").
    val upcoming get() = queued + added
    val firstHeading get() = if (upcoming > 0) "Next in queue" else "Next up"

    fun startsContext(index: Int) = upcoming > 0 && first + index == upcoming
}

internal data class LyricWord(val startMs: Int, val endMs: Int, val text: String)
internal data class LyricLine(
    val timeMs: Int,
    val text: String,
    val endMs: Int = 0,
    val background: Boolean = false,
    val opposite: Boolean = false,
    val words: List<LyricWord> = emptyList(),
)
internal data class LyricsInfo(
    val state: Int = 0,
    val uri: String = "",
    val active: Int = -1,
    val text: String = "",
    val lines: List<LyricLine> = emptyList(),
    val wordSynced: Boolean = false,
)

internal data class FriendActivityInfo(
    val timestampMs: Long = 0L,
    val isPlaying: Boolean = false,
    val age: String = "",
    val userName: String = "",
    val userUri: String = "",
    val userId: String = "",
    val userImage: String = "",
    val trackId: String = "",
    val trackName: String = "",
    val artistId: String = "",
    val artistName: String = "",
    val albumId: String = "",
    val albumName: String = "",
    val contextKind: Int = 0,
    val contextId: String = "",
    val contextName: String = "",
    val trackImage: String = "",
) {
    fun trackItem(): Item? {
        if (trackId.isEmpty()) {
            return null
        }

        val json = JSONObject()
            .put("kind", BuildConfig.ITEM_TRACK)
            .put("id", trackId)
            .put("title", trackName)
            .put("detail", artistName)
            .put("artistId", artistId)
            .put("albumId", albumId)
            .put("albumTitle", albumName)
            .put("artwork", trackImage)
            .put("playable", true)
            .toString()

        return itemFromJson(json)
    }

    fun artistItem(): Item? =
        artistId.takeIf { it.isNotEmpty() }?.let { itemStub(BuildConfig.ITEM_ARTIST, it, artistName, "") }

    fun albumItem(): Item? =
        albumId.takeIf { it.isNotEmpty() }?.let { itemStub(BuildConfig.ITEM_ALBUM, it, albumName, trackImage) }

    fun contextItem(): Item? {
        if (contextId.isEmpty()) {
            return null
        }

        if (contextKind != BuildConfig.ITEM_ALBUM &&
            contextKind != BuildConfig.ITEM_PLAYLIST &&
            contextKind != BuildConfig.ITEM_ARTIST) {
            return null
        }

        val art = if (contextKind == BuildConfig.ITEM_ALBUM) trackImage else ""
        return itemStub(contextKind, contextId, contextName, art)
    }
}

internal data class FriendsInfo(
    val available: Boolean = false,
    val state: Int = BuildConfig.FRIENDS_IDLE,
    val connected: Boolean = false,
    val revision: Int = 0,
    val error: String = "",
    val items: List<FriendActivityInfo> = emptyList(),
)

internal data class CreditArtistInfo(
    val name: String = "",
    val artistId: String = "",
    val subroles: String = "",
)

internal data class CreditRoleInfo(
    val title: String = "",
    val artists: List<CreditArtistInfo> = emptyList(),
)

internal data class TrackCreditsInfo(
    val state: Int = BuildConfig.CREDITS_IDLE,
    val revision: Int = 0,
    val available: Boolean = false,
    val signingIn: Boolean = false,
    val trackId: String = "",
    val trackTitle: String = "",
    val trackArtist: String = "",
    val trackArtwork: String = "",
    val error: String = "",
    val roles: List<CreditRoleInfo> = emptyList(),
    val sources: List<String> = emptyList(),
)

internal data class CoreProfile(
    val id: String = "", val name: String = "", val artwork: String = "", val loaded: Boolean = false,
)

internal data class ProfilePersonInfo(
    val user: String = "", val name: String = "", val image: String = "",
    val kind: Int = BuildConfig.PROFILE_PERSON_PROFILE,
)

internal data class ProfileSocialInfo(
    val user: String = "", val loaded: Boolean = false, val loading: Boolean = false,
    val followersKnown: Boolean = false, val followers: Long = 0,
    val followingKnown: Boolean = false, val following: Long = 0,
    val error: String = "", val revision: Int = 0,
)

internal data class ProfilePeopleInfo(
    val kind: Int = 0, val user: String = "", val loaded: Boolean = false, val loading: Boolean = false,
    val hasArtists: Boolean = false, val hasFriends: Boolean = false,
    val total: Int = 0, val filter: Int = BuildConfig.PROFILE_PEOPLE_FILTER_ALL, val filteredTotal: Int = 0,
    val error: String = "", val revision: Int = 0,
    val people: List<ProfilePersonInfo> = emptyList(),
)

internal data class ProfilePreviewsInfo(
    val user: String = "",
    val followers: List<ProfilePersonInfo> = emptyList(),
    val following: List<ProfilePersonInfo> = emptyList(),
    val followersBackedOff: Boolean = false,
    val followingBackedOff: Boolean = false,
)

internal data class ProfileTopInfo(
    val loading: Boolean = false, val loaded: Boolean = false, val revision: Int = 0, val error: String = "",
    val artistCount: Int = 0, val trackCount: Int = 0,
    val artists: List<Item> = emptyList(), val tracks: List<Item> = emptyList(),
)

internal data class RecPreviewTrackInfo(
    val id: String, val title: String, val detail: String, val artwork: String,
    val durationMs: Int, val playable: Boolean, val explicit: Boolean, val liked: Boolean,
)

internal data class RecPreviewInfo(
    val loading: Boolean = false, val ready: Boolean = false, val count: Int = 0, val uniqueArtists: Int = 0,
    val savingPlaylist: Boolean = false, val pinnedHome: Boolean = false, val savedPlaylistId: String = "",
    val savedPlaylistName: String = "", val error: String = "", val saveNotice: String = "",
    val tracks: List<RecPreviewTrackInfo> = emptyList(),
)

internal data class RecSeedItemInfo(
    val kind: Int, val id: String, val title: String, val detail: String, val artwork: String,
    val releaseDate: String, val durationMs: Int, val playable: Boolean, val json: String,
)

internal data class RecSeedBrowserInfo(
    val loading: Boolean = false, val drilled: Boolean = false, val containerTitle: String = "",
    val containerId: String = "", val error: String = "", val items: List<RecSeedItemInfo> = emptyList(),
)

internal data class PlaylistAdditionInfo(val playlistId: String, val trackId: String, val state: Int)

internal data class CoreState(
    val announcement: Announcement? = null,
    val started: Boolean = false, val authenticated: Boolean = false, val connecting: Boolean = false,
    val loadingIntro: Boolean = true, val playbackPreparing: Boolean = false, val status: String = "", val clientId: String = "", val session: Int = 0, val searchRadio: Boolean = false, val recProvider: Int = 0,
    val librarySort: Int = 0, val libraryByYou: Boolean = false,
    val profile: CoreProfile = CoreProfile(),
    val viewedProfile: CoreProfile = CoreProfile(),
    val profileSocial: ProfileSocialInfo = ProfileSocialInfo(),
    val profilePeople: ProfilePeopleInfo = ProfilePeopleInfo(),
    val profilePreviews: ProfilePreviewsInfo = ProfilePreviewsInfo(),
    val profileTop: ProfileTopInfo = ProfileTopInfo(),
    val savedTracks: Page = Page(), val savedAlbums: Page = Page(),
    val playlistsPage: Page = Page(), val recent: List<Item> = emptyList(), val recentLoaded: Boolean = false,
    val recentPermissionRequired: Boolean = false,
    val dailyMixes: List<Item> = emptyList(), val discoverMixes: List<Item> = emptyList(),
    val suggestedPlaylists: List<Item> = emptyList(), val recommendedTracks: List<Item> = emptyList(),
    val homeRefreshMask: Int = 0,
    val customHome: List<Item> = emptyList(),
    val recPreview: RecPreviewInfo = RecPreviewInfo(),
    val recSeedBrowser: RecSeedBrowserInfo = RecSeedBrowserInfo(),
    val additions: List<PlaylistAdditionInfo> = emptyList(),
    val list: ListState = ListState(),
    val playlists: ListState = ListState(), val details: Details = Details(), val searchTop: Item? = null,
    val searchArtists: List<Item> = emptyList(), val searchAlbums: List<Item> = emptyList(),
    val searchPlaylists: List<Item> = emptyList(), val history: List<Item> = emptyList(),
    val artistLikedCount: Int = 0, val artistLikesReady: Boolean = false, val artistLikesFailed: Boolean = false,
    val playback: PlaybackInfo = PlaybackInfo(), val queue: QueueInfo = QueueInfo(), val lyrics: LyricsInfo = LyricsInfo(),
    val jam: JamInfo = JamInfo(),
    val friends: FriendsInfo = FriendsInfo(),
    val credits: TrackCreditsInfo = TrackCreditsInfo(),
    val engine: Int = 0, val engineMessage: String = "", val setupRevision: Int = 0,
    val devices: DevicesInfo = DevicesInfo(),
)

private fun JSONArray?.objects(): List<JSONObject> = (0 until (this?.length() ?: 0)).mapNotNull { this?.optJSONObject(it) }

private fun JSONArray?.profilePeople(): List<ProfilePersonInfo> = objects().map {
    ProfilePersonInfo(
        it.optString("user"), it.optString("name"), it.optString("image"),
        it.optInt("kind", BuildConfig.PROFILE_PERSON_PROFILE),
    )
}

internal fun itemFromJson(json: String): Item? = runCatching { JSONObject(json).item() }.getOrNull()

internal fun itemStub(kind: Int, id: String, title: String, artwork: String): Item =
    itemFromJson(JSONObject().put("kind", kind).put("id", id).put("title", title).put("artwork", artwork).put("playable", true).toString())!!

private fun JSONObject.item() = Item(
    optInt("kind"), optString("id"), optString("title"), optString("detail"), optString("guests"),
    optString("artwork"), optBoolean("playable"), optInt("durationMs"), optBoolean("explicit"), optBoolean("liked"),
    optInt("trackNumber"), optInt("discNumber"), optString("artistId"), optString("albumId"), optString("albumTitle"),
    optString("releaseDate"), optString("albumType"), optString("ownerId"), toString(),
    likeUnknown = optBoolean("likeUnknown"), lyricsMatch = optBoolean("lyricsMatch"),
)

private fun JSONObject.items(key: String) = optJSONArray(key).objects().map { it.item() }

private fun JSONObject.list(): ListState = ListState(
    optInt("kind", -1), optInt("searchFilter"), optString("query"), optString("id"), optString("title"),
    optString("artwork"), optInt("first"), optInt("count"), optInt("total"), optLong("durationMs"), optInt("sort"),
    optBoolean("descending"), optString("filter"), optBoolean("loaded"), optBoolean("more"), optBoolean("loading"),
    optInt("revision"), optBoolean("arrangeable"), items("rows"),
    owner = optString("owner"),
)

private fun JSONObject.page() = Page(optInt("total"), optBoolean("loaded"), items("items"))

private fun JSONObject.playback(now: Long) = PlaybackInfo(
    optBoolean("playing"), optBoolean("shuffle"), optInt("repeat"), optString("uri"), optString("contextUri"),
    optString("title"), optString("artist"), optString("artistId"), optString("album"), optString("albumId"),
    optString("artwork"), optString("device"), optInt("positionMs"), optInt("durationMs"), optBoolean("hasDevice"),
    optBoolean("canSeek"), optBoolean("canPrevious", true), optBoolean("canNext", true), optBoolean("liked"),
    optInt("revision"), now, optString("deviceId"), optInt("volume", -1), optBoolean("canVolume"),
    optBoolean("changingTrack"),
    optBoolean("seeking"),
    likeUnknown = optBoolean("likeUnknown"),
)

private fun JSONObject.devices(): DevicesInfo {
    val engine = optString("engineId")
    return DevicesInfo(engine, optBoolean("remoteSelected"), optJSONArray("items").objects().map {
        DeviceInfo(it.optString("id"), it.optString("name"), it.optString("type"), it.optBoolean("active"),
            it.optBoolean("restricted"), it.optBoolean("canTransfer"), engine.isNotEmpty() && it.optString("id") == engine)
    })
}

private fun JSONObject.friends(): FriendsInfo = FriendsInfo(
    available = optBoolean("available"),
    state = optInt("state", BuildConfig.FRIENDS_IDLE),
    connected = optBoolean("connected"),
    revision = optInt("revision"),
    error = optString("error"),
    items = optJSONArray("items").objects().map {
        FriendActivityInfo(
            timestampMs = it.optLong("timestampMs"),
            isPlaying = it.optBoolean("isPlaying"),
            age = it.optString("age"),
            userName = it.optString("userName"),
            userUri = it.optString("userUri"),
            userId = it.optString("userId"),
            userImage = it.optString("userImage"),
            trackId = it.optString("trackId"),
            trackName = it.optString("trackName"),
            artistId = it.optString("artistId"),
            artistName = it.optString("artistName"),
            albumId = it.optString("albumId"),
            albumName = it.optString("albumName"),
            contextKind = it.optInt("contextKind"),
            contextId = it.optString("contextId"),
            contextName = it.optString("contextName"),
            trackImage = it.optString("trackImage"),
        )
    },
)

private fun JSONObject.credits(): TrackCreditsInfo {
    val sourcesArray = optJSONArray("sources")
    val sources = (0 until (sourcesArray?.length() ?: 0))
        .mapNotNull { sourcesArray?.optString(it)?.takeIf(String::isNotEmpty) }

    return TrackCreditsInfo(
        state = optInt("state", BuildConfig.CREDITS_IDLE),
        revision = optInt("revision"),
        available = optBoolean("available"),
        signingIn = optBoolean("signingIn"),
        trackId = optString("trackId"),
        trackTitle = optString("trackTitle"),
        trackArtist = optString("trackArtist"),
        trackArtwork = optString("trackArtwork"),
        error = optString("error"),
        roles = optJSONArray("roles").objects().map { role ->
            CreditRoleInfo(
                title = role.optString("title"),
                artists = role.optJSONArray("artists").objects().map { artist ->
                    CreditArtistInfo(
                        name = artist.optString("name"),
                        artistId = artist.optString("artistId"),
                        subroles = artist.optString("subroles"),
                    )
                },
            )
        },
        sources = sources,
    )
}

internal fun parseSnapshot(json: String, now: Long = clock()): CoreState {
    val root = JSONObject(json)
    val queue = root.optJSONObject("queue") ?: JSONObject()
    val lyrics = root.optJSONObject("lyrics") ?: JSONObject()
    val library = root.optJSONArray("library").objects().map { it.page() }
    val details = root.optJSONObject("details") ?: JSONObject()
    val profile = root.optJSONObject("profile") ?: JSONObject()
    val viewedProfile = root.optJSONObject("viewedProfile") ?: JSONObject()
    val social = root.optJSONObject("profileSocial") ?: JSONObject()
    val people = root.optJSONObject("profilePeople") ?: JSONObject()
    val previews = root.optJSONObject("profilePreviews") ?: JSONObject()
    val top = root.optJSONObject("profileTop") ?: JSONObject()

    return CoreState(
        started = true,
        authenticated = root.optBoolean("authenticated"),
        connecting = root.optBoolean("connecting"),
        loadingIntro = root.optBoolean("loadingIntro"),
        playbackPreparing = root.optBoolean("playbackPreparing"),
        announcement = root.optJSONObject("announcement")?.let {
            Announcement(it.getString("key"), it.getString("title"), it.getString("message"),
                it.getString("severity"), it.getBoolean("dismissible"))
        },
        status = root.optString("status"),
        clientId = root.optString("clientId"),
        session = root.optInt("session"),
        searchRadio = root.optBoolean("searchRadio"),
        recProvider = root.optInt("recProvider"),
        librarySort = root.optInt("librarySort"),
        libraryByYou = root.optBoolean("libraryByYou"),
        profile = CoreProfile(profile.optString("id"), profile.optString("name"), profile.optString("artwork"),
            profile.optBoolean("loaded")),
        viewedProfile = CoreProfile(viewedProfile.optString("id"), viewedProfile.optString("name"),
            viewedProfile.optString("artwork"), viewedProfile.optBoolean("loaded")),
        profileSocial = ProfileSocialInfo(
            user = social.optString("user"),
            loaded = social.optBoolean("loaded"),
            loading = social.optBoolean("loading"),
            followersKnown = social.optBoolean("followersKnown"),
            followers = social.optLong("followers"),
            followingKnown = social.optBoolean("followingKnown"),
            following = social.optLong("following"),
            error = social.optString("error"),
            revision = social.optInt("revision"),
        ),
        profilePeople = ProfilePeopleInfo(
            kind = people.optInt("kind"),
            user = people.optString("user"),
            loaded = people.optBoolean("loaded"),
            loading = people.optBoolean("loading"),
            hasArtists = people.optBoolean("hasArtists"),
            hasFriends = people.optBoolean("hasFriends"),
            total = people.optInt("total"),
            filter = people.optInt("filter", BuildConfig.PROFILE_PEOPLE_FILTER_ALL),
            filteredTotal = people.optInt("filteredTotal"),
            error = people.optString("error"),
            revision = people.optInt("revision"),
            people = people.optJSONArray("people").profilePeople(),
        ),
        profilePreviews = ProfilePreviewsInfo(
            user = previews.optString("user"),
            followers = previews.optJSONArray("followers").profilePeople(),
            following = previews.optJSONArray("following").profilePeople(),
            followersBackedOff = previews.optBoolean("followersBackedOff"),
            followingBackedOff = previews.optBoolean("followingBackedOff"),
        ),
        profileTop = ProfileTopInfo(
            loading = top.optBoolean("loading"),
            loaded = top.optBoolean("loaded"),
            revision = top.optInt("revision"),
            error = top.optString("error"),
            artistCount = top.optInt("artistCount"),
            trackCount = top.optInt("trackCount"),
            artists = top.items("artists"),
            tracks = top.items("tracks"),
        ),
        savedTracks = library.getOrElse(0) { Page() },
        savedAlbums = library.getOrElse(1) { Page() },
        playlistsPage = library.getOrElse(2) { Page() },
        recent = root.items("recent"),
        recentLoaded = root.optBoolean("recentLoaded"),
        recentPermissionRequired = root.optBoolean("recentPermissionRequired"),
        dailyMixes = root.items("dailyMixes"),
        discoverMixes = root.items("discoverMixes"),
        suggestedPlaylists = root.items("suggestedPlaylists"),
        recommendedTracks = root.items("recommendedTracks"),
        homeRefreshMask = root.optInt("homeRefreshMask"),
        customHome = root.items("customHome"),
        recPreview = root.optJSONObject("recPreview")?.let { rp ->
            RecPreviewInfo(
                loading = rp.optBoolean("loading"),
                ready = rp.optBoolean("ready"),
                count = rp.optInt("count"),
                uniqueArtists = rp.optInt("uniqueArtists"),
                savingPlaylist = rp.optBoolean("savingPlaylist"),
                pinnedHome = rp.optBoolean("pinnedHome"),
                savedPlaylistId = rp.optString("savedPlaylistId"),
                savedPlaylistName = rp.optString("savedPlaylistName"),
                error = rp.optString("error"),
                saveNotice = rp.optString("saveNotice"),
                tracks = rp.optJSONArray("tracks").objects().map { t ->
                    RecPreviewTrackInfo(
                        t.optString("id"), t.optString("title"), t.optString("detail"), t.optString("artwork"),
                        t.optInt("durationMs"), t.optBoolean("playable"), t.optBoolean("explicit"), t.optBoolean("liked"),
                    )
                },
            )
        } ?: RecPreviewInfo(),
        recSeedBrowser = root.optJSONObject("recSeedBrowser")?.let { sb ->
            RecSeedBrowserInfo(
                loading = sb.optBoolean("loading"),
                drilled = sb.optBoolean("drilled"),
                containerTitle = sb.optString("containerTitle"),
                containerId = sb.optString("containerId"),
                error = sb.optString("error"),
                items = sb.optJSONArray("items").objects().map { s ->
                    RecSeedItemInfo(
                        s.optInt("kind"), s.optString("id"), s.optString("title"), s.optString("detail"),
                        s.optString("artwork"), s.optString("releaseDate"), s.optInt("durationMs"),
                        s.optBoolean("playable"), s.toString(),
                    )
                },
            )
        } ?: RecSeedBrowserInfo(),
        additions = root.optJSONArray("additions").objects().map { a ->
            PlaylistAdditionInfo(a.optString("playlistId"), a.optString("trackId"), a.optInt("state"))
        },
        list = root.optJSONObject("list")?.list() ?: ListState(),
        playlists = root.optJSONObject("playlists")?.list() ?: ListState(),
        details = Details(
            details.items("item").firstOrNull()?.takeIf { it.id.isNotEmpty() },
            details.items("artist").firstOrNull()?.takeIf { it.id.isNotEmpty() },
            details.items("popular"), details.optString("release"), details.optString("duration"),
            details.optString("label"), details.optString("copyrights"), details.optInt("totalTracks"),
            details.optLong("followers"), details.optBoolean("followersKnown"), details.optBoolean("popularLoaded"),
            details.optBoolean("loaded"), details.optBoolean("saved"), details.optBoolean("savedKnown"),
            details.optBoolean("saving"), details.optBoolean("permissionRequired")),
        searchTop = root.items("searchTop").firstOrNull(),
        searchArtists = root.items("searchArtists"),
        searchAlbums = root.items("searchAlbums"),
        searchPlaylists = root.items("searchPlaylists"),
        history = root.items("history"),
        artistLikedCount = root.optInt("artistLikedCount"),
        artistLikesReady = root.optBoolean("artistLikesReady"),
        artistLikesFailed = root.optBoolean("artistLikesFailed"),
        playback = root.optJSONObject("playback")?.playback(now) ?: PlaybackInfo(),
        queue = QueueInfo(queue.optInt("first"), queue.optInt("total"), queue.optInt("queued"),
            queue.items("current").firstOrNull(), queue.items("items"), queue.optInt("added")),
        lyrics = LyricsInfo(
            state = lyrics.optInt("state"),
            uri = lyrics.optString("uri"),
            active = lyrics.optInt("active", -1),
            text = lyrics.optString("text"),
            lines = lyrics.optJSONArray("lines").objects().map { lineObj ->
                LyricLine(
                    timeMs = lineObj.optInt("timeMs"),
                    text = lineObj.optString("text"),
                    endMs = lineObj.optInt("endMs"),
                    background = lineObj.optBoolean("background"),
                    opposite = lineObj.optBoolean("opposite"),
                    words = lineObj.optJSONArray("words").objects().map { w ->
                        LyricWord(w.optInt("startMs"), w.optInt("endMs"), w.optString("text"))
                    },
                )
            },
            wordSynced = lyrics.optBoolean("wordSynced"),
        ),
        jam = root.optJSONObject("jam")?.jam() ?: JamInfo(),
        friends = root.optJSONObject("friends")?.friends() ?: FriendsInfo(),
        credits = root.optJSONObject("credits")?.credits() ?: TrackCreditsInfo(),
        engine = root.optInt("engine"),
        engineMessage = root.optString("engineMessage"),
        setupRevision = root.optInt("setupRevision"),
        devices = root.optJSONObject("devices")?.devices() ?: DevicesInfo(),
    )
}

internal object Core {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    val sleepTimer = SleepTimer(scope) { action(BuildConfig.ACTION_PAUSE) }
    @OptIn(kotlinx.coroutines.ExperimentalCoroutinesApi::class)
    private val commands = Dispatchers.Default.limitedParallelism(1)
    private val wakes = Channel<Unit>(Channel.CONFLATED)
    private val ticks = Channel<Unit>(Channel.CONFLATED)
    @Volatile private var visible = false
    @Volatile private var context: Context? = null
    private val mutableState = MutableStateFlow(CoreState())
    val state: StateFlow<CoreState> = mutableState
    @Volatile private var started = false

    @Synchronized
    fun start(context: Context) {
        if (started) {
            return
        }

        this.context = context.applicationContext
        CoreHost.initialize(context)
        CoreHost.upgradeSignIn(context)
        scope.launch {
            for (wake in wakes) {
                NativeCore.snapshot()?.let { bytes ->
                    runCatching { parseSnapshot(bytes.decodeToString()) }.onSuccess(::publish)
                }
            }
        }
        scope.launch {
            while (true) {
                val wait = NativeCore.tick(visible || state.value.playback.playing || EngineHost.running)

                if (wait < 0) {
                    ticks.receive()
                } else {
                    withTimeoutOrNull(wait.toLong()) { ticks.receive() }
                }
            }
        }
        started = NativeCore.start(context.filesDir.resolve("core").path)
        requestSnapshot()
    }

    private fun publish(next: CoreState) {
        val before = mutableState.value
        mutableState.value = next

        if (next.engine != before.engine && next.engine == BuildConfig.ENGINE_READY) {
            Engine.ready()
        }
    }

    fun requestSnapshot() {
        wakes.trySend(Unit)
        ticks.trySend(Unit)
    }

    fun setVisible(value: Boolean) {
        visible = value
        ticks.trySend(Unit)
    }

    private fun send(command: () -> Unit) {
        scope.launch(commands) {
            command()
            requestSnapshot()
        }
    }

    fun connect() = send { NativeCore.connect() }
    fun setClientId(clientId: String) = send { NativeCore.setClientId(clientId.trim()) }
    fun disconnect() {
        sleepTimer.cancel()
        send { NativeCore.disconnect() }
    }
    fun dismissAnnouncement(key: String) = send { NativeCore.dismissAnnouncement(key) }

    fun refresh() = send { NativeCore.refresh() }
    fun search(query: String, filter: Int) = send { NativeCore.search(query, filter) }
    fun browse(kind: Int) = send { NativeCore.browse(kind) }
    fun browseProfile(user: String) = send { NativeCore.browseProfile(user) }
    fun browseProfilePeople(kind: Int, user: String) = send { NativeCore.browseProfilePeople(kind, user) }
    fun profilePeopleFilter(filter: Int) = send { NativeCore.profilePeopleFilter(filter) }
    fun profileTopRequest() = send { NativeCore.profileTopRequest() }
    fun profileTopOpen(kind: Int) = send { NativeCore.profileTopOpen(kind) }
    fun profilePreviewsRequest(user: String) = send { NativeCore.profilePreviewsRequest(user) }
    fun open(item: Item) = send { NativeCore.open(item.json) }
    fun toggleLike(item: Item) = send { NativeCore.toggleLike(item.json) }
    fun artistLikes(item: Item) = send { NativeCore.artistLikes(item.json) }
    fun songRadio(item: Item) = send { NativeCore.songRadio(item.json) }
    fun historyAdd(item: Item) = send { NativeCore.historyAdd(item.json) }
    fun historyRemove(item: Item) = send { NativeCore.historyRemove(item.id) }
    fun toggleSaved() = send { NativeCore.toggleSaved() }
    fun discography(group: String) = send { NativeCore.discography(group) }
    fun sort(sort: Int, descending: Boolean) = send { NativeCore.sort(sort, descending) }
    fun filter(query: String) = send { NativeCore.filter(query) }
    fun loadMore() = send { NativeCore.loadMore() }
    fun viewport(first: Int) = send { NativeCore.viewport(first) }
    fun libraryViewport(first: Int) = send { NativeCore.libraryViewport(first) }
    fun libraryFilter(query: String) = send { NativeCore.libraryFilter(query) }
    fun librarySort(sort: Int) = send { NativeCore.librarySort(sort) }
    fun libraryByYou(enabled: Boolean) = send { NativeCore.libraryByYou(enabled) }
    fun regenerateHome(mask: Int = 0x0F) = send { NativeCore.regenerateHome(mask) }
    fun openCustomMix(index: Int) = send { NativeCore.openCustomMix(index) }
    fun removeCustomMix(id: String, title: String) = send { NativeCore.removeCustomMix(id, title) }
    fun customMixRemoveTrack(mixId: String, mixTitle: String, trackId: String) =
        send { NativeCore.customMixRemoveTrack(mixId, mixTitle, trackId) }
    fun playlistCreate(name: String, trackId: String = "") =
        send { NativeCore.playlistCreate(name, trackId) }
    fun playlistUpdate(id: String, name: String, makePublic: Int = -1) =
        send { NativeCore.playlistUpdate(id, name, makePublic) }
    fun playlistRemove(id: String) = send { NativeCore.playlistRemove(id) }
    fun playlistAddTrack(playlistId: String, trackId: String) =
        send { NativeCore.playlistAddTrack(playlistId, trackId) }
    fun playlistRemoveTrack(playlistId: String, trackId: String) =
        send { NativeCore.playlistRemoveTrack(playlistId, trackId) }
    fun playlistInvalidate(id: String) = send { NativeCore.playlistInvalidate(id) }
    fun recSeedSearch(query: String, filter: Int = BuildConfig.SEARCH_ALL) =
        send { NativeCore.recSeedSearch(query, filter) }
    fun recSeedOpen(item: RecSeedItemInfo) = send { NativeCore.recSeedOpen(item.json) }
    fun recGenerate(configJson: String) = send { NativeCore.recGenerate(configJson) }
    fun recPlayPreview(startIndex: Int) = send { NativeCore.recPlayPreview(startIndex) }
    fun recRemovePreviewTrack(index: Int) = send { NativeCore.recRemovePreviewTrack(index) }
    fun recPinHome(title: String) = send { NativeCore.recPinHome(title) }
    fun recSavePlaylist(name: String) = send { NativeCore.recSavePlaylist(name) }
    fun setSearchRadio(enabled: Boolean) = send { NativeCore.setSearchRadio(enabled) }
    fun setRecProvider(choice: Int) = send { NativeCore.setRecProvider(choice) }
    fun play(item: Item) = send { NativeCore.play(item.json) }
    fun playHistory(item: Item) = send { NativeCore.playHistory(item.json) }
    fun playUpcoming(item: Item) = send { NativeCore.playUpcoming(item.json) }
    fun startRadio(item: Item) = send { NativeCore.startRadio(item.json) }
    fun enqueue(item: Item) = send { NativeCore.enqueue(item.json) }
    fun dequeue(item: Item) = send { NativeCore.dequeue(item.id) }
    fun playQueued(item: Item) = send { NativeCore.playQueued(item.id) }
    fun clearQueue() = send { NativeCore.clearQueue() }
    fun queueViewport(first: Int) = send { NativeCore.queueViewport(first) }
    fun queueVisible(visible: Boolean) = send { NativeCore.queueVisible(visible) }
    fun lyricsVisible(visible: Boolean) = send { NativeCore.lyricsVisible(visible) }
    fun friendsVisible(visible: Boolean) = send { NativeCore.friendsVisible(visible) }
    fun jam(action: Int) = send { NativeCore.jam(action) }
    fun jamRemove(member: Int, revision: Int) = send { NativeCore.jamRemove(member, revision) }
    fun friendsLogin() = send { NativeCore.friendsLogin() }
    fun friendsCancelLogin() = send { NativeCore.friendsCancelLogin() }
    fun friendsRefresh() = send { NativeCore.friendsRefresh() }
    fun friendsLogout() = send { NativeCore.friendsLogout() }
    fun friendsPlay(index: Int) = send { NativeCore.friendsPlay(index) }
    fun creditsOpen(item: Item) = send { NativeCore.creditsOpen(item.json) }
    fun creditsRetry() = send { NativeCore.creditsRetry() }
    fun creditsLogin() = send { NativeCore.creditsLogin() }
    fun creditsCancelLogin() = send { NativeCore.creditsCancelLogin() }
    fun creditsClose() = send { NativeCore.creditsClose() }
    fun playCollection() = send { NativeCore.playCollection() }
    fun playList() = send { NativeCore.playList() }
    fun playPopular(index: Int) = send { NativeCore.playPopular(index) }
    fun action(action: Int) = send { NativeCore.action(action) }
    fun seek(fraction: Int) = send { NativeCore.seek(fraction.coerceIn(0, 1000)) }
    fun seekLyric(uri: String, position: Int) = send { NativeCore.seekLyric(uri, position) }
    fun engineStop() {
        sleepTimer.cancel()
        send { NativeCore.engineStop() }
    }
    fun engineRestart() = send { NativeCore.engineRestart() }
    fun devicesVisible(visible: Boolean) = send { NativeCore.devicesVisible(visible) }
    fun transferTo(device: DeviceInfo) = send { NativeCore.transferTo(device.id) }
    fun transferHere() = send { NativeCore.transferHere() }
    fun volume(percent: Int) = send { NativeCore.volume(percent.coerceIn(0, 100)) }
}
