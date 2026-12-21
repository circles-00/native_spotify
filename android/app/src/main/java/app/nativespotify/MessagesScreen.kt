package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowRight
import androidx.compose.material.icons.outlined.EditNote
import androidx.compose.material.icons.outlined.Groups
import androidx.compose.material.icons.outlined.History
import androidx.compose.material.icons.outlined.Person
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.key
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import coil.compose.AsyncImage
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter

private val shortDate = DateTimeFormatter.ofPattern("MMM d")

@Composable
private fun ComposeButton(onClick: () -> Unit) {
    IconButton(onClick = onClick) {
        Icon(Icons.Outlined.EditNote, "New message", Modifier.size(30.dp), tint = Palette.muted)
    }
}

@Composable
internal fun MessagesDrawer(
    messages: Messages,
    friends: FriendsInfo,
    show: (Conversation?, Boolean) -> Unit,
) {
    Row(Modifier.fillMaxWidth().padding(start = 16.dp, end = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        Row(
            Modifier.weight(1f).height(52.dp).pressable(label = "Messages") { show(null, false) },
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text("Messages", fontSize = 20.sp, fontWeight = FontWeight.Bold, color = Palette.text)
            Icon(Icons.AutoMirrored.Filled.KeyboardArrowRight, null, Modifier.padding(start = 4.dp), tint = Palette.text)
        }
        ComposeButton { show(null, true) }
    }

    MessageStatus(messages)

    messages.chats.take(3).forEach { chat ->
        ConversationRow(chat, friends) { show(chat, false) }
    }

    MessageAction("New message", Icons.Outlined.EditNote) { show(null, true) }
}

@Composable
internal fun MessagesScreen(
    messages: Messages,
    friends: FriendsInfo,
    profile: CoreProfile,
    back: () -> Unit,
    open: (SharedMedia) -> Unit,
) {
    val inboxScroll = rememberLazyListState()
    val active = messages.chat
    val compose = messages.composer
    val inbox = active == null && compose == null

    Column(Modifier.fillMaxSize().background(Palette.body).imePadding()) {
        if (active != null && friends.connected) {
            ConversationHeader(messages, active, friends, back)

            key(active.id) {
                val pages = rememberSaveableStateHolder()
                pages.SaveableStateProvider(messages.sharesVisible) {
                    if (messages.sharesVisible) {
                        SharesPage(messages, active, profile, friends, open)
                    } else {
                        ConversationScreen(messages, active, open)
                    }
                }
            }
            return@Column
        }

        Box(Modifier.fillMaxWidth().background(Palette.tile).statusBarsPadding().height(56.dp)) {
            IconButton(onClick = back, modifier = Modifier.align(Alignment.CenterStart)) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, "Back", tint = Palette.text)
            }
            Text(
                compose ?: active?.name ?: "Messages",
                Modifier.align(Alignment.Center).padding(horizontal = 56.dp),
                color = Palette.text, fontSize = 17.sp, fontWeight = FontWeight.Bold,
                maxLines = 1, overflow = TextOverflow.Ellipsis,
            )

            if (inbox && friends.connected) {
                Box(Modifier.align(Alignment.CenterEnd)) {
                    ComposeButton { messages.open(compose = "New message") }
                }
            }
        }

        when {
            !friends.connected -> Text("Connect Spotify in Settings to use Messages.", Modifier.padding(16.dp))
            compose != null -> RecipientPicker(messages, friends, compose == "Create group")
            else -> LazyColumn(state = inboxScroll, contentPadding = PaddingValues(vertical = 12.dp)) {
                item {
                    MessageAction("Create group", Icons.Outlined.Groups) { messages.open(compose = "Create group") }
                    MessageStatus(messages)
                }

                items(messages.chats, key = { it.id }) { chat ->
                    ConversationRow(chat, friends) { messages.open(chat) }
                }
            }
        }
    }
}

@Composable
internal fun MessageStatus(messages: Messages) {
    when {
        messages.error.isNotEmpty() -> Column(Modifier.padding(horizontal = 16.dp, vertical = 8.dp)) {
            Text(messages.error, color = Palette.muted, fontSize = 14.sp)

            if (messages.composer == null) {
                PillButton("Refresh", false, onClick = messages::retry)
            }
        }
        !messages.loaded && messages.composer == null && messages.chat == null && messages.chats.isEmpty() ->
            Column(Modifier.padding(horizontal = 16.dp)) {
                repeat(3) { SkeletonRow(circle = true) }
            }
        messages.loaded && messages.chat == null && messages.composer == null && messages.chats.isEmpty() ->
            Text("No conversations yet", Modifier.padding(16.dp), color = Palette.muted)
    }
}

@Composable
private fun MessageAction(title: String, icon: ImageVector, onClick: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().pressable(label = title, onClick = onClick).padding(horizontal = 16.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Box(Modifier.size(48.dp).background(Palette.control, CircleShape), contentAlignment = Alignment.Center) {
            Icon(icon, null, Modifier.size(26.dp), tint = Palette.text)
        }
        Text(title, color = Palette.text, fontSize = 16.sp)
    }
}

@Composable
private fun ConversationRow(chat: Conversation, friends: FriendsInfo, onClick: () -> Unit) {
    val activity = chat.activity(friends.items)
    val image = chat.image.ifBlank { activity?.userImage.orEmpty() }
    val name = activity?.userName?.takeIf { it.isNotBlank() } ?: chat.name
    val date = chat.last?.time?.takeIf { it > 0 }?.let {
        " • " + Instant.ofEpochMilli(it).atZone(ZoneId.systemDefault()).format(shortDate)
    }.orEmpty()

    Row(
        Modifier.fillMaxWidth().pressable(label = name, onClick = onClick).padding(horizontal = 16.dp, vertical = 9.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(48.dp).clip(CircleShape).background(Palette.control), contentAlignment = Alignment.Center) {
            Icon(if (chat.group) Icons.Outlined.Groups else Icons.Outlined.Person, null, tint = Palette.muted)

            if (image.isNotBlank()) {
                AsyncImage(image, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
            }
        }
        Column(Modifier.weight(1f)) {
            Text(name, fontSize = 15.sp, fontWeight = if (chat.unread) FontWeight.Bold else FontWeight.Medium,
                color = Palette.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Row {
                Text(chat.preview, Modifier.weight(1f, fill = false), fontSize = 14.sp,
                    color = if (chat.unread) Palette.text else Palette.muted, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(date, fontSize = 14.sp, color = Palette.muted, maxLines = 1)
            }

            if (activity != null && activity.trackName.isNotBlank()) {
                Row(Modifier.padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                    Icon(Icons.Outlined.History, null, Modifier.size(16.dp), tint = Palette.muted)
                    Text(listOf(activity.trackName, activity.artistName).filter(String::isNotBlank).joinToString(" · "),
                        Modifier.padding(start = 4.dp), fontSize = 14.sp, color = Palette.muted,
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
            }
        }

        if (chat.unread) {
            Box(Modifier.size(8.dp).background(Palette.accent, CircleShape))
        }
    }
}
