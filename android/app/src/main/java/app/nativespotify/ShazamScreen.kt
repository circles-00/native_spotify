package app.nativespotify

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.Animatable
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
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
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
import androidx.compose.material.icons.filled.History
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
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.abs
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONObject

private fun ShazamMatch.toSpotifyItem(): Item? {
    val id = spotifyUri.removePrefix("spotify:track:")
        .takeIf { spotifyUri.startsWith("spotify:track:") && it.length == 22 }
        ?: return null
    return itemFromJson(
        JSONObject()
            .put("kind", BuildConfig.ITEM_TRACK)
            .put("id", id)
            .put("title", title)
            .put("detail", artist)
            .put("albumTitle", album)
            .put("artwork", artwork)
            .put("playable", true)
            .toString(),
    )
}

@Composable
internal fun ShazamScreen(
    onPlayUri: (String) -> Unit,
    onSearchTrack: (String) -> Unit,
    onAddToPlaylist: (Item) -> Unit,
    onStartRadio: (Item) -> Unit,
    onShare: (String) -> Unit,
) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val history by ShazamStore.history.collectAsState()
    val uiState by ShazamController.state.collectAsState()
    var tab by rememberSaveable { mutableIntStateOf(0) }
    var menuMatch by remember { mutableStateOf<ShazamMatch?>(null) }
    var deletedToast by remember { mutableStateOf<ShazamMatch?>(null) }
    var infoToast by remember { mutableStateOf<String?>(null) }

    LaunchedEffect(Unit) {
        ShazamStore.ensureLoaded(context)
        ShazamController.clearBanner()
    }

    DisposableEffect(Unit) {
        ShazamController.identifyScreenVisible = true
        onDispose { ShazamController.identifyScreenVisible = false }
    }

    LaunchedEffect(deletedToast) {
        if (deletedToast != null) {
            delay(4_000)
            deletedToast = null
        }
    }

    LaunchedEffect(infoToast) {
        if (infoToast != null) {
            delay(2_600)
            infoToast = null
        }
    }

    fun startListening() {
        ShazamController.start(context)
    }

    fun stopListening() {
        ShazamController.stop(context)
    }

    val permissionsLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { results ->
        val micGranted = results[Manifest.permission.RECORD_AUDIO] == true ||
            ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
        if (micGranted) {
            startListening()
        } else {
            ShazamController.updateState(
                ShazamUiState(
                    ShazamPhase.Error,
                    message = "Microphone permission is required to identify songs.",
                ),
            )
        }
    }

    fun toggleListen() {
        val active = uiState.phase == ShazamPhase.Listening || uiState.phase == ShazamPhase.Matching
        if (active) {
            stopListening()
            return
        }

        val needed = buildList {
            if (ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
                add(Manifest.permission.RECORD_AUDIO)
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
                ContextCompat.checkSelfPermission(context, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
            ) {
                add(Manifest.permission.POST_NOTIFICATIONS)
            }
        }

        if (needed.isEmpty()) {
            startListening()
        } else {
            permissionsLauncher.launch(needed.toTypedArray())
        }
    }

    fun withResolved(match: ShazamMatch, action: (ShazamMatch, Item?) -> Unit) {
        val existing = match.toSpotifyItem()
        if (existing != null) {
            action(match, existing)
            return
        }

        scope.launch {
            val resolved = ShazamRecognizer.resolveSpotifyTrack(match)
            if (resolved.spotifyUri != match.spotifyUri && history.any { it.id == match.id }) {
                ShazamStore.add(context, resolved)
            }
            action(resolved, resolved.toSpotifyItem())
        }
    }

    fun openMatch(match: ShazamMatch) {
        withResolved(match) { resolved, item ->
            if (item != null) {
                Core.playHistory(item)
            } else {
                onSearchTrack(listOf(resolved.title, resolved.artist).filter(String::isNotBlank).joinToString(" "))
            }
        }
    }

    fun deleteMatch(match: ShazamMatch) {
        ShazamStore.remove(context, match.id)
        infoToast = null
        deletedToast = match
    }

    fun shareMatch(match: ShazamMatch) {
        withResolved(match) { resolved, item ->
            val text = if (item != null) {
                "https://open.spotify.com/track/${item.id}"
            } else {
                listOf(resolved.title, resolved.artist).filter(String::isNotBlank).joinToString(" – ")
            }
            onShare(text)
        }
    }

    menuMatch?.let { match ->
        val inHistory = history.any { it.id == match.id }
        ShazamMatchActionsSheet(
            match = match,
            inHistory = inHistory,
            dismiss = { menuMatch = null },
            onPlay = { openMatch(match) },
            onQueue = {
                withResolved(match) { _, item ->
                    if (item != null) {
                        Core.enqueue(item)
                        deletedToast = null
                        infoToast = "Added “${match.title}” to queue"
                    } else {
                        infoToast = "Could not find this track on Spotify"
                    }
                }
            },
            onLike = {
                withResolved(match) { _, item ->
                    if (item != null) {
                        Core.toggleLike(item)
                        deletedToast = null
                        infoToast = "Saved “${match.title}” to Liked Songs"
                    } else {
                        infoToast = "Could not find this track on Spotify"
                    }
                }
            },
            onAddToPlaylist = {
                withResolved(match) { _, item ->
                    if (item != null) {
                        onAddToPlaylist(item)
                    } else {
                        infoToast = "Could not find this track on Spotify"
                    }
                }
            },
            onStartRadio = {
                withResolved(match) { _, item ->
                    if (item != null) {
                        onStartRadio(item)
                    } else {
                        infoToast = "Could not find this track on Spotify"
                    }
                }
            },
            onShare = { shareMatch(match) },
            onRemove = if (inHistory) { { deleteMatch(match) } } else null,
        )
    }

    Box(Modifier.fillMaxSize()) {
        Column(Modifier.fillMaxSize()) {
            // Segmented switcher: Identify | Library
            Row(
                Modifier
                    .fillMaxWidth()
                    .padding(bottom = 12.dp)
                    .clip(RoundedCornerShape(12.dp))
                    .background(Palette.tile)
                    .padding(4.dp),
                horizontalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                listOf("Identify" to Icons.Filled.GraphicEq, "Library (${history.size})" to Icons.Filled.History)
                    .forEachIndexed { index, (label, icon) ->
                        val selected = tab == index
                        Row(
                            Modifier
                                .weight(1f)
                                .height(40.dp)
                                .clip(RoundedCornerShape(10.dp))
                                .background(if (selected) Palette.selected else Color.Transparent)
                                .clickable(role = Role.Tab) { tab = index },
                            horizontalArrangement = Arrangement.Center,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Icon(icon, contentDescription = null, tint = if (selected) Palette.accent else Palette.muted, modifier = Modifier.size(18.dp))
                            Spacer(Modifier.width(6.dp))
                            Text(
                                label,
                                style = MaterialTheme.typography.labelLarge,
                                color = if (selected) Palette.text else Palette.muted,
                                maxLines = 1,
                            )
                        }
                    }
            }

            if (tab == 0) {
                IdentifyView(
                    state = uiState,
                    onToggle = ::toggleListen,
                    onOpenMatch = ::openMatch,
                    onLikeMatch = { match ->
                        withResolved(match) { _, item ->
                            if (item != null) {
                                Core.toggleLike(item)
                                deletedToast = null
                                infoToast = "Saved “${match.title}” to Liked Songs"
                            } else {
                                infoToast = "Could not find this track on Spotify"
                            }
                        }
                    },
                    onMoreMatch = { menuMatch = it },
                )
            } else {
                ShazamLibraryView(
                    history = history,
                    onOpen = ::openMatch,
                    onMore = { menuMatch = it },
                    onRemove = ::deleteMatch,
                )
            }
        }

        // Swipeable bottom toast for Undo on delete or quick confirmation feedback.
        val toastText = deletedToast?.let { "Removed “${it.title}”" } ?: infoToast
        val toastUndo: (() -> Unit)? = deletedToast?.let { removed ->
            {
                ShazamStore.add(context, removed)
                deletedToast = null
            }
        }
        SwipeableToast(
            message = toastText,
            actionLabel = if (toastUndo != null) "Undo" else null,
            onAction = toastUndo,
            onDismiss = {
                deletedToast = null
                infoToast = null
            },
            modifier = Modifier
                .align(Alignment.BottomCenter)
                .padding(bottom = 12.dp),
        )
    }
}

@Composable
private fun IdentifyView(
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
            // Animated concentric rings only run while actively listening/matching (no idle timer).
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
private fun ShazamLibraryView(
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

@Composable
private fun SwipeableToast(
    message: String?,
    actionLabel: String?,
    onAction: (() -> Unit)?,
    onDismiss: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val scope = rememberCoroutineScope()
    val density = LocalDensity.current
    val dismissThreshold = with(density) { 72.dp.toPx() }
    val offsetX = remember(message) { Animatable(0f) }

    AnimatedVisibility(
        visible = message != null,
        enter = slideInVertically(tween(220)) { it / 2 } + fadeIn(tween(200)),
        exit = slideOutVertically(tween(180)) { it / 2 } + fadeOut(tween(160)),
        modifier = modifier,
    ) {
        if (message != null) {
            val alpha = (1f - abs(offsetX.value) / (dismissThreshold * 2.2f)).coerceIn(0.15f, 1f)
            Row(
                Modifier
                    .fillMaxWidth()
                    .graphicsLayer {
                        translationX = offsetX.value
                        this.alpha = alpha
                    }
                    .pointerInput(message) {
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
                    .shadow(12.dp, RoundedCornerShape(12.dp))
                    .clip(RoundedCornerShape(12.dp))
                    .background(Palette.sheet)
                    .padding(start = 16.dp, end = if (actionLabel != null) 8.dp else 16.dp, top = 6.dp, bottom = 6.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(
                    message,
                    Modifier.weight(1f).padding(vertical = 8.dp),
                    style = MaterialTheme.typography.bodyMedium,
                    color = Palette.text,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                if (actionLabel != null && onAction != null) {
                    TextButton(onClick = onAction) {
                        Text(actionLabel, color = Palette.accent, style = MaterialTheme.typography.labelLarge)
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun ShazamMatchActionsSheet(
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
