package app.nativespotify

import android.net.Uri
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.QueueMusic
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Album
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.LibraryMusic
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.outlined.Home
import androidx.compose.material.icons.outlined.LibraryMusic
import androidx.compose.material.icons.outlined.Search
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.ripple
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import coil.compose.AsyncImage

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

private data class TabSpec(val key: String, val label: String, val selected: ImageVector, val unselected: ImageVector)

private val tabs = listOf(
    TabSpec("Home", "Home", Icons.Filled.Home, Icons.Outlined.Home),
    TabSpec("Search", "Search", Icons.Filled.Search, Icons.Outlined.Search),
    TabSpec("Library", "Your Library", Icons.Filled.LibraryMusic, Icons.Outlined.LibraryMusic),
    TabSpec("Create", "Create", Icons.Filled.Add, Icons.Filled.Add),
)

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

@Composable
internal fun Avatar(profile: CoreProfile, size: Dp = 32.dp, onClick: () -> Unit) {
    IconButton(onClick = onClick) {
        Box(Modifier.size(size).clip(CircleShape).background(Palette.accent), contentAlignment = Alignment.Center) {
            Text(profile.name.take(1).uppercase().ifBlank { "?" }, color = Palette.body,
                style = MaterialTheme.typography.labelLarge)
            val image = profile.artwork

            if (image.isNotBlank()) {
                AsyncImage(image, contentDescription = "Account menu", modifier = Modifier.fillMaxSize(),
                    contentScale = ContentScale.Crop)
            }
        }
    }
}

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

@Composable
internal fun ItemRow(item: Item?, index: Int = -1, actions: ((Item) -> Unit)? = null, select: (Item) -> Unit) {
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

internal fun spotifyUri(input: String): String? {
    val value = input.trim()
    if (value.matches(Regex("spotify:(track|album|playlist|episode):[a-zA-Z0-9]{22}"))) {
        return value
    }

    val uri = Uri.parse(value)
    if (uri.scheme != "https" || uri.host != "open.spotify.com") {
        return null
    }

    val path = uri.pathSegments.takeLast(2)
    if (path.size != 2 || path[0] !in setOf("track", "album", "playlist", "episode") ||
        !path[1].matches(Regex("[a-zA-Z0-9]{22}"))) {
        return null
    }

    return "spotify:${path[0]}:${path[1]}"
}

internal class ActionConfirmation {
    private data class Request(val title: String, val label: String, val action: () -> Unit)

    private var pending by mutableStateOf<Request?>(null)

    fun ask(title: String, label: String = "Remove", action: () -> Unit) {
        pending = Request(title, label, action)
    }

    @Composable
    internal fun Dialog() {
        val request = pending ?: return

        AlertDialog(
            onDismissRequest = { pending = null },
            containerColor = Palette.sheet,
            title = { Text(request.title, color = Palette.text) },
            confirmButton = {
                TextButton(
                    onClick = {
                        if (pending === request) {
                            pending = null
                            request.action()
                        }
                    },
                ) {
                    Text(request.label, color = Palette.error)
                }
            },
            dismissButton = {
                TextButton(onClick = { pending = null }) {
                    Text("Cancel", color = Palette.muted)
                }
            },
        )
    }
}

@Composable
internal fun rememberActionConfirmation(): ActionConfirmation {
    val confirmation = remember { ActionConfirmation() }

    confirmation.Dialog()
    return confirmation
}
