package app.nativespotify

import android.annotation.SuppressLint
import android.content.Context
import android.media.AudioFormat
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
import java.util.concurrent.TimeUnit
import kotlin.math.sqrt
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.withContext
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

/** Formats date group labels ("Today", "Yesterday", or "MMM d, yyyy") and groups matches newest-first. */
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

/** Parses a Shazam discovery/v5 JSON response into a [ShazamMatch], or null if no match. */
internal fun parseShazamResponse(json: String, nowMs: Long = System.currentTimeMillis()): ShazamMatch? {
    val root = runCatching { JSONObject(json) }.getOrNull() ?: return null
    val track = root.optJSONObject("track") ?: return null
    val title = track.optString("title").trim()

    if (title.isEmpty()) {
        return null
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
    return ShazamMatch(
        id = "$id-$nowMs",
        title = title,
        artist = artist,
        album = album,
        artwork = artwork,
        spotifyUri = spotifyUri,
        timestampMs = nowMs,
    )
}

/** Local persistent library of identified songs, stored in app-private storage. */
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

    fun add(context: Context, match: ShazamMatch) {
        ensureLoaded(context)
        val updated = (listOf(match) + mutableHistory.value).take(MAX_ITEMS)
        mutableHistory.value = updated
        save(context, updated)
    }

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
            File(context.filesDir, FILE_NAME).writeText(arr.toString())
        }
    }
}

/** Captures 16 kHz mono audio, generates C17 Shazam signatures, and queries Shazam discovery. */
internal object ShazamRecognizer {
    private const val SAMPLE_RATE = 16_000
    private const val MAX_SECONDS = 11
    private val checkMarks = listOf(4 * SAMPLE_RATE, 7 * SAMPLE_RATE, 10 * SAMPLE_RATE)

    private val client = OkHttpClient.Builder()
        .connectTimeout(6, TimeUnit.SECONDS)
        .readTimeout(10, TimeUnit.SECONDS)
        .callTimeout(12, TimeUnit.SECONDS)
        .build()

    @SuppressLint("MissingPermission")
    suspend fun recognize(
        context: Context,
        onState: (ShazamUiState) -> Unit,
    ) = withContext(Dispatchers.IO) {
        val minBuf = AudioRecord.getMinBufferSize(
            SAMPLE_RATE,
            AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT,
        )

        if (minBuf <= 0) {
            onState(ShazamUiState(ShazamPhase.Error, message = "Microphone unavailable on this device."))
            return@withContext
        }

        val recorder = AudioRecord(
            MediaRecorder.AudioSource.MIC,
            SAMPLE_RATE,
            AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT,
            maxOf(minBuf * 2, SAMPLE_RATE / 2),
        )

        if (recorder.state != AudioRecord.STATE_INITIALIZED) {
            recorder.release()
            onState(ShazamUiState(ShazamPhase.Error, message = "Could not initialize microphone."))
            return@withContext
        }

        val totalBuffer = ShortArray(SAMPLE_RATE * MAX_SECONDS)
        val chunk = ShortArray(800) // 50ms chunks for responsive live amplitude
        var collected = 0
        var nextCheckIdx = 0

        try {
            recorder.startRecording()
            onState(ShazamUiState(ShazamPhase.Listening, amplitude = 0.05f, message = "Listening for music…"))

            while (currentCoroutineContext().isActive && collected < totalBuffer.size) {
                val read = recorder.read(chunk, 0, minOf(chunk.size, totalBuffer.size - collected))

                if (read <= 0) {
                    continue
                }

                System.arraycopy(chunk, 0, totalBuffer, collected, read)
                collected += read

                var sumSq = 0.0
                for (i in 0 until read) {
                    val v = chunk[i].toDouble() / 32768.0
                    sumSq += v * v
                }
                val rms = sqrt(sumSq / read).toFloat()
                val level = (rms * 5.5f).coerceIn(0f, 1f)
                onState(ShazamUiState(ShazamPhase.Listening, amplitude = level, message = "Listening for music…"))

                if (nextCheckIdx < checkMarks.size && collected >= checkMarks[nextCheckIdx]) {
                    nextCheckIdx++
                    onState(ShazamUiState(ShazamPhase.Matching, amplitude = level, message = "Matching song…"))
                    val slice = totalBuffer.copyOf(collected)
                    val rawMatch = queryShazam(slice)

                    if (rawMatch != null) {
                        val match = resolveSpotifyTrack(rawMatch)
                        ShazamStore.add(context, match)
                        onState(ShazamUiState(ShazamPhase.Matched, amplitude = 0f, match = match, message = "Song identified"))
                        return@withContext
                    }

                    if (nextCheckIdx < checkMarks.size) {
                        onState(ShazamUiState(ShazamPhase.Listening, amplitude = level, message = "Still listening…"))
                    }
                }
            }

            onState(ShazamUiState(ShazamPhase.NoMatch, message = "Couldn't recognize the song. Try holding the phone closer."))
        } catch (e: CancellationException) {
            onState(ShazamUiState(ShazamPhase.Idle))
            throw e
        } catch (e: Exception) {
            onState(ShazamUiState(ShazamPhase.Error, message = e.message ?: "Recognition failed."))
        } finally {
            runCatching { recorder.stop() }
            runCatching { recorder.release() }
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

    private fun queryShazam(pcm: ShortArray): ShazamMatch? {
        val signatureUri = NativeCore.shazamSignature(pcm)
        if (signatureUri == null) {
            Log.w("Shazam", "shazamSignature returned null for ${pcm.size} samples")
            return null
        }
        val sampleMs = (pcm.size * 1000L) / SAMPLE_RATE
        val uuid1 = UUID.randomUUID().toString().uppercase(Locale.US)
        val uuid2 = UUID.randomUUID().toString().uppercase(Locale.US)
        val url = "https://amp.shazam.com/discovery/v5/en/US/android/-/tag/$uuid1/$uuid2" +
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

        return runCatching {
            client.newCall(request).execute().use { response ->
                val text = response.body?.string().orEmpty()
                Log.i("Shazam", "HTTP ${response.code}, sigLen=${signatureUri.length}, body=${text.take(240)}")
                if (!response.isSuccessful) return null
                parseShazamResponse(text)
            }
        }.onFailure { err ->
            Log.e("Shazam", "Request failed: ${err.message}", err)
        }.getOrNull()
    }
}
