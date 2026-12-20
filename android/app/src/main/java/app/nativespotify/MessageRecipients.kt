package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import coil.compose.AsyncImage

internal data class Recipient(
    val id: String,
    val name: String = id,
    val image: String = "",
    val recent: Boolean = false,
) {
    fun matches(query: String) = name.contains(query, true) || id.contains(query, true)

    val initials: String get() = name.trim().split(' ').filter(String::isNotBlank).take(2)
        .joinToString("") { it.substring(0, it.offsetByCodePoints(0, 1)) }.uppercase()
}

internal fun messageRecipients(chats: List<Conversation>, friends: List<FriendActivityInfo>): List<Recipient> {
    val people = linkedMapOf<String, Recipient>()

    for (chat in chats) {
        if (chat.group) continue
        val id = chat.users.singleOrNull()?.takeIf(String::isNotBlank) ?: continue

        people.putIfAbsent(id, Recipient(id, chat.name.ifBlank { id }, chat.image, recent = true))
    }

    for (friend in friends) {
        val id = friend.userId.ifBlank { friend.userUri.removePrefix("spotify:user:") }
        if (id.isBlank()) continue

        val previous = people[id]
        val name = friend.userName.takeIf { it.isNotBlank() && it != id } ?: previous?.name ?: id
        val image = friend.userImage.ifBlank { previous?.image.orEmpty() }

        people[id] = Recipient(id, name, image, previous?.recent == true)
    }

    val (recent, others) = people.values.partition { it.recent }
    return recent + others.sortedBy { it.name.lowercase() }
}

@Composable
private fun RecipientAvatar(person: Recipient, size: Dp) {
    Box(
        Modifier.size(size).clip(CircleShape).background(Palette.accentTint),
        contentAlignment = Alignment.Center,
    ) {
        Text(person.initials, color = Palette.accent, fontWeight = FontWeight.Bold,
            fontSize = if (size < 40.dp) 11.sp else 17.sp, maxLines = 1)

        if (person.image.isNotBlank()) {
            AsyncImage(person.image, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
        }
    }
}

@Composable
private fun RecipientRow(person: Recipient, checked: Boolean, select: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().semantics { selected = checked }
            .pressable(label = person.name, onClick = select).padding(vertical = 9.dp),
        horizontalArrangement = Arrangement.spacedBy(14.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        RecipientAvatar(person, 50.dp)
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
            Text(person.name, fontWeight = FontWeight.SemiBold, fontSize = 16.sp,
                color = Palette.text, maxLines = 1, overflow = TextOverflow.Ellipsis)

            if (person.id != person.name) {
                Text(person.id, fontSize = 13.sp, color = Palette.muted, maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
        }

        if (checked) {
            Box(Modifier.size(24.dp).background(Palette.accent, CircleShape), contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.Check, null, Modifier.size(18.dp), tint = Palette.body)
            }
        } else {
            Box(Modifier.size(24.dp).border(1.5.dp, Palette.outline, CircleShape))
        }
    }
}

@Composable
private fun ChosenRecipients(people: List<Recipient>, deselect: (String) -> Unit) {
    LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        items(people, key = { it.id }) { person ->
            Row(
                Modifier.clip(CircleShape).background(Palette.control)
                    .pressable(label = "Deselect ${person.name}") { deselect(person.id) }
                    .padding(start = 4.dp, end = 10.dp, top = 4.dp, bottom = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                RecipientAvatar(person, 28.dp)
                Text(person.name, Modifier.widthIn(max = 142.dp), color = Palette.text, fontSize = 14.sp,
                    maxLines = 1, overflow = TextOverflow.Ellipsis)
                Icon(Icons.Filled.Close, null, Modifier.size(16.dp), tint = Palette.muted)
            }
        }
    }
}

@Composable
internal fun RecipientPicker(messages: Messages, friends: FriendsInfo, group: Boolean) {
    var query by remember { mutableStateOf("") }
    var title by remember { mutableStateOf("") }
    var chosen by remember { mutableStateOf(listOf<String>()) }
    val input = query.trim().removePrefix("spotify:user:")
    val people = remember(friends.items, messages.chats) { messageRecipients(messages.chats, friends.items) }
    val byId = remember(people) { people.associateBy { it.id } }
    val matches = remember(people, input) { people.filter { it.matches(input) } }
    val manual = input.isNotBlank() && input !in byId && !input.any(Char::isWhitespace)

    fun select(id: String) {
        if (messages.busy) return

        chosen = when {
            id in chosen -> chosen - id
            !group -> listOf(id)
            chosen.size < 9 -> chosen + id
            else -> return
        }
        query = ""
    }

    Column(Modifier.fillMaxSize().padding(horizontal = 16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        if (group) {
            OutlinedTextField(title, { title = it.take(60) }, Modifier.fillMaxWidth(),
                label = { Text("Group name (optional)") }, singleLine = true)
        }

        TextField(
            query, { query = it.take(150) }, Modifier.fillMaxWidth().padding(top = 8.dp),
            leadingIcon = { Icon(Icons.Filled.Search, null, tint = Palette.muted) },
            trailingIcon = {
                if (query.isNotEmpty()) {
                    IconButton(onClick = { query = "" }) { Icon(Icons.Filled.Close, "Clear search") }
                }
            },
            placeholder = { Text("Name or Spotify username", color = Palette.muted) },
            singleLine = true, shape = RoundedCornerShape(12.dp),
            colors = TextFieldDefaults.colors(
                focusedContainerColor = Palette.control, unfocusedContainerColor = Palette.control,
                focusedIndicatorColor = Palette.control, unfocusedIndicatorColor = Palette.control,
            ),
        )

        if (chosen.isNotEmpty()) {
            ChosenRecipients(chosen.map { byId[it] ?: Recipient(it) }, ::select)
        }
        MessageStatus(messages)

        key(input) {
            LazyColumn(Modifier.weight(1f)) {
                if (people.isEmpty() && !messages.loaded && input.isEmpty()) {
                    items(4) { SkeletonRow(circle = true) }
                } else if (matches.isEmpty() && !manual) {
                    item {
                        Text("Enter an exact Spotify username to start a conversation.",
                            Modifier.padding(vertical = 12.dp), color = Palette.muted)
                    }
                }

                val sections = if (input.isEmpty()) {
                    listOf("Recent conversations" to matches.filter { it.recent }, "Friends" to matches.filterNot { it.recent })
                } else {
                    listOf("Search results" to matches)
                }

                sections.forEach { (heading, rows) ->
                    if (rows.isNotEmpty()) {
                        item {
                            Text(heading, Modifier.padding(top = 12.dp, bottom = 6.dp),
                                fontWeight = FontWeight.Bold, fontSize = 16.sp, color = Palette.text)
                        }
                        items(rows, key = { it.id }) { person ->
                            RecipientRow(person, person.id in chosen) { select(person.id) }
                        }
                    }
                }

                if (manual) {
                    item {
                        Text("Exact username", Modifier.padding(vertical = 8.dp), color = Palette.muted)
                        RecipientRow(Recipient(input), input in chosen) { select(input) }
                    }
                }
            }
        }

        PillButton(
            if (group) "Create group (${chosen.size}/9)" else "Open conversation",
            true, Modifier.fillMaxWidth().padding(bottom = 12.dp),
            enabled = !messages.busy && chosen.size >= if (group) 2 else 1,
        ) {
            val person = chosen.singleOrNull()?.let { byId[it] }
            messages.start(chosen, if (group) title else person?.name.orEmpty(), person?.image.orEmpty())
        }
    }
}
