package app.nativespotify

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.graphics.Bitmap
import android.graphics.drawable.BitmapDrawable
import android.graphics.drawable.Icon
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.session.MediaSession
import android.media.session.PlaybackState
import android.os.IBinder
import android.os.PowerManager
import coil.imageLoader
import coil.request.ImageRequest
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch

internal object EngineHost {
    @Volatile var transport: WebPlaybackTransport? = null
    @Volatile var running = false
        private set
    @Volatile private var current = 0

    fun start(context: Context, id: Int): Boolean {
        current = id
        running = true
        Engine.starting()
        val intent = Intent(context, PlaybackService::class.java).setAction(PlaybackService.START).putExtra("id", id)

        if (runCatching { context.startForegroundService(intent) }.isSuccess) {
            return true
        }

        running = false
        Engine.failed("initialization_error", "Could not start background playback service.")
        return false
    }

    fun isCurrent(id: Int): Boolean = running && current == id

    fun stop(context: Context, id: Int) {
        if (id != current || !running) {
            return
        }

        running = false
        transport?.close()
        transport = null
        Engine.stopped()
        context.stopService(Intent(context, PlaybackService::class.java))
    }

    fun exited(id: Int, code: Int) {
        if (!isCurrent(id)) {
            return
        }

        running = false
        transport?.close()
        transport = null
        NativeCore.engineExited(id, code)
    }

    fun ensureHealthy() {
        val coreState = Core.state.value

        if (!coreState.authenticated) {
            return
        }

        if (!running) {
            if (coreState.engine == BuildConfig.ENGINE_FAILED || coreState.engine == BuildConfig.ENGINE_READY) {
                Core.engineRestart()
            }
            return
        }

        val active = transport

        if (active == null) {
            Core.engineRestart()
            return
        }

        active.checkHealth {
            if (running && transport === active) {
                Core.engineRestart()
            }
        }
    }
}

class PlaybackService : Service() {
    companion object {
        const val START = "start"
        const val QUIT = "quit"
        private const val PREV = "previous"
        private const val TOGGLE = "toggle"
        private const val NEXT = "next"
    }

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private lateinit var media: MediaSession
    private var wakeLock: PowerManager.WakeLock? = null
    private var localTransport: WebPlaybackTransport? = null
    private var sessionId = 0

    private var artworkUrl = ""
    private var artworkBitmap: Bitmap? = null
    private var artworkJob: Job? = null

    private val noisyReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action == AudioManager.ACTION_AUDIO_BECOMING_NOISY) {
                Core.action(BuildConfig.ACTION_PAUSE)
            }
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        getSystemService(NotificationManager::class.java).createNotificationChannel(
            NotificationChannel("playback", "Local playback", NotificationManager.IMPORTANCE_LOW),
        )
        val powerManager = getSystemService(PowerManager::class.java)
        wakeLock = powerManager.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "NativeSpotify:Playback")
        wakeLock?.setReferenceCounted(false)

        registerReceiver(noisyReceiver, IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY))

        media = MediaSession(this, BuildConfig.APP_NAME)
        media.setSessionActivity(
            PendingIntent.getActivity(
                this,
                0,
                Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
                PendingIntent.FLAG_IMMUTABLE,
            ),
        )
        media.setCallback(object : MediaSession.Callback() {
            override fun onPlay() = Core.action(BuildConfig.ACTION_PLAY)
            override fun onPause() = Core.action(BuildConfig.ACTION_PAUSE)
            override fun onSkipToNext() = Core.action(BuildConfig.ACTION_NEXT)
            override fun onSkipToPrevious() = Core.action(BuildConfig.ACTION_PREVIOUS)

            override fun onSeekTo(position: Long) {
                val playback = Core.state.value.playback

                if (playback.canSeek && playback.durationMs > 0) {
                    Core.seekLyric(playback.uri, position.coerceIn(0, playback.durationMs.toLong() - 1).toInt())
                }
            }

            override fun onStop() = Core.action(BuildConfig.ACTION_PAUSE)
        })
        media.isActive = true

        scope.launch {
            Core.state.map { it.playback }.distinctUntilChanged().collect(::publish)
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        startForeground(1, notification(Core.state.value.playback, artworkBitmap))

        when (intent?.action) {
            QUIT -> {
                Core.engineStop()
                return START_NOT_STICKY
            }
            PREV -> {
                Core.action(BuildConfig.ACTION_PREVIOUS)
                return START_NOT_STICKY
            }
            TOGGLE -> {
                Core.action(BuildConfig.ACTION_TOGGLE_PLAYBACK)
                return START_NOT_STICKY
            }
            NEXT -> {
                Core.action(BuildConfig.ACTION_NEXT)
                return START_NOT_STICKY
            }
        }

        val id = intent?.getIntExtra("id", 0) ?: 0

        if (intent?.action != START || !EngineHost.isCurrent(id)) {
            return START_NOT_STICKY
        }

        sessionId = id
        localTransport?.close()

        val transport = WebPlaybackTransport(
            context = this,
            onReady = {
                Engine.ready()
                Core.refresh()
            },
            onNotReady = {
                if (EngineHost.isCurrent(id)) {
                    Engine.starting()
                }
            },
            onDisconnected = { reason ->
                if (EngineHost.isCurrent(id)) {
                    Engine.starting()
                    EngineHost.exited(id, -1)
                    stopSelf()
                }
            },
            onError = { kind, message ->
                Engine.failed(kind, message)
                if (kind == "initialization_error" || kind == "account_error" ||
                    kind == "authentication_error" || kind == "network_error") {
                    EngineHost.exited(id, -1)
                    stopSelf()
                }
            },
            onPlayingChanged = ::updatePlayingResources,
        )

        localTransport = transport
        EngineHost.transport = transport
        transport.start()
        return START_NOT_STICKY
    }

    // NOTE: Chromium WebView manages Android AudioFocus; requesting focus here pauses playback.
    private fun updatePlayingResources(playing: Boolean) {
        if (playing) {
            if (wakeLock?.isHeld == false) {
                wakeLock?.acquire(60 * 60 * 1000L)
            }
        } else {
            if (wakeLock?.isHeld == true) {
                wakeLock?.release()
            }
        }
    }

    private fun publish(playback: PlaybackInfo) {
        if (playback.artwork != artworkUrl) {
            artworkUrl = playback.artwork
            artworkJob?.cancel()

            if (artworkUrl.isBlank()) {
                artworkBitmap = null
            } else {
                val targetUrl = artworkUrl
                artworkJob = scope.launch {
                    val result = runCatching {
                        val request = ImageRequest.Builder(this@PlaybackService)
                            .data(targetUrl)
                            .size(512)
                            .allowHardware(false)
                            .build()
                        (imageLoader.execute(request).drawable as? BitmapDrawable)?.bitmap
                    }.getOrNull()

                    if (targetUrl == artworkUrl && result != null) {
                        artworkBitmap = result
                        pushMediaAndNotification(Core.state.value.playback, result)
                    }
                }
            }
        }

        pushMediaAndNotification(playback, artworkBitmap)
    }

    private fun pushMediaAndNotification(playback: PlaybackInfo, art: Bitmap?) {
        val meta = MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_TITLE, playback.title)
            .putString(MediaMetadata.METADATA_KEY_ARTIST, playback.artist)
            .putString(MediaMetadata.METADATA_KEY_ALBUM, playback.album)
            .putLong(MediaMetadata.METADATA_KEY_DURATION, playback.durationMs.toLong())

        if (art != null) {
            meta.putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, art)
            meta.putBitmap(MediaMetadata.METADATA_KEY_ART, art)
        }

        media.setMetadata(meta.build())

        val status = when {
            playback.changingTrack -> PlaybackState.STATE_BUFFERING
            playback.playing -> PlaybackState.STATE_PLAYING
            else -> PlaybackState.STATE_PAUSED
        }
        val actions = PlaybackState.ACTION_PLAY_PAUSE or PlaybackState.ACTION_PLAY or PlaybackState.ACTION_PAUSE or
            PlaybackState.ACTION_STOP or (if (playback.canSeek) PlaybackState.ACTION_SEEK_TO else 0L) or
            (if (playback.canPrevious) PlaybackState.ACTION_SKIP_TO_PREVIOUS else 0L) or
            (if (playback.canNext) PlaybackState.ACTION_SKIP_TO_NEXT else 0L)
        media.setPlaybackState(
            PlaybackState.Builder()
                .setActions(actions)
                .setState(
                    status,
                    playback.position().toLong(),
                    if (status == PlaybackState.STATE_PLAYING && !playback.seeking) 1f else 0f,
                )
                .build(),
        )

        if (EngineHost.running) {
            getSystemService(NotificationManager::class.java).notify(1, notification(playback, art))
        }
    }

    private fun serviceAction(code: Int, action: String): PendingIntent = PendingIntent.getService(
        this,
        code,
        Intent(this, PlaybackService::class.java).setAction(action),
        PendingIntent.FLAG_IMMUTABLE,
    )

    private fun notification(playback: PlaybackInfo, art: Bitmap?): Notification {
        val builder = Notification.Builder(this, "playback")
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle(playback.title.ifBlank { BuildConfig.APP_NAME })
            .setContentText(playback.artist.ifBlank { "In-app playback" })
            .setSubText(playback.album.ifBlank { null })
            .setVisibility(Notification.VISIBILITY_PUBLIC)
            .setContentIntent(
                PendingIntent.getActivity(
                    this,
                    0,
                    Intent(this, MainActivity::class.java),
                    PendingIntent.FLAG_IMMUTABLE,
                ),
            )
            .addAction(
                Notification.Action.Builder(
                    Icon.createWithResource(this, android.R.drawable.ic_media_previous),
                    "Previous",
                    serviceAction(2, PREV),
                ).build(),
            )
            .addAction(
                Notification.Action.Builder(
                    Icon.createWithResource(
                        this,
                        if (playback.playing) android.R.drawable.ic_media_pause else android.R.drawable.ic_media_play,
                    ),
                    if (playback.playing) "Pause" else "Play",
                    serviceAction(3, TOGGLE),
                ).build(),
            )
            .addAction(
                Notification.Action.Builder(
                    Icon.createWithResource(this, android.R.drawable.ic_media_next),
                    "Next",
                    serviceAction(4, NEXT),
                ).build(),
            )
            .addAction(
                Notification.Action.Builder(null, "Quit", serviceAction(1, QUIT)).build(),
            )
            .setStyle(
                Notification.MediaStyle()
                    .setMediaSession(media.sessionToken)
                    .setShowActionsInCompactView(0, 1, 2),
            )
            .setOngoing(true)

        if (art != null) {
            builder.setLargeIcon(art)
        }

        return builder.build()
    }

    override fun onDestroy() {
        artworkJob?.cancel()
        runCatching { unregisterReceiver(noisyReceiver) }
        updatePlayingResources(false)
        localTransport?.close()
        localTransport = null

        if (EngineHost.isCurrent(sessionId)) {
            EngineHost.exited(sessionId, 0)
        }

        scope.cancel()
        media.release()
        stopForeground(STOP_FOREGROUND_REMOVE)
        super.onDestroy()
    }
}
