package app.nativespotify

import androidx.compose.animation.AnimatedContentTransitionScope
import androidx.compose.animation.ContentTransform
import androidx.compose.animation.core.CubicBezierEasing
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.slideOutVertically
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.outlined.QueueMusic
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.TrackChanges
import androidx.compose.material.icons.outlined.AddCircleOutline
import androidx.compose.material.icons.outlined.Album
import androidx.compose.material.icons.outlined.Bedtime
import androidx.compose.material.icons.outlined.DeleteOutline
import androidx.compose.material.icons.outlined.FavoriteBorder
import androidx.compose.material.icons.outlined.PersonOutline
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
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject

/** Where the app is: a bottom tab, the page on top of it, and how deep that page is. */
internal data class Nav(val tab: String, val screen: String, val depth: Int = 0)

/**
 * A page opened on top of a tab. `request` says how to ask the core for the page's data
 * again when you come back to it: open an item, browse a library kind, and so on.
 */
internal data class Destination(val screen: String, val request: String = "", val item: String = "") {
    /** Asks the core for this page's list again; the core serves it from its cache when it can. */
    fun replay() {
        val target = itemFromJson(item)

        when {
            request == "open" && target != null -> Core.open(target)
            request == "likes" && target != null -> Core.artistLikes(target)
            request == "radio" && target != null -> Core.songRadio(target)
            request.startsWith("browse:") -> request.removePrefix("browse:").toIntOrNull()?.let(Core::browse)
        }
    }
}

internal fun encodeStacks(stacks: Map<String, List<Destination>>): String = JSONObject(stacks.mapValues { (_, stack) ->
    JSONArray(stack.map { JSONObject().put("screen", it.screen).put("request", it.request).put("item", it.item) })
}).toString()

internal fun decodeStacks(text: String): Map<String, List<Destination>> = runCatching {
    val root = JSONObject(text)
    root.keys().asSequence().associateWith { tab ->
        val array = root.getJSONArray(tab)
        (0 until array.length()).map { index ->
            val entry = array.getJSONObject(index)
            Destination(entry.getString("screen"), entry.optString("request"), entry.optString("item"))
        }
    }
}.getOrDefault(emptyMap())

/** Material 3's emphasized easing, used by the platform for navigation. */
internal val emphasizedEasing = CubicBezierEasing(0.2f, 0f, 0f, 1f)

/**
 * Android-style motion between destinations: tabs fade through, pages slide in from the
 * trailing edge and back out. Now Playing uses its own full-screen bottom-to-top sheet overlay.
 */
internal fun AnimatedContentTransitionScope<Nav>.navTransition(from: Nav, to: Nav, back: Boolean): ContentTransform {
    val slow = tween<Float>(350, easing = emphasizedEasing)

    // Switching tabs: fade through, the new tab settling in from slightly smaller.
    if (from.tab != to.tab || (from.depth == 0 && to.depth == 0)) {
        return (fadeIn(tween(220, delayMillis = 90)) + scaleIn(tween(220, delayMillis = 90), initialScale = 0.96f))
            .togetherWith(fadeOut(tween(90)))
    }

    if (back) {
        return (slideInHorizontally(tween(350, easing = emphasizedEasing)) { -it / 4 } + fadeIn(slow))
            .togetherWith(slideOutHorizontally(tween(350, easing = emphasizedEasing)) { it / 3 } + fadeOut(tween(200)))
            .apply { targetContentZIndex = -1f }
    }

    return (slideInHorizontally(tween(350, easing = emphasizedEasing)) { it / 3 } + fadeIn(slow))
        .togetherWith(slideOutHorizontally(tween(350, easing = emphasizedEasing)) { -it / 4 } + fadeOut(tween(200)))
}

@Composable
internal fun SpotifySheetHandle() {
    Box(
        Modifier
            .padding(top = 12.dp, bottom = 6.dp)
            .width(36.dp)
            .height(4.dp)
            .clip(CircleShape)
            .background(Palette.muted.copy(alpha = 0.45f)),
    )
}

@Composable
internal fun SpotifySheetRow(
    icon: ImageVector,
    label: String,
    iconTint: Color = Palette.muted,
    textColor: Color = Palette.text,
    badge: String? = null,
    enabled: Boolean = true,
    onClick: () -> Unit,
) {
    Row(
        Modifier
            .fillMaxWidth()
            .height(52.dp)
            .pressable(label = label, onClick = { if (enabled) onClick() })
            .padding(horizontal = 20.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        Icon(
            icon,
            contentDescription = null,
            tint = if (enabled) iconTint else Palette.muted.copy(alpha = 0.45f),
            modifier = Modifier.size(24.dp),
        )
        Text(
            label,
            Modifier.weight(1f),
            fontSize = 15.sp,
            fontWeight = FontWeight.Medium,
            color = if (enabled) textColor else Palette.muted.copy(alpha = 0.5f),
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
        if (badge != null) {
            Box(
                Modifier
                    .clip(CircleShape)
                    .background(Palette.selected)
                    .padding(horizontal = 10.dp, vertical = 3.dp),
            ) {
                Text(badge, style = MaterialTheme.typography.labelSmall, color = Palette.accent, fontWeight = FontWeight.SemiBold)
            }
        }
    }
}

/** Spotify-style song actions bottom sheet: track header with quick-like, crisp outlined icons, and grouped actions. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun TrackActions(
    track: Item,
    dismiss: () -> Unit,
    addToQueue: () -> Unit,
    addToPlaylist: () -> Unit,
    removeFromPlaylist: (() -> Unit)? = null,
    toggleLiked: () -> Unit,
    startMix: () -> Unit,
    openAlbum: (() -> Unit)?,
    openArtist: (() -> Unit)?,
    sleepTimer: () -> Unit,
    share: () -> Unit,
) {
    val state = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val scope = rememberCoroutineScope()
    val sleepActive by Core.sleepTimer.deadline.collectAsState()

    // Let the sheet slide away before acting, so the next screen doesn't animate under it.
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
        Column(
            Modifier
                .verticalScroll(rememberScrollState())
                .navigationBarsPadding()
                .padding(bottom = 14.dp),
        ) {
            Row(
                Modifier
                    .fillMaxWidth()
                    .padding(start = 20.dp, end = 12.dp, top = 6.dp, bottom = 12.dp),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Cover(track.artwork, Icons.Filled.MusicNote, Modifier.size(52.dp), radius = 6.dp)
                Column(Modifier.weight(1f)) {
                    Text(
                        track.title,
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.SemiBold,
                        color = Palette.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    Spacer(Modifier.height(2.dp))
                    val meta = listOf(subtitle(track), track.albumTitle)
                        .filter(String::isNotBlank)
                        .distinct()
                        .joinToString(" • ")
                    Text(
                        meta,
                        style = MaterialTheme.typography.bodySmall,
                        color = Palette.muted,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                IconButton(onClick = { run(toggleLiked) }) {
                    Icon(
                        if (track.liked) Icons.Filled.Favorite else Icons.Outlined.FavoriteBorder,
                        contentDescription = if (track.liked) "Remove from Liked Songs" else "Save to Liked Songs",
                        tint = if (track.liked) Palette.accent else Palette.muted,
                        modifier = Modifier.size(24.dp),
                    )
                }
            }

            HorizontalDivider(color = Palette.border.copy(alpha = 0.5f), modifier = Modifier.padding(bottom = 4.dp))

            SpotifySheetRow(
                icon = if (track.liked) Icons.Filled.Favorite else Icons.Outlined.FavoriteBorder,
                label = if (track.liked) "Remove from Liked Songs" else "Save to Liked Songs",
                iconTint = if (track.liked) Palette.accent else Palette.muted,
            ) { run(toggleLiked) }
            SpotifySheetRow(Icons.Outlined.AddCircleOutline, "Add to playlist") { run(addToPlaylist) }
            removeFromPlaylist?.let {
                SpotifySheetRow(
                    icon = Icons.Outlined.DeleteOutline,
                    label = "Remove from this playlist",
                    iconTint = Palette.error,
                    textColor = Palette.error,
                ) { run(it) }
            }
            SpotifySheetRow(Icons.AutoMirrored.Outlined.QueueMusic, "Add to queue") { run(addToQueue) }
            SpotifySheetRow(Icons.Outlined.Radio, "Go to song radio") { run(startMix) }
            openAlbum?.let { SpotifySheetRow(Icons.Outlined.Album, "Go to album") { run(it) } }
            openArtist?.let { SpotifySheetRow(Icons.Outlined.PersonOutline, "Go to artist") { run(it) } }

            HorizontalDivider(color = Palette.border.copy(alpha = 0.35f), modifier = Modifier.padding(vertical = 4.dp))

            SpotifySheetRow(
                icon = Icons.Outlined.Bedtime,
                label = "Sleep timer",
                iconTint = if (sleepActive != null) Palette.accent else Palette.muted,
                badge = if (sleepActive != null) "On" else null,
            ) { run(sleepTimer) }
            SpotifySheetRow(Icons.Outlined.Share, "Share") { run(share) }
        }
    }
}

@Composable
private fun CreateOptionRow(
    icon: ImageVector,
    iconTint: Color,
    badgeBg: Color,
    title: String,
    subtitle: String,
    onClick: () -> Unit,
) {
    Row(
        Modifier
            .fillMaxWidth()
            .padding(horizontal = 12.dp, vertical = 4.dp)
            .clip(RoundedCornerShape(12.dp))
            .pressable(label = title, onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        Box(
            Modifier
                .size(52.dp)
                .clip(CircleShape)
                .background(badgeBg),
            contentAlignment = Alignment.Center,
        ) {
            Icon(icon, contentDescription = null, tint = iconTint, modifier = Modifier.size(26.dp))
        }
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.titleMedium, color = Palette.text)
            Spacer(Modifier.height(2.dp))
            Text(subtitle, style = MaterialTheme.typography.bodySmall, color = Palette.muted, maxLines = 2, overflow = TextOverflow.Ellipsis)
        }
    }
}

/** Spotify-style "+ Create" bottom sheet offering Mixtape, Identify Song, and Refresh Daily Mixes. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun CreateSheet(
    dismiss: () -> Unit,
    onMixtape: () -> Unit,
    onIdentify: () -> Unit,
    onRefreshMixes: () -> Unit,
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
    ) {
        Column(Modifier.navigationBarsPadding().padding(bottom = 16.dp)) {
            CreateOptionRow(
                icon = Icons.Filled.AutoAwesome,
                iconTint = Palette.accent,
                badgeBg = Palette.selected,
                title = "Mixtape & Playlist",
                subtitle = "Build a custom mixtape from seed songs and save it as a Spotify playlist",
                onClick = { run(onMixtape) },
            )
            CreateOptionRow(
                icon = Icons.Filled.TrackChanges,
                iconTint = Palette.text,
                badgeBg = Palette.tile,
                title = "Identify song",
                subtitle = "Listen with your microphone to recognize music playing around you",
                onClick = { run(onIdentify) },
            )
            CreateOptionRow(
                icon = Icons.Filled.Refresh,
                iconTint = Palette.text,
                badgeBg = Palette.tile,
                title = "Refresh Daily Mixes",
                subtitle = "Regenerate your Home recommendations and suggested playlists",
                onClick = { run(onRefreshMixes) },
            )
        }
    }
}
