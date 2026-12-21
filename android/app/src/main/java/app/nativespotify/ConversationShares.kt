package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.SwapVert
import androidx.compose.material.icons.outlined.History
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import coil.compose.AsyncImage
import java.time.Instant
import java.time.Year
import java.time.ZoneId
import java.time.format.DateTimeFormatter

@Composable
internal fun ConversationHeader(messages: Messages, chat: Conversation, friends: FriendsInfo, back: () -> Unit) {
    val activity = chat.activity(friends.items)

    Column(Modifier.fillMaxWidth().background(Palette.tile).statusBarsPadding()) {
        Row(Modifier.fillMaxWidth().heightIn(min = 58.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = back) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, "Back", tint = Palette.text)
            }
            FriendAvatar(chat.image.ifBlank { activity?.userImage.orEmpty() }, false, 34.dp, Palette.tile)
            Column(Modifier.weight(1f).padding(horizontal = 10.dp)) {
                Text(activity?.userName?.takeIf { it.isNotBlank() } ?: chat.name,
                    color = Palette.text, fontWeight = FontWeight.Bold, fontSize = 17.sp,
                    maxLines = 1, overflow = TextOverflow.Ellipsis)

                if (activity != null && activity.trackName.isNotBlank()) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Outlined.History, null, Modifier.size(15.dp), tint = Palette.muted)
                        Text(listOf(activity.trackName, activity.artistName).filter(String::isNotBlank).joinToString(" · "),
                            Modifier.padding(start = 4.dp), color = Palette.muted, fontSize = 14.sp,
                            maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                }
            }
        }

        Row(Modifier.padding(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(28.dp)) {
            listOf("Messages", "Shares").forEachIndexed { index, name ->
                val selected = messages.sharesVisible == (index == 1)
                Column(
                    Modifier.width(IntrinsicSize.Max).pressable(label = name) { messages.sharesVisible = index == 1 },
                ) {
                    Text(name, Modifier.padding(vertical = 12.dp), fontWeight = FontWeight.Bold,
                        fontSize = 14.sp, color = if (selected) Palette.text else Palette.muted)

                    if (selected) {
                        Box(Modifier.fillMaxWidth().height(3.dp).background(Palette.accent, CircleShape))
                    }
                }
            }
        }
    }
}

@Composable
private fun SharedCover(media: SharedMedia, modifier: Modifier) {
    val icon: ImageVector = media.item()?.let(::fallbackIcon) ?: Icons.Filled.MusicNote
    Cover(media.artwork, icon, modifier, radius = if (media.kind == ShareKind.ARTIST) 50.dp else 5.dp)
}

@Composable
internal fun SharedCard(media: SharedMedia, open: (SharedMedia) -> Unit) {
    Column(
        Modifier.width(218.dp).clip(RoundedCornerShape(12.dp)).background(Palette.chrome)
            .pressable(label = media.title.ifBlank { media.kind.label }) { open(media) }.padding(10.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Box {
            SharedCover(media, Modifier.fillMaxWidth().aspectRatio(1f))

            if (media.playable) {
                Box(Modifier.align(Alignment.BottomEnd).padding(8.dp).size(42.dp).background(Palette.text, CircleShape),
                    contentAlignment = Alignment.Center) {
                    Icon(Icons.Filled.PlayArrow, "Play", Modifier.size(28.dp), tint = Palette.body)
                }
            }
        }

        Text(media.title.ifBlank { media.kind.label }, color = Palette.text, fontWeight = FontWeight.Bold,
            fontSize = 16.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
        Text(media.caption, color = Palette.muted, fontSize = 13.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

private val monthFormat = DateTimeFormatter.ofPattern("MMMM yyyy")
private val dayFormat = DateTimeFormatter.ofPattern("MMMM d")
private val fullDateFormat = DateTimeFormatter.ofPattern("MMMM d, yyyy")

@Composable
internal fun SharesPage(
    messages: Messages,
    chat: Conversation,
    profile: CoreProfile,
    friends: FriendsInfo,
    open: (SharedMedia) -> Unit,
) {
    var filter by rememberSaveable(chat.id) { mutableStateOf<String?>(null) }
    var recent by rememberSaveable(chat.id) { mutableStateOf(true) }
    val groups = remember(messages.history, filter, recent) { groupedShares(messages.history, filter, recent) }

    LazyRow(
        contentPadding = PaddingValues(horizontal = 16.dp, vertical = 10.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        items(ShareKind.entries.map { it.filter }.distinct()) { category ->
            val active = category == filter
            Text(category, Modifier.clip(CircleShape).background(if (active) Palette.text else Palette.control)
                .pressable { filter = if (active) null else category }.padding(horizontal = 12.dp, vertical = 7.dp),
                color = if (active) Palette.body else Palette.text, fontSize = 14.sp)
        }
    }

    MessageStatus(messages)

    key(filter, recent) {
        LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(bottom = 16.dp)) {
            item {
                Row(
                    Modifier.pressable(label = "Change sort order") { recent = !recent }.padding(horizontal = 14.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Icon(Icons.Filled.SwapVert, null, Modifier.size(20.dp), tint = Palette.text)
                    Text(if (recent) "Recents" else "Oldest first", Modifier.padding(start = 4.dp),
                        color = Palette.text, fontSize = 14.sp, fontWeight = FontWeight.Bold)
                }
            }

            if (groups.isEmpty() && messages.error.isEmpty()) {
                item {
                    if (!messages.loaded) {
                        Column(Modifier.padding(horizontal = 16.dp)) {
                            repeat(3) { SkeletonRow() }
                        }
                    } else {
                        Text("No matching shares in recent messages", Modifier.padding(16.dp), color = Palette.muted)
                    }
                }
            }

            groups.forEach { (month, rows) ->
                item {
                    Text(month?.format(monthFormat) ?: "Undated", Modifier.padding(start = 12.dp, top = 16.dp, bottom = 6.dp),
                        fontWeight = FontWeight.Bold, color = Palette.muted, fontSize = 17.sp)
                }

                items(rows, key = { it.id }) { message ->
                    val avatar = when {
                        message.mine -> profile.artwork
                        !chat.group -> chat.image.ifBlank { chat.activity(friends.items)?.userImage.orEmpty() }
                        else -> friends.items.find { it.userId == message.author }?.userImage.orEmpty()
                    }
                    val media = messages.previews[message.uri]

                    if (media == null) {
                        Box(Modifier.padding(horizontal = 12.dp)) { SkeletonRow() }
                    } else {
                        ShareRow(message, media, avatar, open)
                    }
                }
            }
        }
    }
}

@Composable
private fun ShareRow(message: DirectMessage, media: SharedMedia, avatar: String, open: (SharedMedia) -> Unit) {
    val clipboard = LocalClipboardManager.current
    var menu by remember { mutableStateOf(false) }

    Row(Modifier.fillMaxWidth().pressable { open(media) }.padding(start = 12.dp, top = 10.dp, bottom = 10.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(50.dp)) {
            SharedCover(media, Modifier.size(38.dp))

            if (avatar.isNotBlank()) {
                AsyncImage(avatar, null, Modifier.align(Alignment.BottomEnd).size(34.dp).clip(CircleShape),
                    contentScale = ContentScale.Crop)
            }
        }

        Column(Modifier.weight(1f).padding(start = 12.dp), verticalArrangement = Arrangement.spacedBy(5.dp)) {
            if (message.time > 0) {
                val date = Instant.ofEpochMilli(message.time).atZone(ZoneId.systemDefault())
                val format = if (date.year == Year.now().value) dayFormat else fullDateFormat
                Text(date.format(format), color = Palette.muted, fontSize = 13.sp)
            }

            Text(media.title.ifBlank { media.kind.label }, color = Palette.text,
                maxLines = 2, overflow = TextOverflow.Ellipsis, fontSize = 16.sp)
            Text(media.caption, color = Palette.muted, fontSize = 14.sp,
                maxLines = 1, overflow = TextOverflow.Ellipsis)
        }

        Box {
            IconButton(onClick = { menu = true }) {
                Icon(Icons.Filled.MoreVert, "More options", tint = Palette.muted)
            }
            DropdownMenu(expanded = menu, onDismissRequest = { menu = false }, containerColor = Palette.sheet) {
                DropdownMenuItem(text = { Text(if (media.playable) "Play" else "Open") }, onClick = {
                    menu = false
                    open(media)
                })
                DropdownMenuItem(text = { Text("Copy link") }, onClick = {
                    menu = false
                    clipboard.setText(AnnotatedString(media.link))
                })
            }
        }
    }
}
