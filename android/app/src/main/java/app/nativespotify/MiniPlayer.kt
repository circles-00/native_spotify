package app.nativespotify

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.FavoriteBorder
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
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
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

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

    DisposableEffect(Unit) {
        Core.queueVisible(true)
        onDispose { Core.queueVisible(false) }
    }

    LaunchedEffect(uri) {
        if (uri.isNotEmpty()) {
            Core.action(BuildConfig.ACTION_QUEUE)
        }
    }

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

        Box(Modifier.fillMaxWidth().padding(horizontal = 8.dp).height(2.dp).clip(CircleShape)
            .background(Palette.track).clearAndSetSemantics { }) {
            Box(Modifier.fillMaxWidth(played).fillMaxHeight().background(Palette.progress))
        }
    }
}

@Composable
internal fun MiniPlayerBar(
    core: CoreState,
    openPlayer: () -> Unit,
    openDevices: () -> Unit,
) {
    val confirmation = rememberActionConfirmation()
    val playback = core.playback

    if (playback.uri.isNotEmpty()) {
        val position = livePosition(playback, step = 1_000)
        val device = currentDevice(core)
        val remote = playback.hasDevice && device?.here != true && playback.deviceId != core.devices.engineId
        MiniPlayer(
            uri = playback.uri,
            title = playback.title,
            subtitle = if (remote) deviceName(core, device) else miniSubtitle(core),
            image = playback.artwork,
            nextTrack = core.queue.items.firstOrNull(),
            playing = playback.playing,
            preparing = core.playbackPreparing,
            liked = playback.liked,
            canLike = playback.item() != null,
            progress = if (playback.durationMs > 0) position.toFloat() / playback.durationMs else 0f,
            changingTrack = playback.changingTrack,
            deviceIcon = deviceIcon(device),
            remote = remote,
            open = openPlayer,
            toggleLike = { playback.item()?.let(confirmation::toggleTrackLike) },
            devices = openDevices,
            toggle = { Core.action(BuildConfig.ACTION_TOGGLE_PLAYBACK) },
            onNext = { Core.action(BuildConfig.ACTION_NEXT) },
            onPrevious = { Core.action(BuildConfig.ACTION_PREVIOUS) },
            onRestart = {
                Core.seek(0)
                if (!playback.playing) {
                    Core.action(BuildConfig.ACTION_TOGGLE_PLAYBACK)
                }
            },
        )
        Spacer(Modifier.height(4.dp))
    }
}
