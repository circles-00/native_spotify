package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.OpenInFull
import androidx.compose.material3.Icon
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

internal fun activeLyricIndex(lines: List<LyricLine>, positionMs: Int): Int {
    if (lines.isEmpty()) return -1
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
                Icon(Icons.Filled.OpenInFull, contentDescription = "Expand lyrics", tint = Palette.text, modifier = Modifier.size(16.dp))
            }
        }

        Spacer(Modifier.height(14.dp))

        when (lyrics.state) {
            BuildConfig.LYRICS_SYNCED -> {
                val start = (active.coerceAtLeast(0) - 1).coerceAtLeast(0)
                val end = (start + 4).coerceAtMost(lyrics.lines.size)
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    for (i in start until end) {
                        val isCurrent = i == active
                        Text(
                            lyrics.lines[i].text.ifBlank { "♪" },
                            fontSize = 20.sp,
                            lineHeight = 27.sp,
                            fontWeight = FontWeight.Bold,
                            color = when {
                                isCurrent -> Palette.text
                                i < active -> Palette.text.copy(alpha = 0.45f)
                                else -> Palette.text.copy(alpha = 0.68f)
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
    val position = livePosition(playback, step = 120)
    val activeIndex = remember(lyrics.lines, position) { activeLyricIndex(lyrics.lines, position) }
    val list = rememberLazyListState()
    var follow by remember { mutableStateOf(true) }
    var scrub by remember(playback.uri, playback.deviceId) { mutableStateOf<Float?>(null) }
    val backdrop = artworkColor(playback.artwork)
    val bgTop = lerp(backdrop, Palette.artTint, 0.35f)
    val bgBottom = lerp(backdrop, Palette.body, 0.7f)

    DisposableEffect(Unit) {
        Core.lyricsVisible(true)
        onDispose { Core.lyricsVisible(false) }
    }

    LaunchedEffect(activeIndex, follow) {
        if (follow && activeIndex >= 0 && activeIndex < lyrics.lines.size) {
            list.animateScrollToItem(activeIndex, scrollOffset = -220)
        }
    }

    Column(
        Modifier
            .fillMaxSize()
            .background(Brush.verticalGradient(listOf(bgTop, bgBottom)))
            .statusBarsPadding()
            .navigationBarsPadding()
            .padding(horizontal = 20.dp),
    ) {
        Row(Modifier.fillMaxWidth().height(56.dp), verticalAlignment = Alignment.CenterVertically) {
            if (back != null) {
                IconControl(BuildConfig.ICON_CHEVRON_RIGHT, "Close lyrics", 22.dp, Palette.text, rotation = 90f, onClick = back)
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
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                    contentPadding = PaddingValues(top = 24.dp, bottom = 120.dp),
                ) {
                    itemsIndexed(lyrics.lines) { index, line ->
                        val active = index == activeIndex
                        Text(
                            line.text.ifBlank { "♪" },
                            Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(8.dp))
                                .clickable {
                                    follow = true
                                    Core.seekLyric(playback.uri, line.timeMs)
                                }
                                .padding(vertical = 6.dp, horizontal = 4.dp),
                            fontSize = 25.sp,
                            lineHeight = 34.sp,
                            fontWeight = FontWeight.Bold,
                            color = when {
                                active -> Palette.text
                                index < activeIndex -> Palette.text.copy(alpha = 0.42f)
                                else -> Palette.text.copy(alpha = 0.70f)
                            },
                        )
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
        }

        if (playback.uri.isNotEmpty()) {
            val duration = playback.durationMs.coerceAtLeast(1)
            Column(Modifier.fillMaxWidth().padding(top = 8.dp, bottom = 12.dp)) {
                ThinSlider(position.toFloat() / duration, playback.canSeek, "Song position", { scrub = it }) {
                    val requested = (it * duration).toInt().coerceIn(0, duration - 1)
                    Core.seekLyric(playback.uri, requested)
                }
                Row(Modifier.fillMaxWidth()) {
                    Text(clockText(scrub?.let { (it * duration).toInt() } ?: position), fontSize = 11.sp, color = Palette.text.copy(alpha = 0.72f))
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
                        DesktopIcon(if (playback.playing) BuildConfig.ICON_PAUSE else BuildConfig.ICON_PLAY, 24.dp, Palette.body)
                    }
                }
            }
        }
    }
}
