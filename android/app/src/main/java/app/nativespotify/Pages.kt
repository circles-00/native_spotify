package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.flow.distinctUntilChanged

internal class SongActions(val play: (Item) -> Unit, val more: (Item) -> Unit)

@Composable
internal fun FollowWindow(state: LazyListState, list: ListState, header: Int, library: Boolean = false) {
    val current by rememberUpdatedState(list)

    // Applying a library filter resets the native window even if Compose
    // remains on the same row.
    LaunchedEffect(state, header, library, if (library) list.revision else 0) {
        snapshotFlow { (state.firstVisibleItemIndex - header).coerceAtLeast(0) }.distinctUntilChanged().collect { first ->
            if (library) Core.libraryViewport(first) else Core.viewport(first)
        }
    }

    LaunchedEffect(state, header, library) {
        snapshotFlow { state.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0 }.distinctUntilChanged().collect { last ->
            val nearEnd = last - header >= current.count - 12

            if (!library && nearEnd && current.more && !current.loading) {
                Core.loadMore()
            }
        }
    }
}

internal fun LazyListScope.rows(list: ListState, numbered: Boolean, actions: SongActions, open: (Item) -> Unit) {
    items(list.count, key = { index -> list.row(index)?.let { "${it.id}:$index" } ?: "slot:$index" }) { index ->
        val item = list.row(index)
        val song = item != null && (item.kind == BuildConfig.ITEM_TRACK || item.kind == BuildConfig.ITEM_EPISODE)

        ItemRow(item, index = if (numbered && song) (item?.trackNumber?.minus(1) ?: index) else -1,
            actions = if (song) actions.more else null) { selected ->
            if (song) actions.play(selected) else open(selected)
        }
    }
}

@Composable
internal fun SkeletonRow(circle: Boolean = false) {
    Row(
        Modifier.fillMaxWidth().height(64.dp).padding(vertical = 6.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(
            Modifier
                .size(52.dp)
                .clip(if (circle) CircleShape else RoundedCornerShape(4.dp))
                .background(Palette.hover),
        )
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Box(Modifier.fillMaxWidth(0.58f).height(12.dp).clip(RoundedCornerShape(4.dp)).background(Palette.hover))
            Box(Modifier.fillMaxWidth(0.36f).height(9.dp).clip(RoundedCornerShape(4.dp)).background(Palette.tile))
        }
    }
}

@Composable
internal fun SkeletonShelfRow(circle: Boolean = false, count: Int = 4) {
    LazyRow(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        items(count) {
            Column(
                Modifier
                    .width(140.dp)
                    .clip(RoundedCornerShape(8.dp))
                    .background(Palette.tile)
                    .padding(10.dp),
            ) {
                Box(
                    Modifier
                        .size(120.dp)
                        .clip(if (circle) CircleShape else RoundedCornerShape(6.dp))
                        .background(Palette.hover),
                )
                Spacer(Modifier.height(10.dp))
                Box(Modifier.fillMaxWidth(0.76f).height(12.dp).clip(RoundedCornerShape(4.dp)).background(Palette.hover))
                Spacer(Modifier.height(6.dp))
                Box(Modifier.fillMaxWidth(0.54f).height(9.dp).clip(RoundedCornerShape(4.dp)).background(Palette.control))
            }
        }
    }
}

@Composable
internal fun LoadingLine(visible: Boolean) {
    Box(Modifier.fillMaxWidth().height(2.dp)) {
        if (visible) {
            LinearProgressIndicator(Modifier.fillMaxWidth(), color = Palette.accent, trackColor = Palette.tile)
        }
    }
}

@Composable
internal fun Chips(options: List<Pair<String, Int>>, selected: Int, select: (Int) -> Unit) {
    LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp), contentPadding = PaddingValues(vertical = 8.dp)) {
        items(options) { (label, value) ->
            FilterChip(selected = selected == value, onClick = { select(value) }, label = { Text(label) },
                colors = FilterChipDefaults.filterChipColors(containerColor = Palette.tile, labelColor = Palette.text,
                    selectedContainerColor = Palette.accent, selectedLabelColor = Palette.body),
                border = null)
        }
    }
}

internal val PLACEHOLDER = Item(0, "", "", "", "", "", false, 0, false, false, 0, 0, "", "", "", "", "", "", "{}")
internal val PLACEHOLDER_ARTIST = PLACEHOLDER.copy(kind = BuildConfig.ITEM_ARTIST)
internal val PLACEHOLDER_ALBUM = PLACEHOLDER.copy(kind = BuildConfig.ITEM_ALBUM)
internal val PLACEHOLDER_PLAYLIST = PLACEHOLDER.copy(kind = BuildConfig.ITEM_PLAYLIST)

@Composable
internal fun SectionTitle(text: String) {
    Text(text, Modifier.padding(top = 16.dp, bottom = 8.dp).semantics { heading() }, style = MaterialTheme.typography.titleLarge)
}

@Composable
internal fun EmptyLine(text: String) {
    Text(text, Modifier.padding(vertical = 16.dp), style = MaterialTheme.typography.bodyMedium, color = Palette.muted)
}

@Composable
internal fun PlayButton(enabled: Boolean, play: () -> Unit) {
    IconButton(onClick = play, enabled = enabled, modifier = Modifier.size(56.dp).clip(CircleShape)
        .background(if (enabled) Palette.accent else Palette.control)) {
        Icon(Icons.Filled.PlayArrow, contentDescription = "Play", tint = Palette.body, modifier = Modifier.size(32.dp))
    }
}

private val discography = listOf("All" to 0, "Albums" to 1, "Singles and EPs" to 2)
private val groups = listOf("", "album", "single")

@Composable
internal fun ArtistScreen(
    core: CoreState,
    actions: SongActions,
    open: (Item) -> Unit,
    currentList: Boolean,
    openLikes: (Item) -> Unit,
) {
    val state = rememberLazyListState()
    val list = core.list

    if (waitingForRows(state, list, currentList)) {
        return
    }

    val artist = core.details.item
    var expanded by rememberSaveable { mutableStateOf(false) }
    val group = groups.indexOf(list.query).coerceAtLeast(0)
    FollowWindow(state, list, header = 4 + (if (expanded) 10 else 5))

    LazyColumn(state = state, contentPadding = PaddingValues(bottom = 24.dp)) {
        item {
            Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
                Cover(artist?.artwork ?: list.artwork, fallbackIcon(PLACEHOLDER_ARTIST), Modifier.size(200.dp), radius = 100.dp)
                Spacer(Modifier.height(16.dp))
                Text(artist?.title ?: list.title, style = MaterialTheme.typography.headlineMedium, textAlign = TextAlign.Center,
                    modifier = Modifier.semantics { heading() })

                if (core.details.followersKnown) {
                    Text("%,d followers".format(core.details.followers), style = MaterialTheme.typography.bodyMedium,
                        color = Palette.muted)
                }

                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Spacer(Modifier.weight(1f))
                    PlayButton(artist != null) { Core.playCollection() }
                }
            }
        }

        item { SectionTitle("Popular") }
        val popular = core.details.popular.take(if (expanded) 10 else 5)
        items(popular.size) { index ->
            ItemRow(popular[index], index = index, actions = actions.more) { Core.playPopular(index) }
        }
        item {
            if (core.details.popular.size > 5) {
                TextButton(onClick = { expanded = !expanded }) { Text(if (expanded) "Show less" else "See more", color = Palette.muted) }
            }
        }
        item {
            if (artist != null && core.artistLikesReady && core.artistLikedCount > 0) {
                Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(6.dp)).pressable { openLikes(artist) }.padding(vertical = 8.dp),
                    horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(52.dp), contentAlignment = Alignment.Center) {
                        Cover(artist.artwork, fallbackIcon(PLACEHOLDER_ARTIST), Modifier.size(52.dp), radius = 26.dp)
                        Box(Modifier.align(Alignment.BottomEnd).size(20.dp).clip(CircleShape).background(Palette.accent),
                            contentAlignment = Alignment.Center) {
                            Icon(Icons.Filled.Favorite, contentDescription = null, tint = Palette.body, modifier = Modifier.size(12.dp))
                        }
                    }
                    Column {
                        Text("Liked songs", style = MaterialTheme.typography.bodyLarge)
                        Text("${core.artistLikedCount} songs by ${artist.title}", style = MaterialTheme.typography.bodyMedium,
                            color = Palette.muted)
                    }
                }
            }
            SectionTitle("Discography")
            Chips(discography, group) { Core.discography(groups[it]) }
        }

        rows(list, numbered = false, actions, open)
    }
}

@Composable
internal fun ProfileScreen(core: CoreState, actions: SongActions, open: (Item) -> Unit) {
    val state = rememberLazyListState()
    val profile = core.profile
    val list = core.list
    val current = list.kind == BuildConfig.BROWSE_PROFILE_PLAYLISTS

    if (waitingForRows(state, list, current)) {
        return
    }

    FollowWindow(state, list, header = 2)

    LazyColumn(state = state, contentPadding = PaddingValues(bottom = 24.dp)) {
        item {
            Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
                Box(Modifier.size(140.dp).clip(CircleShape).background(Palette.accent), contentAlignment = Alignment.Center) {
                    Text(profile.name.take(1).uppercase().ifBlank { "?" }, style = MaterialTheme.typography.displayMedium,
                        color = Palette.body)

                    if (profile.artwork.isNotBlank()) {
                        Cover(profile.artwork, fallbackIcon(PLACEHOLDER_ARTIST), Modifier.size(140.dp), radius = 70.dp)
                    }
                }
                Spacer(Modifier.height(12.dp))
                Text(profile.name.ifBlank { "Spotify account" }, style = MaterialTheme.typography.headlineSmall)
            }
        }
        item {
            SectionTitle("Public playlists")
            LoadingLine(list.loading)
        }

        if (list.kind == BuildConfig.BROWSE_PROFILE_PLAYLISTS) {
            if (list.loaded && !list.loading && list.count == 0) item { EmptyLine("No public playlists.") }
            rows(list, numbered = false, actions, open)
        }
    }
}
