package app.nativespotify

import kotlinx.coroutines.flow.MutableStateFlow

/** Status of the in-app Android WebView playback engine. */
internal enum class EngineStep { Idle, Starting, Ready, Failed }

internal data class EngineStatus(
    val step: EngineStep = EngineStep.Idle,
    val message: String = "",
    val error: Boolean = false,
    val reLoginRequired: Boolean = false,
)

internal object Engine {
    val state = MutableStateFlow(EngineStatus())

    fun starting() {
        state.value = EngineStatus(EngineStep.Starting, "Starting in-app playback…")
    }

    fun ready() {
        state.value = EngineStatus(EngineStep.Ready, "Ready. Music plays on this phone.")
    }

    fun stopped() {
        state.value = EngineStatus(EngineStep.Idle, "Playback engine stopped.")
    }

    fun failed(kind: String, rawMessage: String) {
        val reLogin = kind == "authentication_error"
        val message = when (kind) {
            "authentication_error" ->
                "Spotify rejected in-app playback authentication. Log out and sign in again to grant streaming access."
            "account_error" ->
                "Spotify Premium is required for in-app playback."
            "initialization_error" ->
                rawMessage.ifBlank { "Could not initialize WebView DRM playback on this device." }
            "network_error" ->
                rawMessage.ifBlank { "Could not load Spotify playback scripts. Check your connection." }
            else ->
                rawMessage.ifBlank { "In-app playback error." }
        }
        state.value = EngineStatus(EngineStep.Failed, message, error = true, reLoginRequired = reLogin)
    }
}
