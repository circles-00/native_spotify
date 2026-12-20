package app.nativespotify

import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.StartOffset
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowRight
import androidx.compose.material.icons.automirrored.filled.QueueMusic
import androidx.compose.material.icons.filled.Album
import androidx.compose.material.icons.filled.Group
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import coil.compose.AsyncImage

@Composable
internal fun EqualizerBars(
    color: Color,
    modifier: Modifier = Modifier.size(12.dp),
    phaseIndex: Int = 0,
) {
    val transition = rememberInfiniteTransition(label = "friendEqualizer")
    val seed = ((phaseIndex % 7) + 7) % 7
    val h0 by transition.animateFloat(
        initialValue = 0.25f,
        targetValue = 0.92f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 390, easing = FastOutSlowInEasing),
            repeatMode = RepeatMode.Reverse,
            initialStartOffset = StartOffset((seed * 73) % 390),
        ),
        label = "eqBar0",
    )
    val h1 by transition.animateFloat(
        initialValue = 0.34f,
        targetValue = 1.0f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 470, easing = FastOutSlowInEasing),
            repeatMode = RepeatMode.Reverse,
            initialStartOffset = StartOffset((170 + seed * 91) % 470),
        ),
        label = "eqBar1",
    )
    val h2 by transition.animateFloat(
        initialValue = 0.22f,
        targetValue = 0.86f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 530, easing = FastOutSlowInEasing),
            repeatMode = RepeatMode.Reverse,
            initialStartOffset = StartOffset((310 + seed * 67) % 530),
        ),
        label = "eqBar2",
    )

    Canvas(modifier) {
        val barWidth = size.width * 0.22f
        val gap = (size.width - barWidth * 3f) / 2f
        val heights = floatArrayOf(h0, h1, h2)
        val radius = CornerRadius(barWidth * 0.45f, barWidth * 0.45f)

        for (i in 0 until 3) {
            val h = size.height * heights[i]
            val x = i * (barWidth + gap)
            drawRoundRect(
                color = color,
                topLeft = Offset(x, size.height - h),
                size = Size(barWidth, h),
                cornerRadius = radius,
            )
        }
    }
}

@Composable
internal fun FriendAvatar(
    imageUrl: String,
    isPlaying: Boolean,
    size: Dp,
    ringBackground: Color = Palette.chrome,
) {
    val ringColor = if (isPlaying) Palette.accent else Palette.border.copy(alpha = 0.7f)
    val ringWidth = if (isPlaying) 2.dp else 1.dp

    Box(
        modifier = Modifier
            .size(size)
            .clip(CircleShape)
            .border(ringWidth, ringColor, CircleShape)
            .padding(if (isPlaying) 3.dp else 1.dp)
            .clip(CircleShape)
            .background(Palette.control),
        contentAlignment = Alignment.Center,
    ) {
        Icon(
            Icons.Filled.Person,
            contentDescription = null,
            tint = Palette.muted,
            modifier = Modifier.size(size * 0.45f),
        )

        if (imageUrl.isNotEmpty()) {
            AsyncImage(
                model = imageUrl,
                contentDescription = null,
                contentScale = ContentScale.Crop,
                modifier = Modifier
                    .fillMaxSize()
                    .clip(CircleShape),
            )
        }
    }
}

@Composable
internal fun FriendsDrawerSection(
    friends: FriendsInfo,
    onSelectFriend: (Int, FriendActivityInfo) -> Unit,
    onConnect: () -> Unit,
    onCancelConnect: () -> Unit,
    onRefresh: () -> Unit,
) {
    if (!friends.available) {
        return
    }

    val isWaitingForLogin = !friends.connected && friends.state == BuildConfig.FRIENDS_LOADING
    val isLoadingList = friends.connected && friends.state == BuildConfig.FRIENDS_LOADING && friends.items.isEmpty()

    Column(Modifier.fillMaxWidth().padding(top = 6.dp, bottom = 8.dp)) {
        Row(
            Modifier
                .fillMaxWidth()
                .padding(start = 18.dp, end = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                "Listening activity",
                style = MaterialTheme.typography.titleSmall,
                color = Palette.text,
                modifier = Modifier.weight(1f),
            )

            if (friends.connected) {
                IconButton(
                    onClick = onRefresh,
                    enabled = friends.state != BuildConfig.FRIENDS_LOADING,
                    modifier = Modifier.size(34.dp),
                ) {
                    Icon(
                        Icons.Filled.Refresh,
                        contentDescription = "Refresh listening activity",
                        tint = if (friends.state == BuildConfig.FRIENDS_LOADING) Palette.disabled else Palette.muted,
                        modifier = Modifier.size(18.dp),
                    )
                }
            }
        }

        Spacer(Modifier.height(8.dp))

        when {
            isWaitingForLogin -> {
                Column(
                    Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp)
                        .clip(RoundedCornerShape(12.dp))
                        .background(Palette.tile)
                        .padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Text(
                        "Waiting for Spotify sign-in...",
                        style = MaterialTheme.typography.titleSmall,
                        color = Palette.text,
                    )
                    Text(
                        "Complete the extra sign-in in your browser to continue.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Palette.muted,
                    )
                    Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                        PillButton("Cancel", filled = false, onClick = onCancelConnect)
                    }
                }
            }

            !friends.connected -> {
                Column(
                    Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp)
                        .clip(RoundedCornerShape(12.dp))
                        .background(Palette.tile)
                        .padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        Box(
                            Modifier
                                .size(30.dp)
                                .clip(CircleShape)
                                .background(Palette.accentTint),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(
                                Icons.Filled.Group,
                                contentDescription = null,
                                tint = Palette.accent,
                                modifier = Modifier.size(17.dp),
                            )
                        }
                        Text(
                            "See what friends play",
                            style = MaterialTheme.typography.titleSmall,
                            color = Palette.text,
                        )
                    }

                    Text(
                        "Needs an extra Spotify sign-in with additional permissions to show your friends' live activity.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Palette.muted,
                    )

                    if (friends.error.isNotBlank()) {
                        Text(
                            friends.error,
                            style = MaterialTheme.typography.bodySmall,
                            color = Palette.error,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }

                    Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                        PillButton("Continue with Spotify", filled = true, onClick = onConnect)
                    }
                }
            }

            isLoadingList -> {
                LazyRow(
                    contentPadding = PaddingValues(horizontal = 16.dp),
                    horizontalArrangement = Arrangement.spacedBy(14.dp),
                ) {
                    items(4) {
                        Column(
                            Modifier.width(70.dp),
                            horizontalAlignment = Alignment.CenterHorizontally,
                        ) {
                            Box(
                                Modifier
                                    .size(58.dp)
                                    .clip(CircleShape)
                                    .background(Palette.control),
                            )
                            Spacer(Modifier.height(8.dp))
                            Box(
                                Modifier
                                    .width(50.dp)
                                    .height(10.dp)
                                    .clip(RoundedCornerShape(5.dp))
                                    .background(Palette.control),
                            )
                            Spacer(Modifier.height(5.dp))
                            Box(
                                Modifier
                                    .width(62.dp)
                                    .height(9.dp)
                                    .clip(RoundedCornerShape(4.dp))
                                    .background(Palette.tile),
                            )
                        }
                    }
                }
            }

            friends.state == BuildConfig.FRIENDS_ERROR && friends.items.isEmpty() -> {
                Column(
                    Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp)
                        .clip(RoundedCornerShape(12.dp))
                        .background(Palette.tile)
                        .padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Text(
                        friends.error.ifBlank { "Couldn't load listening activity." },
                        style = MaterialTheme.typography.bodySmall,
                        color = Palette.error,
                    )
                    PillButton("Retry", filled = false, onClick = onRefresh)
                }
            }

            friends.items.isEmpty() -> {
                Text(
                    "No recent friend activity yet.",
                    style = MaterialTheme.typography.bodySmall,
                    color = Palette.muted,
                    modifier = Modifier.padding(horizontal = 18.dp, vertical = 6.dp),
                )
            }

            else -> {
                LazyRow(
                    contentPadding = PaddingValues(horizontal = 16.dp),
                    horizontalArrangement = Arrangement.spacedBy(14.dp),
                ) {
                    itemsIndexed(friends.items, key = { idx, item -> "${item.userUri}:$idx" }) { index, friend ->
                        Column(
                            Modifier
                                .width(72.dp)
                                .clip(RoundedCornerShape(10.dp))
                                .pressable(label = "View ${friend.userName}'s listening activity") {
                                    onSelectFriend(index, friend)
                                }
                                .padding(vertical = 4.dp),
                            horizontalAlignment = Alignment.CenterHorizontally,
                        ) {
                            Box(Modifier.size(62.dp)) {
                                FriendAvatar(
                                    imageUrl = friend.userImage,
                                    isPlaying = friend.isPlaying,
                                    size = 58.dp,
                                )

                                Box(
                                    Modifier
                                        .align(Alignment.BottomEnd)
                                        .size(24.dp)
                                        .clip(RoundedCornerShape(6.dp))
                                        .background(Palette.chrome)
                                        .padding(2.dp)
                                        .clip(RoundedCornerShape(4.dp))
                                        .background(Palette.control),
                                    contentAlignment = Alignment.Center,
                                ) {
                                    Icon(
                                        Icons.Filled.MusicNote,
                                        contentDescription = null,
                                        tint = Palette.muted,
                                        modifier = Modifier.size(12.dp),
                                    )
                                    if (friend.trackImage.isNotEmpty()) {
                                        AsyncImage(
                                            model = friend.trackImage,
                                            contentDescription = null,
                                            contentScale = ContentScale.Crop,
                                            modifier = Modifier.fillMaxSize(),
                                        )
                                    }
                                }
                            }

                            Spacer(Modifier.height(6.dp))

                            Text(
                                friend.userName.ifBlank { "Friend" },
                                style = MaterialTheme.typography.labelMedium,
                                color = Palette.text,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                                textAlign = TextAlign.Center,
                            )

                            Spacer(Modifier.height(2.dp))

                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(3.dp),
                            ) {
                                if (friend.isPlaying) {
                                    EqualizerBars(
                                        color = Palette.accent,
                                        modifier = Modifier.size(10.dp),
                                        phaseIndex = index,
                                    )
                                }
                                Text(
                                    friend.trackName.ifBlank { "Listening" },
                                    style = MaterialTheme.typography.bodySmall,
                                    color = if (friend.isPlaying) Palette.accent else Palette.muted,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                )
                            }
                        }
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun FriendActivitySheet(
    friend: FriendActivityInfo,
    onDismiss: () -> Unit,
    onPlay: () -> Unit,
    onEnqueue: ((Item) -> Unit)?,
    onOpenItem: (Item) -> Unit,
    onOpenProfile: (String) -> Unit,
) {
    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val trackItem = friend.trackItem()
    val artistItem = friend.artistItem()
    val albumItem = friend.albumItem()
    val contextItem = friend.contextItem()
    val openContextTarget = contextItem ?: albumItem

    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = sheetState,
        containerColor = Palette.sheet,
        contentColor = Palette.text,
    ) {
        Column(
            Modifier
                .fillMaxWidth()
                .navigationBarsPadding()
                .padding(horizontal = 20.dp)
                .padding(bottom = 24.dp),
        ) {
            Row(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(10.dp))
                    .then(
                        if (friend.userId.isNotEmpty()) {
                            Modifier.clickable {
                                onDismiss()
                                onOpenProfile(friend.userId)
                            }
                        } else {
                            Modifier
                        },
                    )
                    .padding(vertical = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                FriendAvatar(
                    imageUrl = friend.userImage,
                    isPlaying = friend.isPlaying,
                    size = 46.dp,
                    ringBackground = Palette.sheet,
                )

                Column(Modifier.weight(1f)) {
                    Text(
                        friend.userName.ifBlank { "Friend" },
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.SemiBold,
                        color = Palette.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                    ) {
                        if (friend.isPlaying) {
                            EqualizerBars(
                                color = Palette.accent,
                                modifier = Modifier.size(11.dp),
                                phaseIndex = friend.userName.hashCode(),
                            )
                        }
                        Text(
                            if (friend.isPlaying) "Listening now" else friend.age.ifBlank { "Recently active" },
                            style = MaterialTheme.typography.bodySmall,
                            color = if (friend.isPlaying) Palette.accent else Palette.muted,
                        )
                    }
                }

                if (friend.userId.isNotEmpty()) {
                    Icon(
                        Icons.AutoMirrored.Filled.KeyboardArrowRight,
                        contentDescription = "Open profile",
                        tint = Palette.muted,
                    )
                }
            }

            Spacer(Modifier.height(14.dp))

            Row(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(14.dp))
                    .background(Palette.tile)
                    .padding(12.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Cover(
                    url = friend.trackImage,
                    fallback = Icons.Filled.MusicNote,
                    modifier = Modifier
                        .size(56.dp)
                        .then(
                            if (albumItem != null) {
                                Modifier.clickable {
                                    onDismiss()
                                    onOpenItem(albumItem)
                                }
                            } else {
                                Modifier
                            },
                        ),
                    radius = 8.dp,
                )

                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                    Text(
                        friend.trackName.ifBlank { "Unknown track" },
                        style = MaterialTheme.typography.titleSmall,
                        color = Palette.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = if (albumItem != null) {
                            Modifier.clickable {
                                onDismiss()
                                onOpenItem(albumItem)
                            }
                        } else {
                            Modifier
                        },
                    )

                    if (friend.artistName.isNotEmpty()) {
                        Text(
                            friend.artistName,
                            style = MaterialTheme.typography.bodySmall,
                            color = Palette.muted,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = if (artistItem != null) {
                                Modifier.clickable {
                                    onDismiss()
                                    onOpenItem(artistItem)
                                }
                            } else {
                                Modifier
                            },
                        )
                    }

                    if (friend.contextName.isNotEmpty()) {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(4.dp),
                            modifier = if (openContextTarget != null) {
                                Modifier.clickable {
                                    onDismiss()
                                    onOpenItem(openContextTarget)
                                }
                            } else {
                                Modifier
                            },
                        ) {
                            Icon(
                                if (friend.contextKind == BuildConfig.ITEM_ALBUM) {
                                    Icons.Filled.Album
                                } else {
                                    Icons.AutoMirrored.Filled.QueueMusic
                                },
                                contentDescription = null,
                                tint = Palette.muted,
                                modifier = Modifier.size(13.dp),
                            )
                            Text(
                                friend.contextName,
                                style = MaterialTheme.typography.bodySmall,
                                color = Palette.muted,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                    }
                }

                Box(
                    Modifier
                        .size(44.dp)
                        .clip(CircleShape)
                        .background(Palette.accent)
                        .pressable(label = "Play ${friend.trackName}") {
                            onDismiss()
                            onPlay()
                        },
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        Icons.Filled.PlayArrow,
                        contentDescription = "Play",
                        tint = Palette.body,
                        modifier = Modifier.size(26.dp),
                    )
                }
            }

            Spacer(Modifier.height(14.dp))

            Row(
                Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                if (trackItem != null && onEnqueue != null) {
                    PillButton("Queue", filled = false) {
                        onEnqueue(trackItem)
                        onDismiss()
                    }
                }

                if (openContextTarget != null) {
                    val label = when (openContextTarget.kind) {
                        BuildConfig.ITEM_PLAYLIST -> "Playlist"
                        BuildConfig.ITEM_ALBUM -> "Album"
                        else -> "Open"
                    }
                    PillButton(label, filled = false) {
                        onDismiss()
                        onOpenItem(openContextTarget)
                    }
                }

                if (artistItem != null) {
                    PillButton("Artist", filled = false) {
                        onDismiss()
                        onOpenItem(artistItem)
                    }
                }
            }
        }
    }
}

@Composable
internal fun FriendsDisconnectDialog(
    onConfirm: () -> Unit,
    onDismiss: () -> Unit,
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = Palette.sheet,
        titleContentColor = Palette.text,
        textContentColor = Palette.muted,
        title = {
            Text("Disconnect Spotify?", style = MaterialTheme.typography.titleMedium)
        },
        text = {
            Text(
                "Listening activity and Spotify radio stop until you sign in again. Radio and mixes use the " +
                    "built-in engine meanwhile.",
                style = MaterialTheme.typography.bodyMedium,
            )
        },
        confirmButton = {
            TextButton(onClick = onConfirm) {
                Text("Disconnect", color = Palette.error, fontWeight = FontWeight.SemiBold)
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text("Cancel", color = Palette.muted)
            }
        },
    )
}
