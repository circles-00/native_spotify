package app.nativespotify

import android.graphics.Bitmap
import android.graphics.drawable.BitmapDrawable
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.setProgress
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import coil.imageLoader
import coil.request.ImageRequest
import kotlin.math.abs
import kotlinx.coroutines.delay

internal fun clockText(ms: Int) = "${ms / 60_000}:${(ms / 1_000 % 60).toString().padStart(2, '0')}"

@Composable
internal fun livePosition(playback: PlaybackInfo, step: Long = 500): Int {
    var position by remember(playback) { mutableStateOf(playback.position()) }

    LaunchedEffect(playback) {
        position = playback.position()

        while (playback.playing && !playback.changingTrack && !playback.seeking) {
            delay(step)
            position = playback.position()
        }
    }

    return position
}

internal fun playingFrom(core: CoreState): String {
    val uri = core.playback.contextUri

    return when {
        uri.startsWith("spotify:playlist:") -> core.playlistsPage.items.firstOrNull { it.id == uri.removePrefix("spotify:playlist:") }?.title.orEmpty()
        uri.startsWith("spotify:album:") -> core.playback.album
        else -> ""
    }
}

internal fun deviceIcon(device: DeviceInfo?): Int = when {
    device == null -> BuildConfig.ICON_SPEAKER
    device.here -> BuildConfig.ICON_PHONE
    device.type == "Computer" -> BuildConfig.ICON_DEVICE
    device.type == "Smartphone" || device.type == "Tablet" -> BuildConfig.ICON_PHONE
    else -> BuildConfig.ICON_SPEAKER
}

internal fun currentDevice(core: CoreState): DeviceInfo? {
    val items = core.devices.items
    return items.firstOrNull { core.playback.hasDevice && it.id == core.playback.deviceId } ?: items.firstOrNull { it.active }
}

internal fun deviceName(core: CoreState, device: DeviceInfo?): String = when {
    device?.here == true -> "This phone"
    device != null -> device.name
    core.playback.deviceId.isNotEmpty() && core.playback.deviceId == core.devices.engineId -> "This phone"
    else -> core.playback.device
}

@Composable
internal fun artworkColor(url: String): Color {
    val context = LocalContext.current
    var color by remember { mutableStateOf(Palette.tile) }

    LaunchedEffect(url) {
        if (url.isBlank()) {
            color = Palette.tile
            return@LaunchedEffect
        }

        val result = context.imageLoader.execute(ImageRequest.Builder(context).data(url).allowHardware(false).size(64).build())
        val bitmap = (result.drawable as? BitmapDrawable)?.bitmap ?: return@LaunchedEffect
        val pixel = Bitmap.createScaledBitmap(bitmap, 1, 1, true).getPixel(0, 0)
        val hsv = FloatArray(3)
        android.graphics.Color.colorToHSV(pixel, hsv)
        if (hsv[1] > 0.15f) {
            if (hsv[0] in 60f..180f) {
                color = Palette.artTint
                return@LaunchedEffect
            }

            hsv[1] = hsv[1].coerceAtLeast(0.35f)
        }

        hsv[2] = 0.42f
        color = Color(android.graphics.Color.HSVToColor(hsv))
    }

    return animateColorAsState(color, tween(600), label = "backdrop").value
}

@Composable
internal fun IconControl(icon: Int, label: String, size: Dp, tint: Color, enabled: Boolean = true, dot: Boolean = false,
                        badge: String? = null, rotation: Float = 0f, onClick: () -> Unit) {
    Box(Modifier.size(48.dp).clip(CircleShape).clickable(enabled = enabled, role = Role.Button, onClickLabel = label, onClick = onClick)
        .semantics { contentDescription = label }, contentAlignment = Alignment.Center) {
        DesktopIcon(icon, size, if (enabled) tint else Palette.muted.copy(alpha = 0.4f), Modifier.rotate(rotation))

        if (badge != null) {
            Text(badge, fontSize = 8.sp, fontWeight = FontWeight.Bold, color = tint)
        }

        if (dot) {
            Box(Modifier.align(Alignment.BottomCenter).padding(bottom = 6.dp).size(4.dp).clip(CircleShape).background(tint))
        }
    }
}

@Composable
internal fun ThinSlider(fraction: Float, enabled: Boolean, label: String, scrub: (Float?) -> Unit, seek: (Float) -> Unit) {
    var drag by remember { mutableStateOf<Float?>(null) }
    val currentSeek by rememberUpdatedState(seek)
    val currentScrub by rememberUpdatedState(scrub)
    val shown = (drag ?: fraction).coerceIn(0f, 1f)

    Box(Modifier.fillMaxWidth().height(28.dp)
        .pointerInput(enabled) {
            if (!enabled) return@pointerInput
            awaitEachGesture {
                val down = awaitFirstDown()
                try {
                    while (true) {
                        val change = awaitPointerEvent().changes.firstOrNull { it.id == down.id } ?: break
                        if (change.isConsumed) break
                        val fraction = (change.position.x / size.width).coerceIn(0f, 1f)
                        if (!change.pressed) {
                            change.consume()
                            currentSeek(fraction)
                            break
                        }

                        val delta = change.position - down.position
                        val slop = viewConfiguration.touchSlop
                        if (drag == null && abs(delta.y) > slop && abs(delta.y) > abs(delta.x)) break
                        if (drag != null || abs(delta.x) > slop) {
                            change.consume()
                            drag = fraction
                            currentScrub(fraction)
                        }
                    }
                } finally {
                    drag = null
                    currentScrub(null)
                }
            }
        }
        .semantics {
            contentDescription = label
            progressBarRangeInfo = ProgressBarRangeInfo(shown, 0f..1f)
            if (enabled) {
                setProgress {
                    currentSeek(it.coerceIn(0f, 1f))
                    true
                }
            }
        },
        contentAlignment = Alignment.CenterStart) {
        Box(Modifier.fillMaxWidth().height(4.dp).clip(CircleShape).background(Palette.track))
        Box(Modifier.fillMaxWidth(shown).height(4.dp).clip(CircleShape)
            .background(if (drag != null) Palette.accentHover else Palette.text))

        if (enabled) {
            BoxWithConstraints(Modifier.fillMaxWidth()) {
                val knob = if (drag != null) 16.dp else 12.dp
                Box(Modifier.offset(x = maxWidth * shown - knob / 2).size(knob).clip(CircleShape).background(Palette.text))
            }
        }
    }
}

internal fun miniSubtitle(core: CoreState): String = when {
    core.playback.artist.isNotEmpty() && core.playback.hasDevice -> core.playback.artist
    core.engineMessage.isNotEmpty() -> core.engineMessage
    core.status.isNotEmpty() -> core.status
    else -> core.playback.artist
}

internal fun ActionConfirmation.toggleTrackLike(track: Item) {
    if (track.liked) {
        ask("Remove “${track.title}” from Liked Songs?") {
            Core.toggleLike(track)
        }
    } else {
        Core.toggleLike(track)
    }
}
