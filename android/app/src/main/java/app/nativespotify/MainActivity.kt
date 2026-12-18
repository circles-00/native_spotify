package app.nativespotify

import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import coil.Coil
import coil.ImageLoader
import kotlinx.coroutines.flow.MutableStateFlow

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

        val confirmation = rememberActionConfirmation()

        Shell(core, engineStatus, openIdentifyNonce) {
            confirmation.ask("Log out of Spotify?", "Log out") {
                Core.disconnect()
            }
        }
    }

    private fun openUrl(url: String) {
        startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
    }
}
