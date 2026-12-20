package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.QueueMusic
import androidx.compose.material.icons.filled.Album
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.outlined.Search
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import java.util.Calendar

internal fun greeting(hour: Int = Calendar.getInstance().get(Calendar.HOUR_OF_DAY)) = when {
    hour < 12 -> "Good morning"
    hour < 18 -> "Good afternoon"
    else -> "Good evening"
}

internal fun homePlaylistShelf(playlists: List<Item>, suggested: List<Item> = emptyList()): Pair<String, List<Item>> {
    val mixes = (playlists + suggested)
        .filter { it.ownerId == "spotify" && it.title in setOf("Discover Weekly", "Release Radar") }
        .distinctBy { it.id }
    return if (mixes.isNotEmpty()) "Made for you" to mixes else "Your playlists" to playlists
}

internal sealed interface Shortcut {
    data object LikedSongs : Shortcut
    data class Open(val item: Item) : Shortcut
    data class Tab(val title: String, val icon: ImageVector, val tab: String) : Shortcut
}

internal fun homeShortcuts(playlists: List<Item>): List<Shortcut> {
    if (playlists.isEmpty()) {
        return listOf(Shortcut.LikedSongs, Shortcut.Tab("Albums", Icons.Filled.Album, "Library"),
            Shortcut.Tab("Playlists", Icons.AutoMirrored.Filled.QueueMusic, "Library"),
            Shortcut.Tab("Search", Icons.Filled.Search, "Search"))
    }

    return listOf(Shortcut.LikedSongs) + playlists.take(7).map { Shortcut.Open(it) }
}

@Composable
private fun QuickTileSkeleton(modifier: Modifier) {
    Row(
        modifier.height(56.dp).clip(RoundedCornerShape(6.dp)).background(Palette.tile),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(56.dp).background(Palette.hover))
        Box(
            Modifier
                .padding(horizontal = 10.dp)
                .fillMaxWidth(0.68f)
                .height(13.dp)
                .clip(RoundedCornerShape(4.dp))
                .background(Palette.hover),
        )
    }
}

@Composable
private fun QuickTile(shortcut: Shortcut, modifier: Modifier, select: () -> Unit) {
    val title = when (shortcut) {
        Shortcut.LikedSongs -> "Liked Songs"
        is Shortcut.Open -> shortcut.item.title
        is Shortcut.Tab -> shortcut.title
    }

    Row(modifier.height(56.dp).pressable(onClick = select).clip(RoundedCornerShape(6.dp)).background(Palette.tile),
        verticalAlignment = Alignment.CenterVertically) {
        when (shortcut) {
            Shortcut.LikedSongs -> Cover("", Icons.Filled.Favorite, Modifier.size(56.dp), liked = true)
            is Shortcut.Open -> Cover(shortcut.item.artwork, Icons.AutoMirrored.Filled.QueueMusic, Modifier.size(56.dp))
            is Shortcut.Tab -> Cover("", shortcut.icon, Modifier.size(56.dp))
        }
        Text(title, Modifier.padding(horizontal = 10.dp), style = MaterialTheme.typography.labelLarge,
            maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
private fun ShelfCard(item: Item, fallback: ImageVector, select: () -> Unit) {
    Column(Modifier.width(140.dp).clip(RoundedCornerShape(6.dp)).pressable(onClick = select).padding(vertical = 8.dp)) {
        Cover(item.artwork, fallback, Modifier.fillMaxWidth().aspectRatio(1f),
            radius = if (item.kind == BuildConfig.ITEM_ARTIST) 70.dp else 6.dp, tint = coverTint(item.kind))
        Spacer(Modifier.height(8.dp))
        Text(item.title, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
        Text(subtitle(item), style = MaterialTheme.typography.bodySmall,
            color = Palette.muted, maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
private fun ShelfHeading(title: String, actionLabel: String? = null, onAction: (() -> Unit)? = null) {
    Row(Modifier.fillMaxWidth().padding(top = 20.dp, bottom = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(title, Modifier.weight(1f).semantics { heading() }, style = MaterialTheme.typography.titleLarge)

        if (onAction != null && actionLabel != null) {
            TextButton(onClick = onAction) { Text(actionLabel, color = Palette.accent) }
        }
    }
}

@Composable
internal fun Shelf(title: String, items: List<Item>, empty: String, fallback: ImageVector,
                  showAll: (() -> Unit)?, open: (Item) -> Unit, loading: Boolean = false) {
    ShelfHeading(title, "Show all".takeIf { showAll != null && items.isNotEmpty() }, showAll)

    if (items.isEmpty()) {
        if (loading) {
            SkeletonShelfRow()
        } else {
            Text(empty, style = MaterialTheme.typography.bodyMedium, color = Palette.muted)
        }
        return
    }

    LazyRow(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        items(items.take(20), key = { it.uri }) { item -> ShelfCard(item, fallback) { open(item) } }
    }
}

@Composable
private fun MixtapeBanner(onClick: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .padding(top = 12.dp, bottom = 4.dp)
            .pressable(label = "Create Mixtape", onClick = onClick)
            .clip(RoundedCornerShape(12.dp))
            .background(Brush.horizontalGradient(listOf(Palette.accentTint, Palette.selected)))
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Box(
            Modifier.size(44.dp).clip(RoundedCornerShape(10.dp)).background(Palette.brand),
            contentAlignment = Alignment.Center,
        ) {
            Icon(Icons.Filled.AutoAwesome, contentDescription = null, tint = Palette.text, modifier = Modifier.size(22.dp))
        }
        Column(Modifier.weight(1f)) {
            Text("Build a Mixtape", style = MaterialTheme.typography.titleMedium, color = Palette.text)
            Text(
                "Pick seed songs, tune discovery & variety, then pin or save.",
                style = MaterialTheme.typography.bodySmall,
                color = Palette.muted,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

@Composable
internal fun HomeScreen(
    core: CoreState,
    list: LazyListState,
    openLiked: () -> Unit,
    open: (Item) -> Unit,
    openMix: (Item) -> Unit,
    openTab: (String) -> Unit,
    openMixtape: () -> Unit,
    openCustomMix: (Int) -> Unit,
    actions: SongActions,
) {
    val (playlistTitle, playlists) = homePlaylistShelf(core.playlistsPage.items, core.suggestedPlaylists)
    val shortcuts = homeShortcuts(core.playlistsPage.items)
    val otherSuggestedPlaylists = core.suggestedPlaylists.filterNot {
        it.ownerId == "spotify" && it.title in setOf("Discover Weekly", "Release Radar")
    }

    LazyColumn(state = list, contentPadding = PaddingValues(bottom = 24.dp)) {
        if (!core.playlistsPage.loaded && core.playlistsPage.items.isEmpty()) {
            item {
                Row(Modifier.fillMaxWidth().padding(bottom = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    QuickTile(Shortcut.LikedSongs, Modifier.weight(1f), openLiked)
                    QuickTileSkeleton(Modifier.weight(1f))
                }
                Row(Modifier.fillMaxWidth().padding(bottom = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    QuickTileSkeleton(Modifier.weight(1f))
                    QuickTileSkeleton(Modifier.weight(1f))
                }
            }
        } else {
            items(shortcuts.chunked(2)) { row ->
                Row(Modifier.fillMaxWidth().padding(bottom = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    row.forEach { shortcut ->
                        QuickTile(shortcut, Modifier.weight(1f)) {
                            when (shortcut) {
                                Shortcut.LikedSongs -> openLiked()
                                is Shortcut.Open -> open(shortcut.item)
                                is Shortcut.Tab -> openTab(shortcut.tab)
                            }
                        }
                    }

                    if (row.size == 1) {
                        Spacer(Modifier.weight(1f))
                    }
                }
            }
        }

        item { MixtapeBanner(openMixtape) }

        if (core.customHome.isNotEmpty()) {
            item {
                ShelfHeading("Your Mixtapes", "New", openMixtape)
                LazyRow(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                    items(core.customHome.size, key = { index -> "custom:${core.customHome[index].id}:$index" }) { index ->
                        val mix = core.customHome[index]
                        ShelfCard(mix, Icons.Filled.AutoAwesome) { openCustomMix(index) }
                    }
                }
            }
        }

        val mixes = core.dailyMixes + core.discoverMixes
        if (mixes.isNotEmpty()) {
            item {
                Row(
                    Modifier.fillMaxWidth().padding(top = 20.dp, bottom = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text("Daily mixes", Modifier.weight(1f).semantics { heading() }, style = MaterialTheme.typography.titleLarge)
                    IconButton(onClick = { Core.regenerateHome(1) }) {
                        SpinningRefreshIcon(
                            spinning = (core.homeRefreshMask and 1) != 0,
                            tint = if ((core.homeRefreshMask and 1) != 0) Palette.accent else Palette.muted,
                            contentDescription = "Refresh daily mixes",
                            modifier = Modifier.size(22.dp),
                        )
                    }
                }
                LazyRow(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                    items(mixes.take(12), key = { "${it.uri}:${it.title}" }) { item ->
                        ShelfCard(item, Icons.AutoMirrored.Filled.QueueMusic) { openMix(item) }
                    }
                }
            }
        }

        if (core.recommendedTracks.isNotEmpty()) {
            item {
                Row(
                    Modifier.fillMaxWidth().padding(top = 20.dp, bottom = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text("Recommended songs", Modifier.weight(1f).semantics { heading() }, style = MaterialTheme.typography.titleLarge)
                    IconButton(onClick = { Core.regenerateHome(4) }) {
                        SpinningRefreshIcon(
                            spinning = (core.homeRefreshMask and 4) != 0,
                            tint = if ((core.homeRefreshMask and 4) != 0) Palette.accent else Palette.muted,
                            contentDescription = "Refresh recommended songs",
                            modifier = Modifier.size(22.dp),
                        )
                    }
                }
            }
            items(core.recommendedTracks.take(8), key = { "rec:${it.id}" }) { track ->
                ItemRow(track, actions = actions.more) { Core.playHistory(it) }
            }
        }

        if (otherSuggestedPlaylists.isNotEmpty()) {
            item {
                Shelf(
                    "Suggested playlists",
                    otherSuggestedPlaylists,
                    "",
                    Icons.AutoMirrored.Filled.QueueMusic,
                    null,
                    open,
                )
            }
        }

        item {
            Shelf(playlistTitle, playlists, "Your playlists will appear here.", Icons.AutoMirrored.Filled.QueueMusic,
                { openTab("Library") }, open, loading = !core.playlistsPage.loaded)
        }
        item {
            val empty = if (core.recentPermissionRequired) "Log in again to allow recently played."
                else "Play a song to see it here."
            Shelf("Recently played", core.recent, empty, Icons.Filled.Album, null, open,
                loading = !core.recentLoaded && !core.recentPermissionRequired)
        }
        item {
            Shelf("Saved albums", core.savedAlbums.items, "Save albums to find them here.", Icons.Filled.Album,
                { openTab("Library") }, open, loading = !core.savedAlbums.loaded)
        }
    }
}
