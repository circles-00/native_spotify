package app.nativespotify

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Test

class HomeTest {
    private fun playlist(title: String, owner: String = "me") = itemFromJson(JSONObject()
        .put("kind", BuildConfig.ITEM_PLAYLIST).put("id", title.padEnd(22, 'x').take(22)).put("title", title)
        .put("ownerId", owner).toString())!!

    @Test
    fun seeAllStartsAtSixItemsAfterFiltering() {
        val playlists = (1..6).map { playlist("Playlist $it") }
        assertEquals(false, homeHasMore(5))
        assertEquals(true, homeHasMore(playlists.size))

        val (_, featured) = homePlaylistShelf(playlists, listOf(playlist("Release Radar", "spotify")))
        assertEquals(false, homeHasMore(featured.size))
    }

    @Test
    fun categoryIconsMatchDesktopGeometry() {
        assertEquals(listOf(0f, 8f, 0f, 8f), categoryGridRects.map { it.left })
        assertEquals(listOf(0f, 0f, 8f, 8f), categoryGridRects.map { it.top })
        assertEquals(true, categoryGridRects.all { it.width == 6f && it.height == 6f })
        assertEquals(listOf(1f, 6f, 11f), categoryListRects.chunked(2).map { it.first().top })

        for ((dot, line) in categoryListRects.chunked(2)) {
            assertEquals(dot.top, line.top)
            assertEquals(2f, dot.width, 0f)
            assertEquals(4f, line.left, 0f)
            assertEquals(14f, line.right, 0f)
        }
    }

    @Test
    fun layoutActionIsLimitedToHomeCategories() {
        assertEquals(true, isHomeCategory("Discover"))
        assertEquals(true, isHomeCategory("Daily mixes"))
        assertEquals(true, isHomeCategory("Saved albums"))
        assertEquals(false, isHomeCategory(""))
        assertEquals(false, isHomeCategory("Collection"))
    }

    @Test
    fun categoryDestinationsUsePagedLibraryDataOnlyForAlbumsAndPlaylists() {
        assertEquals(Destination("Discover"), homeCategoryDestination("Discover"))
        assertEquals(Destination("Daily mixes"), homeCategoryDestination("Daily mixes"))
        assertEquals("browse:${BuildConfig.BROWSE_SAVED_ALBUMS}", homeCategoryDestination("Saved albums").request)
        assertEquals("browse:${BuildConfig.BROWSE_PLAYLISTS}", homeCategoryDestination("Your playlists").request)
    }

    @Test
    fun spotifyMixesBecomeMadeForYou() {
        val mix = playlist("Discover Weekly", owner = "spotify")
        val (title, shelf) = homePlaylistShelf(listOf(playlist("Road trip"), mix))
        assertEquals("Made for you", title)
        assertEquals(listOf(mix), shelf)
    }

    @Test
    fun aMixNameFromAnotherOwnerIsJustAPlaylist() {
        val copy = playlist("Discover Weekly")
        assertEquals("Your playlists" to listOf(copy), homePlaylistShelf(listOf(copy)))
    }

    @Test
    fun shortcutsAreLikedSongsAndUpToSevenPlaylists() {
        val shortcuts = homeShortcuts((1..10).map { playlist("List $it") })
        assertEquals(8, shortcuts.size)
        assertEquals(Shortcut.LikedSongs, shortcuts.first())
    }

    @Test
    fun withoutPlaylistsTheDesktopFixedShortcutsAppear() {
        val titles = homeShortcuts(emptyList()).map {
            when (it) {
                Shortcut.LikedSongs -> "Liked Songs"
                is Shortcut.Tab -> it.title
                is Shortcut.Open -> it.item.title
            }
        }
        assertEquals(listOf("Liked Songs", "Albums", "Playlists", "Search"), titles)
    }

    @Test
    fun greetingFollowsTheDesktopHours() {
        assertEquals("Good morning", greeting(11))
        assertEquals("Good afternoon", greeting(12))
        assertEquals("Good evening", greeting(18))
    }
}
