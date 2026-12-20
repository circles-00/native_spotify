package app.nativespotify

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class CoreSnapshotTest {
    @Test
    fun jamRequiresConnectedBridgeAndDefaultsToInactive() {
        assertFalse(parseSnapshot("{}").jam.active)
        assertFalse(parseSnapshot("""{"friends":{"available":true}}""").canJam)

        val state = parseSnapshot("""{"friends":{"available":true,"connected":true},
            "jam":{"active":true,"owner":true,"link":"https://example.org/invite"}}""")
        assertTrue(state.canJam)
        assertTrue(state.jam.active)
        assertTrue(state.jam.owner)
        assertEquals("https://example.org/invite", state.jam.link)
    }

    @Test
    fun announcementIsOptionalAndPreservesRevision() {
        assertNull(parseSnapshot("{}").announcement)

        val state = parseSnapshot("""{"announcement":{"key":"jam:3","severity":"Warning",
            "title":"Jam","message":"Unavailable","dismissible":false}}""")

        assertEquals(Announcement("jam:3", "Jam", "Unavailable", "Warning", false), state.announcement)
    }

    private val song = """{"kind":${BuildConfig.ITEM_TRACK},"id":"4uLU6hMCjMI75M1A2tKUQC","title":"Let Down",""" +
        """"detail":"Radiohead","guests":"","artwork":"","playable":true,"durationMs":299000,"liked":true,""" +
        """"albumId":"6dVIqQ8qmQ5GBnJ9shOYGE","albumTitle":"OK Computer"}"""

    @Test
    fun listRowsAreAddressedByAbsoluteIndex() {
        val state = parseSnapshot("""{"authenticated":true,"list":{"kind":${BuildConfig.BROWSE_PLAYLIST_TRACKS},""" +
            """"first":64,"count":200,"rows":[$song]}}""")

        assertTrue(state.authenticated)
        assertEquals(200, state.list.count)
        assertEquals("Let Down", state.list.row(64)?.title)
        assertNull(state.list.row(0))
        assertNull(state.list.row(65))
    }

    @Test
    fun itemsKeepTheirJsonForCommandsAndBuildPlayableTracks() {
        val state = parseSnapshot("""{"history":[$song]}""")
        val item = state.history.single()

        assertEquals("spotify:track:4uLU6hMCjMI75M1A2tKUQC", item.uri)
        assertEquals(item, itemFromJson(item.json))
        assertEquals("Radiohead", subtitle(item))
    }

    @Test
    fun playbackPositionMovesOnOnlyWhilePlaying() {
        val playing = parseSnapshot("""{"playback":{"playing":true,"uri":"spotify:track:4uLU6hMCjMI75M1A2tKUQC",""" +
            """"positionMs":1000,"durationMs":5000}}""", now = 10_000).playback
        val paused = playing.copy(playing = false)

        assertEquals(3_000, playing.position(now = 12_000))
        assertEquals(5_000, playing.position(now = 99_000))
        assertEquals(1_000, paused.position(now = 12_000))
        assertEquals("4uLU6hMCjMI75M1A2tKUQC", playing.item()?.id)
    }

    @Test
    fun repeatTrackWrapsOnlyWhileAdvancing() {
        val playback = PlaybackInfo(
            playing = true, repeat = BuildConfig.REPEAT_TRACK, positionMs = 4_900,
            durationMs = 5_000, receivedAt = 10_000,
        )

        assertEquals(0, playback.position(now = 10_100))
        assertEquals(150, playback.position(now = 20_250))
        assertEquals(4_900, playback.copy(seeking = true).position(now = 10_250))
        assertEquals(5_000, playback.copy(repeat = BuildConfig.REPEAT_CONTEXT).position(now = 10_250))
    }

    @Test
    fun trackChangeFreezesProgressEvenIfPlaybackIsStillPlaying() {
        val playback = parseSnapshot(
            """{"playback":{"playing":true,"changingTrack":true,"positionMs":0,"durationMs":240000}}""",
            now = 10_000,
        ).playback

        assertTrue(playback.changingTrack)
        assertEquals(0, playback.position(now = 12_000))
        assertEquals(2_000, playback.copy(changingTrack = false).position(now = 12_000))
    }

    @Test
    fun searchSubtitlesFollowTheDesktopRules() {
        val song = itemFromJson(song)!!
        val album = song.copy(kind = BuildConfig.ITEM_ALBUM)
        val playlist = song.copy(kind = BuildConfig.ITEM_PLAYLIST, detail = "")

        assertEquals("Song · Radiohead", searchSubtitle(song, top = true))
        assertEquals("Album · Radiohead", searchSubtitle(album, top = true))
        assertEquals("Radiohead", searchSubtitle(album, top = false))
        assertEquals("Playlist", searchSubtitle(playlist, top = false))
        assertEquals("Artist", searchSubtitle(song.copy(kind = BuildConfig.ITEM_ARTIST), top = false))
    }

    @Test
    fun missingSectionsFallBackToEmptyState() {
        val state = parseSnapshot("{}")

        assertFalse(state.authenticated)
        assertTrue(state.list.rows.isEmpty())
        assertNull(state.details.item)
    }

    @Test
    fun navigationStacksSurviveSaving() {
        val stacks = mapOf("Home" to listOf(Destination("Collection", "open", song)), "Search" to emptyList())
        assertEquals(stacks, decodeStacks(encodeStacks(stacks)))
    }

    @Test
    fun wordSyncedLyricsParseAndInterpolateSmoothly() {
        val state = parseSnapshot(
            """{"lyrics":{"state":${BuildConfig.LYRICS_SYNCED},"uri":"spotify:track:1","wordSynced":true,""" +
                """"lines":[{"timeMs":1000,"endMs":2400,"text":"I'm enough","background":false,"opposite":true,""" +
                """"words":[{"startMs":1000,"endMs":1400,"text":"I'm "},{"startMs":1400,"endMs":1800,"text":"e"},""" +
                """{"startMs":1800,"endMs":2400,"text":"nough"}]}]}}""",
        )

        assertTrue(state.lyrics.wordSynced)
        val line = state.lyrics.lines.single()
        assertEquals(2400, line.endMs)
        assertTrue(line.opposite)
        assertEquals(3, line.words.size)
        assertEquals(0f, lyricWordProgress(line.words[1], 1400), 0.001f)
        assertEquals(0.5f, lyricWordProgress(line.words[1], 1600), 0.001f)
        assertEquals(1f, lyricWordProgress(line.words[1], 1800), 0.001f)
    }

    @Test
    fun songCreditsSnapshotParsesRolesArtistsAndSources() {
        val state = parseSnapshot(
            """{"credits":{"state":${BuildConfig.CREDITS_READY},"revision":3,"available":true,""" +
                """"trackId":"4uLU6hMCjMI75M1A2tKUQC","trackTitle":"Let Down","trackArtist":"Radiohead",""" +
                """"roles":[{"title":"Performed by","artists":[{"name":"Radiohead","artistId":"4Z8W4fKeB5YxbusRsdQVPb","subroles":""}]},""" +
                """{"title":"Written by","artists":[{"name":"Thom Yorke","artistId":"","subroles":"Composer, Lyricist"}]}],""" +
                """"sources":["XL Recordings"]}}""",
        )

        assertEquals(BuildConfig.CREDITS_READY, state.credits.state)
        assertTrue(state.credits.available)
        assertEquals("Let Down", state.credits.trackTitle)
        assertEquals(2, state.credits.roles.size)
        assertEquals("Performed by", state.credits.roles[0].title)
        assertEquals("4Z8W4fKeB5YxbusRsdQVPb", state.credits.roles[0].artists.single().artistId)
        assertEquals("Composer, Lyricist", state.credits.roles[1].artists.single().subroles)
        assertEquals(listOf("XL Recordings"), state.credits.sources)
    }

    @Test
    fun homeRefreshMaskParsesFromSnapshot() {
        val state = parseSnapshot("""{"homeRefreshMask":5}""")
        assertEquals(5, state.homeRefreshMask)
    }
}
