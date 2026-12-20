package app.nativespotify

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.collectIsDraggedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.OpenInFull
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.TransformOrigin
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.PI
import kotlin.math.sin

internal fun activeLyricIndex(lines: List<LyricLine>, positionMs: Int): Int {
    if (lines.isEmpty()) {
        return -1
    }

    var active = -1

    for (i in lines.indices) {
        if (lines[i].timeMs <= positionMs + 150) {
            active = i
        } else {
            break
        }
    }

    return active
}

internal fun lyricWordProgress(word: LyricWord, positionMs: Int): Float {
    if (positionMs <= word.startMs) {
        return 0f
    }

    val end = if (word.endMs > word.startMs) word.endMs else word.startMs + 200

    if (positionMs >= end) {
        return 1f
    }

    return (positionMs - word.startMs).toFloat() / (end - word.startMs).toFloat()
}

private fun findInterludeGap(
    lines: List<LyricLine>,
    activeIndex: Int,
    positionMs: Int,
    durationMs: Int,
): Pair<Int, Int>? {
    if (lines.isEmpty()) {
        return null
    }

    if (activeIndex < 0) {
        val first = lines[0].timeMs
        return if (first >= 3200 && positionMs < first) 0 to first else null
    }

    if (activeIndex + 1 >= lines.size) {
        return null
    }

    val current = lines[activeIndex]
    val nextStart = lines[activeIndex + 1].timeMs
    val end = when {
        current.endMs > current.timeMs -> current.endMs
        nextStart > current.timeMs -> nextStart
        else -> durationMs
    }

    if (nextStart > end && nextStart - end >= 3200 && positionMs >= end + 250 && positionMs < nextStart) {
        return (end + 250) to nextStart
    }

    return null
}

@Composable
private fun liveLyricPosition(playback: PlaybackInfo): Int {
    var position by remember(playback) { mutableIntStateOf(playback.position()) }

    LaunchedEffect(playback) {
        position = playback.position()

        if (!playback.playing || playback.changingTrack || playback.seeking) {
            return@LaunchedEffect
        }

        while (true) {
            kotlinx.coroutines.delay(90)
            position = playback.position()
        }
    }

    return position
}

@Composable
private fun InterludeDots(
    positionMs: Int,
    gapStart: Int,
    gapEnd: Int,
    modifier: Modifier = Modifier,
) {
    val span = (gapEnd - gapStart).coerceAtLeast(1)
    val overall = ((positionMs - gapStart).toFloat() / span.toFloat()).coerceIn(0f, 1f)

    Canvas(modifier.height(22.dp).width(56.dp)) {
        val baseRadius = 4.5.dp.toPx()
        val spacing = 16.dp.toPx()
        val cy = size.height * 0.55f

        for (d in 0 until 3) {
            val seg = (overall * 3f - d.toFloat()).coerceIn(0f, 1f)
            val pulse = sin(seg * PI).toFloat()
            val eased = 1f - (1f - seg) * (1f - seg) * (1f - seg)
            val radius = baseRadius * (1f + 0.24f * pulse)
            val bounceY = -4.5.dp.toPx() * pulse
            val color = lerp(
                Palette.text.copy(alpha = 0.28f),
                lerp(Palette.accentHover, Palette.text, 0.55f),
                eased,
            )

            drawCircle(
                color = color,
                radius = radius,
                center = Offset(baseRadius + d * spacing, cy + bounceY),
            )
        }
    }
}

@Composable
internal fun LyricsPreviewCard(
    lyrics: LyricsInfo,
    positionMs: Int,
    backdrop: Color,
    onExpand: () -> Unit,
) {
    val cardColor = lerp(backdrop, Palette.artTint, 0.45f)
    val active = remember(lyrics.lines, positionMs) { activeLyricIndex(lyrics.lines, positionMs) }

    Column(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(16.dp))
            .background(cardColor)
            .clickable(role = Role.Button, onClickLabel = "Open fullscreen lyrics", onClick = onExpand)
            .padding(18.dp),
    ) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text(
                "Lyrics",
                Modifier.weight(1f),
                fontSize = 16.sp,
                fontWeight = FontWeight.Bold,
                color = Palette.text,
            )
            Box(
                Modifier
                    .size(34.dp)
                    .clip(CircleShape)
                    .background(Palette.body.copy(alpha = 0.35f)),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    Icons.Filled.OpenInFull,
                    contentDescription = "Expand lyrics",
                    tint = Palette.text,
                    modifier = Modifier.size(16.dp),
                )
            }
        }

        Spacer(Modifier.height(14.dp))

        when (lyrics.state) {
            BuildConfig.LYRICS_SYNCED -> {
                val start = (active.coerceAtLeast(0) - 1).coerceAtLeast(0)
                val end = (start + 4).coerceAtMost(lyrics.lines.size)
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    for (i in start until end) {
                        val line = lyrics.lines[i]
                        val isCurrent = i == active

                        Text(
                            line.text.ifBlank { "♪" },
                            fontSize = 20.sp,
                            lineHeight = 27.sp,
                            fontWeight = FontWeight.Bold,
                            color = when {
                                isCurrent -> Palette.text
                                i < active -> Palette.text.copy(alpha = 0.42f)
                                else -> Palette.text.copy(alpha = 0.66f)
                            },
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
            }
            BuildConfig.LYRICS_PLAIN -> {
                Text(
                    lyrics.text.lines().take(5).joinToString("\n"),
                    fontSize = 18.sp,
                    lineHeight = 26.sp,
                    fontWeight = FontWeight.SemiBold,
                    color = Palette.text.copy(alpha = 0.9f),
                    maxLines = 5,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            else -> {
                Text(
                    when (lyrics.state) {
                        BuildConfig.LYRICS_INSTRUMENTAL -> "Instrumental"
                        BuildConfig.LYRICS_ERROR -> "Could not load lyrics."
                        BuildConfig.LYRICS_MISSING -> "Lyrics unavailable for this song."
                        else -> "Finding lyrics…"
                    },
                    fontSize = 16.sp,
                    fontWeight = FontWeight.Medium,
                    color = Palette.text.copy(alpha = 0.72f),
                )
            }
        }

        Spacer(Modifier.height(14.dp))
        Box(
            Modifier
                .clip(CircleShape)
                .background(Palette.body.copy(alpha = 0.35f))
                .padding(horizontal = 14.dp, vertical = 6.dp),
        ) {
            Text("MORE", fontSize = 11.sp, fontWeight = FontWeight.Bold, letterSpacing = 0.8.sp, color = Palette.text)
        }
    }
}

@Composable
internal fun LyricsScreen(core: CoreState, back: (() -> Unit)? = null) {
    val lyrics = core.lyrics
    val playback = core.playback
    val position = liveLyricPosition(playback)
    val activeIndex = remember(lyrics.lines, position) { activeLyricIndex(lyrics.lines, position) }
    val interlude = remember(lyrics.lines, activeIndex, position, playback.durationMs) {
        if (lyrics.state == BuildConfig.LYRICS_SYNCED) {
            findInterludeGap(lyrics.lines, activeIndex, position, playback.durationMs)
        } else {
            null
        }
    }
    val list = rememberLazyListState()
    var follow by remember(lyrics.uri) { mutableStateOf(true) }
    var scrub by remember(playback.uri, playback.deviceId) { mutableStateOf<Float?>(null) }
    val backdrop = artworkColor(playback.artwork)
    val bgTop = lerp(backdrop, Palette.artTint, 0.35f)
    val bgMid = lerp(backdrop, Palette.accentTint, 0.55f)
    val bgBottom = lerp(backdrop, Palette.body, 0.78f)

    DisposableEffect(Unit) {
        Core.lyricsVisible(true)
        onDispose { Core.lyricsVisible(false) }
    }

    val userDragged by list.interactionSource.collectIsDraggedAsState()

    LaunchedEffect(userDragged) {
        if (userDragged && follow) {
            follow = false
        }
    }

    LaunchedEffect(activeIndex, follow) {
        if (follow && activeIndex >= 0 && activeIndex < lyrics.lines.size) {
            list.animateScrollToItem(activeIndex, scrollOffset = -260)
        }
    }

    Column(
        Modifier
            .fillMaxSize()
            .background(Brush.verticalGradient(listOf(bgTop, bgMid, bgBottom)))
            .statusBarsPadding()
            .navigationBarsPadding()
            .padding(horizontal = 20.dp),
    ) {
        Row(Modifier.fillMaxWidth().height(56.dp), verticalAlignment = Alignment.CenterVertically) {
            if (back != null) {
                IconControl(
                    BuildConfig.ICON_CHEVRON_RIGHT,
                    "Close lyrics",
                    22.dp,
                    Palette.text,
                    rotation = 90f,
                    onClick = back,
                )
            }
            Column(Modifier.weight(1f).padding(horizontal = 8.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                Text(
                    playback.title.ifBlank { "Lyrics" },
                    fontSize = 15.sp,
                    fontWeight = FontWeight.Bold,
                    color = Palette.text,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                if (playback.artist.isNotBlank()) {
                    Text(
                        playback.artist,
                        fontSize = 12.sp,
                        color = Palette.text.copy(alpha = 0.72f),
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }
            if (lyrics.state == BuildConfig.LYRICS_SYNCED) {
                TextButton(onClick = { follow = !follow }) {
                    Text(
                        if (follow) "Sync on" else "Sync off",
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                        color = if (follow) Palette.text else Palette.text.copy(alpha = 0.55f),
                    )
                }
            } else if (back != null) {
                Spacer(Modifier.size(48.dp))
            }
        }

        Box(Modifier.weight(1f).fillMaxWidth()) {
            when (lyrics.state) {
                BuildConfig.LYRICS_SYNCED -> LazyColumn(
                    state = list,
                    verticalArrangement = Arrangement.spacedBy(14.dp),
                    contentPadding = PaddingValues(top = 24.dp, bottom = 140.dp),
                ) {
                    if (interlude != null && activeIndex < 0) {
                        item(key = "intro_interlude") {
                            InterludeDots(
                                positionMs = position,
                                gapStart = interlude.first,
                                gapEnd = interlude.second,
                                modifier = Modifier.padding(start = 6.dp, bottom = 4.dp),
                            )
                        }
                    }

                    itemsIndexed(lyrics.lines) { index, line ->
                        val active = index == activeIndex
                        val targetAlpha = when {
                            active -> 1f
                            activeIndex >= 0 && index < activeIndex -> 0.36f
                            else -> {
                                val dist = (index - activeIndex.coerceAtLeast(-1)).coerceAtLeast(1)
                                when (dist) {
                                    1 -> 0.72f
                                    2 -> 0.58f
                                    3 -> 0.46f
                                    else -> 0.38f
                                }
                            }
                        }
                        val lineAlpha by animateFloatAsState(
                            targetValue = targetAlpha,
                            animationSpec = tween(durationMillis = 260, easing = FastOutSlowInEasing),
                            label = "lyricAlpha",
                        )
                        val lineScale by animateFloatAsState(
                            targetValue = if (active) 1.02f else 0.97f,
                            animationSpec = tween(durationMillis = 280, easing = FastOutSlowInEasing),
                            label = "lyricScale",
                        )
                        val lineSize = if (line.background) 20.sp else 26.sp
                        val lineHeight = if (line.background) 28.sp else 35.sp

                        Column(
                            Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(10.dp))
                                .clickable {
                                    follow = true
                                    Core.seekLyric(playback.uri, line.timeMs)
                                }
                                .padding(vertical = 6.dp, horizontal = 4.dp)
                                .graphicsLayer {
                                    scaleX = lineScale
                                    scaleY = lineScale
                                    transformOrigin = TransformOrigin(if (line.opposite) 1f else 0f, 0.5f)
                                },
                        ) {
                            Text(
                                text = line.text.ifBlank { "♪" },
                                modifier = Modifier.fillMaxWidth(),
                                fontSize = lineSize,
                                lineHeight = lineHeight,
                                fontWeight = FontWeight.Bold,
                                textAlign = if (line.opposite) TextAlign.End else TextAlign.Start,
                                color = Palette.text.copy(alpha = lineAlpha),
                            )

                            if (interlude != null && active) {
                                Spacer(Modifier.height(10.dp))
                                InterludeDots(
                                    positionMs = position,
                                    gapStart = interlude.first,
                                    gapEnd = interlude.second,
                                    modifier = Modifier.padding(start = 2.dp),
                                )
                            }
                        }
                    }
                }
                BuildConfig.LYRICS_PLAIN -> LazyColumn(contentPadding = PaddingValues(top = 16.dp, bottom = 48.dp)) {
                    item {
                        Text(
                            lyrics.text,
                            fontSize = 21.sp,
                            lineHeight = 32.sp,
                            fontWeight = FontWeight.SemiBold,
                            color = Palette.text,
                        )
                    }
                }
                else -> Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                    Text(
                        when {
                            playback.uri.isEmpty() -> "Play a song first."
                            lyrics.state == BuildConfig.LYRICS_INSTRUMENTAL -> "Instrumental"
                            lyrics.state == BuildConfig.LYRICS_ERROR -> "Could not load lyrics."
                            lyrics.state == BuildConfig.LYRICS_MISSING -> "Lyrics unavailable."
                            else -> "Finding lyrics…"
                        },
                        style = MaterialTheme.typography.titleMedium,
                        color = Palette.text.copy(alpha = 0.75f),
                    )
                }
            }

            androidx.compose.animation.AnimatedVisibility(
                visible = lyrics.state == BuildConfig.LYRICS_SYNCED && !follow,
                enter = fadeIn(tween(180)),
                exit = fadeOut(tween(180)),
                modifier = Modifier.align(Alignment.BottomEnd).padding(bottom = 12.dp),
            ) {
                Box(
                    Modifier
                        .clip(CircleShape)
                        .background(Palette.sheet.copy(alpha = 0.92f))
                        .clickable { follow = true }
                        .padding(horizontal = 14.dp, vertical = 8.dp),
                ) {
                    Text(
                        "Follow playback",
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                        color = Palette.text,
                    )
                }
            }
        }

        if (playback.uri.isNotEmpty()) {
            val duration = playback.durationMs.coerceAtLeast(1)
            Column(Modifier.fillMaxWidth().padding(top = 8.dp, bottom = 12.dp)) {
                ThinSlider(position.toFloat() / duration, playback.canSeek, "Song position", { scrub = it }) {
                    val requested = (it * duration).toInt().coerceIn(0, duration - 1)
                    Core.seekLyric(playback.uri, requested)
                }
                Row(Modifier.fillMaxWidth()) {
                    Text(
                        clockText(scrub?.let { (it * duration).toInt() } ?: position),
                        fontSize = 11.sp,
                        color = Palette.text.copy(alpha = 0.72f),
                    )
                    Spacer(Modifier.weight(1f))
                    Text(clockText(playback.durationMs), fontSize = 11.sp, color = Palette.text.copy(alpha = 0.72f))
                }
                Spacer(Modifier.height(6.dp))
                Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                    Box(
                        Modifier
                            .size(56.dp)
                            .clip(CircleShape)
                            .background(Palette.text)
                            .clickable(role = Role.Button) { Core.action(BuildConfig.ACTION_TOGGLE_PLAYBACK) }
                            .semantics { contentDescription = if (playback.playing) "Pause" else "Play" },
                        contentAlignment = Alignment.Center,
                    ) {
                        DesktopIcon(
                            if (playback.playing) BuildConfig.ICON_PAUSE else BuildConfig.ICON_PLAY,
                            24.dp,
                            Palette.body,
                        )
                    }
                }
            }
        }
    }
}
