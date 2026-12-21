package app.nativespotify

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.rememberLazyGridState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.unit.dp

// Match category_icon in home_scene.c using the same 14-unit coordinate system.
internal val categoryGridRects = List(4) { index ->
    Rect(Offset(index % 2 * 8f, index / 2 * 8f), Size(6f, 6f))
}

internal val categoryListRects = buildList {
    repeat(3) { row ->
        val top = 1f + row * 5f
        add(Rect(Offset(0f, top), Size(2f, 2f)))
        add(Rect(Offset(4f, top), Size(10f, 2f)))
    }
}

@Composable
internal fun CategoryViewIcon(showList: Boolean) {
    val shapes = if (showList) categoryListRects else categoryGridRects

    Canvas(
        modifier = Modifier.size(18.dp),
        contentDescription = if (showList) "Switch to list view" else "Switch to grid view",
    ) {
        val scale = size.minDimension / 14f

        for (shape in shapes) {
            drawRoundRect(Palette.text, shape.topLeft * scale, shape.size * scale, CornerRadius(scale))
        }
    }
}

internal fun isHomeCategory(title: String) = when (title) {
    "Daily mixes", "Discover", "Your Mixtapes", "Suggested playlists", "Recommended songs",
    "Recently played", "Made for you", "Your playlists", "Saved albums" -> true
    else -> false
}

private fun categoryBrowseKind(title: String) = when (title) {
    "Your playlists" -> BuildConfig.BROWSE_PLAYLISTS
    "Saved albums" -> BuildConfig.BROWSE_SAVED_ALBUMS
    else -> null
}

internal fun homeCategoryDestination(title: String): Destination {
    val kind = categoryBrowseKind(title) ?: return Destination(title)
    return Destination(title, "browse:$kind")
}

@Composable
internal fun HomeCategory(
    title: String,
    listMode: Boolean,
    entries: List<Item>,
    list: ListState,
    actions: SongActions,
    select: (Int, Item) -> Unit,
) {
    val state = rememberLazyGridState()
    val kind = categoryBrowseKind(title)
    val song = title == "Recently played" || title == "Recommended songs"

    if (kind != null && list.kind != kind) {
        LoadingLine(true)
        return
    }

    if (kind != null) {
        if (waitingForRows(state, list, current = true)) {
            return
        }

        LaunchedEffect(state, kind) {
            snapshotFlow { state.firstVisibleItemIndex }.collect { Core.viewport(it) }
        }

        LaunchedEffect(state, list.more, list.loading, list.count) {
            if (list.more && !list.loading) {
                snapshotFlow { (state.layoutInfo.visibleItemsInfo.lastOrNull()?.index ?: 0) >= list.count - 12 }
                    .collect { nearEnd -> if (nearEnd) Core.loadMore() }
            }
        }
    }

    if (kind != null) {
        LoadingLine(list.loading)
    }

    LazyVerticalGrid(
        columns = if (listMode) GridCells.Fixed(1) else GridCells.Adaptive(140.dp),
        state = state,
        horizontalArrangement = Arrangement.spacedBy(14.dp),
        contentPadding = PaddingValues(bottom = 24.dp),
    ) {
        items(if (kind == null) entries.size else list.count) { index ->
            val item = if (kind == null) entries[index] else list.row(index)

            if (item == null) {
                SkeletonRow()
            } else if (listMode) {
                ItemRow(item, actions = if (song) actions.more else null) { select(index, it) }
            } else {
                ShelfCard(item, fallbackIcon(item), Modifier.fillMaxWidth()) { select(index, item) }
            }
        }
    }
}
