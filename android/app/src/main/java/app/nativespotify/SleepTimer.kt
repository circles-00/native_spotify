package app.nativespotify

import android.os.SystemClock
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Bedtime
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.outlined.Schedule
import androidx.compose.material.icons.outlined.Tune
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch

internal class SleepTimer(
    private val scope: CoroutineScope,
    private val now: () -> Long = SystemClock::elapsedRealtime,
    private val wait: suspend (Long) -> Unit = { delay(it) },
    private val pause: () -> Unit,
) {
    private val activeDeadline = MutableStateFlow<Long?>(null)
    val deadline = activeDeadline.asStateFlow()
    private var countdown: Job? = null
    private var generation = 0L

    @Synchronized
    fun start(hours: Int, minutes: Int): Boolean {
        val duration = sleepTimerDuration(hours, minutes) ?: return false
        cancel()
        val ticket = generation
        val deadlineMs = now() + duration
        activeDeadline.value = deadlineMs
        countdown = scope.launch {
            var remaining = deadlineMs - now()
            while (remaining > 0) {
                wait(remaining)
                remaining = deadlineMs - now()
            }

            synchronized(this@SleepTimer) {
                if (generation == ticket) {
                    activeDeadline.value = null
                    countdown = null
                    pause()
                }
            }
        }
        return true
    }

    @Synchronized
    fun cancel() {
        ++generation
        countdown?.cancel()
        countdown = null
        activeDeadline.value = null
    }
}

internal fun sleepTimerDuration(hours: Int, minutes: Int): Long? =
    if (hours in 0..23 && minutes in 0..59 && hours + minutes > 0) (hours * 60L + minutes) * 60_000 else null

private data class SleepPreset(val label: String, val hours: Int, val minutes: Int)

private val sleepPresets = listOf(
    SleepPreset("5 minutes", 0, 5),
    SleepPreset("10 minutes", 0, 10),
    SleepPreset("15 minutes", 0, 15),
    SleepPreset("30 minutes", 0, 30),
    SleepPreset("45 minutes", 0, 45),
    SleepPreset("1 hour", 1, 0),
)

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun SleepTimerDialog(timer: SleepTimer, dismiss: () -> Unit) {
    val deadline by timer.deadline.collectAsState()
    val seconds by produceState(0L, deadline) {
        val end = deadline ?: return@produceState
        do {
            value = ((end - SystemClock.elapsedRealtime() + 999) / 1000).coerceAtLeast(0)
            if (value == 0L) break
            delay(1000)
        } while (true)
    }
    var customOpen by rememberSaveable { mutableStateOf(false) }
    var hours by rememberSaveable { mutableStateOf("0") }
    var minutes by rememberSaveable { mutableStateOf("20") }
    val hourCount = hours.toIntOrNull() ?: 0
    val minuteCount = minutes.toIntOrNull() ?: 0

    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val scope = rememberCoroutineScope()

    fun closeAfter(action: () -> Unit) {
        scope.launch { sheetState.hide() }.invokeOnCompletion {
            action()
            dismiss()
        }
    }

    ModalBottomSheet(
        onDismissRequest = dismiss,
        sheetState = sheetState,
        containerColor = Palette.sheet,
        contentColor = Palette.text,
        shape = RoundedCornerShape(topStart = 20.dp, topEnd = 20.dp),
        dragHandle = {
            Box(
                Modifier
                    .padding(top = 12.dp, bottom = 6.dp)
                    .width(36.dp)
                    .height(4.dp)
                    .clip(CircleShape)
                    .background(Palette.muted.copy(alpha = 0.45f)),
            )
        },
    ) {
        Column(
            Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .navigationBarsPadding()
                .padding(bottom = 16.dp),
        ) {
            Row(
                Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 20.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Box(
                    Modifier
                        .size(40.dp)
                        .clip(CircleShape)
                        .background(Palette.selected),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(Icons.Filled.Bedtime, contentDescription = null, tint = Palette.accent, modifier = Modifier.size(20.dp))
                }
                Column(Modifier.weight(1f)) {
                    Text("Sleep timer", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold, color = Palette.text)
                    Text("Stop audio automatically", style = MaterialTheme.typography.bodySmall, color = Palette.muted)
                }
            }

            if (deadline != null) {
                val clock = if (seconds >= 3600) {
                    "%d:%02d:%02d".format(seconds / 3600, seconds / 60 % 60, seconds % 60)
                } else {
                    "%d:%02d".format(seconds / 60, seconds % 60)
                }
                Row(
                    Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 20.dp, vertical = 6.dp)
                        .clip(RoundedCornerShape(12.dp))
                        .background(Palette.selected)
                        .padding(horizontal = 14.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Icon(Icons.Outlined.Schedule, contentDescription = null, tint = Palette.accent, modifier = Modifier.size(20.dp))
                    Spacer(Modifier.width(10.dp))
                    Text(
                        "Pausing in $clock",
                        Modifier.weight(1f),
                        style = MaterialTheme.typography.bodyMedium,
                        fontWeight = FontWeight.SemiBold,
                        color = Palette.accent,
                    )
                    TextButton(onClick = { closeAfter { timer.cancel() } }) {
                        Icon(Icons.Filled.Close, contentDescription = null, tint = Palette.text, modifier = Modifier.size(16.dp))
                        Spacer(Modifier.width(4.dp))
                        Text("Turn off", color = Palette.text, style = MaterialTheme.typography.labelLarge)
                    }
                }
            }

            HorizontalDivider(color = Palette.border.copy(alpha = 0.45f), modifier = Modifier.padding(vertical = 8.dp))

            sleepPresets.forEach { preset ->
                Row(
                    Modifier
                        .fillMaxWidth()
                        .height(52.dp)
                        .pressable(label = preset.label) {
                            closeAfter { timer.start(preset.hours, preset.minutes) }
                        }
                        .padding(horizontal = 20.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(
                        preset.label,
                        fontSize = 16.sp,
                        fontWeight = FontWeight.Medium,
                        color = Palette.text,
                    )
                }
            }

            HorizontalDivider(color = Palette.border.copy(alpha = 0.4f), modifier = Modifier.padding(vertical = 6.dp))

            Row(
                Modifier
                    .fillMaxWidth()
                    .height(52.dp)
                    .pressable(label = "Custom duration") { customOpen = !customOpen }
                    .padding(horizontal = 20.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                Icon(Icons.Outlined.Tune, contentDescription = null, tint = Palette.muted, modifier = Modifier.size(22.dp))
                Text(
                    "Custom duration",
                    Modifier.weight(1f),
                    fontSize = 15.sp,
                    fontWeight = FontWeight.Medium,
                    color = Palette.text,
                )
            }

            AnimatedVisibility(visible = customOpen) {
                Column(
                    Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 20.dp, vertical = 8.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    val keyboard = KeyboardOptions(keyboardType = KeyboardType.Number)
                    val fieldColors = OutlinedTextFieldDefaults.colors(
                        focusedBorderColor = Palette.accent,
                        unfocusedBorderColor = Palette.border,
                        focusedTextColor = Palette.text,
                        unfocusedTextColor = Palette.text,
                        focusedLabelColor = Palette.accent,
                        unfocusedLabelColor = Palette.muted,
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        OutlinedTextField(
                            value = hours,
                            onValueChange = { hours = it.filter(Char::isDigit).take(2) },
                            modifier = Modifier.weight(1f),
                            label = { Text("Hours") },
                            singleLine = true,
                            keyboardOptions = keyboard,
                            isError = hourCount > 23,
                            colors = fieldColors,
                        )
                        OutlinedTextField(
                            value = minutes,
                            onValueChange = { minutes = it.filter(Char::isDigit).take(2) },
                            modifier = Modifier.weight(1f),
                            label = { Text("Minutes") },
                            singleLine = true,
                            keyboardOptions = keyboard,
                            isError = minuteCount > 59,
                            colors = fieldColors,
                        )
                    }
                    PillButton(
                        label = if (deadline == null) "Start custom timer" else "Update timer",
                        filled = true,
                        enabled = sleepTimerDuration(hourCount, minuteCount) != null,
                        modifier = Modifier.fillMaxWidth(),
                        onClick = {
                            if (sleepTimerDuration(hourCount, minuteCount) != null) {
                                closeAfter { timer.start(hourCount, minuteCount) }
                            }
                        },
                    )
                }
            }
        }
    }
}
