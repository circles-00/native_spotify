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

    @Test
    fun profileSocialAndPeopleParseFromSnapshot() {
        val state = parseSnapshot(
            """{"profileSocial":{"user":"listener","loaded":true,"followersKnown":true,"followers":24,""" +
                """"followingKnown":true,"following":26,"revision":2},""" +
                """"profilePeople":{"kind":${BuildConfig.PROFILE_PEOPLE_FOLLOWERS},"user":"listener",""" +
                """"loaded":true,"hasArtists":true,"hasFriends":true,"total":2,""" +
                """"filter":${BuildConfig.PROFILE_PEOPLE_FILTER_ARTISTS},""" +
                """"filteredTotal":1,"revision":3,"people":[{"user":"alice","name":"Alice",""" +
                """"image":"https://i.scdn.co/a","kind":${BuildConfig.PROFILE_PERSON_ARTIST}},""" +
                """{"user":"bob","name":"Bob","image":"","kind":${BuildConfig.PROFILE_PERSON_PROFILE}}]}}""",
        )

        assertTrue(state.profileSocial.loaded)
        assertEquals("listener", state.profileSocial.user)
        assertEquals(24, state.profileSocial.followers)
        assertEquals(26, state.profileSocial.following)
        assertEquals(BuildConfig.PROFILE_PEOPLE_FOLLOWERS, state.profilePeople.kind)
        assertTrue(state.profilePeople.hasArtists)
        assertTrue(state.profilePeople.hasFriends)
        assertEquals(2, state.profilePeople.total)
        assertEquals(BuildConfig.PROFILE_PEOPLE_FILTER_ARTISTS, state.profilePeople.filter)
        assertEquals(1, state.profilePeople.filteredTotal)
        assertEquals("Alice", state.profilePeople.people[0].name)
        assertEquals("alice", state.profilePeople.people[0].user)
        assertEquals("https://i.scdn.co/a", state.profilePeople.people[0].image)
        assertEquals(BuildConfig.PROFILE_PERSON_ARTIST, state.profilePeople.people[0].kind)
        assertEquals(BuildConfig.PROFILE_PERSON_PROFILE, state.profilePeople.people[1].kind)
    }

    @Test
    fun profilePreviewsAndTopParseFromSnapshot() {
        val artist = """{"kind":${BuildConfig.ITEM_ARTIST},"id":"4Z8W4fKeB5YxbusRsdQVPb","title":"Radiohead",""" +
            """"artwork":"https://i.scdn.co/artist","playable":true}"""
        val state = parseSnapshot(
            """{"profilePreviews":{"user":"listener","followers":[{"kind":${BuildConfig.PROFILE_PERSON_PROFILE},""" +
                """"user":"alice","name":"Alice","image":"https://i.scdn.co/a"}],""" +
                """"following":[{"kind":${BuildConfig.PROFILE_PERSON_ARTIST},"user":"artist","name":"Artist",""" +
                """"image":""}],"followersBackedOff":true,"followingBackedOff":false},""" +
                """"profileTop":{"loading":false,"loaded":true,"revision":4,"artistCount":1,"trackCount":1,""" +
                """"artists":[$artist],"tracks":[$song]}}""",
        )

        assertEquals("listener", state.profilePreviews.user)
        assertEquals("Alice", state.profilePreviews.followers.single().name)
        assertEquals("artist", state.profilePreviews.following.single().user)
        assertTrue(state.profilePreviews.followersBackedOff)
        assertFalse(state.profilePreviews.followingBackedOff)
        assertTrue(state.profileTop.loaded)
        assertEquals(4, state.profileTop.revision)
        assertEquals(1, state.profileTop.artistCount)
        assertEquals(1, state.profileTop.trackCount)
        assertEquals("Radiohead", state.profileTop.artists.single().title)
        assertEquals("Let Down", state.profileTop.tracks.single().title)
    }

    @Test
    fun profileTopParsesAllFiftyItems() {
        val artists = (1..50).joinToString(",") {
            """{"kind":${BuildConfig.ITEM_ARTIST},"id":"a$it","title":"Artist $it","artwork":"","playable":true}"""
        }
        val tracks = (1..50).joinToString(",") {
            """{"kind":${BuildConfig.ITEM_TRACK},"id":"t$it","title":"Track $it","artwork":"","playable":true}"""
        }
        val state = parseSnapshot(
            """{"profileTop":{"loaded":true,"artistCount":50,"trackCount":50,""" +
                """"artists":[$artists],"tracks":[$tracks]}}""",
        )

        assertEquals(50, state.profileTop.artistCount)
        assertEquals(50, state.profileTop.trackCount)
        assertEquals(50, state.profileTop.artists.size)
        assertEquals(50, state.profileTop.tracks.size)
        assertEquals("Artist 50", state.profileTop.artists.last().title)
        assertEquals("Track 50", state.profileTop.tracks.last().title)
    }
}
