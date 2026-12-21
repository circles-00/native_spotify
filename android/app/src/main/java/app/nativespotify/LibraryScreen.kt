package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay

internal const val LIBRARY_PLAYLISTS = "playlists"
internal const val LIBRARY_ALBUMS = "albums"
internal const val LIBRARY_ARTISTS = "artists"

@Composable
internal fun LibraryScreen(core: CoreState, section: String, setSection: (String) -> Unit, openLiked: () -> Unit,
                           actions: SongActions, open: (Item) -> Unit, onCreate: () -> Unit) {
    val playlists = rememberLazyListState()
    val albums = rememberLazyListState()
    val artists = rememberLazyListState()
    val state = when (section) {
        LIBRARY_ALBUMS -> albums
        LIBRARY_ARTISTS -> artists
        else -> playlists
    }

    val options = listOf("Playlists" to 0, "Albums" to 1, "Artists" to 2)
    val selected = when (section) {
        LIBRARY_ALBUMS -> 1
        LIBRARY_ARTISTS -> 2
        else -> 0
    }
    val wanted = if (section == LIBRARY_ALBUMS) BuildConfig.BROWSE_SAVED_ALBUMS else BuildConfig.BROWSE_FOLLOWED_ARTISTS
    val list = if (section == LIBRARY_PLAYLISTS) core.playlists else core.list
    val ready = section == LIBRARY_PLAYLISTS || list.kind == wanted
    var libraryQuery by rememberSaveable { mutableStateOf("") }
    var appliedQuery by rememberSaveable { mutableStateOf("") }
    var searchOpen by rememberSaveable { mutableStateOf(false) }

    LaunchedEffect(section) {
        if (section != LIBRARY_PLAYLISTS) {
            searchOpen = false
            if (Core.state.value.list.kind != wanted) {
                Core.browse(wanted)
            }
        }
    }

    LaunchedEffect(libraryQuery, section) {
        if (section == LIBRARY_PLAYLISTS && libraryQuery != appliedQuery) {
            delay(150)
            Core.libraryFilter(libraryQuery)
            appliedQuery = libraryQuery
        }
    }

    val library = section == LIBRARY_PLAYLISTS
    val waiting = waitingForRows(state, list, ready, paged = !library)

    if (ready && !waiting) {
        FollowWindow(state, list, header = if (library) 1 else 0, library = library)
    }

    Column {
        Row(
            Modifier.fillMaxWidth().padding(bottom = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                options.forEach { (label, index) ->
                    val active = index == selected
                    Box(
                        Modifier
                            .clip(RoundedCornerShape(50))
                            .background(if (active) Palette.text else Palette.tile)
                            .pressable { setSection(listOf(LIBRARY_PLAYLISTS, LIBRARY_ALBUMS, LIBRARY_ARTISTS)[index]) }
                            .padding(horizontal = 14.dp, vertical = 7.dp),
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(
                            label,
                            style = MaterialTheme.typography.labelLarge,
                            color = if (active) Palette.body else Palette.text,
                        )
                    }
                }
            }

            if (section == LIBRARY_PLAYLISTS) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    IconButton(
                        onClick = onCreate,
                        modifier = Modifier.size(36.dp),
                    ) {
                        Icon(
                            Icons.Filled.Add,
                            contentDescription = "Create",
                            tint = Palette.text,
                            modifier = Modifier.size(22.dp),
                        )
                    }
                    IconButton(
                        onClick = {
                            if (searchOpen) {
                                searchOpen = false
                                if (libraryQuery.isNotEmpty()) {
                                    libraryQuery = ""
                                    appliedQuery = ""
                                    Core.libraryFilter("")
                                }
                            } else {
                                searchOpen = true
                            }
                        },
                        modifier = Modifier.size(36.dp),
                    ) {
                        Icon(
                            if (searchOpen) Icons.Filled.Close else Icons.Filled.Search,
                            contentDescription = if (searchOpen) "Close search" else "Search library",
                            tint = if (searchOpen || libraryQuery.isNotEmpty()) Palette.text else Palette.muted,
                            modifier = Modifier.size(20.dp),
                        )
                    }
                }
            }
        }

        if (section == LIBRARY_PLAYLISTS) {
            if (searchOpen) {
                OutlinedTextField(
                    value = libraryQuery,
                    onValueChange = { libraryQuery = it.take(80) },
                    placeholder = { Text("Search in Your Library") },
                    leadingIcon = { Icon(Icons.Filled.Search, contentDescription = null, tint = Palette.muted) },
                    trailingIcon = {
                        IconButton(onClick = {
                            if (libraryQuery.isNotEmpty()) {
                                libraryQuery = ""
                            } else {
                                searchOpen = false
                            }
                        }) {
                            Icon(Icons.Filled.Close, contentDescription = "Clear filter", tint = Palette.muted)
                        }
                    },
                    singleLine = true,
                    shape = RoundedCornerShape(10.dp),
                    modifier = Modifier.fillMaxWidth().padding(top = 2.dp, bottom = 10.dp),
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedContainerColor = Palette.tile,
                        unfocusedContainerColor = Palette.tile,
                        focusedBorderColor = Palette.accent,
                        unfocusedBorderColor = Palette.border,
                        focusedTextColor = Palette.text,
                        unfocusedTextColor = Palette.text,
                    ),
                )
            } else {
                val sortLabel = when (core.librarySort) {
                    1 -> "A–Z"
                    2 -> "Creator"
                    else -> "Recently played"
                }

                Row(
                    Modifier.fillMaxWidth().padding(top = 2.dp, bottom = 10.dp),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Row(
                        Modifier
                            .clip(RoundedCornerShape(50))
                            .background(Palette.tile)
                            .pressable { Core.librarySort((core.librarySort + 1) % 3) }
                            .padding(start = 10.dp, end = 12.dp, top = 6.dp, bottom = 6.dp),
                        horizontalArrangement = Arrangement.spacedBy(4.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Icon(
                            Icons.Filled.KeyboardArrowDown,
                            contentDescription = null,
                            tint = Palette.muted,
                            modifier = Modifier.size(16.dp),
                        )
                        Text(
                            sortLabel,
                            style = MaterialTheme.typography.labelLarge,
                            color = Palette.text,
                        )
                    }

                    Box(
                        Modifier
                            .clip(RoundedCornerShape(50))
                            .background(if (core.libraryByYou) Palette.text else Palette.tile)
                            .pressable { Core.libraryByYou(!core.libraryByYou) }
                            .padding(horizontal = 12.dp, vertical = 6.dp),
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(
                            "By You",
                            style = MaterialTheme.typography.labelLarge,
                            color = if (core.libraryByYou) Palette.body else Palette.text,
                        )
                    }
                }
            }
        }
        if (waiting) {
            return@Column
        }

        LoadingLine(!ready || list.loading)

        LazyColumn(state = state, contentPadding = PaddingValues(bottom = 24.dp)) {
            if (section == LIBRARY_PLAYLISTS) {
                item {
                    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).pressable(onClick = openLiked).padding(vertical = 6.dp),
                        horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
                        Cover("", Icons.Filled.Favorite, Modifier.size(52.dp), radius = 4.dp, liked = true)
                        Column {
                            Text("Liked Songs", style = MaterialTheme.typography.bodyLarge)
                            val total = core.savedTracks.total
                            Text(if (total > 0) "Playlist · $total songs" else "Playlist", style = MaterialTheme.typography.bodyMedium,
                                color = Palette.muted)
                        }
                    }
                }
            }

            if (!ready || (!list.loaded && list.loading && list.count == 0)) {
                items(6) { SkeletonRow(circle = section == LIBRARY_ARTISTS) }
                return@LazyColumn
            }

            if (list.loaded && list.count == 0) {
                item {
                    EmptyLine(when (section) {
                        LIBRARY_ALBUMS -> "Save albums to find them here."
                        LIBRARY_ARTISTS -> "Artists you follow will appear here."
                        else -> "Your playlists will appear here."
                    })
                }
            }

            rows(list, numbered = false, actions, open)

            if (list.more && list.loading) {
                items(3) { SkeletonRow(circle = section == LIBRARY_ARTISTS) }
            }
        }
    }
}
