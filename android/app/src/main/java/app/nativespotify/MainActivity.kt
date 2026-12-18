package app.nativespotify

import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import coil.Coil
import coil.ImageLoader
import kotlin.math.abs
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.launch

class MainActivity : ComponentActivity() {
    private val openIdentifyNonce = MutableStateFlow(0)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        Core.start(applicationContext)
        enableEdgeToEdge()

        if (intent?.getBooleanExtra(EXTRA_OPEN_IDENTIFY, false) == true) {
            openIdentifyNonce.value += 1
        }

        Coil.setImageLoader(ImageLoader.Builder(this).crossfade(true).build())
        setContent { NativeTheme { App() } }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        if (intent.getBooleanExtra(EXTRA_OPEN_IDENTIFY, false)) {
            openIdentifyNonce.value += 1
        }
    }

    override fun onStart() {
        super.onStart()
        ShazamController.appForeground = true
        Core.setVisible(true)
        EngineHost.ensureHealthy()
    }

    override fun onStop() {
        ShazamController.appForeground = false
        Core.setVisible(false)
        super.onStop()
    }

    @Composable
    private fun App() {
        val core by Core.state.collectAsState()
        val engineStatus by Engine.state.collectAsState()

        if (!core.started) {
            Box(Modifier.fillMaxSize().background(Palette.body))
            return
        }

        if (!core.authenticated) {
            LoginScreen(
                connecting = core.connecting,
                status = core.status,
                savedClientId = core.clientId,
                saveClientId = Core::setClientId,
                openDashboard = { openUrl("https://developer.spotify.com/dashboard") },
                login = Core::connect,
            )
            return
        }

        Shell(core, engineStatus, openIdentifyNonce) {
            Core.disconnect()
        }
    }

    private fun openUrl(url: String) {
        startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
    }
}

internal fun spotifyUri(input: String): String? {
    val value = input.trim()
    if (value.matches(Regex("spotify:(track|album|playlist|episode):[a-zA-Z0-9]{22}"))) return value
    val uri = Uri.parse(value)
    if (uri.scheme != "https" || uri.host != "open.spotify.com") return null
    val path = uri.pathSegments.takeLast(2)
    if (path.size != 2 || path[0] !in setOf("track", "album", "playlist", "episode") ||
        !path[1].matches(Regex("[a-zA-Z0-9]{22}"))) return null
    return "spotify:${path[0]}:${path[1]}"
}

@Composable
internal fun ShazamFoundToast(
    match: ShazamMatch?,
    onOpen: () -> Unit,
    onDismiss: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val scope = rememberCoroutineScope()
    val density = LocalDensity.current
    val dismissThreshold = with(density) { 72.dp.toPx() }
    val offsetX = remember(match?.id) { Animatable(0f) }

    AnimatedVisibility(
        visible = match != null,
        enter = slideInVertically(tween(240)) { it / 2 } + fadeIn(tween(220)),
        exit = slideOutVertically(tween(180)) { it / 2 } + fadeOut(tween(160)),
        modifier = modifier,
    ) {
        if (match != null) {
            val alpha = (1f - abs(offsetX.value) / (dismissThreshold * 2.2f)).coerceIn(0.15f, 1f)
            Row(
                Modifier
                    .fillMaxWidth()
                    .graphicsLayer {
                        translationX = offsetX.value
                        this.alpha = alpha
                    }
                    .pointerInput(match.id) {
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
                    .shadow(16.dp, RoundedCornerShape(14.dp))
                    .clip(RoundedCornerShape(14.dp))
                    .background(Palette.sheet)
                    .pressable(label = "Open identified song", onClick = onOpen)
                    .padding(horizontal = 12.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Cover(match.artwork, Icons.Filled.MusicNote, Modifier.size(44.dp), radius = 6.dp)
                Column(Modifier.weight(1f)) {
                    Text("Song identified", style = MaterialTheme.typography.labelSmall, color = Palette.accent)
                    Text(
                        match.title,
                        style = MaterialTheme.typography.titleSmall,
                        color = Palette.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    if (match.artist.isNotBlank()) {
                        Text(
                            match.artist,
                            style = MaterialTheme.typography.bodySmall,
                            color = Palette.muted,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
                Text("View", style = MaterialTheme.typography.labelLarge, color = Palette.accent,
                    modifier = Modifier.padding(horizontal = 6.dp))
            }
        }
    }
}
