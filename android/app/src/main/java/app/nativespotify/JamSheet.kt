package app.nativespotify

import android.content.Intent
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.outlined.VolumeUp
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.outlined.AutoAwesome
import androidx.compose.material.icons.outlined.Groups
import androidx.compose.material.icons.outlined.Repeat
import androidx.compose.material.icons.outlined.Settings
import androidx.compose.material.icons.outlined.Shuffle
import androidx.compose.material.icons.outlined.SkipNext
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

internal val CoreState.canJam get() = friends.available && friends.connected

private enum class JamPage { Main, Invite, People, Guests }

// What a Jam confirmation will do; every exit and removal asks first.
private sealed interface JamConfirm {
    data object Exit : JamConfirm
    data object RemoveAll : JamConfirm
    data object ClearQueue : JamConfirm
    data class Remove(val member: Int, val name: String, val revision: Int) : JamConfirm
}

@Composable
internal fun CreateDialogs(
    core: CoreState,
    open: Boolean,
    dismiss: () -> Unit,
    jamOpen: Boolean,
    setJamOpen: (Boolean) -> Unit,
    onAddSongs: (() -> Unit)? = null,
) {
    var playlist by remember(core.session) { mutableStateOf(false) }

    if (open) {
        CreateSheet(
            dismiss = dismiss,
            onPlaylist = { playlist = true },
            active = core.jam.active,
            onJam = if (core.canJam) ({ setJamOpen(true) }) else null,
        )
    }

    if (playlist) {
        CreatePlaylistDialog(
            title = "Create playlist",
            confirmLabel = "Create",
            onConfirm = {
                Core.playlistCreate(it)
                playlist = false
            },
            onDismiss = { playlist = false },
        )
    }

    if (jamOpen && core.canJam) {
        JamSheet(core, dismiss = { setJamOpen(false) }, onAddSongs = onAddSongs)
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun JamSheet(core: CoreState, dismiss: () -> Unit, onAddSongs: (() -> Unit)? = null) {
    val jam = core.jam
    var page by remember(jam.active) { mutableStateOf(JamPage.Main) }
    var confirm by remember(jam.active) { mutableStateOf<JamConfirm?>(null) }

    ModalBottomSheet(
        onDismissRequest = dismiss,
        sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
        containerColor = Palette.sheet,
        contentColor = Palette.text,
    ) {
        if (!jam.active) {
            JamStart(jam)
        } else {
            JamMain(core, open = { page = it }, ask = { confirm = it }, onAddSongs = onAddSongs?.let {
                {
                    dismiss()
                    it()
                }
            })
        }
    }

    if (jam.active && page != JamPage.Main) {
        ModalBottomSheet(onDismissRequest = { page = JamPage.Main }, containerColor = Palette.sheet,
            contentColor = Palette.text) {
            when (page) {
                JamPage.Invite -> JamInvite(jam, back = { page = JamPage.Main })
                JamPage.People -> JamPeople(jam, back = { page = JamPage.Main }, ask = { confirm = it })
                JamPage.Guests -> JamGuestControls(jam, deviceName(core, currentDevice(core)), back = { page = JamPage.Main })
                JamPage.Main -> Unit
            }
        }
    }

    confirm?.let { action ->
        JamConfirmDialog(jam, action, close = { confirm = null })
    }
}

@Composable
private fun JamMain(core: CoreState, open: (JamPage) -> Unit, ask: (JamConfirm) -> Unit, onAddSongs: (() -> Unit)?) {
    val jam = core.jam
    val playback = core.playback
    val queue = core.queue

    Column(Modifier.fillMaxWidth().navigationBarsPadding()) {
        Text(jam.title, Modifier.padding(horizontal = 20.dp), style = MaterialTheme.typography.headlineSmall,
            fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)

        Row(Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 16.dp), verticalAlignment = Alignment.CenterVertically) {
            RoundIcon(Icons.Filled.Add, "Invite friends") { open(JamPage.Invite) }
            Spacer(Modifier.width(4.dp))
            Box(Modifier.clip(CircleShape).clickable(role = Role.Button, onClickLabel = "People in this Jam") {
                open(JamPage.People)
            }.padding(4.dp)) {
                JamFacePile(jam.members, Palette.sheet, size = 40.dp, slots = 4)
            }
            Spacer(Modifier.weight(1f))

            if (jam.owner) {
                RoundIcon(Icons.Outlined.Settings, "Guest controls", outlined = true) { open(JamPage.Guests) }
                Spacer(Modifier.width(12.dp))
            }

            Button(
                enabled = !jam.locked,
                onClick = { ask(JamConfirm.Exit) },
                colors = ButtonDefaults.buttonColors(containerColor = Palette.control, contentColor = Palette.error),
            ) {
                Text(if (jam.owner) "End" else "Leave", fontWeight = FontWeight.Bold)
            }
        }

        HorizontalDivider(color = Palette.border)

        LazyColumn(Modifier.weight(1f, fill = false).heightIn(max = 520.dp), contentPadding = androidx.compose.foundation.layout.PaddingValues(20.dp)) {
            item {
                Text("Queue", fontSize = 22.sp, fontWeight = FontWeight.Bold, modifier = Modifier.semantics { heading() })
                val device = deviceName(core, currentDevice(core))

                if (device.isNotEmpty()) {
                    Row(Modifier.padding(top = 4.dp, bottom = 12.dp), verticalAlignment = Alignment.CenterVertically) {
                        DesktopIcon(BuildConfig.ICON_SPEAKER, 18.dp, Palette.accent)
                        Text(device, Modifier.padding(start = 6.dp), color = Palette.accent, fontSize = 14.sp)
                    }
                }
            }

            item { QueueHeading("Now playing") }
            item {
                if (playback.title.isEmpty()) {
                    Text("Nothing playing", fontSize = 13.sp, color = Palette.muted)
                } else {
                    JamQueueRow(playback.artwork, playback.title, playback.artist, playback.durationMs,
                        playing = true, queuedBy = null)
                }
            }

            item {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.weight(1f)) { QueueHeading(queue.firstHeading) }

                    if (queue.upcoming > 0) {
                        TextButton(enabled = jam.canSteer, onClick = { ask(JamConfirm.ClearQueue) }) {
                            Text("Clear queue", color = Palette.muted)
                        }
                    }
                }
            }

            itemsIndexed(queue.items, key = { index, item -> "${queue.first + index}:${item.id}" }) { index, item ->
                if (queue.startsContext(index)) {
                    QueueHeading("Next up")
                }

                JamQueueRow(item.artwork, item.title, item.detail, item.durationMs,
                    playing = false, queuedBy = jam.queuedByAt(index))
            }

            if (queue.items.isEmpty()) {
                item { Text("Add songs and they'll show up here for everyone.", color = Palette.muted, fontSize = 14.sp) }
            }
        }

        Row(Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 12.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            JamAction(Icons.Outlined.Shuffle, "Shuffle", playback.shuffle, jam.canSteer, Modifier.weight(1f)) {
                Core.action(BuildConfig.ACTION_SHUFFLE)
            }
            JamAction(Icons.Outlined.Repeat, "Repeat", playback.repeat != BuildConfig.REPEAT_OFF, jam.canSteer, Modifier.weight(1f)) {
                Core.action(BuildConfig.ACTION_REPEAT)
            }

            if (onAddSongs != null) {
                JamAction(Icons.Outlined.AutoAwesome, "Add songs", false, true, Modifier.weight(1f), onAddSongs)
            }
        }
    }
}

@Composable
private fun JamQueueRow(artwork: String, title: String, subtitle: String, durationMs: Int,
                        playing: Boolean, queuedBy: JamMember?) {
    Row(Modifier.fillMaxWidth().padding(vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        Cover(artwork, Icons.Filled.MusicNote, Modifier.size(56.dp), radius = 4.dp)
        Column(Modifier.weight(1f).padding(horizontal = 14.dp)) {
            Text(title, fontSize = 16.sp, color = if (playing) Palette.accent else Palette.text, maxLines = 1,
                overflow = TextOverflow.Ellipsis)
            Text(subtitle, fontSize = 14.sp, color = Palette.muted, maxLines = 1, overflow = TextOverflow.Ellipsis)

            if (queuedBy != null && queuedBy.name.isNotBlank()) {
                Text("Added by ${queuedBy.name}", fontSize = 12.sp, color = Palette.muted,
                    maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
        }

        queuedBy?.let {
            Box(Modifier.semantics { contentDescription = "Queued by ${it.name}" }) { JamAvatar(it, 26.dp) }
        }

        if (durationMs > 0) {
            Text(clockText(durationMs), Modifier.padding(start = 8.dp), fontSize = 13.sp, color = Palette.muted)
        }
    }
}

@Composable
private fun JamAction(icon: ImageVector, label: String, on: Boolean, enabled: Boolean, modifier: Modifier, onClick: () -> Unit) {
    Column(
        modifier.clip(RoundedCornerShape(12.dp)).background(Palette.control)
            .clickable(enabled = enabled, role = Role.Button, onClick = onClick).padding(vertical = 14.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        val tint = when {
            !enabled -> Palette.disabled
            on -> Palette.accent
            else -> Palette.text
        }

        Icon(icon, null, Modifier.size(26.dp), tint = tint)
        Text(label, Modifier.padding(top = 6.dp), fontSize = 14.sp, color = tint)
    }
}

@Composable
private fun RoundIcon(icon: ImageVector, label: String, outlined: Boolean = false, onClick: () -> Unit) {
    val shape = CircleShape
    val base = Modifier.size(44.dp).clip(shape)
    val styled = if (outlined) base.border(1.dp, Palette.outline, shape) else base.background(Palette.control)

    Box(styled.clickable(role = Role.Button, onClickLabel = label, onClick = onClick)
        .semantics { contentDescription = label }, contentAlignment = Alignment.Center) {
        Icon(icon, null, Modifier.size(24.dp), tint = Palette.text)
    }
}

@Composable
private fun SheetHeader(title: String, back: () -> Unit) {
    Column {
        Row(Modifier.fillMaxWidth().padding(horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = back) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Back", tint = Palette.text) }
            Text(title, Modifier.weight(1f).padding(end = 48.dp), textAlign = TextAlign.Center, fontSize = 20.sp,
                fontWeight = FontWeight.Bold)
        }
        HorizontalDivider(Modifier.padding(top = 12.dp), color = Palette.border)
    }
}

@Composable
private fun JamInvite(jam: JamInfo, back: () -> Unit) {
    val context = LocalContext.current
    val clipboard = LocalClipboardManager.current
    var copied by remember(jam.link) { mutableStateOf(false) }

    Column(Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).navigationBarsPadding()) {
        SheetHeader("Invite friends", back)
        Column(Modifier.fillMaxWidth().padding(24.dp), horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(16.dp)) {
            JamQrCode(jam, Modifier.size(220.dp))
            Text(
                when {
                    jam.error.isNotEmpty() -> jam.error
                    jam.link.isEmpty() -> "The invite link isn't ready. Try again."
                    else -> "Copy and share the link with your friends, or ask them to scan the QR code."
                },
                color = if (jam.error.isNotEmpty()) Palette.error else Palette.muted,
                textAlign = TextAlign.Center,
            )

            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                if (jam.link.isEmpty()) {
                    Button(enabled = !jam.busy, onClick = { Core.jam(BuildConfig.JAM_REFRESH) },
                        colors = ButtonDefaults.buttonColors(containerColor = Palette.accent, contentColor = Palette.body)) {
                        Text("Try again")
                    }
                } else {
                    OutlinedButton(onClick = {
                        clipboard.setText(AnnotatedString(jam.link))
                        copied = true
                    }) {
                        Text(if (copied) "Copied" else "Copy link", color = Palette.text)
                    }
                    Button(
                        onClick = {
                            val send = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, jam.link)
                            context.startActivity(Intent.createChooser(send, "Invite friends"))
                        },
                        colors = ButtonDefaults.buttonColors(containerColor = Palette.accent, contentColor = Palette.body),
                    ) {
                        Text("Share")
                    }
                }
            }
        }
    }
}

@Composable
private fun JamPeople(jam: JamInfo, back: () -> Unit, ask: (JamConfirm) -> Unit) {
    Column(Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).navigationBarsPadding()) {
        SheetHeader("In this Jam", back)
        Column(Modifier.fillMaxWidth().padding(horizontal = 24.dp, vertical = 16.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            Text("Listen and add songs together in real time, from anywhere.", color = Palette.muted)

            jam.members.forEachIndexed { index, member ->
                Row(verticalAlignment = Alignment.CenterVertically) {
                    JamAvatar(member, 44.dp)
                    Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                        Text(member.name.ifBlank { "Spotify user" }, fontWeight = FontWeight.Bold, maxLines = 1,
                            overflow = TextOverflow.Ellipsis)
                        Text(if (member.host) "Host" else "Guest", fontSize = 13.sp, color = Palette.muted)
                    }

                    if (jam.owner && !member.host) {
                        OutlinedButton(enabled = !jam.locked, onClick = {
                            ask(JamConfirm.Remove(index, member.name.ifBlank { "this guest" }, jam.revision))
                        }) {
                            Text("Remove", color = Palette.text)
                        }
                    }
                }
            }

            if (jam.owner && jam.members.any { !it.host }) {
                TextButton(enabled = !jam.locked, onClick = { ask(JamConfirm.RemoveAll) }) {
                    Text("Remove all guests", color = Palette.error)
                }
            }

            Text("People in the Jam can see your username and profile picture.", fontSize = 13.sp, color = Palette.muted)
        }
    }
}

@Composable
private fun JamGuestControls(jam: JamInfo, device: String, back: () -> Unit) {
    Column(Modifier.fillMaxWidth().navigationBarsPadding()) {
        SheetHeader("Guest controls", back)
        Column(Modifier.fillMaxWidth().padding(24.dp), verticalArrangement = Arrangement.spacedBy(20.dp)) {
            // NOTE: Playback control comes first, matching the desktop Jam panel.
            GuestSwitch(Icons.Outlined.SkipNext, "Play, pause, and skip tracks", !jam.queueOnly, !jam.locked) {
                Core.jam(if (it) BuildConfig.JAM_ALLOW_PLAYBACK else BuildConfig.JAM_QUEUE_ONLY)
            }

            if (jam.volumeAvailable) {
                GuestSwitch(Icons.AutoMirrored.Outlined.VolumeUp,
                    if (device.isNotEmpty()) "Change the volume on $device" else "Change the volume",
                    jam.volumeAllowed, !jam.locked) {
                    Core.jam(if (it) BuildConfig.JAM_ALLOW_VOLUME else BuildConfig.JAM_BLOCK_VOLUME)
                }
            }

            Text("Anyone in the Jam can add songs to the queue.", color = Palette.muted, fontSize = 15.sp)
        }
    }
}

@Composable
private fun GuestSwitch(icon: ImageVector, label: String, checked: Boolean, enabled: Boolean, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Icon(icon, null, Modifier.size(28.dp), tint = Palette.text)
        // One line, as on desktop; a long device name is cut short rather than wrapping.
        Text(label, Modifier.weight(1f).padding(horizontal = 16.dp), fontSize = 16.sp, maxLines = 1,
            overflow = TextOverflow.Ellipsis)
        Switch(
            checked = checked,
            enabled = enabled,
            onCheckedChange = onChange,
            colors = SwitchDefaults.colors(checkedTrackColor = Palette.accent, checkedThumbColor = Palette.body),
        )
    }
}

@Composable
private fun JamConfirmDialog(jam: JamInfo, action: JamConfirm, close: () -> Unit) {
    val (title, body, confirm) = when (action) {
        JamConfirm.Exit -> if (jam.owner) {
            Triple("End the Jam for everyone?", "You'll no longer be listening together, and the queue will be cleared.", "End Jam")
        } else {
            Triple("Leave the Jam?", "You'll no longer be listening together, and your queue will be cleared.", "Leave Jam")
        }
        JamConfirm.RemoveAll -> Triple("Remove all guests?", "Everyone else leaves the Jam. It keeps playing for you.", "Remove all")
        JamConfirm.ClearQueue -> Triple("Clear the Jam queue?", "Every song added to the Jam queue will be removed for everyone.", "Clear")
        is JamConfirm.Remove -> Triple("Remove ${action.name} from the Jam?",
            "They'll stop listening with you. They can join again with a new invite.", "Remove")
    }

    AlertDialog(
        onDismissRequest = close,
        containerColor = Palette.sheet,
        title = { Text(title, color = Palette.text) },
        text = { Text(body, color = Palette.muted) },
        confirmButton = {
            TextButton(onClick = {
                close()

                when (action) {
                    JamConfirm.Exit -> Core.jam(BuildConfig.JAM_EXIT)
                    JamConfirm.RemoveAll -> Core.jam(BuildConfig.JAM_REMOVE_ALL)
                    JamConfirm.ClearQueue -> Core.clearQueue()
                    is JamConfirm.Remove -> Core.jamRemove(action.member, action.revision)
                }
            }) { Text(confirm, color = Palette.error) }
        },
        dismissButton = {
            TextButton(onClick = close) { Text("Cancel", color = Palette.text) }
        },
    )
}

@Composable
private fun JamStart(jam: JamInfo) {
    Column(
        Modifier.fillMaxWidth().navigationBarsPadding().padding(24.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Icon(Icons.Outlined.Groups, null, Modifier.size(48.dp), tint = Palette.accent)
        Text("Listen together", style = MaterialTheme.typography.headlineSmall)
        Text(
            when {
                jam.busy -> "Connecting to Spotify\u2026"
                jam.error.isNotEmpty() -> jam.error
                else -> "Start a Jam with Spotify Premium."
            },
            color = Palette.muted,
            textAlign = TextAlign.Center,
        )

        if (!jam.busy) {
            Button(
                colors = ButtonDefaults.buttonColors(containerColor = Palette.accent, contentColor = Palette.body),
                onClick = { Core.jam(BuildConfig.JAM_START) },
            ) {
                Text("Start a Jam")
            }
        }
    }
}
