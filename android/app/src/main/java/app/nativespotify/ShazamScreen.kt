package app.nativespotify

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.History
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import kotlin.math.abs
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
