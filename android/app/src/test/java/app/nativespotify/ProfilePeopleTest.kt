package app.nativespotify

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ProfilePeopleTest {
    @Test
    fun peopleRequestsKeepBrowseKindAndParseBack() {
        for (kind in listOf(BuildConfig.BROWSE_PROFILE_FOLLOWERS, BuildConfig.BROWSE_PROFILE_FOLLOWING)) {
            val other = peopleRequest(kind, "listener")
            val own = peopleRequest(kind, "")

            assertEquals(kind to "listener", parsePeopleDestination(other))
            assertEquals(kind to "", parsePeopleDestination(own))
        }
    }

    @Test
    fun loadedListsMatchBothBrowseKinds() {
        val followers = parseSnapshot(
            """{"profilePeople":{"kind":${BuildConfig.PROFILE_PEOPLE_FOLLOWERS},"user":"listener",""" +
                """"loaded":true,"loading":false}}""",
        ).profilePeople
        val following = parseSnapshot(
            """{"profilePeople":{"kind":${BuildConfig.PROFILE_PEOPLE_FOLLOWING},"user":"listener",""" +
                """"loaded":true,"loading":false}}""",
        ).profilePeople

        assertFalse(followers.loading)
        assertFalse(following.loading)
        assertTrue(profilePeopleMatches(followers, BuildConfig.BROWSE_PROFILE_FOLLOWERS, "listener"))
        assertTrue(profilePeopleMatches(following, BuildConfig.BROWSE_PROFILE_FOLLOWING, "listener"))
        assertFalse(profilePeopleMatches(followers, BuildConfig.BROWSE_PROFILE_FOLLOWING, "listener"))
        assertFalse(profilePeopleMatches(following, BuildConfig.BROWSE_PROFILE_FOLLOWERS, "listener"))
        assertFalse(profilePeopleMatches(followers, BuildConfig.BROWSE_PROFILE_FOLLOWERS, "other"))
        assertFalse(profilePeopleMatches(followers, BuildConfig.BROWSE_PROFILE_FOLLOWERS, ""))
        assertFalse(profilePeopleMatches(followers, BuildConfig.BROWSE_PROFILE_PLAYLISTS, "listener"))
    }

    @Test
    fun ownedPeopleListRequiresExactUserOrSignedInFallback() {
        val followers = ProfilePeopleInfo(kind = BuildConfig.PROFILE_PEOPLE_FOLLOWERS, user = "listener", loaded = true)

        assertEquals("listener", profilePeopleOwner("", "listener"))
        assertEquals("other", profilePeopleOwner("other", "listener"))
        assertTrue(profilePeopleMatches(followers, BuildConfig.BROWSE_PROFILE_FOLLOWERS, profilePeopleOwner("", "listener")))
        assertFalse(profilePeopleMatches(followers, BuildConfig.BROWSE_PROFILE_FOLLOWERS, profilePeopleOwner("", "other")))
    }

    @Test
    fun followerCountsHideZeroAndKeepPositiveValues() {
        assertNull(profileCountValue(known = false, value = 0))
        assertNull(profileCountValue(known = true, value = 0))
        assertEquals(1L, profileCountValue(known = true, value = 1))
        assertEquals(15L, profileCountValue(known = true, value = 15))
    }

    @Test
    fun headerNeverLeaksOwnProfileIntoAnotherProfile() {
        val own = CoreProfile("listener", "Listener", "https://i.scdn.co/me", loaded = true)
        val viewed = CoreProfile("friend", "Friend", "https://i.scdn.co/friend", loaded = true)

        assertEquals(own, profileHeaderFor("", own, viewed, headerReady = true))
        assertEquals(CoreProfile("friend", "Friend", "https://i.scdn.co/friend", true),
            profileHeaderFor("friend", own, viewed, headerReady = true))
        assertEquals(CoreProfile(id = "stranger"), profileHeaderFor("stranger", own, viewed, headerReady = false))
        assertTrue(profileShowsOwnTop(""))
        assertFalse(profileShowsOwnTop("friend"))
    }

    @Test
    fun socialPreviewDetailCountsPeopleNotShownByName() {
        val people = (1..4).map { ProfilePersonInfo("user$it", "User $it", "") }

        assertEquals("User 1", profilePeoplePreviewDetail(people.take(1), 1))
        assertEquals("User 1, User 2, User 3 and 1 more", profilePeoplePreviewDetail(people, 4))
        assertEquals("User 1, User 2, User 3 and 2 more", profilePeoplePreviewDetail(people, 5))
        assertEquals("User 1, User 2, User 3", profilePeoplePreviewDetail(people, null))
        assertEquals("7 total", profilePeoplePreviewDetail(emptyList(), 7))
        assertEquals("", profilePeoplePreviewDetail(emptyList(), null))
    }

    @Test
    fun browseKindsMapToCorePeopleKinds() {
        assertEquals(
            BuildConfig.PROFILE_PEOPLE_FOLLOWERS,
            profilePeopleKind(BuildConfig.BROWSE_PROFILE_FOLLOWERS),
        )
        assertEquals(
            BuildConfig.PROFILE_PEOPLE_FOLLOWING,
            profilePeopleKind(BuildConfig.BROWSE_PROFILE_FOLLOWING),
        )
        assertEquals(-1, profilePeopleKind(BuildConfig.BROWSE_PROFILE_PLAYLISTS))
    }
}
