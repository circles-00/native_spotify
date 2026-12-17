package app.nativespotify

import android.Manifest
import android.app.Activity
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.graphics.Bitmap
import android.graphics.drawable.BitmapDrawable
import android.os.Build
import android.os.Bundle
import android.os.IBinder
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.service.quicksettings.Tile
import android.service.quicksettings.TileService
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import coil.imageLoader
import coil.request.ImageRequest
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch

internal const val EXTRA_OPEN_IDENTIFY = "app.nativespotify.OPEN_IDENTIFY"

/**
 * Shared state holder for song identification so recognition survives navigating away from
 * ShazamScreen, leaving the app, or being triggered from the Quick Settings tile.
 */
internal object ShazamController {
    private val mutableState = MutableStateFlow(ShazamUiState())
    val state = mutableState.asStateFlow()

    /** Emits a newly matched song when the user is inside the app on another screen. */
    private val mutableBanner = MutableStateFlow<ShazamMatch?>(null)
    val bannerMatch = mutableBanner.asStateFlow()

    @Volatile
    var appForeground: Boolean = false

    @Volatile
    var identifyScreenVisible: Boolean = false

    val isActive: Boolean
        get() {
            val phase = mutableState.value.phase
            return phase == ShazamPhase.Listening || phase == ShazamPhase.Matching
        }

    fun updateState(next: ShazamUiState) {
        mutableState.value = next
    }

    fun postInAppBanner(match: ShazamMatch) {
        mutableBanner.value = match
    }

    fun clearBanner() {
        mutableBanner.value = null
    }

    fun start(context: Context) {
        val intent = Intent(context, ShazamService::class.java).setAction(ShazamService.ACTION_START)
        ContextCompat.startForegroundService(context, intent)
    }

    fun stop(context: Context) {
        val intent = Intent(context, ShazamService::class.java).setAction(ShazamService.ACTION_STOP)
        context.startService(intent)
    }

    fun toggle(context: Context) {
        if (isActive) stop(context) else start(context)
    }

    fun requestTileRefresh(context: Context) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            runCatching {
                TileService.requestListeningState(context, ComponentName(context, ShazamTileService::class.java))
            }
        }
    }
}

/**
 * Microphone foreground service that runs Shazam recognition in the background and posts a
 * push notification (when outside the app) or an in-app clickable toast (when on another tab).
 */
class ShazamService : Service() {
    companion object {
        const val ACTION_START = "app.nativespotify.shazam.START"
        const val ACTION_STOP = "app.nativespotify.shazam.STOP"

        private const val CHANNEL_LISTENING = "shazam_listening_v2"
        private const val CHANNEL_MATCH = "shazam_match_v2"
        private const val NOTIF_LISTENING_ID = 201
        private const val NOTIF_MATCH_ID = 202
        private val MATCH_VIBRATION = longArrayOf(0, 90, 70, 130)
        private val NO_MATCH_VIBRATION = longArrayOf(0, 180)
    }

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private var job: Job? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        Core.start(applicationContext)
        ensureChannels()

        when (intent?.action) {
            ACTION_STOP -> {
                job?.cancel()
                job = null
                ShazamController.updateState(ShazamUiState(ShazamPhase.Idle))
                ShazamController.requestTileRefresh(this)
                stopForeground(STOP_FOREGROUND_REMOVE)
                stopSelf()
                return START_NOT_STICKY
            }
            else -> {
                val hasMic = ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO) ==
                    PackageManager.PERMISSION_GRANTED
                if (!hasMic) {
                    ShazamController.updateState(
                        ShazamUiState(ShazamPhase.Error, message = "Microphone permission is required to identify songs."),
                    )
                    ShazamController.requestTileRefresh(this)
                    stopSelf()
                    return START_NOT_STICKY
                }

                // Clear any previous result notification when starting a fresh identification.
                getSystemService(NotificationManager::class.java)?.cancel(NOTIF_MATCH_ID)
                ShazamController.updateState(ShazamUiState(ShazamPhase.Listening, amplitude = 0.05f, message = "Listening for music…"))
                startAsForeground(buildListeningNotification("Listening for music…"))
                startRecognition()
                return START_NOT_STICKY
            }
        }
    }

    override fun onDestroy() {
        job?.cancel()
        scope.cancel()
        ShazamController.requestTileRefresh(this)
        super.onDestroy()
    }

    private fun startAsForeground(notification: Notification) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(NOTIF_LISTENING_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE)
        } else {
            startForeground(NOTIF_LISTENING_ID, notification)
        }
    }

    private fun startRecognition() {
        job?.cancel()
        ShazamController.requestTileRefresh(this)

        job = scope.launch {
            var matched: ShazamMatch? = null
            var cancelled = false
            var failureReason: String? = null

            try {
                ShazamRecognizer.recognize(applicationContext) { next ->
                    ShazamController.updateState(next)
                    if (next.phase == ShazamPhase.Matching) {
                        notifyListening("Matching song…")
                    }
                    if (next.phase == ShazamPhase.Matched && next.match != null) {
                        matched = next.match
                    }
                    if (next.phase == ShazamPhase.NoMatch || next.phase == ShazamPhase.Error) {
                        failureReason = next.message.ifBlank { "Couldn't recognize the song." }
                    }
                }
            } catch (e: CancellationException) {
                cancelled = true
                throw e
            } finally {
                val found = matched
                if (!cancelled) {
                    if (found != null) {
                        vibrateResult(matched = true)
                        if (ShazamController.appForeground && !ShazamController.identifyScreenVisible) {
                            ShazamController.postInAppBanner(found)
                        } else if (!ShazamController.appForeground) {
                            postMatchNotification(found)
                        }
                    } else {
                        vibrateResult(matched = false)
                        if (!ShazamController.appForeground) {
                            postNoMatchNotification(failureReason ?: "Couldn't recognize the song. Tap to try again.")
                        }
                    }
                }

                ShazamController.requestTileRefresh(this@ShazamService)
                stopForeground(STOP_FOREGROUND_REMOVE)
                stopSelf()
            }
        }
    }

    private fun ensureChannels() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val manager = getSystemService(NotificationManager::class.java) ?: return

        if (manager.getNotificationChannel(CHANNEL_LISTENING) == null) {
            manager.createNotificationChannel(
                NotificationChannel(CHANNEL_LISTENING, "Song identification", NotificationManager.IMPORTANCE_DEFAULT).apply {
                    description = "Shows while Native Spotify is listening for a song."
                    setSound(null, null)
                    enableVibration(false)
                    setShowBadge(false)
                },
            )
        }

        if (manager.getNotificationChannel(CHANNEL_MATCH) == null) {
            manager.createNotificationChannel(
                NotificationChannel(CHANNEL_MATCH, "Identified songs", NotificationManager.IMPORTANCE_HIGH).apply {
                    description = "Notifies you when a song is identified in the background."
                    enableVibration(true)
                    vibrationPattern = MATCH_VIBRATION
                },
            )
        }
    }

    private fun vibrateResult(matched: Boolean) {
        val pattern = if (matched) MATCH_VIBRATION else NO_MATCH_VIBRATION
        runCatching {
            val vibrator = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                getSystemService(VibratorManager::class.java)?.defaultVibrator
            } else {
                @Suppress("DEPRECATION")
                getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
            } ?: return

            if (!vibrator.hasVibrator()) return

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                vibrator.vibrate(VibrationEffect.createWaveform(pattern, -1))
            } else {
                @Suppress("DEPRECATION")
                vibrator.vibrate(pattern, -1)
            }
        }
    }

    private fun openIdentifyIntent(): PendingIntent {
        val intent = Intent(this, MainActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_NEW_TASK
            putExtra(EXTRA_OPEN_IDENTIFY, true)
        }
        return PendingIntent.getActivity(
            this,
            NOTIF_MATCH_ID,
            intent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )
    }

    private fun stopIntent(): PendingIntent {
        val intent = Intent(this, ShazamService::class.java).setAction(ACTION_STOP)
        return PendingIntent.getService(
            this,
            NOTIF_LISTENING_ID,
            intent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )
    }

    private fun buildListeningNotification(text: String): Notification =
        NotificationCompat.Builder(this, CHANNEL_LISTENING)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle("Identifying song")
            .setContentText(text)
            .setOngoing(true)
            .setSilent(true)
            .setOnlyAlertOnce(true)
            .setCategory(NotificationCompat.CATEGORY_PROGRESS)
            .setProgress(0, 0, true)
            .setContentIntent(openIdentifyIntent())
            .addAction(0, "Stop", stopIntent())
            .build()

    private fun notifyListening(text: String) {
        val manager = getSystemService(NotificationManager::class.java) ?: return
        manager.notify(NOTIF_LISTENING_ID, buildListeningNotification(text))
    }

    private suspend fun postMatchNotification(match: ShazamMatch) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            return
        }

        val artwork: Bitmap? = if (match.artwork.isNotBlank()) {
            runCatching {
                val request = ImageRequest.Builder(this)
                    .data(match.artwork)
                    .size(256)
                    .allowHardware(false)
                    .build()
                (imageLoader.execute(request).drawable as? BitmapDrawable)?.bitmap
            }.getOrNull()
        } else {
            null
        }

        val notification = NotificationCompat.Builder(this, CHANNEL_MATCH)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle(match.title)
            .setContentText(match.artist.ifBlank { "Tap to view identified song" })
            .setSubText("Song identified")
            .setLargeIcon(artwork)
            .setAutoCancel(true)
            .setPriority(NotificationCompat.PRIORITY_HIGH)
            .setVibrate(MATCH_VIBRATION)
            .setContentIntent(openIdentifyIntent())
            .build()

        getSystemService(NotificationManager::class.java)?.notify(NOTIF_MATCH_ID, notification)
    }

    private fun postNoMatchNotification(reason: String) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            return
        }

        val retryIntent = PendingIntent.getActivity(
            this,
            NOTIF_MATCH_ID + 1,
            Intent(this, ShazamTileActivity::class.java).apply {
                flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP
            },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )

        val notification = NotificationCompat.Builder(this, CHANNEL_MATCH)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle("Couldn't identify song")
            .setContentText(reason)
            .setAutoCancel(true)
            .setPriority(NotificationCompat.PRIORITY_HIGH)
            .setVibrate(NO_MATCH_VIBRATION)
            .setContentIntent(openIdentifyIntent())
            .addAction(0, "Try again", retryIntent)
            .build()

        getSystemService(NotificationManager::class.java)?.notify(NOTIF_MATCH_ID, notification)
    }
}

/**
 * Translucent zero-UI trampoline launched from the Quick Settings tile so Android collapses the
 * notification shade and grants a foreground activity window for Android 14+ microphone FGS start.
 */
class ShazamTileActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val hasMic = ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO) ==
            PackageManager.PERMISSION_GRANTED

        if (!hasMic) {
            startActivity(
                Intent(this, MainActivity::class.java).apply {
                    flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP
                    putExtra(EXTRA_OPEN_IDENTIFY, true)
                },
            )
        } else {
            ShazamController.toggle(applicationContext)
        }

        finish()
        @Suppress("DEPRECATION")
        overridePendingTransition(0, 0)
    }
}

/**
 * Android Quick Settings tile ("Identify song") in the notification bar.
 * Collapses the shade via ShazamTileActivity, starts listening in the background with a listening
 * notification, and posts a match (or no-match) push notification with a deep link into the app.
 */
class ShazamTileService : TileService() {
    override fun onStartListening() {
        super.onStartListening()
        syncTile()
    }

    override fun onClick() {
        super.onClick()
        val intent = Intent(this, ShazamTileActivity::class.java).apply {
            flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP
        }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            val pi = PendingIntent.getActivity(
                this,
                301,
                intent,
                PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
            )
            startActivityAndCollapse(pi)
        } else {
            @Suppress("DEPRECATION")
            startActivityAndCollapse(intent)
        }
    }

    private fun syncTile() {
        val tile = qsTile ?: return
        val active = ShazamController.isActive
        tile.state = if (active) Tile.STATE_ACTIVE else Tile.STATE_INACTIVE
        tile.label = "Identify song"
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            tile.subtitle = if (active) "Listening…" else "Tap to identify"
        }
        tile.updateTile()
    }
}
