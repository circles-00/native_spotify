package app.nativespotify

import java.time.ZonedDateTime
import java.time.format.DateTimeFormatter

internal const val SHAZAM_LISTEN_MS = 13_200
internal const val SHAZAM_LAST_SEND_MS = 18_000L

private const val MISS_DELAY_MS = 3_000

internal data class ShazamCheckpoint(
    val minMs: Int,
    val forceMs: Int,
    val minPeaks: Int,
    val windowMs: Int,
    private val latestMs: Int = SHAZAM_LISTEN_MS,
) {
    // After backoff, use the full recording if finished or skip a late intermediate check.
    fun exportWindowMs(sampleMs: Int, finished: Boolean): Int? = when {
        finished -> 0
        sampleMs > latestMs -> null
        else -> windowMs
    }
}

internal val shazamCheckpoints = listOf(
    ShazamCheckpoint(minMs = 1_150, forceMs = 1_350, minPeaks = 10, windowMs = 0),
    ShazamCheckpoint(minMs = 4_150, forceMs = 4_350, minPeaks = 1, windowMs = 8_000),
    ShazamCheckpoint(
        minMs = 7_150,
        forceMs = 7_350,
        minPeaks = 1,
        windowMs = 8_000,
        latestMs = SHAZAM_LISTEN_MS - MISS_DELAY_MS,
    ),
    ShazamCheckpoint(minMs = SHAZAM_LISTEN_MS, forceMs = SHAZAM_LISTEN_MS, minPeaks = 1, windowMs = 0),
)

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

internal fun retryAfterMs(header: String?, nowMs: Long): Long {
    val value = header?.trim() ?: return 0L

    value.toLongOrNull()?.let { seconds ->
        return seconds.coerceIn(0L, Long.MAX_VALUE / 1000) * 1000
    }

    val date = runCatching {
        ZonedDateTime.parse(value, DateTimeFormatter.RFC_1123_DATE_TIME).toInstant().toEpochMilli()
    }.getOrNull() ?: return 0L

    return (date - nowMs).coerceAtLeast(0L)
}

// Shared across sessions. The caller serializes requests and uses elapsed time for deadlines.
internal class ShazamTiming {
    private var nextAllowedMs = 0L
    private var limited = false

    fun waitMs(nowMs: Long): Long = (nextAllowedMs - nowMs).coerceAtLeast(0L)

    fun isLimited(nowMs: Long): Boolean = limited && waitMs(nowMs) > 0

    fun record(outcome: ShazamApiOutcome, nowMs: Long) {
        limited = outcome.rateLimited

        val minimum = when {
            limited -> 30_000L
            outcome.match != null -> 0L
            else -> MISS_DELAY_MS.toLong()
        }

        val wait = maxOf(minimum, outcome.retryMs?.toLong() ?: 0L, outcome.retryAfterMs)
        nextAllowedMs = nowMs + wait.coerceAtMost(Long.MAX_VALUE - nowMs)
    }
}
