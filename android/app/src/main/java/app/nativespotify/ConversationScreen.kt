package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Send
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.*
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter

private val messageDate = DateTimeFormatter.ofPattern("MMM d, HH:mm")

@Composable
private fun Bubble(
    message: DirectMessage,
    group: Boolean,
    pending: Boolean,
    media: SharedMedia?,
    open: (SharedMedia) -> Unit,
) {
    val shared = shareKind(message.uri) != null
    Row(Modifier.fillMaxWidth(), horizontalArrangement = if (message.mine) Arrangement.End else Arrangement.Start) {
        Column(
            Modifier.widthIn(max = 290.dp).background(
                if (message.mine) Palette.accentTint else Palette.tile, RoundedCornerShape(18.dp),
            ).padding(horizontal = 14.dp, vertical = 9.dp),
        ) {
            if (group && !message.mine) {
                Text(message.author, color = Palette.accent, fontWeight = FontWeight.Bold, fontSize = 13.sp)
            }

            if (shared) {
                if (media == null) {
                    Box(Modifier.width(218.dp).height(92.dp), contentAlignment = Alignment.Center) {
                        SkeletonRow()
                    }
                } else {
                    SharedCard(media, open)
                }
            }

            if (!shared || message.text.isNotBlank()) {
                Text(message.label, color = Palette.text, fontSize = 16.sp)
            }

            if (pending || message.time > 0) {
                val time = Instant.ofEpochMilli(message.time).atZone(ZoneId.systemDefault()).format(messageDate)
                Text(if (pending) "Sending…" else time, color = Palette.muted, fontSize = 11.sp)
            }
        }
    }
}

@Composable
private fun ConversationSkeleton() {
    val widths = listOf(0.56f, 0.72f, 0.38f, 0.64f, 0.48f, 0.74f, 0.42f)

    Column(
        Modifier.fillMaxWidth().semantics { contentDescription = "Loading conversation" },
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        widths.forEachIndexed { index, width ->
            val outgoing = index % 2 == 1
            val alignment = if (outgoing) Alignment.End else Alignment.Start
            val color = if (outgoing) Palette.accentTint else Palette.tile

            Box(
                Modifier.align(alignment).fillMaxWidth(width)
                    .height(if (width > 0.65f) 72.dp else 48.dp)
                    .background(color, RoundedCornerShape(18.dp)),
            )
        }
    }
}

@Composable
internal fun ColumnScope.ConversationScreen(messages: Messages, chat: Conversation, open: (SharedMedia) -> Unit) {
    var confirm by remember(chat.id) { mutableStateOf(false) }

    MessageStatus(messages)
    LazyColumn(
        Modifier.fillMaxWidth().weight(1f),
        reverseLayout = true,
        contentPadding = PaddingValues(12.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp, Alignment.Bottom),
    ) {
        messages.pending?.let { outgoing ->
            item { Bubble(outgoing, chat.group, true, messages.previews[outgoing.uri], open) }
        }

        items(messages.history.asReversed(), key = { it.id }) {
            Bubble(it, chat.group, false, messages.previews[it.uri], open)
        }

        if (messages.history.isEmpty() && messages.pending == null && messages.error.isEmpty()) {
            item {
                if (messages.loaded) {
                    Text("Start the conversation", color = Palette.muted)
                } else {
                    ConversationSkeleton()
                }
            }
        }
    }

    if (chat.request == 2) {
        Row(Modifier.fillMaxWidth().padding(12.dp), horizontalArrangement = Arrangement.SpaceEvenly) {
            PillButton("Decline", false, enabled = !messages.busy) { confirm = true }
            PillButton("Accept", true, enabled = !messages.busy) { messages.answer(true) }
        }
    } else if (chat.request == 3) {
        Text("Waiting for your request to be accepted", Modifier.padding(16.dp), color = Palette.muted)
    } else {
        Row(Modifier.fillMaxWidth().padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(
                messages.draft, { if (it.encodeToByteArray().size <= 4096) messages.draft = it },
                Modifier.weight(1f), enabled = !messages.busy, placeholder = { Text("Message or Spotify link") },
                maxLines = 4, shape = RoundedCornerShape(24.dp),
            )
            IconButton(
                onClick = { messages.send(spotifyUri(messages.draft)) },
                enabled = !messages.busy && messages.pending == null &&
                    messages.error.isEmpty() && messages.draft.isNotBlank(),
            ) {
                Icon(Icons.AutoMirrored.Filled.Send, "Send", tint = if (messages.draft.isBlank()) Palette.muted else Palette.accent)
            }
        }
    }

    if (confirm) {
        AlertDialog(
            onDismissRequest = { confirm = false },
            title = { Text("Decline message request from ${chat.name}?") },
            confirmButton = {
                TextButton(onClick = {
                    confirm = false
                    messages.answer(false)
                }) { Text("Decline") }
            },
            dismissButton = { TextButton(onClick = { confirm = false }) { Text("Cancel") } },
        )
    }
}
