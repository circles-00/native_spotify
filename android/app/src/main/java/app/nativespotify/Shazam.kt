package app.nativespotify

import android.annotation.SuppressLint
import android.content.Context
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioRecord
import android.media.MediaRecorder
import android.util.Log
import java.io.File
import java.net.URLEncoder
import java.text.SimpleDateFormat
import java.util.Calendar
import java.util.Date
import java.util.Locale
import java.util.UUID
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicLong
import java.util.concurrent.atomic.AtomicReference
import coil.imageLoader
import coil.request.ImageRequest
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.withContext
import okhttp3.Call
import okhttp3.ConnectionPool
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONArray
import org.json.JSONObject

internal data class ShazamMatch(
    val id: String,
    val title: String,
    val artist: String,
    val album: String,
    val artwork: String,
    val spotifyUri: String,
    val timestampMs: Long,
)

internal enum class ShazamPhase { Idle, Listening, Matching, Matched, NoMatch, Error }

internal data class ShazamUiState(
    val phase: ShazamPhase = ShazamPhase.Idle,
    val amplitude: Float = 0f,
    val match: ShazamMatch? = null,
    val message: String = "",
)

internal data class ShazamApiOutcome(
    val match: ShazamMatch? = null,
    val retryMs: Int? = null,
    val tagId: String? = null,
    val rateLimited: Boolean = false,
)

internal data class ShazamCheckpoint(
    val minMs: Int,
    val forceMs: Int,
    val minPeaks: Int,
    val windowMs: Int,
)

internal val shazamCheckpoints: List<ShazamCheckpoint> = listOf(
    ShazamCheckpoint(minMs = 1_150, forceMs = 1_350, minPeaks = 10, windowMs = 0),
    ShazamCheckpoint(minMs = 1_900, forceMs = 2_100, minPeaks = 1, windowMs = 0),
    ShazamCheckpoint(minMs = 2_750, forceMs = 2_950, minPeaks = 1, windowMs = 0),
    ShazamCheckpoint(minMs = 3_800, forceMs = 4_000, minPeaks = 1, windowMs = 0),
    ShazamCheckpoint(minMs = 5_200, forceMs = 5_400, minPeaks = 1, windowMs = 0),
    ShazamCheckpoint(minMs = 7_000, forceMs = 7_200, minPeaks = 1, windowMs = 0),
    ShazamCheckpoint(minMs = 9_400, forceMs = 9_600, minPeaks = 1, windowMs = 8_000),
    ShazamCheckpoint(minMs = 12_500, forceMs = 12_700, minPeaks = 1, windowMs = 10_000),
)

private val mzStaticSizeRegex = Regex("/\\d+x\\d+([a-zA-Z]*\\.(?:jpg|jpeg|png|webp))(?=\\?|$)")

internal fun notificationArtworkUrl(artwork: String): String {
    if (artwork.isBlank()) {
        return ""
    }

    if (artwork.contains("mzstatic.com", ignoreCase = true)) {
        return mzStaticSizeRegex.replace(artwork, "/256x256$1")
    }

    return artwork
}

internal fun isCheckpointReady(
    checkpoint: ShazamCheckpoint,
    processedMs: Int,
    peakCount: Int,
): Boolean {
    if (processedMs < checkpoint.minMs) {
        return false
    }

    return peakCount >= checkpoint.minPeaks || processedMs >= checkpoint.forceMs
}

internal fun parsePackedSignature(packed: String?): Pair<Int, String>? {
    if (packed.isNullOrBlank()) {
        return null
    }

    val sep = packed.indexOf('|')
    if (sep <= 0 || sep + 1 >= packed.length) {
        return null
    }

    val sampleMs = packed.substring(0, sep).toIntOrNull() ?: return null
    val uri = packed.substring(sep + 1)
    if (sampleMs <= 0 || !uri.startsWith("data:audio/vnd.shazam.sig;base64,")) {
        return null
    }

    return sampleMs to uri
}

internal fun groupShazamByDate(
    items: List<ShazamMatch>,
    nowMs: Long = System.currentTimeMillis(),
): List<Pair<String, List<ShazamMatch>>> {
    if (items.isEmpty()) return emptyList()

    val today = Calendar.getInstance().apply { timeInMillis = nowMs }
    val yesterday = (today.clone() as Calendar).apply { add(Calendar.DAY_OF_YEAR, -1) }
    val dateFormat = SimpleDateFormat("MMM d, yyyy", Locale.getDefault())

    fun dayKey(ts: Long): String {
        val cal = Calendar.getInstance().apply { timeInMillis = ts }
        val sameYear = cal.get(Calendar.YEAR) == today.get(Calendar.YEAR)
        return when {
            sameYear && cal.get(Calendar.DAY_OF_YEAR) == today.get(Calendar.DAY_OF_YEAR) -> "Today"
            cal.get(Calendar.YEAR) == yesterday.get(Calendar.YEAR) &&
                cal.get(Calendar.DAY_OF_YEAR) == yesterday.get(Calendar.DAY_OF_YEAR) -> "Yesterday"
            else -> dateFormat.format(Date(ts))
        }
    }

    val grouped = LinkedHashMap<String, MutableList<ShazamMatch>>()
    items.sortedByDescending { it.timestampMs }.forEach { item ->
        grouped.getOrPut(dayKey(item.timestampMs)) { mutableListOf() }.add(item)
    }
    return grouped.entries.map { it.key to it.value }
}

internal fun parseShazamOutcome(
    json: String,
    nowMs: Long = System.currentTimeMillis(),
): ShazamApiOutcome {
    val root = runCatching { JSONObject(json) }.getOrNull() ?: return ShazamApiOutcome()
    val retryMs = root.optInt("retryms", -1).takeIf { it > 0 }
    val tagId = root.optString("tagid").trim().ifEmpty { null }
    val track = root.optJSONObject("track") ?: return ShazamApiOutcome(retryMs = retryMs, tagId = tagId)
    val title = track.optString("title").trim()

    if (title.isEmpty()) {
        return ShazamApiOutcome(retryMs = retryMs, tagId = tagId)
    }

    val artist = track.optString("subtitle").trim()
    val images = track.optJSONObject("images")
    val artwork = images?.optString("coverarthq").orEmpty()
        .ifBlank { images?.optString("coverart").orEmpty() }
    var album = ""
    val sections = track.optJSONArray("sections")

    if (sections != null) {
        for (i in 0 until sections.length()) {
            val meta = sections.optJSONObject(i)?.optJSONArray("metadata") ?: continue
            for (j in 0 until meta.length()) {
                val entry = meta.optJSONObject(j) ?: continue
                if (entry.optString("title").equals("Album", ignoreCase = true)) {
                    album = entry.optString("text").trim()
                    break
                }
            }
            if (album.isNotEmpty()) break
        }
    }

    var spotifyUri = ""
    val providers = track.optJSONObject("hub")?.optJSONArray("providers")

    if (providers != null) {
        for (i in 0 until providers.length()) {
            val provider = providers.optJSONObject(i) ?: continue
            if (!provider.optString("type").equals("SPOTIFY", ignoreCase = true)) continue
            val actions = provider.optJSONArray("actions") ?: continue
            for (j in 0 until actions.length()) {
                val uri = actions.optJSONObject(j)?.optString("uri").orEmpty()
                if (uri.startsWith("spotify:track:")) {
                    spotifyUri = uri
                    break
                }
            }
            if (spotifyUri.isNotEmpty()) break
        }
    }

    val id = track.optString("key").ifBlank { UUID.randomUUID().toString() }
    val match = ShazamMatch(
        id = "$id-$nowMs",
        title = title,
        artist = artist,
        album = album,
        artwork = artwork,
        spotifyUri = spotifyUri,
        timestampMs = nowMs,
    )
    return ShazamApiOutcome(match = match, retryMs = retryMs, tagId = tagId)
}

internal fun parseShazamResponse(json: String, nowMs: Long = System.currentTimeMillis()): ShazamMatch? =
    parseShazamOutcome(json, nowMs).match

internal fun upsertShazamHistory(
    existing: List<ShazamMatch>,
    match: ShazamMatch,
    maxItems: Int = 200,
): List<ShazamMatch> {
    val index = existing.indexOfFirst { it.id == match.id }
    return if (index >= 0) {
        existing.toMutableList().apply { set(index, match) }
    } else {
        (listOf(match) + existing).take(maxItems)
    }
}

internal object ShazamStore {
    private const val FILE_NAME = "shazam-history.json"
    private const val MAX_ITEMS = 200
    private val mutableHistory = MutableStateFlow<List<ShazamMatch>>(emptyList())
    val history: StateFlow<List<ShazamMatch>> = mutableHistory
    @Volatile private var loaded = false

    fun ensureLoaded(context: Context) {
        if (loaded) return
        loaded = true
        val file = File(context.filesDir, FILE_NAME)
        if (!file.exists()) return

        val parsed = runCatching {
            val arr = JSONArray(file.readText())
            (0 until arr.length()).mapNotNull { idx ->
                val obj = arr.optJSONObject(idx) ?: return@mapNotNull null
                val title = obj.optString("title")
                if (title.isBlank()) return@mapNotNull null
                ShazamMatch(
                    id = obj.optString("id").ifBlank { UUID.randomUUID().toString() },
                    title = title,
                    artist = obj.optString("artist"),
                    album = obj.optString("album"),
                    artwork = obj.optString("artwork"),
                    spotifyUri = obj.optString("spotifyUri"),
                    timestampMs = obj.optLong("timestampMs", System.currentTimeMillis()),
                )
            }
        }.getOrDefault(emptyList())

        mutableHistory.value = parsed.sortedByDescending { it.timestampMs }
    }

    fun upsert(context: Context, match: ShazamMatch) {
        ensureLoaded(context)
        val updated = upsertShazamHistory(mutableHistory.value, match, MAX_ITEMS)
        mutableHistory.value = updated
        save(context, updated)
    }

    fun add(context: Context, match: ShazamMatch) = upsert(context, match)

    fun remove(context: Context, id: String) {
        ensureLoaded(context)
        val updated = mutableHistory.value.filterNot { it.id == id }
        mutableHistory.value = updated
        save(context, updated)
    }

    private fun save(context: Context, items: List<ShazamMatch>) {
        runCatching {
            val arr = JSONArray()
            items.forEach { item ->
                arr.put(
                    JSONObject()
                        .put("id", item.id)
                        .put("title", item.title)
                        .put("artist", item.artist)
                        .put("album", item.album)
                        .put("artwork", item.artwork)
                        .put("spotifyUri", item.spotifyUri)
                        .put("timestampMs", item.timestampMs),
                )
            }

            val target = File(context.filesDir, FILE_NAME)
            val tmp = File(context.filesDir, "$FILE_NAME.tmp")
            tmp.writeText(arr.toString())

            if (!tmp.renameTo(target)) {
                tmp.copyTo(target, overwrite = true)
                tmp.delete()
            }
        }
    }
}

private class NativeShazamSession(sampleRate: Int, inputGain: Float) : AutoCloseable {
    private val lock = Any()
    private var handle: Long = NativeCore.shazamSessionCreate(sampleRate, inputGain)

    val isOpen: Boolean
        get() = synchronized(lock) { handle != 0L }

    fun feed(pcm: ShortArray, count: Int): Triple<Float, Int, Int> = synchronized(lock) {
        if (handle == 0L || count <= 0) {
            return Triple(0f, 0, 0)
        }

        val rms = NativeCore.shazamSessionFeed(handle, pcm, count)
        val sampleMs = NativeCore.shazamSessionSampleMs(handle)
        val peaks = NativeCore.shazamSessionPeakCount(handle)
        Triple(rms, sampleMs, peaks)
    }

    fun exportSignature(maxWindowMs: Int): Pair<Int, String>? = synchronized(lock) {
        if (handle == 0L) {
            return null
        }

        parsePackedSignature(NativeCore.shazamSessionSignature(handle, maxWindowMs))
    }

    override fun close() {
        synchronized(lock) {
            if (handle != 0L) {
                NativeCore.shazamSessionDestroy(handle)
                handle = 0L
            }
        }
    }
}

private data class CaptureSetup(
    val recorder: AudioRecord,
    val sampleRate: Int,
    val audioSource: Int,
    val inputGain: Float,
)

private data class CaptureProgress(
    val sampleMs: Int = 0,
    val peakCount: Int = 0,
    val finished: Boolean = false,
)

internal object ShazamRecognizer {
    private const val RATE_48K = 48_000
    private const val RATE_16K = 16_000
    private const val MAX_LISTEN_MS = 13_200
    private const val UNPROCESSED_GAIN = 4.0f
    private const val DEAD_UNPROCESSED_CHECK_MS = 450
    private const val MAX_IN_FLIGHT_REQUESTS = 2
    private const val WARMUP_COOLDOWN_MS = 25_000L

    private val resolveScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val lastWarmupMs = AtomicLong(0L)

    private val client = OkHttpClient.Builder()
        .connectionPool(ConnectionPool(4, 3, TimeUnit.MINUTES))
        .connectTimeout(5, TimeUnit.SECONDS)
        .readTimeout(8, TimeUnit.SECONDS)
        .callTimeout(10, TimeUnit.SECONDS)
        .build()

    fun warmConnection() {
        val now = System.currentTimeMillis()
        val prev = lastWarmupMs.get()
        if (now - prev < WARMUP_COOLDOWN_MS) {
            return
        }
        if (!lastWarmupMs.compareAndSet(prev, now)) {
            return
        }

        resolveScope.launch {
            runCatching {
                val request = Request.Builder()
                    .url("https://amp.shazam.com/")
                    .head()
                    .header("User-Agent", "Dalvik/2.1.0 (Linux; U; Android 14; Pixel 8 Build/UQ1A.240205.004)")
                    .build()
                client.newCall(request).execute().close()
            }
        }
    }

    private fun prefetchNotificationArtwork(context: Context, match: ShazamMatch) {
        val url = notificationArtworkUrl(match.artwork)
        if (url.isBlank()) {
            return
        }

        runCatching {
            val request = ImageRequest.Builder(context.applicationContext)
                .data(url)
                .size(256)
                .allowHardware(false)
                .build()
            context.applicationContext.imageLoader.enqueue(request)
        }
    }

    @SuppressLint("MissingPermission")
    private fun openCapture(context: Context, allowUnprocessed: Boolean): CaptureSetup? {
        val audioManager = context.getSystemService(AudioManager::class.java)
        val supportsUnprocessed = allowUnprocessed &&
            audioManager?.getProperty(AudioManager.PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED) == "true"

        val sources = buildList {
            if (supportsUnprocessed) {
                add(MediaRecorder.AudioSource.UNPROCESSED to UNPROCESSED_GAIN)
            }
            add(MediaRecorder.AudioSource.VOICE_RECOGNITION to 1.0f)
            add(MediaRecorder.AudioSource.MIC to 1.0f)
        }
        val rates = listOf(RATE_48K, RATE_16K)

        for ((source, gain) in sources) {
            for (rate in rates) {
                val minBuf = AudioRecord.getMinBufferSize(
                    rate,
                    AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_16BIT,
                )
                if (minBuf <= 0) {
                    continue
                }

                // 0.5 s hardware ring buffer keeps startup latency low while preventing overruns.
                val bufferBytes = maxOf(minBuf * 2, rate)
                val recorder = runCatching {
                    AudioRecord(
                        source,
                        rate,
                        AudioFormat.CHANNEL_IN_MONO,
                        AudioFormat.ENCODING_PCM_16BIT,
                        bufferBytes,
                    )
                }.getOrNull() ?: continue

                if (recorder.state == AudioRecord.STATE_INITIALIZED) {
                    Log.i("Shazam", "Opened AudioRecord source=$source rate=$rate gain=$gain buf=$bufferBytes")
                    return CaptureSetup(recorder, rate, source, gain)
                }

                runCatching { recorder.release() }
            }
        }

        return null
    }

    @SuppressLint("MissingPermission")
    suspend fun recognize(
        context: Context,
        onState: (ShazamUiState) -> Unit,
    ) = withContext(Dispatchers.IO) {
        val startedAtMs = System.currentTimeMillis()
        warmConnection()

        val initialSetup: CaptureSetup = openCapture(context, allowUnprocessed = true) ?: run {
            onState(ShazamUiState(ShazamPhase.Error, message = "Microphone unavailable on this device."))
            return@withContext
        }

        val initialSession = NativeShazamSession(initialSetup.sampleRate, initialSetup.inputGain)
        if (!initialSession.isOpen) {
            runCatching { initialSetup.recorder.release() }
            onState(ShazamUiState(ShazamPhase.Error, message = "Could not initialize audio fingerprinter."))
            return@withContext
        }

        val sessionLock = Any()
        val stateLock = Any()
        val sessionRef = AtomicReference(initialSession)
        val recorderRef = AtomicReference(initialSetup.recorder)
        val inFlightCount = AtomicInteger(0)
        val lastLevel = AtomicReference(0.05f)
        val matchedRef = AtomicReference<ShazamMatch?>(null)
        val rateLimitedUntilMs = AtomicLong(0L)
        val activeCalls = CopyOnWriteArrayList<Call>()
        val progressFlow = MutableStateFlow(CaptureProgress())
        val sessionUuid = UUID.randomUUID().toString().uppercase(Locale.US)

        fun emitWhileRunning(state: ShazamUiState) {
            synchronized(stateLock) {
                if (matchedRef.get() == null) {
                    onState(state)
                }
            }
        }

        try {
            emitWhileRunning(ShazamUiState(ShazamPhase.Listening, amplitude = 0.05f, message = "Listening for music…"))

            coroutineScope {
                val captureJob = launch(Dispatchers.IO) {
                    var currentSetup = initialSetup
                    var currentSession = initialSession
                    var deadCheckSamples = 0
                    var sawNonZero = false
                    var loggedFirstAudio = false
                    var chunk = ShortArray(currentSetup.sampleRate / 50)

                    currentSetup.recorder.startRecording()

                    try {
                        while (currentCoroutineContext().isActive && matchedRef.get() == null) {
                            val read = currentSetup.recorder.read(chunk, 0, chunk.size)
                            if (read <= 0) {
                                continue
                            }

                            if (!loggedFirstAudio) {
                                loggedFirstAudio = true
                                Log.i("Shazam", "First audio chunk at +${System.currentTimeMillis() - startedAtMs}ms")
                            }

                            if (!sawNonZero && currentSetup.audioSource == MediaRecorder.AudioSource.UNPROCESSED) {
                                for (i in 0 until read) {
                                    if (chunk[i].toInt() != 0) {
                                        sawNonZero = true
                                        break
                                    }
                                }
                                deadCheckSamples += read

                                if (!sawNonZero && deadCheckSamples >= (currentSetup.sampleRate * DEAD_UNPROCESSED_CHECK_MS) / 1000) {
                                    Log.w("Shazam", "UNPROCESSED audio source produced silence; falling back to standard mic")
                                    val fallback = openCapture(context, allowUnprocessed = false)
                                    if (fallback != null) {
                                        val fallbackSession = NativeShazamSession(fallback.sampleRate, fallback.inputGain)
                                        if (fallbackSession.isOpen) {
                                            runCatching { currentSetup.recorder.stop() }
                                            runCatching { currentSetup.recorder.release() }
                                            synchronized(sessionLock) {
                                                currentSession.close()
                                                currentSetup = fallback
                                                currentSession = fallbackSession
                                                sessionRef.set(fallbackSession)
                                                recorderRef.set(fallback.recorder)
                                            }
                                            chunk = ShortArray(fallback.sampleRate / 50)
                                            sawNonZero = true
                                            fallback.recorder.startRecording()
                                            continue
                                        } else {
                                            runCatching { fallback.recorder.release() }
                                        }
                                    }
                                }
                            }

                            val (rms, sampleMs, peaks) = currentSession.feed(chunk, read)
                            val level = (rms * 5.5f).coerceIn(0f, 1f)
                            lastLevel.set(level)

                            val phase = if (inFlightCount.get() > 0) ShazamPhase.Matching else ShazamPhase.Listening
                            val msg = if (phase == ShazamPhase.Matching) "Matching song…" else "Listening for music…"
                            emitWhileRunning(ShazamUiState(phase, amplitude = level, message = msg))

                            progressFlow.value = CaptureProgress(
                                sampleMs = sampleMs,
                                peakCount = peaks,
                                finished = sampleMs >= MAX_LISTEN_MS,
                            )

                            if (sampleMs >= MAX_LISTEN_MS) {
                                break
                            }
                        }
                    } finally {
                        progressFlow.value = progressFlow.value.copy(finished = true)
                    }
                }

                val matcherJob = launch(Dispatchers.IO) {
                    val semaphore = Semaphore(MAX_IN_FLIGHT_REQUESTS)
                    val requestJobs = CopyOnWriteArrayList<Job>()
                    var checkpointIdx = 0

                    while (currentCoroutineContext().isActive &&
                        matchedRef.get() == null &&
                        checkpointIdx < shazamCheckpoints.size
                    ) {
                        val cp = shazamCheckpoints[checkpointIdx]
                        val progress = progressFlow.first { p ->
                            matchedRef.get() != null || isCheckpointReady(cp, p.sampleMs, p.peakCount) || p.finished
                        }

                        if (matchedRef.get() != null) {
                            break
                        }

                        if (progress.finished && progress.sampleMs < 900) {
                            break
                        }

                        val backoffMs = rateLimitedUntilMs.get() - System.currentTimeMillis()
                        if (backoffMs > 0) {
                            delay(backoffMs)
                            if (matchedRef.get() != null) break
                        }

                        semaphore.acquire()
                        if (matchedRef.get() != null) {
                            semaphore.release()
                            break
                        }

                        checkpointIdx++
                        val exported = synchronized(sessionLock) {
                            sessionRef.get().exportSignature(cp.windowMs)
                        }

                        if (exported == null) {
                            semaphore.release()
                            if (progress.finished) break
                            continue
                        }

                        val (sampleMs, signatureUri) = exported
                        val attemptNum = checkpointIdx
                        val sentAtMs = System.currentTimeMillis()
                        inFlightCount.incrementAndGet()
                        emitWhileRunning(ShazamUiState(ShazamPhase.Matching, amplitude = lastLevel.get(), message = "Matching song…"))

                        val reqJob = launch(Dispatchers.IO) {
                            try {
                                val outcome = queryShazam(
                                    signatureUri = signatureUri,
                                    sampleMs = sampleMs,
                                    sessionUuid = sessionUuid,
                                    activeCalls = activeCalls,
                                    attemptNum = attemptNum,
                                    elapsedStartMs = startedAtMs,
                                    sentAtMs = sentAtMs,
                                )

                                if (outcome.match != null && matchedRef.compareAndSet(null, outcome.match)) {
                                    Log.i("Shazam", "Matched on attempt #$attemptNum in +${System.currentTimeMillis() - startedAtMs}ms")
                                    prefetchNotificationArtwork(context, outcome.match)
                                    progressFlow.value = progressFlow.value.copy(finished = true)
                                    activeCalls.forEach { runCatching { it.cancel() } }
                                    synchronized(stateLock) {
                                        onState(
                                            ShazamUiState(
                                                phase = ShazamPhase.Matched,
                                                amplitude = 0f,
                                                match = outcome.match,
                                                message = "Song identified",
                                            ),
                                        )
                                    }
                                    captureJob.cancel()
                                    ShazamStore.upsert(context, outcome.match)
                                    resolveInBackground(context, outcome.match)
                                } else if (outcome.rateLimited) {
                                    val wait = (outcome.retryMs ?: 2_500).coerceIn(1_500, 4_000).toLong()
                                    rateLimitedUntilMs.set(System.currentTimeMillis() + wait)
                                }
                            } finally {
                                val remaining = inFlightCount.decrementAndGet()
                                semaphore.release()
                                if (remaining == 0 && matchedRef.get() == null && checkpointIdx < shazamCheckpoints.size) {
                                    emitWhileRunning(
                                        ShazamUiState(ShazamPhase.Listening, amplitude = lastLevel.get(), message = "Still listening…"),
                                    )
                                }
                            }
                        }

                        requestJobs.add(reqJob)

                        if (progress.finished) {
                            break
                        }
                    }

                    for (reqJob in requestJobs) {
                        if (matchedRef.get() != null) {
                            reqJob.cancel()
                        } else {
                            reqJob.join()
                        }
                    }

                    captureJob.cancel()
                }

                matcherJob.join()
                captureJob.cancel()
            }

            if (matchedRef.get() == null) {
                onState(ShazamUiState(ShazamPhase.NoMatch, message = "Couldn't recognize the song. Try holding the phone closer."))
            }
        } catch (e: CancellationException) {
            activeCalls.forEach { runCatching { it.cancel() } }
            onState(ShazamUiState(ShazamPhase.Idle))
            throw e
        } catch (e: Exception) {
            activeCalls.forEach { runCatching { it.cancel() } }
            onState(ShazamUiState(ShazamPhase.Error, message = e.message ?: "Recognition failed."))
        } finally {
            activeCalls.forEach { runCatching { it.cancel() } }
            runCatching { recorderRef.get()?.stop() }
            runCatching { recorderRef.get()?.release() }
            synchronized(sessionLock) {
                sessionRef.get()?.close()
            }
        }
    }

    fun resolveInBackground(context: Context, match: ShazamMatch) {
        if (match.spotifyUri.startsWith("spotify:track:")) {
            return
        }

        val appContext = context.applicationContext
        resolveScope.launch {
            val resolved = resolveSpotifyTrack(match)
            if (resolved.spotifyUri != match.spotifyUri || resolved.artwork != match.artwork) {
                ShazamStore.upsert(appContext, resolved)
                ShazamController.updateMatchIfCurrent(resolved)
            }
        }
    }

    suspend fun resolveSpotifyTrack(match: ShazamMatch): ShazamMatch = withContext(Dispatchers.IO) {
        if (match.spotifyUri.startsWith("spotify:track:")) {
            return@withContext match
        }

        val token = NativeCore.accessToken()?.decodeToString()?.trim().orEmpty()
        if (token.isEmpty()) {
            return@withContext match
        }

        val query = listOf(match.title, match.artist).filter(String::isNotBlank).joinToString(" ")
        if (query.isBlank()) {
            return@withContext match
        }

        runCatching {
            val encoded = URLEncoder.encode(query, "UTF-8")
            val request = Request.Builder()
                .url("https://api.spotify.com/v1/search?q=$encoded&type=track&limit=1")
                .header("Authorization", "Bearer $token")
                .get()
                .build()

            client.newCall(request).execute().use { response ->
                val body = response.body?.string().orEmpty()
                if (!response.isSuccessful || body.isBlank()) {
                    return@use match
                }

                val items = JSONObject(body).optJSONObject("tracks")?.optJSONArray("items")
                val track = items?.optJSONObject(0) ?: return@use match
                val id = track.optString("id")
                if (id.length != 22) {
                    return@use match
                }

                val art = match.artwork.ifBlank {
                    track.optJSONObject("album")?.optJSONArray("images")?.optJSONObject(0)?.optString("url").orEmpty()
                }
                match.copy(spotifyUri = "spotify:track:$id", artwork = art)
            }
        }.getOrDefault(match)
    }

    private fun queryShazam(
        signatureUri: String,
        sampleMs: Int,
        sessionUuid: String,
        activeCalls: CopyOnWriteArrayList<Call>,
        attemptNum: Int,
        elapsedStartMs: Long,
        sentAtMs: Long,
    ): ShazamApiOutcome {
        val requestUuid = UUID.randomUUID().toString().uppercase(Locale.US)
        val url = "https://amp.shazam.com/discovery/v5/en/US/android/-/tag/$sessionUuid/$requestUuid" +
            "?sync=true&webv3=true&sampling=true&connected=&shazamapiversion=v3" +
            "&sharehub=true&hubv5minorversion=v5.1&hidelb=true&video=v3"

        val bodyJson = JSONObject()
            .put("timestamp", System.currentTimeMillis())
            .put("context", JSONObject())
            .put("geolocation", JSONObject())
            .put(
                "signature",
                JSONObject()
                    .put("uri", signatureUri)
                    .put("samplems", sampleMs),
            )
            .toString()

        val request = Request.Builder()
            .url(url)
            .post(bodyJson.toRequestBody("application/json; charset=utf-8".toMediaType()))
            .header("User-Agent", "Dalvik/2.1.0 (Linux; U; Android 14; Pixel 8 Build/UQ1A.240205.004)")
            .header("Content-Language", "en_US")
            .build()

        val call = client.newCall(request)
        activeCalls.add(call)
        return try {
            call.execute().use { response ->
                val text = response.body?.string().orEmpty()
                val httpMs = System.currentTimeMillis() - sentAtMs
                val totalMs = System.currentTimeMillis() - elapsedStartMs
                Log.i(
                    "Shazam",
                    "Attempt #$attemptNum HTTP ${response.code} in ${httpMs}ms (t=+${totalMs}ms), sampleMs=$sampleMs, sigLen=${signatureUri.length}, body=${text.take(180)}",
                )
                if (response.code == 429) {
                    val parsed = parseShazamOutcome(text)
                    return parsed.copy(match = null, rateLimited = true)
                }
                if (!response.isSuccessful) {
                    return ShazamApiOutcome()
                }
                parseShazamOutcome(text)
            }
        } catch (err: Exception) {
            if (!call.isCanceled()) {
                Log.e("Shazam", "Attempt #$attemptNum failed: ${err.message}", err)
            }
            ShazamApiOutcome()
        } finally {
            activeCalls.remove(call)
        }
    }
}
