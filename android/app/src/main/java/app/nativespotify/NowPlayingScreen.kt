package app.nativespotify

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.spring
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.basicMarquee
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.input.nestedscroll.NestedScrollConnection
import androidx.compose.ui.input.nestedscroll.NestedScrollSource
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Velocity
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.abs
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

@OptIn(ExperimentalFoundationApi::class)
@Composable
internal fun NowPlayingScreen(core: CoreState, back: () -> Unit, openArtist: (Item) -> Unit, openScreen: (String) -> Unit,
                              more: (Item) -> Unit, devices: () -> Unit) {
    val playback = core.playback
    val jam = core.jam.takeIf { it.active && core.canJam }
    val steer = core.jam.canSteer
    var jamOpen by remember { mutableStateOf(false) }
    val position = livePosition(playback, step = 150)
    var scrub by remember(playback.uri, playback.deviceId, playback.changingTrack) { mutableStateOf<Float?>(null) }
    var releasedSeek by remember(playback.uri, playback.deviceId, playback.changingTrack) { mutableStateOf<Int?>(null) }
    LaunchedEffect(releasedSeek, playback.revision, playback.seeking) {
        val requested = releasedSeek ?: return@LaunchedEffect
        if (playback.positionMs == requested || (!playback.seeking && abs(playback.positionMs - requested) <= 500)) {
            releasedSeek = null
        }
    }
    LaunchedEffect(releasedSeek) {
        if (releasedSeek == null) return@LaunchedEffect
        delay(1500)
        releasedSeek = null
    }
    val track = playback.item()
    val confirmation = rememberActionConfirmation()
    val hasTrack = playback.uri.isNotEmpty()
    val backdrop = artworkColor(playback.artwork)
    val device = currentDevice(core)
    val remote = playback.hasDevice && device?.here != true && playback.deviceId != core.devices.engineId

    DisposableEffect(Unit) {
        Core.lyricsVisible(true)
        onDispose { Core.lyricsVisible(false) }
    }

    val scrollState = rememberScrollState()
    val scope = rememberCoroutineScope()
    val density = LocalDensity.current
    val dismissThreshold = with(density) { 140.dp.toPx() }
    val dragY = remember { Animatable(0f) }
    val currentBack by rememberUpdatedState(back)

    val dismissConnection = remember(scrollState, dismissThreshold) {
        object : NestedScrollConnection {
            override fun onPreScroll(available: Offset, source: NestedScrollSource): Offset {
                if (source == NestedScrollSource.UserInput && dragY.value > 0f && available.y < 0f) {
                    val consumedY = available.y.coerceAtLeast(-dragY.value)
                    scope.launch { dragY.snapTo((dragY.value + consumedY).coerceAtLeast(0f)) }
                    return Offset(0f, consumedY)
                }
                return Offset.Zero
            }

            override fun onPostScroll(consumed: Offset, available: Offset, source: NestedScrollSource): Offset {
                if (source == NestedScrollSource.UserInput && scrollState.value == 0 && available.y > 0f) {
                    scope.launch { dragY.snapTo((dragY.value + available.y).coerceAtLeast(0f)) }
                    return Offset(0f, available.y)
                }
                return Offset.Zero
            }

            override suspend fun onPreFling(available: Velocity): Velocity {
                if (dragY.value > 0f) {
                    if (dragY.value >= dismissThreshold || available.y >= 1_200f) {
                        currentBack()
                    } else {
                        dragY.animateTo(0f, spring(dampingRatio = Spring.DampingRatioNoBouncy, stiffness = Spring.StiffnessMedium))
                    }
                    return available
                }
                return Velocity.Zero
            }
        }
    }

    val pullCorner = (dragY.value / dismissThreshold).coerceIn(0f, 1f) * 24f

    BoxWithConstraints(
        Modifier
            .fillMaxSize()
            .graphicsLayer {
                translationY = dragY.value
                shape = RoundedCornerShape(topStart = pullCorner.dp, topEnd = pullCorner.dp)
                clip = dragY.value > 0.5f
            }
            .nestedScroll(dismissConnection)
            .background(Brush.verticalGradient(listOf(backdrop, lerp(backdrop, Palette.body, 0.72f), Palette.body))),
    ) {
        val viewportHeight = maxHeight
        Column(
            Modifier
                .fillMaxSize()
                .verticalScroll(scrollState)
                .statusBarsPadding()
                .navigationBarsPadding()
                .padding(horizontal = 24.dp),
        ) {
            Column(Modifier.fillMaxWidth().height(viewportHeight - 48.dp)) {
                Row(Modifier.fillMaxWidth().height(56.dp), verticalAlignment = Alignment.CenterVertically) {
                    IconControl(BuildConfig.ICON_CHEVRON_RIGHT, "Close Now Playing", 22.dp, Palette.text, rotation = 90f, onClick = back)
                    val source = playingFrom(core)
                    if (jam != null) {
                        // In a Jam, the header names it and opens the invite and participants.
                        Row(
                            Modifier.weight(1f).clip(RoundedCornerShape(20.dp)).clickable(role = Role.Button,
                                onClickLabel = "Manage Jam") { jamOpen = true }.padding(vertical = 4.dp),
                            horizontalArrangement = Arrangement.Center,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            JamFacePile(jam.members, Palette.body, size = 22.dp)
                            Text(jam.title, Modifier.padding(start = 8.dp), fontSize = 13.sp, fontWeight = FontWeight.Bold,
                                color = Palette.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                    } else Column(Modifier.weight(1f), horizontalAlignment = Alignment.CenterHorizontally) {
                        Text(if (source.isNotEmpty()) "PLAYING FROM" else "NOW PLAYING", fontSize = 11.sp, letterSpacing = 1.sp,
                            color = Palette.text.copy(alpha = 0.8f))
                        if (source.isNotEmpty()) {
                            Text(source, fontSize = 13.sp, fontWeight = FontWeight.Bold, color = Palette.text,
                                maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                    }
                    IconControl(BuildConfig.ICON_MORE, "More actions", 22.dp, Palette.text, enabled = track != null) {
                        track?.let(more)
                    }
                }

                Spacer(Modifier.weight(1f))
                Box(Modifier.fillMaxWidth().aspectRatio(1f).shadow(24.dp, RoundedCornerShape(8.dp))) {
                    Cover(playback.artwork, Icons.Filled.MusicNote, Modifier.fillMaxSize(), radius = 8.dp)
                }
                Spacer(Modifier.weight(1f))

                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(playback.title.ifBlank { "Nothing playing" }, Modifier.basicMarquee(), fontSize = 22.sp,
                            fontWeight = FontWeight.Bold, color = Palette.text, maxLines = 1)
                        Text(playback.artist.ifBlank { miniSubtitle(core) }, fontSize = 16.sp, color = Palette.muted,
                            maxLines = 1, overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.clickable(enabled = playback.artistId.isNotEmpty()) {
                                openArtist(itemStub(BuildConfig.ITEM_ARTIST, playback.artistId, playback.artist, ""))
                            })
                    }

                    if (track != null) {
                        LikeHeart(playback.liked, playback.likeUnknown, 24.dp, idleTint = Palette.text) {
                            confirmation.toggleTrackLike(track)
                        }
                    }
                }

                Spacer(Modifier.height(12.dp))
                val duration = playback.durationMs.coerceAtLeast(1)
                val shown = releasedSeek ?: position
                key(playback.uri, playback.deviceId, playback.changingTrack) {
                    ThinSlider(shown.toFloat() / duration, steer && playback.canSeek, "Song position", { scrub = it }) {
                        val requested = (it * duration).toInt().coerceIn(0, duration - 1)
                        releasedSeek = requested
                        Core.seekLyric(playback.uri, requested)
                    }
                }
                Row(Modifier.fillMaxWidth()) {
                    Text(clockText(scrub?.let { (it * duration).toInt() } ?: shown), fontSize = 12.sp, color = Palette.muted)
                    Spacer(Modifier.weight(1f))
                    Text(clockText(playback.durationMs), fontSize = 12.sp, color = Palette.muted)
                }

                Spacer(Modifier.height(8.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                    IconControl(BuildConfig.ICON_SHUFFLE, if (playback.shuffle) "Shuffle on" else "Shuffle off", 22.dp,
                        if (playback.shuffle) Palette.accent else Palette.text, enabled = steer && hasTrack, dot = playback.shuffle) {
                        Core.action(BuildConfig.ACTION_SHUFFLE)
                    }
                    IconControl(BuildConfig.ICON_PREVIOUS, "Previous", 30.dp, Palette.text, enabled = steer && hasTrack && playback.canPrevious) {
                        Core.action(BuildConfig.ACTION_PREVIOUS)
                    }
                    Box(Modifier.size(68.dp).clip(CircleShape).background(Palette.text)
                        .clickable(enabled = steer && !core.playbackPreparing, role = Role.Button) { Core.action(BuildConfig.ACTION_TOGGLE_PLAYBACK) }
                        .semantics { contentDescription = when {
                            core.playbackPreparing -> "Preparing playback"
                            playback.changingTrack -> "Switching track"
                            playback.playing -> "Pause"
                            else -> "Play"
                        } },
                        contentAlignment = Alignment.Center) {
                        if (core.playbackPreparing) {
                            CircularProgressIndicator(
                                modifier = Modifier.size(26.dp),
                                color = Palette.body,
                                strokeWidth = 2.8.dp,
                            )
                        } else {
                            DesktopIcon(if (playback.playing) BuildConfig.ICON_PAUSE else BuildConfig.ICON_PLAY, 28.dp, Palette.body)
                        }
                    }
                    IconControl(BuildConfig.ICON_NEXT, "Next", 30.dp, Palette.text, enabled = steer && hasTrack && playback.canNext) {
                        Core.action(BuildConfig.ACTION_NEXT)
                    }
                    val repeating = playback.repeat != BuildConfig.REPEAT_OFF
                    IconControl(BuildConfig.ICON_REPEAT, when (playback.repeat) {
                        BuildConfig.REPEAT_TRACK -> "Repeat song"
                        BuildConfig.REPEAT_CONTEXT -> "Repeat all"
                        else -> "Repeat off"
                    }, 22.dp, if (repeating) Palette.accent else Palette.text, enabled = steer && hasTrack, dot = repeating,
                        badge = if (playback.repeat == BuildConfig.REPEAT_TRACK) "1" else null) {
                        Core.action(BuildConfig.ACTION_REPEAT)
                    }
                }

                Spacer(Modifier.height(8.dp))
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Row(Modifier.weight(1f).clip(RoundedCornerShape(8.dp)).clickable(role = Role.Button, onClick = devices)
                        .padding(vertical = 12.dp, horizontal = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                        DesktopIcon(deviceIcon(device), 18.dp, if (remote) Palette.accent else Palette.text)
                        Spacer(Modifier.width(8.dp))
                        Text(when {
                            playback.hasDevice -> deviceName(core, device)
                            core.engineMessage.isNotEmpty() -> core.engineMessage
                            else -> "Devices"
                        }, fontSize = 12.sp, color = if (remote) Palette.accent else Palette.text.copy(alpha = 0.8f), maxLines = 1,
                            overflow = TextOverflow.Ellipsis)
                    }
                    IconControl(BuildConfig.ICON_LYRICS, "Lyrics", 20.dp, Palette.text, enabled = hasTrack) { openScreen("Lyrics") }
                    IconControl(BuildConfig.ICON_QUEUE, "Queue", 20.dp, Palette.text) { openScreen("Queue") }
                }
            }

            if (hasTrack) {
                Spacer(Modifier.height(12.dp))
                LyricsPreviewCard(
                    lyrics = core.lyrics,
                    positionMs = position,
                    backdrop = backdrop,
                    onExpand = { openScreen("Lyrics") },
                )
                Spacer(Modifier.height(24.dp))
            }
        }
    }

    if (jamOpen && jam != null) {
        JamSheet(core, dismiss = { jamOpen = false })
    }
}
