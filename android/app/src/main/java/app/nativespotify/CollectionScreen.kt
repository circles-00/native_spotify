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
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Sort
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.Edit
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.FavoriteBorder
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Shuffle
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.material3.pulltorefresh.PullToRefreshBox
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
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay

private val sortLabels = listOf("Custom order" to BuildConfig.LIST_SORT_NONE, "Title" to BuildConfig.LIST_SORT_TITLE,
    "Album" to BuildConfig.LIST_SORT_ALBUM, "Duration" to BuildConfig.LIST_SORT_DURATION)

private fun minutes(ms: Long): String {
    val total = ms / 60_000
    return if (total >= 60) "${total / 60} hr ${total % 60} min" else "$total min"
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
            DropdownMenu(
                expanded = menu,
                onDismissRequest = { menu = false },
                containerColor = Palette.sheet,
                shape = RoundedCornerShape(12.dp),
            ) {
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
internal fun CollectionScreen(
    core: CoreState,
    actions: SongActions,
    open: (Item) -> Unit,
    currentList: Boolean,
    onDeleted: () -> Unit = {},
) {
    val state = rememberLazyListState()
    val list = core.list

    if (waitingForRows(state, list, currentList)) {
        return
    }

    val details = core.details
    val album = list.kind == BuildConfig.BROWSE_ALBUM_TRACKS
    val playlist = list.kind == BuildConfig.BROWSE_PLAYLIST_TRACKS
    val liked = list.kind == BuildConfig.BROWSE_SAVED_TRACKS
    val ownerId = details.item?.ownerId?.ifBlank { null }
        ?: core.playlistsPage.items.find { it.id == list.id }?.ownerId
    val ownedPlaylist = playlist && core.profile.id.isNotEmpty() && ownerId == core.profile.id && list.id.isNotEmpty()

    var renameOpen by remember { mutableStateOf(false) }
    var renameDraft by remember(list.id, list.title) { mutableStateOf(list.title) }
    var deleteOpen by remember(list.kind, list.id) { mutableStateOf(false) }
    var addSongsOpen by remember { mutableStateOf(false) }
    var moreMenu by remember { mutableStateOf(false) }

    val confirmation = rememberActionConfirmation()

    // Pulling down at the top refreshes the open list. The core bumps the list revision when the
    // refreshed page arrives, and a short timeout covers a refresh that changes nothing.
    var refreshRevision by remember(list.kind, list.id) { mutableStateOf<Int?>(null) }
    val refreshing = refreshRevision != null && refreshRevision == list.revision

    LaunchedEffect(refreshRevision) {
        if (refreshRevision != null) {
            delay(4000)
            refreshRevision = null
        }
    }

    fun toggleLibrary() {
        if (details.saved) {
            confirmation.ask("Remove “${list.title}” from Your Library?") {
                val current = Core.state.value

                if (current.list.kind == list.kind && current.list.id == list.id && current.details.saved) {
                    Core.toggleSaved()
                }
            }
        } else {
            Core.toggleSaved()
        }
    }

    FollowWindow(state, list, header = 1)

    if (renameOpen) {
        AlertDialog(
            onDismissRequest = { renameOpen = false },
            containerColor = Palette.sheet,
            titleContentColor = Palette.text,
            textContentColor = Palette.text,
            title = { Text("Rename playlist", color = Palette.text) },
            text = {
                OutlinedTextField(
                    value = renameDraft,
                    onValueChange = { renameDraft = it.take(100) },
                    singleLine = true,
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedContainerColor = Palette.tile,
                        unfocusedContainerColor = Palette.tile,
                        focusedBorderColor = Palette.accent,
                        unfocusedBorderColor = Palette.border,
                        focusedTextColor = Palette.text,
                        unfocusedTextColor = Palette.text,
                        cursorColor = Palette.accent,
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
            titleContentColor = Palette.text,
            textContentColor = Palette.muted,
            title = { Text("Remove playlist?", color = Palette.text) },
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

    if (moreMenu && ownedPlaylist) {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)

        ModalBottomSheet(
            onDismissRequest = { moreMenu = false },
            sheetState = sheetState,
            containerColor = Palette.sheet,
            contentColor = Palette.text,
            shape = RoundedCornerShape(topStart = 20.dp, topEnd = 20.dp),
            dragHandle = { SpotifySheetHandle() },
        ) {
            Column(
                Modifier
                    .fillMaxWidth()
                    .navigationBarsPadding()
                    .padding(bottom = 14.dp),
            ) {
                Row(
                    Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 20.dp, vertical = 10.dp),
                    horizontalArrangement = Arrangement.spacedBy(14.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Cover(
                        list.artwork,
                        fallbackIcon(PLACEHOLDER_PLAYLIST),
                        Modifier.size(48.dp),
                        radius = 6.dp,
                        tint = Palette.coverPlaylist,
                    )
                    Column(Modifier.weight(1f)) {
                        Text(
                            list.title,
                            style = MaterialTheme.typography.titleMedium,
                            fontWeight = FontWeight.SemiBold,
                            color = Palette.text,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                        if (list.total > 0) {
                            Text(
                                "${list.total} songs",
                                style = MaterialTheme.typography.bodySmall,
                                color = Palette.muted,
                            )
                        }
                    }
                }

                HorizontalDivider(
                    color = Palette.border.copy(alpha = 0.5f),
                    modifier = Modifier.padding(bottom = 4.dp),
                )

                SpotifySheetRow(
                    icon = Icons.Filled.Add,
                    label = "Add songs",
                    iconTint = Palette.accent,
                ) {
                    moreMenu = false
                    addSongsOpen = true
                }
                SpotifySheetRow(
                    icon = Icons.Filled.Edit,
                    label = "Rename playlist",
                    iconTint = Palette.text,
                ) {
                    moreMenu = false
                    renameDraft = list.title
                    renameOpen = true
                }
                SpotifySheetRow(
                    icon = Icons.Filled.Delete,
                    label = "Remove playlist",
                    iconTint = Palette.error,
                    textColor = Palette.error,
                ) {
                    moreMenu = false
                    deleteOpen = true
                }
            }
        }
    }

    PullToRefreshBox(
        isRefreshing = refreshing,
        onRefresh = {
            refreshRevision = list.revision
            Core.refresh()
        },
    ) {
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
                        else -> listOf(if (playlist) list.owner else "", if (list.total > 0) "${list.total} songs" else "",
                            if (list.durationMs > 0) minutes(list.durationMs) else "")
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
                            IconButton(onClick = ::toggleLibrary, enabled = !details.saving) {
                                Icon(if (details.saved) Icons.Filled.Favorite else Icons.Filled.FavoriteBorder,
                                    contentDescription = if (details.saved) "Remove from Your Library" else "Save to Your Library",
                                    tint = if (details.saved) Palette.accent else Palette.muted)
                            }
                        }

                        Spacer(Modifier.weight(1f))

                        if (ownedPlaylist) {
                            IconButton(onClick = { moreMenu = true }) {
                                Icon(Icons.Filled.MoreVert, contentDescription = "Playlist options", tint = Palette.muted)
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
}
