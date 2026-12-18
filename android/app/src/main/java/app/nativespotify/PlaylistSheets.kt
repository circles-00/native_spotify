package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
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
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay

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
