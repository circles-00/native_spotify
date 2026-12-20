package app.nativespotify

import android.widget.Toast
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.outlined.Groups
import androidx.compose.material.icons.outlined.Share
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.TextField
import androidx.compose.material3.TextFieldDefaults
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.launch

internal fun shareUri(item: Item): String? =
    if (item.id.isEmpty()) null else "spotify:${kindName(item.kind)}:${item.id}"

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun ShareSheet(
    item: Item,
    messages: Messages,
    friends: FriendsInfo,
    dismiss: () -> Unit,
    moreOptions: () -> Unit,
) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    var query by remember { mutableStateOf("") }
    var sending by remember { mutableStateOf(false) }
    val uri = shareUri(item)
    val targets = shareTargets(messages.chats, friends.items).filter { it.matches(query.trim()) }

    LaunchedEffect(messages) {
        messages.loadShareTargets()
    }

    ModalBottomSheet(
        onDismissRequest = dismiss,
        sheetState = sheetState,
        containerColor = Palette.sheet,
        contentColor = Palette.text,
        dragHandle = { SpotifySheetHandle() },
    ) {
        Column(Modifier.fillMaxWidth().navigationBarsPadding().padding(horizontal = 16.dp)) {
            Text("Share", fontWeight = FontWeight.Bold, fontSize = 18.sp, color = Palette.text)
            Text(item.title, color = Palette.muted, fontSize = 13.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)

            TextField(
                query, { query = it.take(150) }, Modifier.fillMaxWidth().padding(top = 12.dp),
                leadingIcon = { Icon(Icons.Filled.Search, null, tint = Palette.muted) },
                placeholder = { Text("Send in Messages", color = Palette.muted) },
                singleLine = true, shape = RoundedCornerShape(12.dp),
                colors = TextFieldDefaults.colors(
                    focusedContainerColor = Palette.control, unfocusedContainerColor = Palette.control,
                    focusedIndicatorColor = Palette.control, unfocusedIndicatorColor = Palette.control,
                ),
            )

            LazyColumn(Modifier.fillMaxWidth().heightIn(max = 380.dp).padding(top = 8.dp)) {
                if (uri != null && friends.connected) {
                    if (targets.isEmpty() && messages.chats.isEmpty() && query.isBlank()) {
                        items(3) { SkeletonRow(circle = true) }
                    } else if (targets.isEmpty()) {
                        item {
                            Text("No conversations or friends match.", Modifier.padding(vertical = 12.dp),
                                color = Palette.muted)
                        }
                    }

                    items(targets, key = { it.chatId.ifEmpty { "user:" + it.user } }) { target ->
                        ShareTargetRow(target, enabled = !sending) {
                            sending = true

                            scope.launch {
                                val status = messages.shareTo(target, uri)
                                Toast.makeText(context, status, Toast.LENGTH_SHORT).show()
                                sending = false
                                dismiss()
                            }
                        }
                    }
                } else if (uri != null) {
                    item {
                        Text("Connect Spotify in Settings to share in Messages.", Modifier.padding(vertical = 12.dp),
                            color = Palette.muted)
                    }
                }
            }

            SpotifySheetRow(Icons.Outlined.Share, "More options…") {
                dismiss()
                moreOptions()
            }
        }
    }
}

@Composable
private fun ShareTargetRow(target: ShareTarget, enabled: Boolean, send: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().pressable(label = "Send to ${target.name}") { if (enabled) send() }
            .padding(vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (target.group && target.image.isBlank()) {
            Box(Modifier.size(44.dp).background(Palette.accentTint, CircleShape), contentAlignment = Alignment.Center) {
                Icon(Icons.Outlined.Groups, null, tint = Palette.accent)
            }
        } else {
            FriendAvatar(target.image, false, 44.dp, Palette.sheet)
        }

        Column(Modifier.weight(1f)) {
            Text(target.name, fontWeight = FontWeight.SemiBold, color = Palette.text, maxLines = 1,
                overflow = TextOverflow.Ellipsis)
            Text(if (target.group) "Group" else "@${target.user}", fontSize = 13.sp, color = Palette.muted,
                maxLines = 1, overflow = TextOverflow.Ellipsis)
        }

        Text("Send", Modifier.background(if (enabled) Palette.control else Palette.tile, CircleShape)
            .padding(horizontal = 14.dp, vertical = 7.dp), fontWeight = FontWeight.Bold, fontSize = 13.sp,
            color = if (enabled) Palette.text else Palette.muted)
    }
}
