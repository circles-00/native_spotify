package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Sort
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.Edit
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.FavoriteBorder
import androidx.compose.material.icons.filled.FilterList
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.Link
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Share
import androidx.compose.material.icons.filled.Shuffle
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.distinctUntilChanged

internal class SongActions(val play: (Item) -> Unit, val more: (Item) -> Unit)

@Composable
internal fun FollowWindow(state: LazyListState, list: ListState, header: Int, library: Boolean = false) {
    val current by rememberUpdatedState(list)

    LaunchedEffect(state, header, library) {
        snapshotFlow { (state.firstVisibleItemIndex - header).coerceAtLeast(0) }.distinctUntilChanged().collect { first ->
            if (library) Core.libraryViewport(first) else Core.viewport(first)
        }
    }

    LaunchedEffect(state, header, library) {
        snapshotFlow { state.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }.distinctUntilChanged().collect { last ->
            val nearEnd = last - header >= current.count - 12

            if (!library && nearEnd && current.more && !current.loading) {
                Core.loadMore()
            }
        }
    }
}

internal fun LazyListScope.rows(list: ListState, numbered: Boolean, actions: SongActions, open: (Item) -> Unit) {
    items(list.count, key = { index -> list.row(index)?.let { "${it.id}:$index" } ?: "slot:$index" }) { index ->
        val item = list.row(index)
        val song = item != null && (item.kind == BuildConfig.ITEM_TRACK || item.kind == BuildConfig.ITEM_EPISODE)

        ItemRow(item, index = if (numbered && song) (item?.trackNumber?.minus(1) ?: index) else -1,
            actions = if (song) actions.more else null) { selected ->
            if (song) actions.play(selected) else open(selected)
        }
    }
}

@Composable
internal fun SkeletonRow(circle: Boolean = false) {
    Row(
        Modifier.fillMaxWidth().height(64.dp).padding(vertical = 6.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(
            Modifier
                .size(52.dp)
                .clip(if (circle) CircleShape else RoundedCornerShape(4.dp))
                .background(Palette.hover),
        )
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Box(Modifier.fillMaxWidth(0.58f).height(12.dp).clip(RoundedCornerShape(4.dp)).background(Palette.hover))
            Box(Modifier.fillMaxWidth(0.36f).height(9.dp).clip(RoundedCornerShape(4.dp)).background(Palette.tile))
        }
    }
}

@Composable
internal fun SkeletonShelfRow(circle: Boolean = false, count: Int = 4) {
    LazyRow(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        items(count) {
            Column(
                Modifier
                    .width(140.dp)
                    .clip(RoundedCornerShape(8.dp))
                    .background(Palette.tile)
                    .padding(10.dp),
            ) {
                Box(
                    Modifier
                        .size(120.dp)
                        .clip(if (circle) CircleShape else RoundedCornerShape(6.dp))
                        .background(Palette.hover),
                )
                Spacer(Modifier.height(10.dp))
                Box(Modifier.fillMaxWidth(0.76f).height(12.dp).clip(RoundedCornerShape(4.dp)).background(Palette.hover))
                Spacer(Modifier.height(6.dp))
                Box(Modifier.fillMaxWidth(0.54f).height(9.dp).clip(RoundedCornerShape(4.dp)).background(Palette.control))
            }
        }
    }
}

@Composable
internal fun LoadingLine(visible: Boolean) {
    Box(Modifier.fillMaxWidth().height(2.dp)) {
        if (visible) {
            LinearProgressIndicator(Modifier.fillMaxWidth(), color = Palette.accent, trackColor = Palette.tile)
        }
    }
}

@Composable
internal fun Chips(options: List<Pair<String, Int>>, selected: Int, select: (Int) -> Unit) {
    LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp), contentPadding = PaddingValues(vertical = 8.dp)) {
        items(options) { (label, value) ->
            FilterChip(selected = selected == value, onClick = { select(value) }, label = { Text(label) },
                colors = FilterChipDefaults.filterChipColors(containerColor = Palette.tile, labelColor = Palette.text,
                    selectedContainerColor = Palette.accent, selectedLabelColor = Color.Black),
                border = null)
        }
    }
}

internal val PLACEHOLDER = Item(0, "", "", "", "", "", false, 0, false, false, 0, 0, "", "", "", "", "", "", "{}")
internal val PLACEHOLDER_ARTIST = PLACEHOLDER.copy(kind = BuildConfig.ITEM_ARTIST)
internal val PLACEHOLDER_ALBUM = PLACEHOLDER.copy(kind = BuildConfig.ITEM_ALBUM)
internal val PLACEHOLDER_PLAYLIST = PLACEHOLDER.copy(kind = BuildConfig.ITEM_PLAYLIST)

@Composable
internal fun SectionTitle(text: String) {
    Text(text, Modifier.padding(top = 16.dp, bottom = 8.dp).semantics { heading() }, style = MaterialTheme.typography.titleLarge)
}

@Composable
internal fun EmptyLine(text: String) {
    Text(text, Modifier.padding(vertical = 16.dp), style = MaterialTheme.typography.bodyMedium, color = Palette.muted)
}

internal const val LIBRARY_PLAYLISTS = "playlists"
internal const val LIBRARY_ALBUMS = "albums"
internal const val LIBRARY_ARTISTS = "artists"

@Composable
internal fun LibraryScreen(core: CoreState, section: String, setSection: (String) -> Unit, openLiked: () -> Unit,
                           actions: SongActions, open: (Item) -> Unit) {
    val state = rememberLazyListState()
    val options = listOf("Playlists" to 0, "Albums" to 1, "Artists" to 2)
    val selected = when (section) { LIBRARY_ALBUMS -> 1; LIBRARY_ARTISTS -> 2; else -> 0 }
    val wanted = if (section == LIBRARY_ALBUMS) BuildConfig.BROWSE_SAVED_ALBUMS else BuildConfig.BROWSE_FOLLOWED_ARTISTS
    val list = if (section == LIBRARY_PLAYLISTS) core.playlists else core.list
    val ready = section == LIBRARY_PLAYLISTS || list.kind == wanted
    var libraryQuery by rememberSaveable { mutableStateOf("") }
    var searchOpen by rememberSaveable { mutableStateOf(false) }

    LaunchedEffect(section) {
        if (section != LIBRARY_PLAYLISTS) {
            searchOpen = false
            Core.browse(wanted)
        }
    }

    LaunchedEffect(libraryQuery, section) {
        if (section == LIBRARY_PLAYLISTS) {
            delay(150)
            Core.libraryFilter(libraryQuery)
        }
    }

    if (ready) {
        FollowWindow(state, list, header = if (section == LIBRARY_PLAYLISTS) 1 else 0, library = section == LIBRARY_PLAYLISTS)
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
                            color = if (active) Color.Black else Palette.text,
                        )
                    }
                }
            }

            if (section == LIBRARY_PLAYLISTS) {
                IconButton(
                    onClick = {
                        if (searchOpen) {
                            searchOpen = false
                            if (libraryQuery.isNotEmpty()) {
                                libraryQuery = ""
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
                            color = if (core.libraryByYou) Color.Black else Palette.text,
                        )
                    }
                }
            }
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

private val sortLabels = listOf("Custom order" to BuildConfig.LIST_SORT_NONE, "Title" to BuildConfig.LIST_SORT_TITLE,
    "Album" to BuildConfig.LIST_SORT_ALBUM, "Duration" to BuildConfig.LIST_SORT_DURATION)

private fun minutes(ms: Long): String {
    val total = ms / 60_000
    return if (total >= 60) "${total / 60} hr ${total % 60} min" else "$total min"
}

@Composable
private fun PlayButton(enabled: Boolean, play: () -> Unit) {
    IconButton(onClick = play, enabled = enabled, modifier = Modifier.size(56.dp).clip(CircleShape)
        .background(if (enabled) Palette.accent else Palette.control)) {
        Icon(Icons.Filled.PlayArrow, contentDescription = "Play", tint = Color.Black, modifier = Modifier.size(32.dp))
    }
}

@Composable
private fun FilterSortBar(list: ListState) {
    var menu by remember { mutableStateOf(false) }
    var text by rememberSaveable(list.id, list.kind) { mutableStateOf(list.filter) }

    LaunchedEffect(text) {
        delay(180)
        Core.filter(text)
    }

    Row(
        Modifier.fillMaxWidth().padding(bottom = 12.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        OutlinedTextField(
            value = text,
            onValueChange = { text = it.take(120) },
            modifier = Modifier.weight(1f),
            singleLine = true,
            placeholder = { Text("Find in playlist", maxLines = 1, overflow = TextOverflow.Ellipsis) },
            leadingIcon = { Icon(Icons.Filled.Search, contentDescription = null, tint = Palette.muted, modifier = Modifier.size(18.dp)) },
            trailingIcon = {
                if (text.isNotEmpty()) {
                    IconButton(onClick = { text = "" }) {
                        Icon(Icons.Filled.Close, contentDescription = "Clear filter", tint = Palette.muted, modifier = Modifier.size(18.dp))
                    }
                }
            },
            shape = RoundedCornerShape(10.dp),
            colors = OutlinedTextFieldDefaults.colors(
                focusedContainerColor = Palette.tile,
                unfocusedContainerColor = Palette.tile,
                focusedBorderColor = Palette.accent,
                unfocusedBorderColor = Palette.border,
                focusedTextColor = Palette.text,
                unfocusedTextColor = Palette.text,
            ),
        )

        Box {
            val activeSort = list.sort != BuildConfig.LIST_SORT_NONE
            Row(
                Modifier
                    .height(52.dp)
                    .clip(RoundedCornerShape(10.dp))
                    .background(if (activeSort) Palette.selected else Palette.tile)
                    .pressable(label = "Sort songs", onClick = { menu = true })
                    .padding(horizontal = 14.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                Icon(
                    Icons.AutoMirrored.Filled.Sort,
                    contentDescription = null,
                    tint = if (activeSort) Palette.accent else Palette.text,
                    modifier = Modifier.size(18.dp),
                )
                Text(
                    if (activeSort) {
                        val name = sortLabels.firstOrNull { it.second == list.sort }?.first ?: "Sort"
                        "$name ${if (list.descending) "↓" else "↑"}"
                    } else {
                        "Sort"
                    },
                    style = MaterialTheme.typography.labelLarge,
                    color = if (activeSort) Palette.accent else Palette.text,
                    maxLines = 1,
                )
            }
            DropdownMenu(menu, { menu = false }, Modifier.background(Palette.sheet)) {
                sortLabels.forEach { (label, value) ->
                    val active = list.sort == value
                    DropdownMenuItem(
                        text = {
                            Text(
                                if (active && value != BuildConfig.LIST_SORT_NONE) "$label ${if (list.descending) "↓" else "↑"}" else label,
                                color = if (active) Palette.accent else Palette.text,
                            )
                        },
                        onClick = {
                            menu = false
                            Core.sort(value, active && value != BuildConfig.LIST_SORT_NONE && !list.descending)
                        },
                    )
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun CollectionScreen(core: CoreState, actions: SongActions, open: (Item) -> Unit, onDeleted: () -> Unit = {}) {
    val state = rememberLazyListState()
    val list = core.list
    val details = core.details
    val album = list.kind == BuildConfig.BROWSE_ALBUM_TRACKS
    val playlist = list.kind == BuildConfig.BROWSE_PLAYLIST_TRACKS
    val liked = list.kind == BuildConfig.BROWSE_SAVED_TRACKS
    val ownerId = details.item?.ownerId?.ifBlank { null }
        ?: core.playlistsPage.items.find { it.id == list.id }?.ownerId
    val ownedPlaylist = playlist && core.profile.id.isNotEmpty() && ownerId == core.profile.id && list.id.isNotEmpty()

    var renameOpen by remember { mutableStateOf(false) }
    var renameDraft by remember(list.id, list.title) { mutableStateOf(list.title) }
    var deleteOpen by remember { mutableStateOf(false) }
    var addSongsOpen by remember { mutableStateOf(false) }
    var moreMenu by remember { mutableStateOf(false) }

    FollowWindow(state, list, header = 1)

    if (renameOpen) {
        AlertDialog(
            onDismissRequest = { renameOpen = false },
            containerColor = Palette.sheet,
            title = { Text("Rename playlist") },
            text = {
                OutlinedTextField(
                    value = renameDraft,
                    onValueChange = { renameDraft = it.take(100) },
                    singleLine = true,
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedBorderColor = Palette.accent,
                        unfocusedBorderColor = Palette.border,
                        focusedTextColor = Palette.text,
                        unfocusedTextColor = Palette.text,
                    ),
                )
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        val clean = renameDraft.trim()
                        if (clean.isNotEmpty()) {
                            Core.playlistUpdate(list.id, clean)
                        }
                        renameOpen = false
                    },
                ) { Text("Save", color = Palette.accent) }
            },
            dismissButton = {
                TextButton(onClick = { renameOpen = false }) { Text("Cancel", color = Palette.muted) }
            },
        )
    }

    if (deleteOpen) {
        AlertDialog(
            onDismissRequest = { deleteOpen = false },
            containerColor = Palette.sheet,
            title = { Text("Remove playlist?") },
            text = { Text("“${list.title}” will be removed from your Spotify library.", color = Palette.muted) },
            confirmButton = {
                TextButton(
                    onClick = {
                        Core.playlistRemove(list.id)
                        deleteOpen = false
                        onDeleted()
                    },
                ) { Text("Remove", color = Palette.error) }
            },
            dismissButton = {
                TextButton(onClick = { deleteOpen = false }) { Text("Cancel", color = Palette.muted) }
            },
        )
    }

    if (addSongsOpen) {
        AddSongsSheet(core, list.id, list.title) { addSongsOpen = false }
    }

    LazyColumn(state = state, contentPadding = PaddingValues(bottom = 24.dp)) {
        item {
            Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
                val art = details.item?.artwork?.takeIf { album } ?: list.artwork
                Cover(
                    art,
                    if (liked) Icons.Filled.Favorite else fallbackIcon(if (album) PLACEHOLDER_ALBUM else PLACEHOLDER_PLAYLIST),
                    Modifier.size(220.dp),
                    liked = liked && art.isBlank(),
                    tint = if (album) Palette.coverAlbum else Palette.coverPlaylist,
                )
                Spacer(Modifier.height(16.dp))
                Text(list.title.ifBlank { if (liked) "Liked Songs" else "" }, Modifier.fillMaxWidth().semantics { heading() },
                    style = MaterialTheme.typography.headlineSmall, maxLines = 2, overflow = TextOverflow.Ellipsis)

                val meta = when {
                    album -> listOf(details.item?.detail.orEmpty(), details.release,
                        if (details.totalTracks > 0) "${details.totalTracks} songs" else "", details.duration)
                    else -> listOf(if (list.total > 0) "${list.total} songs" else "", if (list.durationMs > 0) minutes(list.durationMs) else "")
                }.filter(String::isNotBlank).joinToString(" · ")
                Text(meta, Modifier.fillMaxWidth(), style = MaterialTheme.typography.bodyMedium, color = Palette.muted)
                Spacer(Modifier.height(8.dp))

                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    PlayButton(list.count > 0) {
                        val arranged = list.sort != BuildConfig.LIST_SORT_NONE || list.filter.isNotEmpty()

                        when {
                            !list.arrangeable -> Core.playCollection()
                            playlist && !arranged -> Core.playCollection()
                            else -> Core.playList()
                        }
                    }
                    Spacer(Modifier.width(8.dp))
                    IconButton(onClick = { Core.action(BuildConfig.ACTION_SHUFFLE) }, enabled = list.count > 0) {
                        Icon(
                            Icons.Filled.Shuffle,
                            contentDescription = if (core.playback.shuffle) "Shuffle on" else "Shuffle off",
                            tint = if (core.playback.shuffle) Palette.accent else Palette.muted,
                        )
                    }

                    if ((album || playlist) && details.savedKnown && !ownedPlaylist) {
                        IconButton(onClick = Core::toggleSaved, enabled = !details.saving) {
                            Icon(if (details.saved) Icons.Filled.Favorite else Icons.Filled.FavoriteBorder,
                                contentDescription = if (details.saved) "Remove from Your Library" else "Save to Your Library",
                                tint = if (details.saved) Palette.accent else Palette.muted)
                        }
                    }

                    if (ownedPlaylist) {
                        IconButton(onClick = { addSongsOpen = true }) {
                            Icon(Icons.Filled.Add, contentDescription = "Add songs", tint = Palette.accent)
                        }
                    }

                    Spacer(Modifier.weight(1f))

                    if (ownedPlaylist) {
                        Box {
                            IconButton(onClick = { moreMenu = true }) {
                                Icon(Icons.Filled.MoreVert, contentDescription = "Playlist options", tint = Palette.muted)
                            }
                            DropdownMenu(moreMenu, { moreMenu = false }, Modifier.background(Palette.sheet)) {
                                DropdownMenuItem(
                                    text = { Text("Add songs", color = Palette.text) },
                                    leadingIcon = { Icon(Icons.Filled.Add, contentDescription = null, tint = Palette.accent) },
                                    onClick = { moreMenu = false; addSongsOpen = true },
                                )
                                DropdownMenuItem(
                                    text = { Text("Rename playlist", color = Palette.text) },
                                    leadingIcon = { Icon(Icons.Filled.Edit, contentDescription = null, tint = Palette.text) },
                                    onClick = { moreMenu = false; renameDraft = list.title; renameOpen = true },
                                )
                                DropdownMenuItem(
                                    text = { Text("Remove playlist", color = Palette.error) },
                                    leadingIcon = { Icon(Icons.Filled.Delete, contentDescription = null, tint = Palette.error) },
                                    onClick = { moreMenu = false; deleteOpen = true },
                                )
                            }
                        }
                    }
                }

                if (list.arrangeable) {
                    Spacer(Modifier.height(10.dp))
                    FilterSortBar(list)
                }

                LoadingLine(list.loading)
            }
        }

        if (!list.loaded && list.loading && list.count == 0) {
            items(6) { SkeletonRow() }
        }

        if (list.loaded && list.count == 0) {
            item { EmptyLine(if (list.filter.isNotEmpty()) "No songs match “${list.filter}”." else "No songs here yet.") }
        }

        rows(list, numbered = album, actions, open)

        if (list.more && list.loading) {
            items(3) { SkeletonRow() }
        }

        if (album && details.copyrights.isNotBlank()) {
            item {
                Text(listOf(details.release, details.label, details.copyrights).filter(String::isNotBlank).joinToString("\n"),
                    Modifier.padding(vertical = 16.dp), style = MaterialTheme.typography.bodySmall, color = Palette.muted)
            }
        }
    }
}

private val discography = listOf("All" to 0, "Albums" to 1, "Singles and EPs" to 2)
private val groups = listOf("", "album", "single")

@Composable
internal fun ArtistScreen(core: CoreState, actions: SongActions, open: (Item) -> Unit, openLikes: (Item) -> Unit) {
    val state = rememberLazyListState()
    val list = core.list
    val artist = core.details.item
    var expanded by rememberSaveable { mutableStateOf(false) }
    val group = groups.indexOf(list.query).coerceAtLeast(0)
    FollowWindow(state, list, header = 4 + (if (expanded) 10 else 5))

    LazyColumn(state = state, contentPadding = PaddingValues(bottom = 24.dp)) {
        item {
            Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
                Cover(artist?.artwork ?: list.artwork, fallbackIcon(PLACEHOLDER_ARTIST), Modifier.size(200.dp), radius = 100.dp)
                Spacer(Modifier.height(16.dp))
                Text(artist?.title ?: list.title, style = MaterialTheme.typography.headlineMedium, textAlign = TextAlign.Center,
                    modifier = Modifier.semantics { heading() })

                if (core.details.followersKnown) {
                    Text("%,d followers".format(core.details.followers), style = MaterialTheme.typography.bodyMedium,
                        color = Palette.muted)
                }

                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Spacer(Modifier.weight(1f))
                    PlayButton(artist != null) { Core.playCollection() }
                }
            }
        }

        item { SectionTitle("Popular") }
        val popular = core.details.popular.take(if (expanded) 10 else 5)
        items(popular.size) { index ->
            ItemRow(popular[index], index = index, actions = actions.more) { Core.playPopular(index) }
        }
        item {
            if (core.details.popular.size > 5) {
                TextButton(onClick = { expanded = !expanded }) { Text(if (expanded) "Show less" else "See more", color = Palette.muted) }
            }
        }
        item {
            if (artist != null && core.artistLikesReady && core.artistLikedCount > 0) {
                Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).pressable { openLikes(artist) }.padding(vertical = 8.dp),
                    horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(52.dp), contentAlignment = Alignment.Center) {
                        Cover(artist.artwork, fallbackIcon(PLACEHOLDER_ARTIST), Modifier.size(52.dp), radius = 26.dp)
                        Box(Modifier.align(Alignment.BottomEnd).size(20.dp).clip(CircleShape).background(Palette.accent),
                            contentAlignment = Alignment.Center) {
                            Icon(Icons.Filled.Favorite, contentDescription = null, tint = Color.Black, modifier = Modifier.size(12.dp))
                        }
                    }
                    Column {
                        Text("Liked songs", style = MaterialTheme.typography.bodyLarge)
                        Text("${core.artistLikedCount} songs by ${artist.title}", style = MaterialTheme.typography.bodyMedium,
                            color = Palette.muted)
                    }
                }
            }
            SectionTitle("Discography")
            Chips(discography, group) { Core.discography(groups[it]) }
        }

        rows(list, numbered = false, actions, open)
    }
}

@Composable
internal fun ProfileScreen(core: CoreState, actions: SongActions, open: (Item) -> Unit) {
    val state = rememberLazyListState()
    val profile = core.profile
    val list = core.list
    FollowWindow(state, list, header = 2)

    LazyColumn(state = state, contentPadding = PaddingValues(bottom = 24.dp)) {
        item {
            Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
                Box(Modifier.size(140.dp).clip(CircleShape).background(Palette.accent), contentAlignment = Alignment.Center) {
                    Text(profile.name.take(1).uppercase().ifBlank { "?" }, style = MaterialTheme.typography.displayMedium,
                        color = Color.Black)

                    if (profile.artwork.isNotBlank()) {
                        Cover(profile.artwork, fallbackIcon(PLACEHOLDER_ARTIST), Modifier.size(140.dp), radius = 70.dp)
                    }
                }
                Spacer(Modifier.height(12.dp))
                Text(profile.name.ifBlank { "Spotify account" }, style = MaterialTheme.typography.headlineSmall)
            }
        }
        item {
            SectionTitle("Public playlists")
            LoadingLine(list.loading)
        }

        if (list.kind == BuildConfig.BROWSE_PROFILE_PLAYLISTS) {
            if (list.loaded && !list.loading && list.count == 0) item { EmptyLine("No public playlists.") }
            rows(list, numbered = false, actions, open)
        }
    }
}

private const val SONG_ADD_PENDING = 1
private const val SONG_ADD_DONE = 2
private const val SONG_ADD_FAILED = 3

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun AddSongsSheet(core: CoreState, playlistId: String, playlistTitle: String, dismiss: () -> Unit) {
    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    var query by rememberSaveable { mutableStateOf("") }
    val browser = core.recSeedBrowser

    LaunchedEffect(query) {
        val trimmed = query.trim()
        if (trimmed.length >= 2) {
            delay(220)
            Core.recSeedSearch(trimmed, BuildConfig.SEARCH_SONGS)
        }
    }

    ModalBottomSheet(onDismissRequest = dismiss, sheetState = sheetState, containerColor = Palette.sheet) {
        Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp).padding(bottom = 24.dp)) {
            Text("Add songs to $playlistTitle", style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Spacer(Modifier.height(10.dp))
            OutlinedTextField(
                value = query,
                onValueChange = { query = it.take(100) },
                placeholder = { Text("Search songs to add…") },
                leadingIcon = { Icon(Icons.Filled.Search, contentDescription = null, tint = Palette.muted) },
                trailingIcon = {
                    if (query.isNotEmpty()) {
                        IconButton(onClick = { query = "" }) {
                            Icon(Icons.Filled.Close, contentDescription = "Clear", tint = Palette.muted)
                        }
                    }
                },
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
                colors = OutlinedTextFieldDefaults.colors(
                    focusedBorderColor = Palette.accent,
                    unfocusedBorderColor = Palette.border,
                    focusedTextColor = Palette.text,
                    unfocusedTextColor = Palette.text,
                ),
            )
            LoadingLine(browser.loading)
            Spacer(Modifier.height(8.dp))

            LazyColumn(Modifier.fillMaxWidth().height(340.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                items(browser.items.filter { it.kind == BuildConfig.ITEM_TRACK }, key = { "add:${it.id}" }) { track ->
                    val status = core.additions.lastOrNull { it.playlistId == playlistId && it.trackId == track.id }?.state ?: 0
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(8.dp))
                            .background(Palette.tile)
                            .pressable(onClick = {
                                if (status != SONG_ADD_PENDING) {
                                    Core.playlistAddTrack(playlistId, track.id)
                                }
                            })
                            .padding(horizontal = 10.dp, vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        Cover(track.artwork, Icons.Filled.MusicNote, Modifier.size(40.dp), radius = 4.dp)
                        Column(Modifier.weight(1f)) {
                            Text(track.title, style = MaterialTheme.typography.bodyMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(
                                when (status) {
                                    SONG_ADD_PENDING -> "Adding…"
                                    SONG_ADD_DONE -> "Added"
                                    SONG_ADD_FAILED -> "Failed — tap to retry"
                                    else -> track.detail
                                },
                                style = MaterialTheme.typography.bodySmall,
                                color = when (status) {
                                    SONG_ADD_DONE -> Palette.accent
                                    SONG_ADD_FAILED -> Palette.error
                                    else -> Palette.muted
                                },
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                        Icon(
                            when (status) {
                                SONG_ADD_DONE -> Icons.Filled.Check
                                SONG_ADD_FAILED -> Icons.Filled.Refresh
                                else -> Icons.Filled.Add
                            },
                            contentDescription = null,
                            tint = when (status) {
                                SONG_ADD_DONE -> Palette.accent
                                SONG_ADD_FAILED -> Palette.error
                                else -> Palette.text
                            },
                        )
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun AddToPlaylistSheet(core: CoreState, track: Item, dismiss: () -> Unit) {
    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val owned = remember(core.playlistsPage.items, core.profile.id) {
        core.playlistsPage.items.filter { it.ownerId == core.profile.id && it.id.isNotEmpty() }
    }

    ModalBottomSheet(onDismissRequest = dismiss, sheetState = sheetState, containerColor = Palette.sheet) {
        Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp).padding(bottom = 24.dp)) {
            Text("Add “${track.title}” to playlist", style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Spacer(Modifier.height(10.dp))

            if (owned.isEmpty()) {
                EmptyLine("No editable playlists found in your library.")
            } else {
                LazyColumn(Modifier.fillMaxWidth().height(300.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    items(owned, key = { "pick:${it.id}" }) { pl ->
                        val status = core.additions.lastOrNull { it.playlistId == pl.id && it.trackId == track.id }?.state ?: 0
                        Row(
                            Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(8.dp))
                                .background(Palette.tile)
                                .pressable(onClick = {
                                    if (status != SONG_ADD_PENDING) {
                                        Core.playlistAddTrack(pl.id, track.id)
                                    }
                                })
                                .padding(horizontal = 10.dp, vertical = 8.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                        ) {
                            Cover(pl.artwork, fallbackIcon(pl), Modifier.size(40.dp), radius = 4.dp, tint = Palette.coverPlaylist)
                            Column(Modifier.weight(1f)) {
                                Text(pl.title, style = MaterialTheme.typography.bodyMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                Text(
                                    when (status) {
                                        SONG_ADD_PENDING -> "Adding…"
                                        SONG_ADD_DONE -> "Added"
                                        SONG_ADD_FAILED -> "Failed — tap to retry"
                                        else -> "Playlist"
                                    },
                                    style = MaterialTheme.typography.bodySmall,
                                    color = when (status) {
                                        SONG_ADD_DONE -> Palette.accent
                                        SONG_ADD_FAILED -> Palette.error
                                        else -> Palette.muted
                                    },
                                )
                            }
                            Icon(
                                when (status) {
                                    SONG_ADD_DONE -> Icons.Filled.Check
                                    SONG_ADD_FAILED -> Icons.Filled.Refresh
                                    else -> Icons.Filled.Add
                                },
                                contentDescription = null,
                                tint = when (status) {
                                    SONG_ADD_DONE -> Palette.accent
                                    SONG_ADD_FAILED -> Palette.error
                                    else -> Palette.text
                                },
                            )
                        }
                    }
                }
            }
        }
    }
}
