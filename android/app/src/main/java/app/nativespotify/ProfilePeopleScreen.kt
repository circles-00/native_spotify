package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Person
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay

private fun personMatchesFilter(person: ProfilePersonInfo, filter: Int): Boolean = when (filter) {
    BuildConfig.PROFILE_PEOPLE_FILTER_ARTISTS -> person.kind == BuildConfig.PROFILE_PERSON_ARTIST
    BuildConfig.PROFILE_PEOPLE_FILTER_FRIENDS -> person.kind == BuildConfig.PROFILE_PERSON_PROFILE
    else -> true
}

private fun personKindLabel(kind: Int): String = when (kind) {
    BuildConfig.PROFILE_PERSON_ARTIST -> "Artist"
    BuildConfig.PROFILE_PERSON_PLAYLIST -> "Playlist"
    else -> "Profile"
}

@Composable
internal fun ProfilePeopleScreen(
    core: CoreState,
    expectedKind: Int,
    expectedUser: String,
    openPerson: (ProfilePersonInfo) -> Unit,
) {
    val state = core.profilePeople

    if (!core.friends.connected) {
        EmptyLine("Connect Spotify in Settings to see followers and following.")
        return
    }

    val owner = profilePeopleOwner(expectedUser, core.profile.id)
    val matches = profilePeopleMatches(state, expectedKind, owner)

    if (!matches || (!state.loaded && !state.loading)) {
        val error = if (matches) state.error.ifBlank { "Could not open this list." } else null

        ProfileRequestPending("Could not open this list.", error) {
            Core.browseProfilePeople(expectedKind, owner)
        }
        return
    }

    val followers = state.kind == BuildConfig.PROFILE_PEOPLE_FOLLOWERS
    val showFilters = state.loaded && state.hasArtists && state.hasFriends
    val filter = if (!showFilters) {
        BuildConfig.PROFILE_PEOPLE_FILTER_ALL
    } else {
        when (state.filter) {
            BuildConfig.PROFILE_PEOPLE_FILTER_ARTISTS -> state.filter
            BuildConfig.PROFILE_PEOPLE_FILTER_FRIENDS -> state.filter
            else -> BuildConfig.PROFILE_PEOPLE_FILTER_ALL
        }
    }
    val people = if (filter == BuildConfig.PROFILE_PEOPLE_FILTER_ALL) {
        state.people
    } else {
        state.people.filter { personMatchesFilter(it, filter) }
    }

    Column(Modifier.fillMaxSize()) {
        LoadingLine(state.loading)

        if (showFilters) {
            Chips(
                listOf(
                    "All" to BuildConfig.PROFILE_PEOPLE_FILTER_ALL,
                    "Artists" to BuildConfig.PROFILE_PEOPLE_FILTER_ARTISTS,
                    "Friends" to BuildConfig.PROFILE_PEOPLE_FILTER_FRIENDS,
                ),
                filter,
            ) { Core.profilePeopleFilter(it) }
        }

        if (state.loaded && people.isEmpty()) {
            EmptyLine(
                when {
                    state.people.isEmpty() ->
                        if (followers) "No followers yet." else "Not following anyone yet."
                    filter == BuildConfig.PROFILE_PEOPLE_FILTER_ARTISTS -> "No artists followed yet."
                    filter == BuildConfig.PROFILE_PEOPLE_FILTER_FRIENDS -> "No friends yet."
                    else -> "Nothing here yet."
                },
            )
            return@Column
        }

        val placeholders = if (!state.loaded && state.loading) 9 else 0

        LazyVerticalGrid(
            columns = GridCells.Adaptive(100.dp),
            contentPadding = PaddingValues(top = 4.dp, bottom = 24.dp),
            horizontalArrangement = Arrangement.spacedBy(12.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp),
            modifier = Modifier.fillMaxWidth().weight(1f),
        ) {
            items(people.size + placeholders) { index ->
                if (index < people.size) {
                    val person = people[index]

                    Column(
                        Modifier
                            .fillMaxWidth()
                            .pressable(label = "Open ${person.name}") { openPerson(person) },
                        horizontalAlignment = Alignment.CenterHorizontally,
                    ) {
                        Cover(
                            person.image,
                            Icons.Filled.Person,
                            Modifier.size(92.dp),
                            radius = 46.dp,
                        )
                        Spacer(Modifier.height(8.dp))
                        Text(
                            person.name,
                            style = MaterialTheme.typography.bodyMedium,
                            color = Palette.text,
                            textAlign = TextAlign.Center,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis,
                        )
                        Text(
                            personKindLabel(person.kind),
                            style = MaterialTheme.typography.labelSmall,
                            color = Palette.muted,
                        )
                    }
                } else {
                    Column(
                        Modifier.fillMaxWidth(),
                        horizontalAlignment = Alignment.CenterHorizontally,
                    ) {
                        Box(
                            Modifier
                                .size(92.dp)
                                .clip(CircleShape)
                                .background(Palette.hover),
                        )
                        Spacer(Modifier.height(8.dp))
                        Box(
                            Modifier
                                .fillMaxWidth(0.72f)
                                .height(11.dp)
                                .clip(CircleShape)
                                .background(Palette.hover),
                        )
                    }
                }
            }
        }
    }
}

@Composable
internal fun ProfileRequestPending(message: String, error: String? = null, retry: () -> Unit) {
    var waiting by remember(error) { mutableStateOf(error == null) }

    LaunchedEffect(waiting) {
        if (waiting) {
            delay(1200)
            waiting = false
        }
    }

    Column(Modifier.fillMaxWidth()) {
        if (waiting) {
            LoadingLine(true)
        } else {
            EmptyLine(error ?: message)
            TextButton(onClick = {
                waiting = true
                retry()
            }) {
                Text("Try again", color = Palette.accent)
            }
        }
    }
}
