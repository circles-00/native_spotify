package app.nativespotify

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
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
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.outlined.QueueMusic
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.FavoriteBorder
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.Mic
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.outlined.AddCircleOutline
import androidx.compose.material.icons.outlined.DeleteOutline
import androidx.compose.material.icons.outlined.FavoriteBorder
import androidx.compose.material.icons.outlined.PlayCircle
import androidx.compose.material.icons.outlined.Radio
import androidx.compose.material.icons.outlined.Share
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlinx.coroutines.launch

@Composable
internal fun IdentifyView(
    state: ShazamUiState,
    onToggle: () -> Unit,
    onOpenMatch: (ShazamMatch) -> Unit,
    onLikeMatch: (ShazamMatch) -> Unit,
    onMoreMatch: (ShazamMatch) -> Unit,
) {
    val active = state.phase == ShazamPhase.Listening || state.phase == ShazamPhase.Matching
    val smoothAmp by animateFloatAsState(
        targetValue = if (active) state.amplitude else 0f,
        animationSpec = spring(dampingRatio = Spring.DampingRatioMediumBouncy, stiffness = Spring.StiffnessMediumLow),
        label = "amp",
    )

    Column(
        Modifier.fillMaxSize().padding(bottom = 24.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
    ) {
        Box(Modifier.size(250.dp), contentAlignment = Alignment.Center) {
            if (active) {
                ListeningRipples(smoothAmp)
            } else {
                Canvas(Modifier.fillMaxSize()) {
                    drawCircle(
                        brush = Brush.radialGradient(
                            colors = listOf(Palette.brand.copy(alpha = 0.22f), Color.Transparent),
                        ),
                        radius = size.minDimension * 0.48f,
                    )
                }
            }

            val buttonScale = 1f + smoothAmp * 0.14f
            Box(
                Modifier
                    .size(144.dp)
                    .graphicsLayer {
                        scaleX = buttonScale
                        scaleY = buttonScale
                    }
                    .shadow(24.dp, CircleShape, ambientColor = Palette.brand, spotColor = Palette.accent)
                    .clip(CircleShape)
                    .background(
                        Brush.linearGradient(
                            listOf(Palette.brand, Palette.accent),
                        ),
                    )
                    .pressable(label = if (active) "Stop listening" else "Identify song", onClick = onToggle),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    if (active) Icons.Filled.GraphicEq else Icons.Filled.Mic,
                    contentDescription = null,
                    tint = Palette.text,
                    modifier = Modifier.size(56.dp),
                )
            }
        }

        Spacer(Modifier.height(16.dp))
        Text(
            when (state.phase) {
                ShazamPhase.Idle -> "Tap to identify a song"
                ShazamPhase.Listening -> state.message.ifBlank { "Listening for music…" }
                ShazamPhase.Matching -> "Matching audio fingerprint…"
                ShazamPhase.Matched -> "Match found!"
                ShazamPhase.NoMatch -> state.message.ifBlank { "No match found" }
                ShazamPhase.Error -> state.message.ifBlank { "Something went wrong" }
            },
            style = MaterialTheme.typography.titleMedium,
            color = if (state.phase == ShazamPhase.Error) Palette.error else Palette.text,
            textAlign = TextAlign.Center,
        )
        Spacer(Modifier.height(4.dp))
        Text(
            if (active) "Tap again to cancel" else "Hold your phone near the music",
            style = MaterialTheme.typography.bodySmall,
            color = Palette.muted,
            textAlign = TextAlign.Center,
        )

        AnimatedVisibility(
            visible = state.match != null,
            enter = fadeIn(tween(260)) + scaleIn(tween(260), initialScale = 0.94f),
            exit = fadeOut(tween(150)),
        ) {
            state.match?.let { match ->
                Column(
                    Modifier
                        .fillMaxWidth()
                        .padding(top = 24.dp)
                        .clip(RoundedCornerShape(16.dp))
                        .background(Palette.tile)
                        .padding(16.dp),
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                        Cover(match.artwork, Icons.Filled.MusicNote, Modifier.size(72.dp), radius = 8.dp)
                        Column(Modifier.weight(1f)) {
                            Text(match.title, style = MaterialTheme.typography.titleMedium, color = Palette.text, maxLines = 2, overflow = TextOverflow.Ellipsis)
                            Text(match.artist, style = MaterialTheme.typography.bodyMedium, color = Palette.accent, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            if (match.album.isNotBlank()) {
                                Text(match.album, style = MaterialTheme.typography.bodySmall, color = Palette.muted, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            }
                        }
                    }
                    Spacer(Modifier.height(14.dp))
                    Row(
                        Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        PillButton(
                            label = "Play now",
                            filled = true,
                            modifier = Modifier.weight(1f),
                            onClick = { onOpenMatch(match) },
                        )
                        IconButton(
                            onClick = { onLikeMatch(match) },
                            modifier = Modifier
                                .size(44.dp)
                                .clip(CircleShape)
                                .background(Palette.control),
                        ) {
                            Icon(Icons.Filled.FavoriteBorder, contentDescription = "Save to Liked Songs", tint = Palette.text)
                        }
                        IconButton(
                            onClick = { onMoreMatch(match) },
                            modifier = Modifier
                                .size(44.dp)
                                .clip(CircleShape)
                                .background(Palette.control),
                        ) {
                            Icon(Icons.Filled.MoreVert, contentDescription = "More options", tint = Palette.text)
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun ListeningRipples(amplitude: Float) {
    val transition = rememberInfiniteTransition(label = "shazamRipple")
    val phase1 by transition.animateFloat(
        0f, 1f, infiniteRepeatable(tween(1800, easing = LinearEasing), RepeatMode.Restart), label = "r1",
    )
    val phase2 by transition.animateFloat(
        0f, 1f, infiniteRepeatable(tween(1800, delayMillis = 600, easing = LinearEasing), RepeatMode.Restart), label = "r2",
    )
    val phase3 by transition.animateFloat(
        0f, 1f, infiniteRepeatable(tween(1800, delayMillis = 1200, easing = LinearEasing), RepeatMode.Restart), label = "r3",
    )

    Canvas(Modifier.fillMaxSize()) {
        val base = size.minDimension * 0.28f
        val maxR = size.minDimension * 0.49f
        val boost = amplitude * 24f

        listOf(phase1, phase2, phase3).forEach { p ->
            val radius = base + (maxR - base) * p + boost
            val alpha = (1f - p) * (0.45f + amplitude * 0.35f)
            drawCircle(
                color = Palette.accent.copy(alpha = alpha.coerceIn(0f, 0.8f)),
                radius = radius.coerceAtMost(size.minDimension * 0.5f),
                style = Stroke(width = 3.dp.toPx()),
            )
        }
    }
}

@Composable
internal fun ShazamLibraryView(
    history: List<ShazamMatch>,
    onOpen: (ShazamMatch) -> Unit,
    onMore: (ShazamMatch) -> Unit,
    onRemove: (ShazamMatch) -> Unit,
) {
    val groups = remember(history) { groupShazamByDate(history) }
    val timeFormat = remember { SimpleDateFormat("HH:mm", Locale.getDefault()) }

    if (groups.isEmpty()) {
        Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
            Column(horizontalAlignment = Alignment.CenterHorizontally) {
                Icon(Icons.Filled.GraphicEq, contentDescription = null, tint = Palette.muted, modifier = Modifier.size(44.dp))
                Spacer(Modifier.height(10.dp))
                Text("No identified songs yet", style = MaterialTheme.typography.titleMedium, color = Palette.text)
                Spacer(Modifier.height(4.dp))
                Text("Songs you identify will appear here, grouped by date.", style = MaterialTheme.typography.bodySmall, color = Palette.muted)
            }
        }
        return
    }

    LazyColumn(contentPadding = PaddingValues(bottom = 24.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        groups.forEach { (dateLabel, items) ->
            item(key = "header:$dateLabel") {
                Row(
                    Modifier.fillMaxWidth().padding(top = 12.dp, bottom = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(
                        dateLabel,
                        Modifier.weight(1f).semantics { heading() },
                        style = MaterialTheme.typography.titleMedium,
                        color = Palette.accent,
                    )
                    Text("${items.size}", style = MaterialTheme.typography.labelMedium, color = Palette.muted)
                }
            }

            items(items, key = { it.id }) { match ->
                Row(
                    Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(10.dp))
                        .background(Palette.tile)
                        .pressable(onClick = { onOpen(match) })
                        .padding(horizontal = 10.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Cover(match.artwork, Icons.Filled.MusicNote, Modifier.size(48.dp), radius = 6.dp)
                    Column(Modifier.weight(1f)) {
                        Text(match.title, style = MaterialTheme.typography.bodyLarge, color = Palette.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(
                            listOf(match.artist, timeFormat.format(Date(match.timestampMs)))
                                .filter(String::isNotBlank)
                                .joinToString(" · "),
                            style = MaterialTheme.typography.bodySmall,
                            color = Palette.muted,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                    IconButton(onClick = { onMore(match) }) {
                        Icon(Icons.Filled.MoreVert, contentDescription = "More options", tint = Palette.muted)
                    }
                    IconButton(onClick = { onRemove(match) }) {
                        Icon(Icons.Filled.Close, contentDescription = "Remove", tint = Palette.muted, modifier = Modifier.size(18.dp))
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun ShazamMatchActionsSheet(
    match: ShazamMatch,
    inHistory: Boolean,
    dismiss: () -> Unit,
    onPlay: () -> Unit,
    onQueue: () -> Unit,
    onLike: () -> Unit,
    onAddToPlaylist: () -> Unit,
    onStartRadio: () -> Unit,
    onShare: () -> Unit,
    onRemove: (() -> Unit)?,
) {
    val state = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val scope = rememberCoroutineScope()

    fun run(action: () -> Unit) {
        scope.launch { state.hide() }.invokeOnCompletion {
            dismiss()
            action()
        }
    }

    ModalBottomSheet(
        onDismissRequest = dismiss,
        sheetState = state,
        containerColor = Palette.sheet,
        contentColor = Palette.text,
        shape = RoundedCornerShape(topStart = 20.dp, topEnd = 20.dp),
        dragHandle = { SpotifySheetHandle() },
    ) {
        Column(Modifier.navigationBarsPadding().padding(bottom = 14.dp)) {
            Row(
                Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 20.dp, vertical = 10.dp),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Cover(match.artwork, Icons.Filled.MusicNote, Modifier.size(52.dp), radius = 6.dp)
                Column(Modifier.weight(1f)) {
                    Text(
                        match.title,
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.SemiBold,
                        color = Palette.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    Spacer(Modifier.height(2.dp))
                    Text(
                        listOf(match.artist, match.album).filter(String::isNotBlank).joinToString(" • "),
                        style = MaterialTheme.typography.bodySmall,
                        color = Palette.muted,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }

            HorizontalDivider(color = Palette.border.copy(alpha = 0.5f), modifier = Modifier.padding(bottom = 4.dp))

            SpotifySheetRow(Icons.Outlined.PlayCircle, "Play now", iconTint = Palette.accent) { run(onPlay) }
            SpotifySheetRow(Icons.Outlined.FavoriteBorder, "Save to Liked Songs") { run(onLike) }
            SpotifySheetRow(Icons.Outlined.AddCircleOutline, "Add to playlist") { run(onAddToPlaylist) }
            SpotifySheetRow(Icons.AutoMirrored.Outlined.QueueMusic, "Add to queue") { run(onQueue) }
            SpotifySheetRow(Icons.Outlined.Radio, "Go to song radio") { run(onStartRadio) }

            HorizontalDivider(color = Palette.border.copy(alpha = 0.35f), modifier = Modifier.padding(vertical = 4.dp))

            SpotifySheetRow(Icons.Outlined.Share, "Share") { run(onShare) }
            if (inHistory && onRemove != null) {
                SpotifySheetRow(
                    icon = Icons.Outlined.DeleteOutline,
                    label = "Remove from history",
                    iconTint = Palette.error,
                    textColor = Palette.error,
                ) { run(onRemove) }
            }
        }
    }
}
