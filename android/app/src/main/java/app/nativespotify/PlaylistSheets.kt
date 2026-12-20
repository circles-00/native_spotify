package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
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
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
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
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay

private const val SONG_ADD_PENDING = 1
private const val SONG_ADD_DONE = 2
private const val SONG_ADD_FAILED = 3

@Composable
internal fun CreatePlaylistDialog(
    title: String = "Create playlist",
    confirmLabel: String = "Create",
    onConfirm: (String) -> Unit,
    onDismiss: () -> Unit,
) {
    var name by rememberSaveable { mutableStateOf("") }
    val trimmed = name.trim()

    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = Palette.sheet,
        titleContentColor = Palette.text,
        textContentColor = Palette.text,
        title = { Text(title, color = Palette.text) },
        text = {
            OutlinedTextField(
                value = name,
                onValueChange = { name = it.take(100) },
                placeholder = { Text("Playlist name", color = Palette.muted) },
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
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
                enabled = trimmed.isNotEmpty(),
                onClick = {
                    if (trimmed.isNotEmpty()) {
                        onConfirm(trimmed)
                    }
                },
            ) {
                Text(
                    confirmLabel,
                    color = if (trimmed.isNotEmpty()) Palette.accent else Palette.disabled,
                    fontWeight = FontWeight.SemiBold,
                )
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text("Cancel", color = Palette.muted)
            }
        },
    )
}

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

    ModalBottomSheet(
        onDismissRequest = dismiss,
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
                .padding(horizontal = 16.dp)
                .padding(bottom = 24.dp),
        ) {
            Text(
                "Add songs to $playlistTitle",
                style = MaterialTheme.typography.titleMedium,
                color = Palette.text,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            Spacer(Modifier.height(10.dp))
            OutlinedTextField(
                value = query,
                onValueChange = { query = it.take(100) },
                placeholder = { Text("Search songs to add…", color = Palette.muted) },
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
                    focusedContainerColor = Palette.tile,
                    unfocusedContainerColor = Palette.tile,
                    focusedBorderColor = Palette.accent,
                    unfocusedBorderColor = Palette.border,
                    focusedTextColor = Palette.text,
                    unfocusedTextColor = Palette.text,
                    cursorColor = Palette.accent,
                ),
            )
            LoadingLine(browser.loading)
            Spacer(Modifier.height(8.dp))

            LazyColumn(Modifier.fillMaxWidth().height(340.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                items(browser.items.filter { it.kind == BuildConfig.ITEM_TRACK }, key = { "add:${it.id}" }) { track ->
                    PlaylistAdditionRow(core, track.title, playlistId, track.id, track.detail) {
                        Cover(track.artwork, Icons.Filled.MusicNote, Modifier.size(40.dp), radius = 4.dp)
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
    var createOpen by remember { mutableStateOf(false) }
    val owned = remember(core.playlistsPage.items, core.profile.id) {
        core.playlistsPage.items.filter { it.ownerId == core.profile.id && it.id.isNotEmpty() }
    }

    if (createOpen) {
        CreatePlaylistDialog(
            title = "New playlist",
            confirmLabel = "Create & add",
            onConfirm = { name ->
                Core.playlistCreate(name, track.id)
                createOpen = false
                dismiss()
            },
            onDismiss = { createOpen = false },
        )
    }

    ModalBottomSheet(
        onDismissRequest = dismiss,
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
                .padding(horizontal = 16.dp)
                .padding(bottom = 24.dp),
        ) {
            Text(
                "Add “${track.title}” to playlist",
                style = MaterialTheme.typography.titleMedium,
                color = Palette.text,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            Spacer(Modifier.height(12.dp))

            Row(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(8.dp))
                    .background(Palette.accentTint)
                    .pressable(label = "Create new playlist") { createOpen = true }
                    .padding(horizontal = 10.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Box(
                    Modifier
                        .size(40.dp)
                        .clip(RoundedCornerShape(4.dp))
                        .background(Palette.accent),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(Icons.Filled.Add, contentDescription = null, tint = Palette.body)
                }
                Column(Modifier.weight(1f)) {
                    Text(
                        "New playlist",
                        style = MaterialTheme.typography.bodyMedium,
                        fontWeight = FontWeight.SemiBold,
                        color = Palette.text,
                    )
                    Text(
                        "Create a playlist and add this song",
                        style = MaterialTheme.typography.bodySmall,
                        color = Palette.muted,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }

            Spacer(Modifier.height(10.dp))

            if (owned.isEmpty()) {
                EmptyLine("No editable playlists found in your library.")
            } else {
                LazyColumn(Modifier.fillMaxWidth().height(300.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    items(owned, key = { "pick:${it.id}" }) { pl ->
                        PlaylistAdditionRow(core, pl.title, pl.id, track.id, "Playlist") {
                            Cover(pl.artwork, fallbackIcon(pl), Modifier.size(40.dp), radius = 4.dp, tint = Palette.coverPlaylist)
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun PlaylistAdditionRow(
    core: CoreState,
    title: String,
    playlistId: String,
    trackId: String,
    detail: String,
    artwork: @Composable () -> Unit,
) {
    val status = core.additions.lastOrNull { it.playlistId == playlistId && it.trackId == trackId }?.state ?: 0

    Row(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(8.dp))
            .background(Palette.tile)
            .pressable(onClick = {
                if (status != SONG_ADD_PENDING) {
                    Core.playlistAddTrack(playlistId, trackId)
                }
            })
            .padding(horizontal = 10.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        artwork()
        Column(Modifier.weight(1f)) {
            Text(
                title,
                style = MaterialTheme.typography.bodyMedium,
                color = Palette.text,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            Text(
                when (status) {
                    SONG_ADD_PENDING -> "Adding…"
                    SONG_ADD_DONE -> "Added"
                    SONG_ADD_FAILED -> "Failed, tap to retry"
                    else -> detail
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
