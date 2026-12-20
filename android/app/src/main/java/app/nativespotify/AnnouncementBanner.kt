package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.key
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

internal data class Announcement(
    val key: String,
    val title: String,
    val message: String,
    val severity: String,
    val dismissible: Boolean,
)

@Composable
internal fun AnnouncementBanner(notice: Announcement) {
    val (accent, background) = when (notice.severity) {
        "Critical" -> Palette.noticeCritical to Palette.noticeCriticalBg
        "Warning" -> Palette.noticeWarning to Palette.noticeWarningBg
        else -> Palette.noticeInfo to Palette.noticeInfoBg
    }

    Row(
        Modifier.fillMaxWidth().padding(bottom = 8.dp)
            .background(background, RoundedCornerShape(12.dp)),
    ) {
        key(notice.key) {
            Column(Modifier.weight(1f).heightIn(max = 136.dp).verticalScroll(rememberScrollState()).padding(12.dp)) {
                Text(
                    "${notice.severity} · ${notice.title}",
                    color = accent,
                    style = MaterialTheme.typography.titleSmall,
                )

                Text(notice.message, color = Palette.text, style = MaterialTheme.typography.bodySmall)
            }
        }

        if (notice.dismissible) {
            IconButton(onClick = { Core.dismissAnnouncement(notice.key) }) {
                Icon(Icons.Default.Close, contentDescription = "Dismiss announcement", tint = Palette.text)
            }
        }
    }
}
