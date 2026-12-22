package app.nativespotify

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Person
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

private const val PROFILE_PLAYLIST_PREVIEW = 4

@Composable
internal fun ProfileScreen(
    core: CoreState,
    actions: SongActions,
    open: (Item) -> Unit,
    targetUser: String,
    openFollowers: (String) -> Unit,
    openFollowing: (String) -> Unit,
    openTop: (Int) -> Unit,
) {
    val state = rememberLazyListState()
    val list = core.list
    val viewingOther = targetUser.isNotBlank()
    val listMatches = list.kind == BuildConfig.BROWSE_PROFILE_PLAYLISTS &&
        (if (viewingOther) list.query == targetUser else list.query.isBlank())

    if (!listMatches) {
        Box(Modifier.padding(horizontal = 16.dp)) {
            ProfileRequestPending("Could not open this profile.") {
                if (viewingOther) {
                    Core.browseProfile(targetUser)
                } else {
                    Core.browse(BuildConfig.BROWSE_PROFILE_PLAYLISTS)
                }
            }
        }
        return
    }

    val headerReady = !viewingOther || core.viewedProfile.id == targetUser
    val profile = profileHeaderFor(targetUser, core.profile, core.viewedProfile, headerReady)
    val social = core.profileSocial
    val socialTarget = if (viewingOther) targetUser else profile.id
    val socialReady = core.friends.connected && social.loaded &&
        socialTarget.isNotBlank() && social.user == socialTarget
    val followersCount = if (socialReady) profileCountValue(social.followersKnown, social.followers) else null
    val followingCount = if (socialReady) profileCountValue(social.followingKnown, social.following) else null
    val previewsMatch = core.friends.connected && socialTarget.isNotBlank() &&
        core.profilePreviews.user == socialTarget
    val followerPreview = if (previewsMatch) core.profilePreviews.followers else emptyList()
    val followingPreview = if (previewsMatch) core.profilePreviews.following else emptyList()
    val showFollowersPreview = followersCount != null || followerPreview.isNotEmpty()
    val showFollowingPreview = followingCount != null || followingPreview.isNotEmpty()
    val showSocial = showFollowersPreview || showFollowingPreview
    val showOwnTop = profileShowsOwnTop(targetUser)
    val topError = showOwnTop && !core.profileTop.loaded && core.profileTop.error.isNotBlank()
    val topBlocks = when {
        topError -> 1
        showOwnTop -> 2
        else -> 0
    }
    val headerBlocks = 2 + (if (showSocial) 1 else 0) + topBlocks

    if (waitingForRows(state, list, true)) {
        return
    }

    FollowWindow(state, list, header = headerBlocks)

    var showAllPlaylists by rememberSaveable(targetUser) { mutableStateOf(false) }
    val visiblePlaylists = if (showAllPlaylists) list.count else minOf(list.count, PROFILE_PLAYLIST_PREVIEW)
    val hasMorePlaylists = list.count > PROFILE_PLAYLIST_PREVIEW || list.more

    Box(
        Modifier
            .fillMaxSize()
            .background(Palette.body),
    ) {
        LazyColumn(state = state, contentPadding = PaddingValues(bottom = 24.dp)) {
            item(key = "profile-header") {
                ProfileHeader(
                    profile = profile,
                    displayName = profile.name.ifBlank { if (viewingOther) targetUser else "Spotify account" },
                    followersCount = followersCount,
                    followingCount = followingCount,
                    countsLoading = core.friends.connected && socialTarget.isNotBlank() && !socialReady,
                    onOpenFollowers = { openFollowers(socialTarget) },
                    onOpenFollowing = { openFollowing(socialTarget) },
                )
            }

            if (showSocial) {
                item(key = "profile-social") {
                    SocialPreviews(
                        followersCount = followersCount,
                        followingCount = followingCount,
                        followers = followerPreview,
                        following = followingPreview,
                        onOpenFollowers = { openFollowers(socialTarget) },
                        onOpenFollowing = { openFollowing(socialTarget) },
                    )
                }
            }

            if (topError) {
                item(key = "profile-top-error") {
                    Box(Modifier.padding(horizontal = 16.dp)) {
                        EmptyLine(core.profileTop.error)
                    }
                }
            } else if (showOwnTop) {
                item(key = "profile-top-artists") {
                    TopPreviewSection(
                        title = "Top artists this month",
                        entries = core.profileTop.artists,
                        count = core.profileTop.artistCount,
                        loading = core.profileTop.loading,
                        loaded = core.profileTop.loaded,
                        round = true,
                        empty = "No top artists yet.",
                        seeAll = { openTop(BuildConfig.BROWSE_TOP_ARTISTS) },
                        onClick = { item -> open(item) },
                    )
                }

                item(key = "profile-top-tracks") {
                    TopPreviewSection(
                        title = "Top tracks this month",
                        entries = core.profileTop.tracks,
                        count = core.profileTop.trackCount,
                        loading = core.profileTop.loading,
                        loaded = core.profileTop.loaded,
                        round = false,
                        empty = "No top tracks yet.",
                        seeAll = { openTop(BuildConfig.BROWSE_TOP_TRACKS) },
                        onClick = { item -> actions.play(item) },
                    )
                }
            }

            item(key = "profile-playlists-title") {
                Column(
                    Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 16.dp)
                        .padding(top = 12.dp),
                ) {
                    Text(
                        "Public playlists",
                        Modifier.semantics { heading() },
                        style = MaterialTheme.typography.titleLarge,
                        color = Palette.text,
                    )
                    LoadingLine(list.loading)
                }
            }

            if (list.loaded && list.count == 0) {
                item(key = "profile-playlists-empty") {
                    Box(Modifier.padding(horizontal = 16.dp)) {
                        EmptyLine("No public playlists.")
                    }
                }
            }

            items(visiblePlaylists, key = { index ->
                list.row(index)?.let { "${it.id}:$index" } ?: "slot:$index"
            }) { index ->
                ProfilePlaylistRow(list.row(index)) { item -> open(item) }
            }

            if (!showAllPlaylists && hasMorePlaylists) {
                item(key = "profile-playlists-see-all") {
                    Box(Modifier.fillMaxWidth().padding(top = 12.dp), contentAlignment = Alignment.Center) {
                        OutlinedButton(
                            onClick = { showAllPlaylists = true },
                            border = BorderStroke(1.dp, Palette.outline),
                            colors = ButtonDefaults.outlinedButtonColors(contentColor = Palette.text),
                        ) {
                            Text("See all playlists")
                        }
                    }
                }
            }

            if (showAllPlaylists && hasMorePlaylists) {
                item(key = "profile-playlists-show-fewer") {
                    Box(Modifier.fillMaxWidth().padding(top = 12.dp), contentAlignment = Alignment.Center) {
                        OutlinedButton(
                            onClick = { showAllPlaylists = false },
                            border = BorderStroke(1.dp, Palette.outline),
                            colors = ButtonDefaults.outlinedButtonColors(contentColor = Palette.text),
                        ) {
                            Text("Show fewer playlists")
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun ProfileHeader(
    profile: CoreProfile,
    displayName: String,
    followersCount: Long?,
    followingCount: Long?,
    countsLoading: Boolean,
    onOpenFollowers: () -> Unit,
    onOpenFollowing: () -> Unit,
) {
    @Composable
    fun countSkeleton(width: Int) {
        Box(
            Modifier
                .size(width.dp, 14.dp)
                .clip(RoundedCornerShape(4.dp))
                .background(Palette.hover),
        )
    }
    Column(
        Modifier
            .fillMaxWidth()
            .background(Brush.verticalGradient(listOf(Palette.artTint, Palette.body)))
            .padding(horizontal = 16.dp)
            .padding(top = 12.dp, bottom = 8.dp),
    ) {
        Row(
            Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(16.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(
                Modifier.size(112.dp).clip(CircleShape).background(Palette.accent),
                contentAlignment = Alignment.Center,
            ) {
                Text(
                    displayName.take(1).uppercase().ifBlank { "?" },
                    style = MaterialTheme.typography.displaySmall,
                    color = Palette.body,
                )

                if (profile.artwork.isNotBlank()) {
                    Cover(profile.artwork, Icons.Filled.Person, Modifier.size(112.dp), radius = 56.dp)
                }
            }

            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text("Profile", style = MaterialTheme.typography.labelMedium, color = Palette.muted)
                Text(
                    displayName,
                    Modifier.semantics { heading() },
                    style = MaterialTheme.typography.headlineSmall,
                    fontWeight = FontWeight.SemiBold,
                    color = Palette.text,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )

                Row(horizontalArrangement = Arrangement.spacedBy(16.dp), verticalAlignment = Alignment.CenterVertically) {
                    if (followersCount != null) {
                        Text(
                            "%,d followers".format(followersCount),
                            Modifier.pressable(label = "Followers", onClick = onOpenFollowers),
                            style = MaterialTheme.typography.bodyMedium,
                            color = Palette.text,
                        )
                    } else if (countsLoading) {
                        countSkeleton(80)
                    }

                    if (followingCount != null) {
                        Text(
                            "%,d following".format(followingCount),
                            Modifier.pressable(label = "Following", onClick = onOpenFollowing),
                            style = MaterialTheme.typography.bodyMedium,
                            color = Palette.text,
                        )
                    } else if (countsLoading) {
                        countSkeleton(72)
                    }
                }
            }
        }
    }
}

@Composable
private fun SocialPreviews(
    followersCount: Long?,
    followingCount: Long?,
    followers: List<ProfilePersonInfo>,
    following: List<ProfilePersonInfo>,
    onOpenFollowers: () -> Unit,
    onOpenFollowing: () -> Unit,
) {
    Column(
        Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        if (followersCount != null || followers.isNotEmpty()) {
            SocialPreviewRow("Followers", followersCount, followers, onOpenFollowers)
        }

        if (followingCount != null || following.isNotEmpty()) {
            SocialPreviewRow("Following", followingCount, following, onOpenFollowing)
        }
    }
}

@Composable
private fun SocialPreviewRow(
    label: String,
    count: Long?,
    people: List<ProfilePersonInfo>,
    onOpen: () -> Unit,
) {
    val detail = profilePeoplePreviewDetail(people, count)

    Row(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(14.dp))
            .background(Palette.tile)
            .pressable(label = label, onClick = onOpen)
            .padding(horizontal = 14.dp, vertical = 12.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Row(horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically) {
            if (people.isEmpty()) {
                Cover("", Icons.Filled.Person, Modifier.size(40.dp), radius = 20.dp, tint = Palette.hover)
            } else {
                people.take(3).forEach { person ->
                    Cover(
                        person.image,
                        Icons.Filled.Person,
                        Modifier.size(40.dp),
                        radius = 20.dp,
                        tint = Palette.hover,
                    )
                }
            }
        }

        Column(Modifier.weight(1f)) {
            Text(label, style = MaterialTheme.typography.bodyLarge, color = Palette.text)
            if (detail.isNotEmpty()) {
                Text(
                    detail,
                    style = MaterialTheme.typography.bodySmall,
                    color = Palette.muted,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }

        Text("See all", style = MaterialTheme.typography.labelLarge, color = Palette.accent)
    }
}

@Composable
private fun TopPreviewSection(
    title: String,
    entries: List<Item>,
    count: Int,
    loading: Boolean,
    loaded: Boolean,
    round: Boolean,
    empty: String,
    seeAll: () -> Unit,
    onClick: (Item) -> Unit,
) {
    Column(
        Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp)
            .padding(top = 12.dp),
    ) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text(
                title,
                Modifier.weight(1f).semantics { heading() },
                style = MaterialTheme.typography.titleLarge,
                color = Palette.text,
            )

            if (loaded && count > 0) {
                TextButton(onClick = seeAll) {
                    Text("See all", color = Palette.accent)
                }
            }
        }

        when {
            entries.isNotEmpty() -> {
                LazyRow(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    items(entries.size, key = { index -> "${entries[index].uri}:$index" }) { index ->
                        TopCard(entries[index], round) { item -> onClick(item) }
                    }
                }
            }
            loading -> SkeletonShelfRow(circle = round, count = 4)
            loaded -> EmptyLine(empty)
            else -> Unit
        }
    }
}

@Composable
private fun TopCard(item: Item, round: Boolean, onClick: (Item) -> Unit) {
    Column(
        Modifier
            .width(104.dp)
            .clip(RoundedCornerShape(8.dp))
            .pressable(label = "Open ${item.title}", onClick = { onClick(item) })
            .padding(4.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Cover(
            item.artwork,
            if (round) Icons.Filled.Person else Icons.Filled.MusicNote,
            Modifier.size(92.dp),
            radius = if (round) 46.dp else 6.dp,
            tint = coverTint(item.kind),
        )
        Spacer(Modifier.height(6.dp))
        Text(
            item.title,
            style = MaterialTheme.typography.labelMedium,
            color = Palette.text,
            textAlign = TextAlign.Center,
            maxLines = 2,
            overflow = TextOverflow.Ellipsis,
        )
        if (!round && item.detail.isNotBlank()) {
            Text(
                item.detail,
                style = MaterialTheme.typography.labelSmall,
                color = Palette.muted,
                textAlign = TextAlign.Center,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

@Composable
private fun ProfilePlaylistRow(item: Item?, open: (Item) -> Unit) {
    if (item == null) {
        Box(Modifier.padding(horizontal = 16.dp)) {
            SkeletonRow()
        }
        return
    }

    Box(Modifier.fillMaxWidth().padding(horizontal = 16.dp), contentAlignment = Alignment.Center) {
        Row(
            Modifier
                .widthIn(max = 520.dp)
                .fillMaxWidth()
                .clip(RoundedCornerShape(8.dp))
                .pressable(label = "Open ${item.title}", onClick = { open(item) })
                .padding(vertical = 8.dp, horizontal = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(12.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Cover(
                item.artwork,
                Icons.Filled.MusicNote,
                Modifier.size(64.dp),
                radius = 6.dp,
                tint = coverTint(item.kind),
            )

            Column(Modifier.weight(1f)) {
                Text(
                    item.title,
                    style = MaterialTheme.typography.bodyLarge,
                    color = Palette.text,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )
                val meta = subtitle(item)
                if (meta.isNotEmpty()) {
                    Text(
                        meta,
                        style = MaterialTheme.typography.bodyMedium,
                        color = Palette.muted,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }
        }
    }
}

@Composable
internal fun TopScreen(
    core: CoreState,
    actions: SongActions,
    open: (Item) -> Unit,
    expectedKind: Int,
) {
    val list = core.list

    if (expectedKind >= 0 && list.kind != expectedKind) {
        Column(Modifier.fillMaxWidth()) { LoadingLine(true) }
        return
    }

    val state = rememberLazyListState()
    val top = core.profileTop
    val loading = list.loading || top.loading

    if (waitingForRows(state, list, true)) {
        return
    }

    FollowWindow(state, list, header = 1)

    LazyColumn(state = state, contentPadding = PaddingValues(bottom = 24.dp)) {
        item(key = "top-title") {
            Column(Modifier.fillMaxWidth().padding(top = 8.dp)) {
                Text(
                    when (expectedKind) {
                        BuildConfig.BROWSE_TOP_ARTISTS -> "Top artists this month"
                        BuildConfig.BROWSE_TOP_TRACKS -> "Top tracks this month"
                        else -> list.title.ifBlank { "Top this month" }
                    },
                    Modifier.semantics { heading() },
                    style = MaterialTheme.typography.headlineSmall,
                    color = Palette.text,
                )
                LoadingLine(loading)
                if (!list.loaded && !loading && top.error.isNotEmpty()) {
                    EmptyLine(top.error)
                }
            }
        }

        if (!list.loaded && list.count == 0) {
            if (loading) {
                items(5) { SkeletonRow(circle = expectedKind == BuildConfig.BROWSE_TOP_ARTISTS) }
            }
            return@LazyColumn
        }

        if (list.loaded && list.count == 0) {
            item { EmptyLine("Nothing here yet.") }
        }

        rows(list, numbered = false, actions, open)
    }
}
