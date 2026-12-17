package app.nativespotify

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.QueueMusic
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Album
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.FavoriteBorder
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.LibraryMusic
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.outlined.Home
import androidx.compose.material.icons.outlined.LibraryMusic
import androidx.compose.material.icons.outlined.Search
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.ripple
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import coil.compose.AsyncImage
import java.util.Calendar
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/**
 * A tappable surface that dips slightly while pressed, with the platform ripple and an
 * optional long press that gives the standard haptic tick.
 */
@OptIn(ExperimentalFoundationApi::class)
@Composable
internal fun Modifier.pressable(label: String? = null, onLongClick: (() -> Unit)? = null, onClick: () -> Unit): Modifier {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val scale by animateFloatAsState(if (pressed) 0.97f else 1f,
        spring(dampingRatio = Spring.DampingRatioMediumBouncy, stiffness = Spring.StiffnessMedium), label = "press")
    val haptics = LocalHapticFeedback.current

    return this
        .graphicsLayer {
            scaleX = scale
            scaleY = scale
        }
        .combinedClickable(interactionSource = interaction, indication = ripple(), role = Role.Button,
            onClickLabel = label, onLongClick = onLongClick?.let { longClick ->
                {
                    haptics.performHapticFeedback(HapticFeedbackType.LongPress)
                    longClick()
                }
            }, onClick = onClick)
}

/** Artwork with a fallback: the Liked Songs gradient, or a semantic cover tint from dark_palette.h. */
@Composable
internal fun Cover(
    url: String,
    fallback: ImageVector,
    modifier: Modifier,
    radius: Dp = 6.dp,
    liked: Boolean = false,
    tint: Color = Palette.coverNeutral,
) {
    val shape = RoundedCornerShape(radius)
    val background = if (liked) {
        Modifier.background(Brush.linearGradient(listOf(Palette.likedFrom, Palette.likedTo)), shape)
    } else {
        Modifier.background(tint, shape)
    }

    Box(modifier.clip(shape).then(background), contentAlignment = Alignment.Center) {
        Icon(fallback, contentDescription = null, tint = Palette.text, modifier = Modifier.size(24.dp))

        if (url.isNotBlank()) {
            AsyncImage(url, contentDescription = null, modifier = Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
        }
    }
}

internal fun coverTint(kind: Int): Color = when (kind) {
    BuildConfig.ITEM_PLAYLIST -> Palette.coverPlaylist
    BuildConfig.ITEM_ALBUM -> Palette.coverAlbum
    else -> Palette.coverNeutral
}

internal fun greeting(hour: Int = Calendar.getInstance().get(Calendar.HOUR_OF_DAY)) = when {
    hour < 12 -> "Good morning"
    hour < 18 -> "Good afternoon"
    else -> "Good evening"
}

/** Mirrors the desktop shelf rule: Spotify's Discover Weekly & Release Radar become "Made for you". */
internal fun homePlaylistShelf(playlists: List<Item>, suggested: List<Item> = emptyList()): Pair<String, List<Item>> {
    val mixes = (playlists + suggested)
        .filter { it.ownerId == "spotify" && it.title in setOf("Discover Weekly", "Release Radar") }
        .distinctBy { it.id }
    return if (mixes.isNotEmpty()) "Made for you" to mixes else "Your playlists" to playlists
}

internal sealed interface Shortcut {
    data object LikedSongs : Shortcut
    data class Open(val item: Item) : Shortcut
    data class Tab(val title: String, val icon: ImageVector, val tab: String) : Shortcut
}

/** Liked Songs plus up to seven playlists, or the desktop's fixed shortcuts when there are none. */
internal fun homeShortcuts(playlists: List<Item>): List<Shortcut> {
    if (playlists.isEmpty()) {
        return listOf(Shortcut.LikedSongs, Shortcut.Tab("Albums", Icons.Filled.Album, "Library"),
            Shortcut.Tab("Playlists", Icons.AutoMirrored.Filled.QueueMusic, "Library"),
            Shortcut.Tab("Search", Icons.Filled.Search, "Search"))
    }

    return listOf(Shortcut.LikedSongs) + playlists.take(7).map { Shortcut.Open(it) }
}

@Composable
private fun QuickTileSkeleton(modifier: Modifier) {
    Row(
        modifier.height(56.dp).clip(RoundedCornerShape(6.dp)).background(Palette.tile),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(56.dp).background(Palette.hover))
        Box(
            Modifier
                .padding(horizontal = 10.dp)
                .fillMaxWidth(0.68f)
                .height(13.dp)
                .clip(RoundedCornerShape(4.dp))
                .background(Palette.hover),
        )
    }
}

@Composable
private fun QuickTile(shortcut: Shortcut, modifier: Modifier, select: () -> Unit) {
    val title = when (shortcut) {
        Shortcut.LikedSongs -> "Liked Songs"
        is Shortcut.Open -> shortcut.item.title
        is Shortcut.Tab -> shortcut.title
    }

    Row(modifier.height(56.dp).clip(RoundedCornerShape(6.dp)).background(Palette.tile).pressable(onClick = select),
        verticalAlignment = Alignment.CenterVertically) {
        when (shortcut) {
            Shortcut.LikedSongs -> Cover("", Icons.Filled.Favorite, Modifier.size(56.dp), liked = true)
            is Shortcut.Open -> Cover(shortcut.item.artwork, Icons.AutoMirrored.Filled.QueueMusic, Modifier.size(56.dp))
            is Shortcut.Tab -> Cover("", shortcut.icon, Modifier.size(56.dp))
        }
        Text(title, Modifier.padding(horizontal = 10.dp), style = MaterialTheme.typography.labelLarge,
            maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
private fun ShelfCard(item: Item, fallback: ImageVector, select: () -> Unit) {
    Column(Modifier.width(140.dp).clip(RoundedCornerShape(6.dp)).pressable(onClick = select).padding(vertical = 8.dp)) {
        Cover(item.artwork, fallback, Modifier.fillMaxWidth().aspectRatio(1f),
            radius = if (item.kind == BuildConfig.ITEM_ARTIST) 70.dp else 6.dp, tint = coverTint(item.kind))
        Spacer(Modifier.height(8.dp))
        Text(item.title, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
        Text(subtitle(item), style = MaterialTheme.typography.bodySmall,
            color = Palette.muted, maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
private fun ShelfHeading(title: String, actionLabel: String? = null, onAction: (() -> Unit)? = null) {
    Row(Modifier.fillMaxWidth().padding(top = 20.dp, bottom = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(title, Modifier.weight(1f).semantics { heading() }, style = MaterialTheme.typography.titleLarge)

        if (onAction != null && actionLabel != null) {
            TextButton(onClick = onAction) { Text(actionLabel, color = Palette.accent) }
        }
    }
}

@Composable
internal fun Shelf(title: String, items: List<Item>, empty: String, fallback: ImageVector,
                  showAll: (() -> Unit)?, open: (Item) -> Unit, loading: Boolean = false) {
    ShelfHeading(title, "Show all".takeIf { showAll != null && items.isNotEmpty() }, showAll)

    if (items.isEmpty()) {
        if (loading) {
            SkeletonShelfRow()
        } else {
            Text(empty, style = MaterialTheme.typography.bodyMedium, color = Palette.muted)
        }
        return
    }

    // Artwork lines up with the heading; spacing sits between cards rather than inside them.
    LazyRow(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        items(items.take(20), key = { it.uri }) { item -> ShelfCard(item, fallback) { open(item) } }
    }
}

@Composable
private fun MixtapeBanner(onClick: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .padding(top = 12.dp, bottom = 4.dp)
            .clip(RoundedCornerShape(12.dp))
            .background(Brush.horizontalGradient(listOf(Palette.accentTint, Palette.selected)))
            .pressable(label = "Create Mixtape", onClick = onClick)
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Box(
            Modifier.size(44.dp).clip(RoundedCornerShape(10.dp)).background(Palette.brand),
            contentAlignment = Alignment.Center,
        ) {
            Icon(Icons.Filled.AutoAwesome, contentDescription = null, tint = Palette.text, modifier = Modifier.size(22.dp))
        }
        Column(Modifier.weight(1f)) {
            Text("Build a Mixtape", style = MaterialTheme.typography.titleMedium, color = Palette.text)
            Text(
                "Pick seed songs, tune discovery & variety, then pin or save.",
                style = MaterialTheme.typography.bodySmall,
                color = Palette.muted,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

/** Desktop Home, as a single scrolling column with Daily Mixes, Mixtapes, recommendations, and shelves. */
@Composable
internal fun HomeScreen(
    core: CoreState,
    list: LazyListState,
    openLiked: () -> Unit,
    open: (Item) -> Unit,
    openMix: (Item) -> Unit,
    openTab: (String) -> Unit,
    openMixtape: () -> Unit,
    openCustomMix: (Int) -> Unit,
    actions: SongActions,
) {
    val (playlistTitle, playlists) = homePlaylistShelf(core.playlistsPage.items, core.suggestedPlaylists)
    val shortcuts = homeShortcuts(core.playlistsPage.items)
    val otherSuggestedPlaylists = core.suggestedPlaylists.filterNot {
        it.ownerId == "spotify" && it.title in setOf("Discover Weekly", "Release Radar")
    }

    LazyColumn(state = list, contentPadding = PaddingValues(bottom = 24.dp)) {
        if (!core.playlistsPage.loaded && core.playlistsPage.items.isEmpty()) {
            item {
                Row(Modifier.fillMaxWidth().padding(bottom = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    QuickTile(Shortcut.LikedSongs, Modifier.weight(1f), openLiked)
                    QuickTileSkeleton(Modifier.weight(1f))
                }
                Row(Modifier.fillMaxWidth().padding(bottom = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    QuickTileSkeleton(Modifier.weight(1f))
                    QuickTileSkeleton(Modifier.weight(1f))
                }
            }
        } else {
            items(shortcuts.chunked(2)) { row ->
                Row(Modifier.fillMaxWidth().padding(bottom = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    row.forEach { shortcut ->
                        QuickTile(shortcut, Modifier.weight(1f)) {
                            when (shortcut) {
                                Shortcut.LikedSongs -> openLiked()
                                is Shortcut.Open -> open(shortcut.item)
                                is Shortcut.Tab -> openTab(shortcut.tab)
                            }
                        }
                    }

                    if (row.size == 1) {
                        Spacer(Modifier.weight(1f))
                    }
                }
            }
        }

        item { MixtapeBanner(openMixtape) }

        if (core.customHome.isNotEmpty()) {
            item {
                ShelfHeading("Your Mixtapes", "New", openMixtape)
                LazyRow(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                    items(core.customHome.size, key = { index -> "custom:${core.customHome[index].id}:$index" }) { index ->
                        val mix = core.customHome[index]
                        ShelfCard(mix, Icons.Filled.AutoAwesome) { openCustomMix(index) }
                    }
                }
            }
        }

        val mixes = core.dailyMixes + core.discoverMixes
        if (mixes.isNotEmpty()) {
            item {
                Row(
                    Modifier.fillMaxWidth().padding(top = 20.dp, bottom = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text("Daily mixes", Modifier.weight(1f).semantics { heading() }, style = MaterialTheme.typography.titleLarge)
                    IconButton(onClick = { Core.regenerateHome() }) {
                        Icon(Icons.Filled.Refresh, contentDescription = "Refresh suggestions", tint = Palette.muted)
                    }
                }
                LazyRow(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                    items(mixes.take(12), key = { "${it.uri}:${it.title}" }) { item ->
                        ShelfCard(item, Icons.AutoMirrored.Filled.QueueMusic) { openMix(item) }
                    }
                }
            }
        }

        if (core.recommendedTracks.isNotEmpty()) {
            item {
                ShelfHeading("Recommended songs", "Refresh") { Core.regenerateHome() }
            }
            items(core.recommendedTracks.take(8), key = { "rec:${it.id}" }) { track ->
                ItemRow(track, actions = actions.more) { Core.playHistory(it) }
            }
        }

        if (otherSuggestedPlaylists.isNotEmpty()) {
            item {
                Shelf(
                    "Suggested playlists",
                    otherSuggestedPlaylists,
                    "",
                    Icons.AutoMirrored.Filled.QueueMusic,
                    null,
                    open,
                )
            }
        }

        item {
            Shelf(playlistTitle, playlists, "Your playlists will appear here.", Icons.AutoMirrored.Filled.QueueMusic,
                { openTab("Library") }, open, loading = !core.playlistsPage.loaded)
        }
        item {
            val empty = if (core.recentPermissionRequired) "Log in again to allow recently played."
                else "Play a song to see it here."
            Shelf("Recently played", core.recent, empty, Icons.Filled.Album, null, open,
                loading = !core.recentLoaded && !core.recentPermissionRequired)
        }
        item {
            Shelf("Saved albums", core.savedAlbums.items, "Save albums to find them here.", Icons.Filled.Album,
                { openTab("Library") }, open, loading = !core.savedAlbums.loaded)
        }
    }
}

private data class MiniTrackPreview(
    val uri: String,
    val title: String,
    val subtitle: String,
    val image: String,
)

@Composable
private fun MiniTrackSlot(track: MiniTrackPreview, remote: Boolean, modifier: Modifier = Modifier) {
    Row(modifier.fillMaxSize(), verticalAlignment = Alignment.CenterVertically) {
        Cover(track.image, Icons.Filled.MusicNote, Modifier.size(42.dp), radius = 4.dp)
        Column(Modifier.weight(1f).padding(horizontal = 10.dp)) {
            Text(track.title, style = MaterialTheme.typography.labelLarge, color = Palette.text, maxLines = 1,
                overflow = TextOverflow.Ellipsis)

            if (track.subtitle.isNotBlank()) {
                Text(
                    track.subtitle,
                    style = MaterialTheme.typography.bodySmall,
                    color = if (remote) Palette.accent else Palette.muted,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
    }
}

/**
 * The desktop transport bar, as a compact bar above the tabs. Tapping opens Now Playing;
 * swiping left/right previews the next/previous song (or restarts the current song if there is no next song).
 */
@Composable
internal fun MiniPlayer(
    uri: String,
    title: String,
    subtitle: String,
    image: String,
    nextTrack: Item?,
    playing: Boolean,
    preparing: Boolean,
    liked: Boolean,
    canLike: Boolean,
    progress: Float,
    changingTrack: Boolean,
    deviceIcon: Int,
    remote: Boolean,
    open: () -> Unit,
    toggleLike: () -> Unit,
    devices: () -> Unit,
    toggle: () -> Unit,
    onNext: () -> Unit,
    onPrevious: () -> Unit,
    onRestart: () -> Unit,
) {
    val played = if (changingTrack) 0f else animateFloatAsState(progress.coerceIn(0f, 1f), label = "progress").value
    val density = LocalDensity.current
    val scope = rememberCoroutineScope()
    val current = MiniTrackPreview(uri, title, subtitle, image)

    // Keep queue populated while MiniPlayer is visible so next-song swipe preview is always fresh.
    DisposableEffect(Unit) {
        Core.queueVisible(true)
        onDispose { Core.queueVisible(false) }
    }

    LaunchedEffect(uri) {
        if (uri.isNotEmpty()) {
            Core.action(BuildConfig.ACTION_QUEUE)
        }
    }

    // Track the previously playing song for swipe-right preview, and hold an optimistic preview after swipe release.
    var lastSeen by remember { mutableStateOf<MiniTrackPreview?>(null) }
    var previousPreview by remember { mutableStateOf<MiniTrackPreview?>(null) }
    var optimistic by remember { mutableStateOf<MiniTrackPreview?>(null) }

    LaunchedEffect(uri, title, subtitle, image) {
        val prev = lastSeen
        if (prev != null && prev.uri.isNotEmpty() && prev.uri != uri) {
            previousPreview = prev
            optimistic = null
        }
        lastSeen = current
    }

    LaunchedEffect(optimistic) {
        if (optimistic != null) {
            delay(1_200)
            optimistic = null
        }
    }

    val displayed = optimistic ?: current
    val nextPreview = remember(nextTrack, current) {
        if (nextTrack != null) {
            MiniTrackPreview(nextTrack.uri, nextTrack.title, subtitle(nextTrack), nextTrack.artwork)
        } else {
            current
        }
    }
    val prevPreview = previousPreview ?: current

    var slotWidth by remember { mutableFloatStateOf(0f) }
    var dragging by remember { mutableStateOf(false) }
    var rawDragX by remember { mutableFloatStateOf(0f) }
    val settleAnim = remember { Animatable(0f) }
    val shift = if (dragging) rawDragX else settleAnim.value

    val latestNextTrack by rememberUpdatedState(nextTrack)
    val latestNextPreview by rememberUpdatedState(nextPreview)
    val latestPrevPreview by rememberUpdatedState(prevPreview)
    val latestHasPrev by rememberUpdatedState(previousPreview != null)
    val latestOnNext by rememberUpdatedState(onNext)
    val latestOnPrevious by rememberUpdatedState(onPrevious)
    val latestOnRestart by rememberUpdatedState(onRestart)

    Column(
        Modifier
            .fillMaxWidth()
            .padding(horizontal = 8.dp)
            .clip(RoundedCornerShape(8.dp))
            .background(Palette.tile),
    ) {
        Row(
            Modifier
                .fillMaxWidth()
                .height(58.dp)
                .padding(start = 8.dp, end = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(
                Modifier
                    .weight(1f)
                    .fillMaxHeight()
                    .clipToBounds()
                    .onSizeChanged { slotWidth = it.width.toFloat() }
                    .clickable(
                        interactionSource = remember { MutableInteractionSource() },
                        indication = null,
                        role = Role.Button,
                        onClickLabel = "Open Now Playing",
                        onClick = open,
                    )
                    .pointerInput(Unit) {
                        detectHorizontalDragGestures(
                            onDragStart = {
                                dragging = true
                                rawDragX = settleAnim.value
                                scope.launch { settleAnim.stop() }
                            },
                            onHorizontalDrag = { _, delta ->
                                val limit = slotWidth.coerceAtLeast(1f)
                                rawDragX = (rawDragX + delta).coerceIn(-limit, limit)
                            },
                            onDragCancel = {
                                val start = rawDragX
                                dragging = false
                                scope.launch {
                                    settleAnim.snapTo(start)
                                    settleAnim.animateTo(0f, spring(dampingRatio = Spring.DampingRatioNoBouncy, stiffness = Spring.StiffnessMediumLow))
                                }
                            },
                            onDragEnd = {
                                val width = slotWidth.coerceAtLeast(with(density) { 200.dp.toPx() })
                                val threshold = minOf(width * 0.25f, with(density) { 60.dp.toPx() })
                                val start = rawDragX
                                dragging = false

                                scope.launch {
                                    settleAnim.snapTo(start)
                                    when {
                                        start <= -threshold -> {
                                            settleAnim.animateTo(-width, tween(210, easing = FastOutSlowInEasing))
                                            if (latestNextTrack != null) {
                                                optimistic = latestNextPreview
                                                settleAnim.snapTo(0f)
                                                latestOnNext()
                                            } else {
                                                settleAnim.snapTo(0f)
                                                latestOnRestart()
                                            }
                                        }
                                        start >= threshold -> {
                                            settleAnim.animateTo(width, tween(210, easing = FastOutSlowInEasing))
                                            if (latestHasPrev) {
                                                optimistic = latestPrevPreview
                                            }
                                            settleAnim.snapTo(0f)
                                            latestOnPrevious()
                                        }
                                        else -> {
                                            settleAnim.animateTo(0f, spring(dampingRatio = Spring.DampingRatioNoBouncy, stiffness = Spring.StiffnessMediumLow))
                                        }
                                    }
                                }
                            },
                        )
                    },
            ) {
                val width = slotWidth.coerceAtLeast(1f)

                if (shift < -0.5f) {
                    MiniTrackSlot(
                        track = nextPreview,
                        remote = false,
                        modifier = Modifier.graphicsLayer { translationX = shift + width },
                    )
                }

                if (shift > 0.5f) {
                    MiniTrackSlot(
                        track = prevPreview,
                        remote = false,
                        modifier = Modifier.graphicsLayer { translationX = shift - width },
                    )
                }

                MiniTrackSlot(
                    track = displayed,
                    remote = remote && optimistic == null,
                    modifier = Modifier.graphicsLayer { translationX = shift },
                )
            }

            if (canLike) {
                Box(
                    Modifier
                        .size(44.dp)
                        .clip(CircleShape)
                        .clickable(role = Role.Button, onClickLabel = if (liked) "Unlike" else "Like", onClick = toggleLike)
                        .semantics { contentDescription = if (liked) "Remove from Liked Songs" else "Save to Liked Songs" },
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        if (liked) Icons.Filled.Favorite else Icons.Filled.FavoriteBorder,
                        contentDescription = null,
                        tint = if (liked) Palette.accent else Palette.text,
                        modifier = Modifier.size(24.dp),
                    )
                }
            }

            Box(
                Modifier
                    .size(44.dp)
                    .clip(CircleShape)
                    .clickable(role = Role.Button, onClickLabel = "Devices", onClick = devices)
                    .semantics { contentDescription = "Devices" },
                contentAlignment = Alignment.Center,
            ) {
                DesktopIcon(deviceIcon, 24.dp, if (remote) Palette.accent else Palette.text)
            }

            Box(
                Modifier
                    .size(44.dp)
                    .clip(CircleShape)
                    .clickable(enabled = !preparing, role = Role.Button, onClick = toggle)
                    .semantics {
                        contentDescription = when {
                            preparing -> "Preparing playback"
                            playing -> "Pause"
                            else -> "Play"
                        }
                    },
                contentAlignment = Alignment.Center,
            ) {
                if (preparing) {
                    CircularProgressIndicator(
                        modifier = Modifier.size(22.dp),
                        color = Palette.text,
                        strokeWidth = 2.4.dp,
                    )
                } else {
                    DesktopIcon(if (playing) BuildConfig.ICON_PAUSE else BuildConfig.ICON_PLAY, 26.dp, Palette.text)
                }
            }
        }

        // Played portion as a thin line, using the shared progress accent from dark_palette.h.
        Box(Modifier.fillMaxWidth().padding(horizontal = 8.dp).height(2.dp).clip(CircleShape)
            .background(Palette.track).clearAndSetSemantics { }) {
            Box(Modifier.fillMaxWidth(played).fillMaxHeight().background(Palette.progress))
        }
    }
}

private data class TabSpec(val key: String, val label: String, val selected: ImageVector, val unselected: ImageVector)

private val tabs = listOf(
    TabSpec("Home", "Home", Icons.Filled.Home, Icons.Outlined.Home),
    TabSpec("Search", "Search", Icons.Filled.Search, Icons.Outlined.Search),
    TabSpec("Library", "Your Library", Icons.Filled.LibraryMusic, Icons.Outlined.LibraryMusic),
    TabSpec("Create", "Create", Icons.Filled.Add, Icons.Filled.Add),
)

/**
 * Spotify-style 4-tab bottom navigation: large crisp icons (outlined when unselected, filled when
 * active), tactile spring press-in scale with no ripple circle, and a 4th "+ Create" action tab.
 */
@Composable
internal fun BottomTabs(tab: String, select: (String) -> Unit, onCreate: () -> Unit) {
    Column(Modifier.fillMaxWidth().background(Palette.chrome).navigationBarsPadding()) {
        Box(Modifier.fillMaxWidth().height(1.dp).background(Palette.border.copy(alpha = 0.45f)))
        Row(
            Modifier.fillMaxWidth().height(58.dp).padding(horizontal = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            tabs.forEach { spec ->
                val isCreate = spec.key == "Create"
                val active = !isCreate && tab == spec.key
                val color by animateColorAsState(if (active) Palette.text else Palette.muted, label = "tabColor")
                val interaction = remember { MutableInteractionSource() }
                val pressed by interaction.collectIsPressedAsState()
                val scale by animateFloatAsState(
                    targetValue = if (pressed) 0.88f else 1f,
                    animationSpec = spring(dampingRatio = Spring.DampingRatioMediumBouncy, stiffness = Spring.StiffnessMedium),
                    label = "tabScale",
                )

                Column(
                    Modifier
                        .weight(1f)
                        .fillMaxHeight()
                        .graphicsLayer {
                            scaleX = scale
                            scaleY = scale
                        }
                        .selectable(
                            selected = active,
                            interactionSource = interaction,
                            indication = null,
                            role = Role.Tab,
                            onClick = { if (isCreate) onCreate() else select(spec.key) },
                        ),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.Center,
                ) {
                    Icon(
                        if (active) spec.selected else spec.unselected,
                        contentDescription = null,
                        tint = color,
                        modifier = Modifier.size(if (isCreate) 30.dp else 28.dp),
                    )
                    Spacer(Modifier.height(2.dp))
                    Text(
                        spec.label,
                        color = color,
                        style = MaterialTheme.typography.labelSmall,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }
        }
    }
}

/** The account picture, or its initial; it opens the account menu. */
@Composable
internal fun Avatar(profile: CoreProfile, size: Dp = 32.dp, onClick: () -> Unit) {
    IconButton(onClick = onClick) {
        Box(Modifier.size(size).clip(CircleShape).background(Palette.accent), contentAlignment = Alignment.Center) {
            Text(profile.name.take(1).uppercase().ifBlank { "?" }, color = Color.Black,
                style = MaterialTheme.typography.labelLarge)
            val image = profile.artwork

            if (image.isNotBlank()) {
                AsyncImage(image, contentDescription = "Account menu", modifier = Modifier.fillMaxSize(),
                    contentScale = ContentScale.Crop)
            }
        }
    }
}

/** The muted line under an item, as on desktop: artists for songs, owner for playlists. */
internal fun subtitle(item: Item): String {
    val people = listOf(item.detail, item.guests).filter(String::isNotBlank).joinToString(", ")

    return when (item.kind) {
        BuildConfig.ITEM_TRACK, BuildConfig.ITEM_EPISODE -> people
        BuildConfig.ITEM_ALBUM -> listOf(item.albumType.replaceFirstChar(Char::uppercase).ifBlank { "Album" }, people)
            .filter(String::isNotBlank).joinToString(" · ")
        BuildConfig.ITEM_PLAYLIST -> listOf("Playlist", item.detail).filter(String::isNotBlank).joinToString(" · ")
        else -> "Artist"
    }
}

internal fun fallbackIcon(item: Item): ImageVector = when (item.kind) {
    BuildConfig.ITEM_ALBUM -> Icons.Filled.Album
    BuildConfig.ITEM_PLAYLIST -> Icons.AutoMirrored.Filled.QueueMusic
    BuildConfig.ITEM_ARTIST -> Icons.Filled.Person
    else -> Icons.Filled.MusicNote
}

/** One row for any catalog item; artists get round artwork like the desktop. */
@Composable
internal fun ItemRow(item: Item?, index: Int = -1, actions: ((Item) -> Unit)? = null, select: (Item) -> Unit) {
    // Rows outside the core's current window render the desktop-matching skeleton row until snapshot arrives.
    if (item == null) {
        SkeletonRow()
        return
    }

    val dimmed = item.kind == BuildConfig.ITEM_TRACK && !item.playable
    val round = item.kind == BuildConfig.ITEM_ARTIST

    Row(Modifier.fillMaxWidth().heightIn(min = 64.dp).clip(RoundedCornerShape(6.dp))
        .pressable(onLongClick = actions?.let { { it(item) } }, onClick = { select(item) }).padding(vertical = 6.dp)
        .graphicsLayer { alpha = if (dimmed) 0.5f else 1f },
        horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
        if (index >= 0) {
            Text("${index + 1}", Modifier.width(28.dp), style = MaterialTheme.typography.bodyMedium, color = Palette.muted,
                maxLines = 1)
        } else {
            Cover(item.artwork, fallbackIcon(item), Modifier.size(52.dp), radius = if (round) 26.dp else 4.dp,
                tint = coverTint(item.kind))
        }
        Column(Modifier.weight(1f)) {
            Text(item.title, style = MaterialTheme.typography.bodyLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Row(verticalAlignment = Alignment.CenterVertically) {
                if (item.explicit) {
                    Box(Modifier.padding(end = 6.dp).clip(RoundedCornerShape(2.dp)).background(Palette.muted)
                        .padding(horizontal = 4.dp)) {
                        Text("E", style = MaterialTheme.typography.labelSmall, color = Palette.body)
                    }
                }
                Text(subtitle(item), style = MaterialTheme.typography.bodyMedium, color = Palette.muted,
                    maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
        }

        if (item.liked) {
            Icon(Icons.Filled.Favorite, contentDescription = "Liked", tint = Palette.accent, modifier = Modifier.size(18.dp))
        }

        if (actions != null) {
            IconButton(onClick = { actions(item) }) {
                Icon(Icons.Filled.MoreVert, contentDescription = "More actions for ${item.title}", tint = Palette.muted)
            }
        }
    }
}
