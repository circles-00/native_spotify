package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun DeviceSheet(core: CoreState, setupReady: Boolean, openSetup: () -> Unit, dismiss: () -> Unit) {
    val playback = core.playback
    val current = currentDevice(core)
    val state = rememberModalBottomSheetState(skipPartiallyExpanded = true)

    DisposableEffect(Unit) {
        Core.devicesVisible(true)
        onDispose { Core.devicesVisible(false) }
    }

    ModalBottomSheet(
        onDismissRequest = dismiss,
        sheetState = state,
        containerColor = Palette.sheet,
        contentColor = Palette.text,
    ) {
        LazyColumn(Modifier.navigationBarsPadding(), contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 16.dp)) {
            item {
                Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).background(Palette.tile).padding(16.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        DesktopIcon(if (playback.hasDevice) deviceIcon(current) else BuildConfig.ICON_SPEAKER, 28.dp,
                            if (playback.hasDevice) Palette.accent else Palette.muted)
                        Spacer(Modifier.width(14.dp))
                        Column(Modifier.weight(1f)) {
                            if (!playback.hasDevice) {
                                Text("No active device", fontSize = 15.sp, fontWeight = FontWeight.Bold)
                                Text("Choose a device below to start listening.", fontSize = 13.sp, color = Palette.muted)
                            } else {
                                Text(if (playback.playing) "Playing on" else "Current device", fontSize = 12.sp, color = Palette.muted)
                                Text(deviceName(core, current), fontSize = 16.sp, fontWeight = FontWeight.Bold, color = Palette.accent,
                                    maxLines = 1, overflow = TextOverflow.Ellipsis)
                                if (playback.title.isNotEmpty()) {
                                    Text(listOf(playback.title, playback.artist).filter(String::isNotEmpty).joinToString(" · "),
                                        fontSize = 13.sp, color = Palette.muted, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                }
                            }
                        }
                    }

                    if (playback.hasDevice) {
                        Spacer(Modifier.height(12.dp))
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.Center, verticalAlignment = Alignment.CenterVertically) {
                            IconControl(BuildConfig.ICON_PREVIOUS, "Previous", 20.dp, Palette.text, enabled = playback.canPrevious) {
                                Core.action(BuildConfig.ACTION_PREVIOUS)
                            }
                            Spacer(Modifier.width(16.dp))
                            Box(Modifier.size(48.dp).clip(CircleShape).background(Palette.text)
                                .clickable(role = Role.Button) { Core.action(BuildConfig.ACTION_TOGGLE_PLAYBACK) }
                                .semantics { contentDescription = if (playback.playing) "Pause" else "Play" },
                                contentAlignment = Alignment.Center) {
                                DesktopIcon(if (playback.playing) BuildConfig.ICON_PAUSE else BuildConfig.ICON_PLAY, 20.dp, Palette.body)
                            }
                            Spacer(Modifier.width(16.dp))
                            IconControl(BuildConfig.ICON_NEXT, "Next", 20.dp, Palette.text, enabled = playback.canNext) {
                                Core.action(BuildConfig.ACTION_NEXT)
                            }
                        }
                    }

                    if (playback.canVolume && playback.volume >= 0) {
                        var draft by remember { mutableStateOf<Float?>(null) }
                        val level = draft ?: (playback.volume / 100f)
                        Spacer(Modifier.height(8.dp))
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            DesktopIcon(if (level <= 0f) BuildConfig.ICON_MUTE else BuildConfig.ICON_VOLUME, 18.dp, Palette.muted)
                            Spacer(Modifier.width(12.dp))
                            Box(Modifier.weight(1f)) {
                                ThinSlider(playback.volume / 100f, true, "Volume", { draft = it }) { Core.volume((it * 100).toInt()) }
                            }
                        }
                    }
                }
            }

            item {
                Text("Select another device", Modifier.padding(top = 20.dp, bottom = 8.dp).semantics { heading() },
                    fontSize = 15.sp, fontWeight = FontWeight.Bold, color = Palette.text)
            }

            val others = core.devices.items.filter { it.id != current?.id || !playback.hasDevice }
            val herePlaying = playback.hasDevice && current?.here == true
            val hereListed = others.any { it.here }

            if (!herePlaying && !hereListed) {
                item {
                    DeviceRow(BuildConfig.ICON_PHONE, "This phone",
                        if (setupReady) "Play on this phone" else "Start in-app playback", true) {
                        if (setupReady) Core.transferHere() else openSetup()
                    }
                }
            }

            items(others, key = { it.id }) { device ->
                val detail = when {
                    device.restricted -> "Can't be controlled from this app"
                    device.here -> "This app"
                    else -> "Spotify Connect"
                }
                DeviceRow(deviceIcon(device), if (device.here) "This phone" else device.name, detail, device.canTransfer) {
                    Core.transferTo(device)
                }
            }

            if (others.isEmpty() && herePlaying) {
                item {
                    Text("No other devices found. Open Spotify on a computer, speaker or TV to see it here.",
                        fontSize = 13.sp, color = Palette.muted)
                }
            }

            if (core.engine in setOf(BuildConfig.ENGINE_STARTING, BuildConfig.ENGINE_PAIRING, BuildConfig.ENGINE_READY)) {
                item {
                    TextButton(
                        onClick = {
                            Core.engineStop()
                            dismiss()
                        },
                        modifier = Modifier.padding(top = 12.dp),
                    ) {
                        Text("Stop playing on this phone", color = Palette.muted)
                    }
                }
            }
        }
    }
}

@Composable
private fun DeviceRow(icon: Int, name: String, detail: String, enabled: Boolean, select: () -> Unit) {
    val color = if (enabled) Palette.text else Palette.muted.copy(alpha = 0.5f)

    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).clickable(enabled = enabled, role = Role.Button, onClick = select)
        .padding(vertical = 10.dp, horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        DesktopIcon(icon, 26.dp, color)
        Spacer(Modifier.width(14.dp))
        Column {
            Text(name, fontSize = 15.sp, color = color, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(detail, fontSize = 12.sp, color = Palette.muted, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
    }
}

@Composable
internal fun QueueScreen(core: CoreState, actions: SongActions) {
    val confirmation = rememberActionConfirmation()
    val queue = core.queue
    val playback = core.playback
    val state = rememberLazyListState()
    val jam = core.jam.takeIf { it.active && core.canJam }
    var jamOpen by remember { mutableStateOf(false) }

    DisposableEffect(Unit) {
        Core.queueVisible(true)
        onDispose { Core.queueVisible(false) }
    }

    LazyColumn(state = state, contentPadding = PaddingValues(bottom = 24.dp)) {
        val source = playingFrom(core)

        if (jam != null) {
            item { JamBanner(jam, onClick = { jamOpen = true }, modifier = Modifier.padding(top = 8.dp)) }
        } else if (source.isNotEmpty()) {
            item {
                Row {
                    Text("Playing from ", fontSize = 13.sp, color = Palette.muted)
                    Text(source, fontSize = 13.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
            }
        }

        item { QueueHeading("Now playing") }
        item {
            if (playback.title.isEmpty()) {
                Text("Nothing playing", fontSize = 13.sp, color = Palette.muted)
            } else {
                Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                    Cover(playback.artwork, Icons.Filled.MusicNote, Modifier.size(48.dp), radius = 4.dp)
                    Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                        Text(playback.title, fontSize = 15.sp, color = Palette.accent, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(playback.artist, fontSize = 13.sp, color = Palette.muted, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    if (playback.durationMs > 0) Text(clockText(playback.durationMs), fontSize = 13.sp, color = Palette.muted)
                }
            }
        }

        item {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.weight(1f)) { QueueHeading(if (queue.upcoming > 0) "Next in queue" else "Next up") }

                if (queue.upcoming > 0) {
                    TextButton(
                        onClick = {
                            val title = if (jam != null) "Clear the Jam queue for everyone?" else "Clear the queue?"
                            confirmation.ask(title, "Clear queue") {
                                Core.clearQueue()
                            }
                        },
                    ) {
                        Text("Clear queue", color = Palette.muted)
                    }
                }
            }
        }

        if (queue.total == 0) {
            item { Text("No upcoming tracks returned by Spotify.", fontSize = 13.sp, color = Palette.muted) }
        }

        itemsIndexed(queue.items, key = { index, item -> "${queue.first + index}:${item.id}" }) { index, item ->
            val absolute = queue.first + index
            val queued = absolute < queue.queued

            // The playing context starts after the queued songs, under its own heading.
            if (absolute == queue.upcoming && queue.upcoming > 0) {
                QueueHeading("Next up")
            }

            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.width(3.dp).height(36.dp).clip(RoundedCornerShape(2.dp))
                    .background(if (queued) Palette.accent else Color.Transparent))
                Spacer(Modifier.width(8.dp))
                Box(Modifier.weight(1f)) {
                    SongRow(item, actions) { if (queued) Core.playQueued(it) else Core.playUpcoming(it) }
                }

                jam?.queuedByAt(index)?.let { member ->
                    Box(Modifier.padding(horizontal = 8.dp).semantics { contentDescription = "Queued by ${member.name}" }) {
                        JamAvatar(member, 22.dp)
                    }
                }

                if (queued) {
                    IconControl(BuildConfig.ICON_CLOSE, "Remove ${item.title} from queue", 16.dp, Palette.muted) {
                        confirmation.ask("Remove “${item.title}” from the queue?") {
                            Core.dequeue(item)
                        }
                    }
                }
            }
        }
    }

    if (jamOpen && jam != null) {
        JamSheet(core, dismiss = { jamOpen = false })
    }
}

@Composable
private fun QueueHeading(text: String) {
    Text(text, Modifier.padding(top = 20.dp, bottom = 8.dp).semantics { heading() }, fontSize = 16.sp, fontWeight = FontWeight.Bold)
}
