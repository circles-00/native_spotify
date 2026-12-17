package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.ExpandLess
import androidx.compose.material.icons.filled.ExpandMore
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.InputChip
import androidx.compose.material3.InputChipDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay
import org.json.JSONArray
import org.json.JSONObject

private data class ChosenSeed(val kind: Int, val id: String, val title: String, val detail: String)

private val presets = listOf("Balanced", "Familiar", "Explorer", "Deep Cuts")
private val trackLimits = listOf(15, 25, 35, 50)
private val seedFilters = listOf(
    "All" to BuildConfig.SEARCH_ALL,
    "Songs" to BuildConfig.SEARCH_SONGS,
    "Artists" to BuildConfig.SEARCH_ARTISTS,
    "Albums" to BuildConfig.SEARCH_ALBUMS,
    "Playlists" to BuildConfig.SEARCH_PLAYLISTS,
)
private val sourceFlags = listOf(
    "Recent" to (1 shl 0),
    "Liked" to (1 shl 1),
    "Playlists" to (1 shl 2),
    "Albums" to (1 shl 3),
    "Seeds" to (1 shl 4),
)

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun MixtapeScreen(core: CoreState) {
    var mixName by rememberSaveable { mutableStateOf("My Mixtape") }
    var preset by rememberSaveable { mutableIntStateOf(0) }
    var discovery by rememberSaveable { mutableFloatStateOf(50f) }
    var diversity by rememberSaveable { mutableFloatStateOf(65f) }
    var trackLimit by rememberSaveable { mutableIntStateOf(25) }
    var advancedOpen by rememberSaveable { mutableStateOf(false) }
    var popularity by rememberSaveable { mutableFloatStateOf(50f) }
    var eraWeight by rememberSaveable { mutableFloatStateOf(30f) }
    var sources by rememberSaveable { mutableIntStateOf(0x1F) }
    var allowExplicit by rememberSaveable { mutableStateOf(true) }
    var skipRecent by rememberSaveable { mutableStateOf(true) }
    var preferUnheard by rememberSaveable { mutableStateOf(false) }
    var seedQuery by rememberSaveable { mutableStateOf("") }
    var seedFilter by rememberSaveable { mutableIntStateOf(BuildConfig.SEARCH_ALL) }
    var seeds by remember { mutableStateOf(listOf<ChosenSeed>()) }

    LaunchedEffect(seedQuery, seedFilter) {
        val trimmed = seedQuery.trim()
        if (trimmed.length >= 2) {
            delay(220)
            Core.recSeedSearch(trimmed, seedFilter)
        }
    }

    fun toggleSeed(kind: Int, id: String, title: String, detail: String) {
        val chosen = seeds.any { it.id == id }
        seeds = if (chosen) {
            seeds.filterNot { it.id == id }
        } else if (seeds.size < 10) {
            seeds + ChosenSeed(kind, id, title, detail)
        } else {
            seeds
        }
    }

    fun generate() {
        val seedArr = JSONArray()
        seeds.forEach { seed ->
            seedArr.put(
                JSONObject()
                    .put("kind", seed.kind)
                    .put("id", seed.id)
                    .put("title", seed.title)
                    .put("detail", seed.detail),
            )
        }
        val payload = JSONObject()
            .put("preset", preset)
            .put("discovery", discovery.toInt())
            .put("diversity", diversity.toInt())
            .put("trackLimit", trackLimit)
            .put("popularity", popularity.toInt())
            .put("eraWeight", eraWeight.toInt())
            .put("sources", sources)
            .put("allowExplicit", allowExplicit)
            .put("skipRecent", skipRecent)
            .put("preferUnheard", preferUnheard)
            .put("seeds", seedArr)
            .toString()
        Core.recGenerate(payload)
    }

    val preview = core.recPreview
    val browser = core.recSeedBrowser
    val searching = seedQuery.trim().length >= 2

    LazyColumn(contentPadding = PaddingValues(bottom = 32.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item {
            OutlinedTextField(
                value = mixName,
                onValueChange = { mixName = it },
                label = { Text("Mixtape title") },
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
                colors = OutlinedTextFieldDefaults.colors(
                    focusedBorderColor = Palette.accent,
                    unfocusedBorderColor = Palette.border,
                    focusedLabelColor = Palette.accent,
                    unfocusedLabelColor = Palette.muted,
                    focusedTextColor = Palette.text,
                    unfocusedTextColor = Palette.text,
                ),
            )
        }

        item {
            Text("Style", style = MaterialTheme.typography.titleMedium)
            Spacer(Modifier.height(6.dp))
            LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                itemsIndexed(presets) { index, label ->
                    FilterChip(
                        selected = preset == index,
                        onClick = {
                            preset = index
                            when (index) {
                                0 -> { discovery = 50f; diversity = 65f; popularity = 50f }
                                1 -> { discovery = 20f; diversity = 45f; popularity = 70f }
                                2 -> { discovery = 80f; diversity = 80f; popularity = 40f }
                                else -> { discovery = 90f; diversity = 85f; popularity = 20f }
                            }
                        },
                        label = { Text(label) },
                        colors = FilterChipDefaults.filterChipColors(
                            containerColor = Palette.tile,
                            labelColor = Palette.text,
                            selectedContainerColor = Palette.accent,
                            selectedLabelColor = Palette.body,
                        ),
                        border = null,
                    )
                }
            }
        }

        item {
            Column(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(12.dp))
                    .background(Palette.tile)
                    .padding(14.dp),
            ) {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("Discovery", style = MaterialTheme.typography.labelLarge)
                    Text("${discovery.toInt()}%", style = MaterialTheme.typography.bodySmall, color = Palette.accent)
                }
                Slider(
                    value = discovery,
                    onValueChange = { discovery = it },
                    valueRange = 0f..100f,
                    colors = SliderDefaults.colors(
                        thumbColor = Palette.accent,
                        activeTrackColor = Palette.accent,
                        inactiveTrackColor = Palette.track,
                    ),
                )
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("Artist variety", style = MaterialTheme.typography.labelLarge)
                    Text("${diversity.toInt()}%", style = MaterialTheme.typography.bodySmall, color = Palette.accent)
                }
                Slider(
                    value = diversity,
                    onValueChange = { diversity = it },
                    valueRange = 0f..100f,
                    colors = SliderDefaults.colors(
                        thumbColor = Palette.accent,
                        activeTrackColor = Palette.accent,
                        inactiveTrackColor = Palette.track,
                    ),
                )
                Spacer(Modifier.height(4.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text("Length", style = MaterialTheme.typography.labelLarge, color = Palette.muted)
                    trackLimits.forEach { limit ->
                        FilterChip(
                            selected = trackLimit == limit,
                            onClick = { trackLimit = limit },
                            label = { Text("$limit") },
                            colors = FilterChipDefaults.filterChipColors(
                                containerColor = Palette.control,
                                labelColor = Palette.text,
                                selectedContainerColor = Palette.selected,
                                selectedLabelColor = Palette.accent,
                            ),
                            border = null,
                        )
                    }
                }

                Spacer(Modifier.height(6.dp))
                Row(
                    Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(8.dp))
                        .pressable(onClick = { advancedOpen = !advancedOpen })
                        .padding(vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text("Advanced", Modifier.weight(1f), style = MaterialTheme.typography.labelLarge, color = Palette.accent)
                    Icon(
                        if (advancedOpen) Icons.Filled.ExpandLess else Icons.Filled.ExpandMore,
                        contentDescription = null,
                        tint = Palette.accent,
                    )
                }

                if (advancedOpen) {
                    Spacer(Modifier.height(6.dp))
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        Text("Popularity", style = MaterialTheme.typography.labelLarge)
                        Text("${popularity.toInt()}%", style = MaterialTheme.typography.bodySmall, color = Palette.accent)
                    }
                    Slider(
                        value = popularity,
                        onValueChange = { popularity = it },
                        valueRange = 0f..100f,
                        colors = SliderDefaults.colors(
                            thumbColor = Palette.accent,
                            activeTrackColor = Palette.accent,
                            inactiveTrackColor = Palette.track,
                        ),
                    )
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        Text("Era weight", style = MaterialTheme.typography.labelLarge)
                        Text("${eraWeight.toInt()}%", style = MaterialTheme.typography.bodySmall, color = Palette.accent)
                    }
                    Slider(
                        value = eraWeight,
                        onValueChange = { eraWeight = it },
                        valueRange = 0f..100f,
                        colors = SliderDefaults.colors(
                            thumbColor = Palette.accent,
                            activeTrackColor = Palette.accent,
                            inactiveTrackColor = Palette.track,
                        ),
                    )
                    Spacer(Modifier.height(6.dp))
                    Text("Sources", style = MaterialTheme.typography.labelLarge, color = Palette.muted)
                    Spacer(Modifier.height(4.dp))
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                        sourceFlags.forEach { (label, bit) ->
                            val enabled = (sources and bit) != 0
                            FilterChip(
                                selected = enabled,
                                onClick = {
                                    val next = sources xor bit
                                    if (next != 0) sources = next
                                },
                                label = { Text(label) },
                                colors = FilterChipDefaults.filterChipColors(
                                    containerColor = Palette.control,
                                    labelColor = Palette.muted,
                                    selectedContainerColor = Palette.selected,
                                    selectedLabelColor = Palette.accent,
                                ),
                                border = null,
                            )
                        }
                    }
                    Spacer(Modifier.height(4.dp))
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Text("Allow explicit", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                        Switch(checked = allowExplicit, onCheckedChange = { allowExplicit = it })
                    }
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Text("Skip recently played", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                        Switch(checked = skipRecent, onCheckedChange = { skipRecent = it })
                    }
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Text("Prefer unheard tracks", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                        Switch(checked = preferUnheard, onCheckedChange = { preferUnheard = it })
                    }
                }
            }
        }

        item {
            Text("Seeds (${seeds.size}/10)", style = MaterialTheme.typography.titleMedium)
            if (seeds.isNotEmpty()) {
                Spacer(Modifier.height(6.dp))
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    seeds.forEach { seed ->
                        InputChip(
                            selected = true,
                            onClick = { seeds = seeds.filterNot { it.id == seed.id } },
                            label = { Text(seed.title, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                            trailingIcon = { Icon(Icons.Filled.Close, contentDescription = "Remove seed", modifier = Modifier.size(16.dp)) },
                            colors = InputChipDefaults.inputChipColors(
                                selectedContainerColor = Palette.selected,
                                selectedLabelColor = Palette.accent,
                                selectedTrailingIconColor = Palette.accent,
                            ),
                            border = null,
                        )
                    }
                }
            }
            Spacer(Modifier.height(8.dp))
            OutlinedTextField(
                value = seedQuery,
                onValueChange = { seedQuery = it },
                placeholder = { Text("Search songs, artists, albums…", maxLines = 1, overflow = TextOverflow.Ellipsis) },
                leadingIcon = { Icon(Icons.Filled.Search, contentDescription = null, tint = Palette.muted) },
                trailingIcon = {
                    if (seedQuery.isNotEmpty()) {
                        IconButton(onClick = { seedQuery = "" }) {
                            Icon(Icons.Filled.Close, contentDescription = "Clear", tint = Palette.muted)
                        }
                    }
                },
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
                colors = OutlinedTextFieldDefaults.colors(
                    focusedBorderColor = Palette.accent,
                    unfocusedBorderColor = Palette.border,
                    focusedTextColor = Palette.text,
                    unfocusedTextColor = Palette.text,
                ),
            )
            LazyRow(
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                contentPadding = PaddingValues(top = 8.dp),
            ) {
                items(seedFilters) { (label, value) ->
                    FilterChip(
                        selected = seedFilter == value,
                        onClick = { seedFilter = value },
                        label = { Text(label) },
                        colors = FilterChipDefaults.filterChipColors(
                            containerColor = Palette.tile,
                            labelColor = Palette.text,
                            selectedContainerColor = Palette.selected,
                            selectedLabelColor = Palette.accent,
                        ),
                        border = null,
                    )
                }
            }
            LoadingLine(browser.loading)
        }

        if (searching && browser.drilled) {
            item {
                Row(
                    Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(8.dp))
                        .background(Palette.control)
                        .pressable(onClick = { Core.recSeedSearch(seedQuery.trim(), seedFilter) })
                        .padding(horizontal = 10.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back to search", tint = Palette.accent, modifier = Modifier.size(18.dp))
                    Text(browser.containerTitle.ifBlank { "Back to results" }, style = MaterialTheme.typography.labelLarge, color = Palette.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
            }
        }

        if (searching && browser.items.isNotEmpty()) {
            items(browser.items.take(15), key = { "seed:${it.kind}:${it.id}" }) { candidate ->
                val chosen = seeds.any { it.id == candidate.id }
                val isContainer = candidate.kind == BuildConfig.ITEM_ALBUM || candidate.kind == BuildConfig.ITEM_PLAYLIST
                SeedRow(
                    artwork = candidate.artwork,
                    kind = candidate.kind,
                    title = candidate.title,
                    detail = if (isContainer) "${subtitleKind(candidate.kind)} · Tap to browse tracks" else candidate.detail,
                    chosen = chosen,
                    isContainer = isContainer,
                    onClick = {
                        if (isContainer) {
                            Core.recSeedOpen(candidate)
                        } else {
                            toggleSeed(candidate.kind, candidate.id, candidate.title, candidate.detail)
                        }
                    },
                )
            }
        } else if (!searching) {
            if (core.history.isNotEmpty()) {
                item { Text("Recent searches", style = MaterialTheme.typography.labelLarge, color = Palette.muted) }
                items(core.history.take(5), key = { "hist:${it.id}" }) { item ->
                    SeedRow(
                        artwork = item.artwork,
                        kind = item.kind,
                        title = item.title,
                        detail = item.detail,
                        chosen = seeds.any { it.id == item.id },
                        isContainer = false,
                        onClick = { toggleSeed(item.kind, item.id, item.title, item.detail) },
                    )
                }
            }
            if (core.recommendedTracks.isNotEmpty()) {
                item { Text("Recommended songs", style = MaterialTheme.typography.labelLarge, color = Palette.muted) }
                items(core.recommendedTracks.take(5), key = { "recseed:${it.id}" }) { item ->
                    SeedRow(
                        artwork = item.artwork,
                        kind = item.kind,
                        title = item.title,
                        detail = item.detail,
                        chosen = seeds.any { it.id == item.id },
                        isContainer = false,
                        onClick = { toggleSeed(item.kind, item.id, item.title, item.detail) },
                    )
                }
            }
        }

        item {
            PillButton(
                label = if (preview.loading) "Generating Mixtape…" else "Generate Mixtape",
                filled = true,
                enabled = !preview.loading,
                modifier = Modifier.fillMaxWidth(),
                onClick = ::generate,
            )
            if (preview.error.isNotBlank()) {
                Spacer(Modifier.height(6.dp))
                Text(preview.error, style = MaterialTheme.typography.bodySmall, color = Palette.error)
            }
            if (preview.saveNotice.isNotBlank()) {
                Spacer(Modifier.height(6.dp))
                Text(preview.saveNotice, style = MaterialTheme.typography.bodySmall, color = Palette.accent)
            }
        }

        if (preview.ready && preview.tracks.isNotEmpty()) {
            item {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    PillButton(
                        label = if (preview.pinnedHome) "Pinned to Home" else "Pin to Home",
                        filled = false,
                        modifier = Modifier.weight(1f),
                        onClick = { Core.recPinHome(mixName.trim().ifBlank { "My Mixtape" }) },
                    )
                    PillButton(
                        label = if (preview.savingPlaylist) "Saving…" else "Save Playlist",
                        filled = false,
                        enabled = !preview.savingPlaylist,
                        modifier = Modifier.weight(1f),
                        onClick = { Core.recSavePlaylist(mixName.trim().ifBlank { "My Mixtape" }) },
                    )
                }
                Spacer(Modifier.height(8.dp))
                Text(
                    "Preview · ${preview.tracks.size} songs · ${preview.uniqueArtists} artists",
                    style = MaterialTheme.typography.titleMedium,
                )
            }

            itemsIndexed(preview.tracks, key = { idx, track -> "prev:${track.id}:$idx" }) { index, track ->
                Row(
                    Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(6.dp))
                        .pressable(onClick = { Core.recPlayPreview(index) })
                        .padding(vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Cover(track.artwork, Icons.Filled.MusicNote, Modifier.size(44.dp), radius = 4.dp)
                    Column(Modifier.weight(1f)) {
                        Text(track.title, style = MaterialTheme.typography.bodyMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(track.detail, style = MaterialTheme.typography.bodySmall, color = Palette.muted, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    IconButton(onClick = { Core.recPlayPreview(index) }) {
                        Icon(Icons.Filled.PlayArrow, contentDescription = "Play", tint = Palette.accent)
                    }
                    IconButton(onClick = { Core.recRemovePreviewTrack(index) }) {
                        Icon(Icons.Filled.Close, contentDescription = "Remove from preview", tint = Palette.muted)
                    }
                }
            }
        }
    }
}

private fun subtitleKind(kind: Int): String = when (kind) {
    BuildConfig.ITEM_ALBUM -> "Album"
    BuildConfig.ITEM_PLAYLIST -> "Playlist"
    BuildConfig.ITEM_ARTIST -> "Artist"
    else -> "Song"
}

@Composable
private fun SeedRow(
    artwork: String,
    kind: Int,
    title: String,
    detail: String,
    chosen: Boolean,
    isContainer: Boolean,
    onClick: () -> Unit,
) {
    Row(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(8.dp))
            .background(if (chosen) Palette.accentTint else Palette.tile)
            .pressable(onClick = onClick)
            .padding(horizontal = 10.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Cover(
            artwork,
            Icons.Filled.MusicNote,
            Modifier.size(40.dp),
            radius = if (kind == BuildConfig.ITEM_ARTIST) 20.dp else 4.dp,
            tint = coverTint(kind),
        )
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.bodyMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(detail, style = MaterialTheme.typography.bodySmall, color = Palette.muted, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
        Icon(
            when {
                chosen -> Icons.Filled.Check
                isContainer -> Icons.Filled.ExpandMore
                else -> Icons.Filled.Add
            },
            contentDescription = null,
            tint = if (chosen) Palette.accent else Palette.muted,
        )
    }
}
