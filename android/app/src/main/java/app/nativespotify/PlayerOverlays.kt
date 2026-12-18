package app.nativespotify

import android.content.Intent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

@Composable
internal fun MainActivity.SelectedTrackActions(
    core: CoreState,
    screen: String,
    item: Item,
    dismiss: () -> Unit,
    addToPlaylist: (Item) -> Unit,
    closePlayer: () -> Unit,
    push: (Destination) -> Unit,
    openItem: (Item) -> Unit,
    showTimer: () -> Unit,
) {
    val currentList = core.list
    val currentOwner = core.details.item?.ownerId?.ifBlank { null }
        ?: core.playlistsPage.items.find { it.id == currentList.id }?.ownerId
    val canRemoveFromPlaylist = screen == "Collection" &&
        currentList.kind == BuildConfig.BROWSE_PLAYLIST_TRACKS &&
        core.profile.id.isNotEmpty() &&
        currentOwner == core.profile.id &&
        currentList.id.isNotEmpty()

    TrackActions(
        track = item,
        dismiss = { dismiss() },
        addToQueue = { Core.enqueue(item) },
        addToPlaylist = { addToPlaylist(item) },
        removeFromPlaylist = if (canRemoveFromPlaylist) {
            { Core.playlistRemoveTrack(currentList.id, item.id) }
        } else {
            null
        },
        toggleLiked = { Core.toggleLike(item) },
        startMix = {
            closePlayer()
            push(Destination("Collection", "radio", item.json))
        },
        openAlbum = item.albumId.takeIf { it.isNotEmpty() }?.let { id ->
            {
                closePlayer()
                openItem(itemStub(BuildConfig.ITEM_ALBUM, id, item.albumTitle, item.artwork))
            }
        },
        openArtist = item.artistId.takeIf { it.isNotEmpty() }?.let { id ->
            {
                closePlayer()
                openItem(itemStub(BuildConfig.ITEM_ARTIST, id, item.detail, ""))
            }
        },
        sleepTimer = { showTimer() },
        share = {
            startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).setType("text/plain")
                .putExtra(Intent.EXTRA_TEXT, "https://open.spotify.com/${kindName(item.kind)}/${item.id}"), null))
        },
    )
}

@Composable
internal fun PlayerOverlay(
    core: CoreState,
    actions: SongActions,
    playerOpen: Boolean,
    playerSubScreen: String,
    closePlayer: () -> Unit,
    openItem: (Item) -> Unit,
    selectScreen: (String) -> Unit,
    selectItem: (Item) -> Unit,
    showDevices: () -> Unit,
) {
    AnimatedVisibility(
        visible = playerOpen,
        enter = slideInVertically(tween(340, easing = emphasizedEasing)) { it },
        exit = slideOutVertically(tween(300, easing = emphasizedEasing)) { it },
    ) {
        Surface(Modifier.fillMaxSize(), color = Color.Transparent, contentColor = Palette.text) {
            Box(Modifier.fillMaxSize()) {
                NowPlayingScreen(
                    core = core,
                    back = { closePlayer() },
                    openArtist = { item ->
                        closePlayer()
                        openItem(item)
                    },
                    openScreen = { dest -> selectScreen(dest) },
                    more = { selectItem(it) },
                    devices = { showDevices() },
                )

                AnimatedVisibility(
                    visible = playerSubScreen == "Lyrics",
                    enter = slideInVertically(tween(340, easing = emphasizedEasing)) { it },
                    exit = slideOutVertically(tween(300, easing = emphasizedEasing)) { it },
                ) {
                    Surface(Modifier.fillMaxSize(), color = Palette.body, contentColor = Palette.text) {
                        LyricsScreen(core, back = { selectScreen("") })
                    }
                }

                AnimatedVisibility(
                    visible = playerSubScreen == "Queue",
                    enter = slideInVertically(tween(340, easing = emphasizedEasing)) { it },
                    exit = slideOutVertically(tween(300, easing = emphasizedEasing)) { it },
                ) {
                    Surface(Modifier.fillMaxSize(), color = Palette.body, contentColor = Palette.text) {
                        Column(
                            Modifier
                                .fillMaxSize()
                                .background(Palette.body)
                                .statusBarsPadding()
                                .navigationBarsPadding()
                                .padding(horizontal = 16.dp),
                        ) {
                            Row(Modifier.fillMaxWidth().height(64.dp), verticalAlignment = Alignment.CenterVertically) {
                                IconButton(onClick = { selectScreen("") }) {
                                    Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back", tint = Palette.text)
                                }
                                Text(
                                    "Queue",
                                    Modifier.weight(1f).padding(start = 8.dp),
                                    style = MaterialTheme.typography.headlineSmall,
                                    color = Palette.text,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                )
                            }
                            QueueScreen(core, actions)
                        }
                    }
                }
            }
        }
    }
}
