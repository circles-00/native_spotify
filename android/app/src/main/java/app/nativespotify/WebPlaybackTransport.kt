package app.nativespotify

import android.annotation.SuppressLint
import android.content.Context
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.webkit.ConsoleMessage
import android.webkit.JavascriptInterface
import android.webkit.PermissionRequest
import android.webkit.RenderProcessGoneDetail
import android.webkit.WebChromeClient
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import java.util.concurrent.CompletableFuture
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import org.json.JSONArray
import org.json.JSONObject

internal class WebPlaybackTransport(
    private val context: Context,
    private val onReady: (String) -> Unit,
    private val onNotReady: () -> Unit,
    private val onDisconnected: (String) -> Unit,
    private val onError: (String, String) -> Unit,
    private val onPlayingChanged: (Boolean) -> Unit,
) {
    companion object {
        private const val BASE_URL = "https://sdk.scdn.co/"
        private const val USER_AGENT =
            "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"
        private const val UNAVAILABLE = 0
        private const val ACCEPTED = 1
        private const val UNCONFIRMED = 2
        private val localCommands = setOf("play", "pause", "next", "previous", "seek", "volume")
    }

    private val main = Handler(Looper.getMainLooper())
    private val tokenExecutor = Executors.newSingleThreadExecutor()
    private val seqGen = AtomicInteger(0)
    private val pending = ConcurrentHashMap<Int, CompletableFuture<Int>>()
    private val playbackState = WebPlaybackState()

    @Volatile private var webView: WebView? = null
    @Volatile private var ready = false
    @Volatile private var closed = false
    @Volatile private var deviceId = ""
    private var notReadyWatchdog: Runnable? = null

    @SuppressLint("SetJavaScriptEnabled")
    fun start() {
        main.post {
            if (closed || webView != null) {
                return@post
            }

            val html = runCatching {
                context.assets.open("web_player.html").bufferedReader().use { it.readText() }
            }.getOrNull()

            if (html == null) {
                onError("initialization_error", "Missing web_player.html asset.")
                return@post
            }

            val view = WebView(context.applicationContext)
            view.settings.apply {
                javaScriptEnabled = true
                domStorageEnabled = true
                mediaPlaybackRequiresUserGesture = false
                mixedContentMode = WebSettings.MIXED_CONTENT_NEVER_ALLOW
                cacheMode = WebSettings.LOAD_DEFAULT
                userAgentString = USER_AGENT
            }

            view.webChromeClient = object : WebChromeClient() {
                override fun onConsoleMessage(consoleMessage: ConsoleMessage): Boolean {
                    Log.d("WebPlayback", "JS ${consoleMessage.messageLevel()}: ${consoleMessage.message()}")
                    return true
                }

                override fun onPermissionRequest(request: PermissionRequest) {
                    val grants = request.resources.filter {
                        it == PermissionRequest.RESOURCE_PROTECTED_MEDIA_ID
                    }.toTypedArray()

                    if (grants.isNotEmpty()) {
                        Log.d("WebPlayback", "Granting DRM permission")
                        request.grant(grants)
                    } else {
                        request.deny()
                    }
                }
            }

            view.webViewClient = object : WebViewClient() {
                override fun onRenderProcessGone(
                    view: WebView,
                    detail: RenderProcessGoneDetail,
                ): Boolean {
                    Log.e("WebPlayback", "WebView render process gone (didCrash=${detail.didCrash()})")
                    ready = false
                    synchronized(playbackState) { playbackState.clear() }
                    onPlayingChanged(false)
                    if (!closed) {
                        onDisconnected("render_process_gone")
                    }
                    return true
                }
            }
            view.addJavascriptInterface(Bridge(), "AndroidBridge")
            webView = view
            view.loadDataWithBaseURL(BASE_URL, html, "text/html", "utf-8", null)
        }
    }

    fun close() {
        closed = true
        ready = false
        deviceId = ""
        synchronized(playbackState) { playbackState.clear() }
        onPlayingChanged(false)

        for ((id, future) in pending) {
            if (pending.remove(id, future)) {
                future.complete(UNCONFIRMED)
            }
        }

        tokenExecutor.shutdownNow()

        main.post {
            notReadyWatchdog?.let { main.removeCallbacks(it) }
            notReadyWatchdog = null
            val view = webView
            webView = null

            if (view != null) {
                runCatching { view.evaluateJavascript("window.__nsCommand && window.__nsCommand(0, 'disconnect', 0);", null) }
                view.removeJavascriptInterface("AndroidBridge")
                view.stopLoading()
                view.loadUrl("about:blank")
                view.destroy()
            }
        }
    }

    fun checkHealth(onUnhealthy: () -> Unit) {
        if (closed) {
            onUnhealthy()
            return
        }

        main.post {
            val view = webView

            if (closed || !ready || view == null) {
                onUnhealthy()
                return@post
            }

            var answered = false
            val timeout = Runnable {
                if (!answered && !closed) {
                    answered = true
                    Log.w("WebPlayback", "Health ping timed out")
                    onUnhealthy()
                }
            }

            main.postDelayed(timeout, 3000L)
            view.evaluateJavascript("window.__nsPing && window.__nsPing();") { result ->
                if (!answered) {
                    answered = true
                    main.removeCallbacks(timeout)

                    if (result != "true") {
                        Log.w("WebPlayback", "Health ping returned $result")
                        onUnhealthy()
                    }
                }
            }
        }
    }

    fun playback(device: String): ByteArray? = synchronized(playbackState) {
        val target = device.ifEmpty { deviceId }
        playbackState.snapshot(target)?.toString()?.toByteArray()
    }

    fun command(action: String, value: Int): Int {
        if (closed || !ready) {
            return UNAVAILABLE
        }

        val command = action.substringBefore(':')
        val uri = action.substringAfter(':', "")

        if (command !in localCommands) {
            return UNAVAILABLE
        }

        if (command == "play" && uri.isNotEmpty()) {
            // NOTE: Mute and pause before Web API track swap to prevent AAudio discontinuity pops.
            main.post {
                val view = webView
                if (!closed && view != null) {
                    view.evaluateJavascript("window.__nsPrepareTrackSwitch && window.__nsPrepareTrackSwitch();", null)
                }
            }
            return UNAVAILABLE
        }

        if (command == "seek") {
            val matches = synchronized(playbackState) { playbackState.matchesTrack(uri) }

            if (!matches) {
                return UNAVAILABLE
            }
        }

        val seq = seqGen.incrementAndGet()
        val future = CompletableFuture<Int>()
        pending[seq] = future

        main.post {
            val view = webView

            if (closed || view == null) {
                pending.remove(seq)?.complete(UNAVAILABLE)
                return@post
            }

            val script = "window.__nsCommand && window.__nsCommand($seq, ${JSONObject.quote(command)}, $value);"
            view.evaluateJavascript(script, null)
        }

        val outcome = runCatching { future.get(2000, TimeUnit.MILLISECONDS) }.getOrDefault(UNCONFIRMED)
        pending.remove(seq)

        if (outcome == UNCONFIRMED && !closed) {
            checkHealth { onDisconnected("command_timeout") }
        }

        return outcome
    }

    private inner class Bridge {
        @JavascriptInterface
        fun requestToken(callbackId: Int) {
            if (closed) {
                return
            }

            runCatching {
                tokenExecutor.execute {
                    val bytes = NativeCore.accessToken()
                    val token = bytes?.decodeToString().orEmpty()
                    bytes?.fill(0)

                    main.post {
                        val view = webView

                        if (!closed && view != null) {
                            view.evaluateJavascript(
                                "window.__nsDeliverToken && window.__nsDeliverToken($callbackId, ${JSONObject.quote(token)});",
                                null,
                            )
                        }
                    }
                }
            }
        }

        @JavascriptInterface
        fun onReady(id: String) {
            if (closed) {
                return
            }

            Log.i("WebPlayback", "SDK ready, device_id=$id")
            deviceId = id
            ready = true
            main.post {
                notReadyWatchdog?.let { main.removeCallbacks(it) }
                notReadyWatchdog = null
            }
            this@WebPlaybackTransport.onReady(id)
            NativeCore.enginePlaybackChanged()
        }

        @JavascriptInterface
        fun onNotReady(id: String) {
            if (closed) {
                return
            }

            Log.w("WebPlayback", "SDK not ready, device_id=$id")
            ready = false
            synchronized(playbackState) { playbackState.clear() }
            onPlayingChanged(false)
            this@WebPlaybackTransport.onNotReady()
            NativeCore.enginePlaybackChanged()

            main.post {
                if (closed) {
                    return@post
                }

                notReadyWatchdog?.let { main.removeCallbacks(it) }
                val view = webView
                if (view != null) {
                    runCatching {
                        view.evaluateJavascript("window.__nsCommand && window.__nsCommand(0, 'reconnect', 0);", null)
                    }
                }

                val watchdog = Runnable {
                    if (!closed && !ready) {
                        Log.w("WebPlayback", "SDK remained not_ready; restarting playback transport")
                        onDisconnected("not_ready_timeout")
                    }
                }
                notReadyWatchdog = watchdog
                main.postDelayed(watchdog, 6000L)
            }
        }

        @JavascriptInterface
        fun onStateChanged(json: String) {
            if (closed) {
                return
            }

            val playing = synchronized(playbackState) {
                if (json.isBlank()) {
                    playbackState.clear()
                    false
                } else {
                    val parsed = runCatching { JSONObject(json) }.getOrNull()

                    if (parsed != null) {
                        playbackState.accept(parsed)
                        !parsed.optBoolean("paused", true)
                    } else {
                        false
                    }
                }
            }

            onPlayingChanged(playing)
            NativeCore.enginePlaybackChanged()
        }

        @JavascriptInterface
        fun onError(kind: String, message: String) {
            if (closed) {
                return
            }

            Log.e("WebPlayback", "SDK error [$kind]: $message")
            this@WebPlaybackTransport.onError(kind, message)
        }

        @JavascriptInterface
        fun onCommandResult(seq: Int, ok: Boolean) {
            pending.remove(seq)?.complete(if (ok) ACCEPTED else UNAVAILABLE)
        }
    }
}

internal class WebPlaybackState {
    private var state: JSONObject? = null
    private var receivedAtMs = 0L

    fun clear() {
        state = null
        receivedAtMs = 0L
    }

    fun matchesTrack(uri: String): Boolean =
        uri.isNotEmpty() && state?.optJSONObject("track")?.optString("uri") == uri

    fun accept(event: JSONObject, now: Long = System.currentTimeMillis()) {
        state = event
        receivedAtMs = now
    }

    fun snapshot(device: String, now: Long = System.currentTimeMillis()): JSONObject? =
        state?.let { webPlaybackJson(it, device, receivedAtMs, now) }
}

internal fun webPlaybackJson(
    state: JSONObject,
    device: String,
    receivedAtMs: Long = System.currentTimeMillis(),
    now: Long = System.currentTimeMillis(),
): JSONObject? {
    val track = state.optJSONObject("track") ?: return null
    val uri = track.optString("uri")

    if (uri.isEmpty()) {
        return null
    }

    val paused = state.optBoolean("paused", true)
    val loading = state.optBoolean("loading", false)
    val playing = !paused && !loading
    val duration = state.optInt("duration", track.optInt("duration_ms", 0)).coerceAtLeast(0)
    val basePos = state.optLong("position", 0L).coerceAtLeast(0L)
    val elapsed = if (playing && receivedAtMs > 0L) (now - receivedAtMs).coerceAtLeast(0L) else 0L

    val repeatState = when (state.optInt("repeat_mode", 0)) {
        1 -> "context"
        2 -> "track"
        else -> "off"
    }

    val progress = if (playing && repeatState == "track" && duration > 0) {
        ((basePos + elapsed) % duration).toInt()
    } else {
        (basePos + elapsed).coerceAtMost(if (duration > 0) duration.toLong() else Int.MAX_VALUE.toLong()).toInt()
    }

    val album = track.optJSONObject("album")
    val images = album?.optJSONArray("images") ?: JSONArray()
    val artists = JSONArray()
    val rawArtists = track.optJSONArray("artists")

    if (rawArtists != null) {
        for (i in 0 until rawArtists.length()) {
            val artist = rawArtists.optJSONObject(i) ?: continue
            artists.put(
                JSONObject()
                    .put("id", artist.optString("uri").substringAfterLast(':'))
                    .put("name", artist.optString("name")),
            )
        }
    }

    val media = JSONObject()
        .put("uri", uri)
        .put("type", track.optString("type", "track").ifEmpty { "track" })
        .put("name", track.optString("name"))
        .put("duration_ms", duration)
        .put("images", images)
        .put(
            "album",
            JSONObject()
                .put("id", album?.optString("uri").orEmpty().substringAfterLast(':'))
                .put("name", album?.optString("name").orEmpty())
                .put("images", images),
        )
        .put("artists", artists)

    val disallows = state.optJSONObject("disallows")
    val volume = state.optInt("volume", 100).coerceIn(0, 100)
    val contextUri = state.optString("context_uri")
    val anchor = JSONObject()
        .put("position_ms", basePos)
        .put("timestamp_ms", receivedAtMs)
        .put("speed", if (playing) 1.0 else 0.0)

    return JSONObject()
        .put("is_playing", playing)
        .put("item", media)
        .put("context", if (contextUri.isNotEmpty()) JSONObject().put("uri", contextUri) else JSONObject.NULL)
        .put("progress_ms", progress)
        .put("soloist_position", anchor)
        .put("soloist_buffering", loading)
        .put("shuffle_state", state.optBoolean("shuffle", false))
        .put("repeat_state", repeatState)
        .put(
            "device",
            JSONObject()
                .put("id", device)
                .put("name", "Native Spotify Phone")
                .put("is_active", true)
                .put("is_restricted", false)
                .put("supports_volume", true)
                .put("volume_percent", volume),
        )
        .put(
            "actions",
            JSONObject().put(
                "disallows",
                JSONObject()
                    .put("seeking", disallows?.optBoolean("seeking") == true)
                    .put("skipping_next", disallows?.optBoolean("skipping_next") == true)
                    .put("skipping_prev", disallows?.optBoolean("skipping_prev") == true)
                    .put("pausing", disallows?.optBoolean("pausing") == true)
                    .put("resuming", disallows?.optBoolean("resuming") == true),
            ),
        )
}
