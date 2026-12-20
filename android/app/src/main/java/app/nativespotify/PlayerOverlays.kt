package app.nativespotify

import android.content.Intent
import androidx.activity.ComponentActivity
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlin.math.abs
import kotlinx.coroutines.launch

internal fun ComponentActivity.shareLink(item: Item) {
    startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).setType("text/plain")
        .putExtra(Intent.EXTRA_TEXT, "https://open.spotify.com/${kindName(item.kind)}/${item.id}"), null))
}

@Composable
internal fun ComponentActivity.SelectedTrackActions(
    core: CoreState,
    screen: String,
    item: Item,
    confirmation: ActionConfirmation,
    dismiss: () -> Unit,
    addToPlaylist: (Item) -> Unit,
    closePlayer: () -> Unit,
    push: (Destination) -> Unit,
    openItem: (Item) -> Unit,
    showCredits: (Item) -> Unit,
    showTimer: () -> Unit,
    shareInMessages: ((Item) -> Unit)? = null,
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
        dismiss = dismiss,
        addToQueue = { Core.enqueue(item) },
        addToPlaylist = { addToPlaylist(item) },
        removeFromPlaylist = if (canRemoveFromPlaylist) {
            {
                confirmation.ask("Remove “${item.title}” from “${currentList.title}”?") {
                    Core.playlistRemoveTrack(currentList.id, item.id)
                }
            }
        } else {
            null
        },
        toggleLiked = { confirmation.toggleTrackLike(item) },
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
        showCredits = if (item.kind == BuildConfig.ITEM_TRACK && item.id.isNotEmpty()) {
            { showCredits(item) }
        } else {
            null
        },
        sleepTimer = showTimer,
        share = {
            if (shareInMessages != null) {
                shareInMessages(item)
            } else {
                shareLink(item)
            }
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
                    back = closePlayer,
                    openArtist = { item ->
                        closePlayer()
                        openItem(item)
                    },
                    openScreen = selectScreen,
                    more = selectItem,
                    devices = showDevices,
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

@Composable
internal fun ShazamFoundToast(
    match: ShazamMatch?,
    onOpen: () -> Unit,
    onDismiss: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val scope = rememberCoroutineScope()
    val density = LocalDensity.current
    val dismissThreshold = with(density) { 72.dp.toPx() }
    val offsetX = remember(match?.id) { Animatable(0f) }

    AnimatedVisibility(
        visible = match != null,
        enter = slideInVertically(tween(240)) { it / 2 } + fadeIn(tween(220)),
        exit = slideOutVertically(tween(180)) { it / 2 } + fadeOut(tween(160)),
        modifier = modifier,
    ) {
        if (match != null) {
            val alpha = (1f - abs(offsetX.value) / (dismissThreshold * 2.2f)).coerceIn(0.15f, 1f)
            Row(
                Modifier
                    .fillMaxWidth()
                    .graphicsLayer {
                        translationX = offsetX.value
                        this.alpha = alpha
                    }
                    .pointerInput(match.id) {
                        detectHorizontalDragGestures(
                            onHorizontalDrag = { _, delta ->
                                scope.launch { offsetX.snapTo(offsetX.value + delta) }
                            },
                            onDragCancel = {
                                scope.launch { offsetX.animateTo(0f, spring()) }
                            },
                            onDragEnd = {
                                if (abs(offsetX.value) >= dismissThreshold) {
                                    val target = if (offsetX.value > 0f) dismissThreshold * 3f else -dismissThreshold * 3f
                                    scope.launch {
                                        offsetX.animateTo(target, tween(140))
                                        onDismiss()
                                    }
                                } else {
                                    scope.launch { offsetX.animateTo(0f, spring()) }
                                }
                            },
                        )
                    }
                    .pressable(label = "Open identified song", onClick = onOpen)
                    .shadow(16.dp, RoundedCornerShape(14.dp))
                    .clip(RoundedCornerShape(14.dp))
                    .background(Palette.sheet)
                    .padding(horizontal = 12.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Cover(match.artwork, Icons.Filled.MusicNote, Modifier.size(44.dp), radius = 6.dp)
                Column(Modifier.weight(1f)) {
                    Text("Song identified", style = MaterialTheme.typography.labelSmall, color = Palette.accent)
                    Text(
                        match.title,
                        style = MaterialTheme.typography.titleSmall,
                        color = Palette.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    if (match.artist.isNotBlank()) {
                        Text(
                            match.artist,
                            style = MaterialTheme.typography.bodySmall,
                            color = Palette.muted,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
                Text("View", style = MaterialTheme.typography.labelLarge, color = Palette.accent,
                    modifier = Modifier.padding(horizontal = 6.dp))
            }
        }
    }
}
