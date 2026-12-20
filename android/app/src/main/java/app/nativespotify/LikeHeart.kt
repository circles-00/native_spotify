package app.nativespotify

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

/** What a song's like button says, for its label and for menu rows. */
internal fun likeLabel(liked: Boolean, unknown: Boolean): String = when {
    unknown -> "Checking Liked Songs"
    liked -> "Remove from Liked Songs"
    else -> "Save to Liked Songs"
}

/** The heart's color: accent when liked, dimmed while the core has no answer yet. */
internal fun likeTint(liked: Boolean, unknown: Boolean, idle: Color = Palette.muted): Color = when {
    unknown -> Palette.disabled
    liked -> Palette.accent
    else -> idle
}

/**
 * The one like button for songs on Android, drawn with the desktop heart icons. While the core has no
 * answer yet ([unknown]) the outline is dimmed and taps do nothing, as on the desktop.
 */
@Composable
internal fun LikeHeart(
    liked: Boolean,
    unknown: Boolean,
    iconSize: Dp,
    modifier: Modifier = Modifier,
    idleTint: Color = Palette.muted,
    touchSize: Dp = 48.dp,
    onToggle: () -> Unit,
) {
    val label = likeLabel(liked, unknown)
    val icon = if (liked && !unknown) BuildConfig.ICON_HEART else BuildConfig.ICON_HEART_OUTLINE

    Box(
        modifier
            .size(touchSize)
            .clip(CircleShape)
            .clickable(enabled = !unknown, role = Role.Button, onClickLabel = label, onClick = onToggle)
            .semantics { contentDescription = label },
        contentAlignment = Alignment.Center,
    ) {
        DesktopIcon(icon, iconSize, likeTint(liked, unknown, idleTint))
    }
}
