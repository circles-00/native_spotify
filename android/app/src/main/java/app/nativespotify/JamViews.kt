package app.nativespotify

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.outlined.Groups
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.json.JSONObject
import kotlin.math.floor

internal data class JamMember(val name: String, val image: String, val host: Boolean)

internal data class JamInfo(
    val active: Boolean = false,
    val owner: Boolean = false,
    val busy: Boolean = false,
    val updating: Boolean = false,
    val revision: Int = 0,
    val link: String = "",
    val error: String = "",
    val queueOnly: Boolean = false,
    val volumeAvailable: Boolean = false,
    val volumeAllowed: Boolean = false,
    val members: List<JamMember> = emptyList(),
    // One-based member index per queue row; zero when Spotify named nobody.
    val queuedBy: List<Int> = emptyList(),
    val qrSize: Int = 0,
    val qr: String = "",
) {
    val hostName get() = members.firstOrNull { it.host }?.name.orEmpty()

    // A guest-control change keeps the other buttons steady instead of greying them out.
    val locked get() = busy && !updating

    val title get() = when {
        owner -> "Your Jam"
        hostName.isNotEmpty() -> "$hostName\u2019s Jam"
        else -> "Jam"
    }

    // Mirrors jam_can_control in the shared core.
    val canSteer get() = !active || owner || !queueOnly
    val canChangeVolume get() = !active || owner || !volumeAvailable || volumeAllowed

    fun queuedByAt(row: Int): JamMember? = queuedBy.getOrNull(row)?.takeIf { it > 0 }?.let { members.getOrNull(it - 1) }
}

internal fun JSONObject.jam(): JamInfo {
    val members = optJSONArray("members")
    val queuedBy = optJSONArray("queuedBy")
    val qrSize = optInt("qrSize")
    val qr = optString("qr")

    return JamInfo(
        active = optBoolean("active"),
        owner = optBoolean("owner"),
        busy = optBoolean("busy"),
        updating = optBoolean("updating"),
        revision = optInt("revision"),
        link = optString("link"),
        error = optString("error"),
        queueOnly = optBoolean("queueOnly"),
        volumeAvailable = optBoolean("volumeAvailable"),
        volumeAllowed = optBoolean("volumeAllowed"),
        members = (0 until (members?.length() ?: 0)).map { index ->
            val member = members!!.getJSONObject(index)
            JamMember(member.optString("name"), member.optString("image"), member.optBoolean("host"))
        },
        queuedBy = (0 until (queuedBy?.length() ?: 0)).map { queuedBy!!.optInt(it) },
        qrSize = if (qrSize > 0 && qr.length == qrSize * qrSize) qrSize else 0,
        qr = if (qrSize > 0 && qr.length == qrSize * qrSize) qr else "",
    )
}

@Composable
internal fun JamAvatar(member: JamMember, size: Dp, ring: Color? = null) {
    val base = Modifier.size(size).let { if (ring == null) it else it.border(2.dp, ring, CircleShape) }.clip(CircleShape)

    if (member.image.isNotBlank()) {
        Cover(member.image, Icons.Filled.Person, base, radius = size / 2)
        return
    }

    // Like Spotify: the first letter of the name on a coloured circle.
    Box(base.background(Palette.accent), contentAlignment = Alignment.Center) {
        val initial = member.name.trim().firstOrNull()?.uppercase().orEmpty()

        if (initial.isEmpty()) {
            Icon(Icons.Filled.Person, null, Modifier.size(size * 0.55f), tint = Palette.body)
        } else {
            Text(initial, fontSize = (size.value * 0.45f).sp, fontWeight = FontWeight.Bold, color = Palette.body)
        }
    }
}

// Overlapping faces with a "+N" count, as in Spotify's Jam header.
@Composable
internal fun JamFacePile(members: List<JamMember>, ring: Color, size: Dp = 24.dp, slots: Int = 3) {
    val shown = members.take(slots)

    Row(verticalAlignment = Alignment.CenterVertically) {
        Box {
            shown.forEachIndexed { index, member ->
                Box(Modifier.offset(x = size * 0.64f * index)) { JamAvatar(member, size, ring) }
            }

            Spacer(Modifier.width(size + size * 0.64f * (shown.size - 1).coerceAtLeast(0)))
        }

        if (members.size > shown.size) {
            Text("+${members.size - shown.size}", Modifier.padding(start = 6.dp), fontSize = 12.sp,
                fontWeight = FontWeight.Bold, color = Palette.text)
        }
    }
}

// The pattern comes from the shared C encoder, so desktop and Android show the same code.
@Composable
internal fun JamQrCode(jam: JamInfo, modifier: Modifier) {
    Box(modifier.clip(RoundedCornerShape(12.dp)).background(Palette.white)
        .semantics { contentDescription = "QR code to join the Jam" }, contentAlignment = Alignment.Center) {
        if (jam.qrSize == 0) {
            Text("Invite link not ready", fontSize = 12.sp, color = Palette.disabled)
            return@Box
        }

        Canvas(Modifier.matchParentSize().padding(8.dp)) {
            val span = jam.qrSize + 8
            val module = floor(minOf(size.width, size.height) / span)
            val origin = Offset(
                floor((size.width - module * jam.qrSize) / 2),
                floor((size.height - module * jam.qrSize) / 2),
            )

            for (y in 0 until jam.qrSize) {
                var x = 0

                while (x < jam.qrSize) {
                    if (jam.qr[y * jam.qrSize + x] != '1') {
                        x++
                        continue
                    }

                    var run = x

                    while (run < jam.qrSize && jam.qr[y * jam.qrSize + run] == '1') {
                        run++
                    }

                    drawRect(Palette.black, Offset(origin.x + x * module, origin.y + y * module),
                        Size((run - x) * module, module))
                    x = run
                }
            }
        }
    }
}

// Tappable header shown above Now Playing and the queue while in a Jam.
@Composable
internal fun JamBanner(jam: JamInfo, onClick: () -> Unit, modifier: Modifier = Modifier) {
    Row(
        modifier.fillMaxWidth().clip(RoundedCornerShape(10.dp)).background(Palette.accentTint)
            .clickable(role = Role.Button, onClickLabel = "Manage Jam", onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(Icons.Outlined.Groups, null, Modifier.size(18.dp), tint = Palette.accent)
        Text(jam.title, Modifier.weight(1f).padding(horizontal = 10.dp), fontSize = 14.sp, fontWeight = FontWeight.Bold,
            color = Palette.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
        JamFacePile(jam.members, Palette.accentTint)
    }
}

// During a Jam, "Add to queue" puts the song in the shared queue everyone sees.
@Composable
internal fun queueActionLabel(): String {
    val core by Core.state.collectAsState()
    return if (core.jam.active && core.canJam) "Add to Jam queue" else "Add to queue"
}
