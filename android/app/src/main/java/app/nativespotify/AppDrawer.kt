package app.nativespotify

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.background
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Logout
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.TrackChanges
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationDrawerItem
import androidx.compose.material3.NavigationDrawerItemDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch

@Composable
internal fun AppDrawer(
    core: CoreState,
    screen: String,
    drawerOpen: Boolean,
    messages: Messages,
    showMessages: (Conversation?, Boolean) -> Unit,
    closeDrawer: () -> Unit,
    push: (Destination) -> Unit,
    navigate: (String) -> Unit,
    selectFriend: (Int) -> Unit,
    logOut: () -> Unit,
    overlays: @Composable BoxScope.() -> Unit,
    content: @Composable BoxScope.() -> Unit,
) {
    val drawerWidth = (LocalConfiguration.current.screenWidthDp.dp * 0.9f).coerceAtMost(384.dp)
    val drawerPx = with(LocalDensity.current) { drawerWidth.toPx() }
    val drawerScroll = rememberScrollState()
    val drawerScope = rememberCoroutineScope()
    val drawerAnim = remember { Animatable(0f) }

    LaunchedEffect(drawerOpen) {
        val target = if (drawerOpen) 1f else 0f
        if (drawerAnim.value != target) {
            drawerAnim.animateTo(target, tween(260, easing = emphasizedEasing))
        }
    }

    val drawerProgress = drawerAnim.value

    Box(
        Modifier
            .fillMaxSize()
            .background(Palette.chrome)
            .pointerInput(drawerOpen) {
                if (!drawerOpen) return@pointerInput
                detectHorizontalDragGestures(
                    onDragStart = { drawerScope.launch { drawerAnim.stop() } },
                    onHorizontalDrag = { _, delta ->
                        drawerScope.launch {
                            drawerAnim.snapTo((drawerAnim.value + delta / drawerPx).coerceIn(0f, 1f))
                        }
                    },
                    onDragCancel = {
                        drawerScope.launch {
                            drawerAnim.animateTo(1f, spring(dampingRatio = Spring.DampingRatioNoBouncy, stiffness = Spring.StiffnessMedium))
                        }
                    },
                    onDragEnd = {
                        if (drawerAnim.value <= 0.78f) {
                            closeDrawer()
                            drawerScope.launch {
                                drawerAnim.animateTo(0f, tween(200, easing = emphasizedEasing))
                            }
                        } else {
                            drawerScope.launch {
                                drawerAnim.animateTo(1f, spring(dampingRatio = Spring.DampingRatioNoBouncy, stiffness = Spring.StiffnessMedium))
                            }
                        }
                    },
                )
            },
    ) {
        if (drawerProgress > 0.001f) {
            Column(
                Modifier
                    .width(drawerWidth)
                    .fillMaxSize()
                    .background(Palette.chrome)
                    .graphicsLayer {
                        translationX = -drawerPx * 0.25f * (1f - drawerProgress)
                    }
                    .statusBarsPadding()
                    .navigationBarsPadding()
                    .verticalScroll(drawerScroll)
                    .padding(top = 12.dp),
            ) {
                Row(
                    Modifier
                        .fillMaxWidth()
                        .pressable(label = "View profile") {
                            closeDrawer()
                            push(Destination("Profile", "browse:${BuildConfig.BROWSE_PROFILE_PLAYLISTS}"))
                        }
                        .padding(horizontal = 16.dp, vertical = 14.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Avatar(core.profile, size = 48.dp) {
                        closeDrawer()
                        push(Destination("Profile", "browse:${BuildConfig.BROWSE_PROFILE_PLAYLISTS}"))
                    }
                    Column(Modifier.weight(1f)) {
                        Text(
                            core.profile.name.ifBlank { "Spotify account" },
                            style = MaterialTheme.typography.titleMedium,
                            color = Palette.text,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                        Text("View profile", style = MaterialTheme.typography.bodySmall, color = Palette.muted)
                    }
                }

                HorizontalDivider(color = Palette.border, modifier = Modifier.padding(vertical = 8.dp))

                val itemColors = NavigationDrawerItemDefaults.colors(
                    selectedContainerColor = Palette.selected,
                    unselectedContainerColor = Palette.chrome,
                    selectedIconColor = Palette.accent,
                    unselectedIconColor = Palette.text,
                    selectedTextColor = Palette.text,
                    unselectedTextColor = Palette.text,
                )

                NavigationDrawerItem(
                    label = { Text("Identify song") },
                    icon = { Icon(Icons.Filled.TrackChanges, contentDescription = null, tint = Palette.text) },
                    selected = screen == "Identify",
                    onClick = {
                        closeDrawer()
                        navigate("Identify")
                    },
                    colors = itemColors,
                    modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                )

                NavigationDrawerItem(
                    label = { Text("Mixtape Builder") },
                    icon = { Icon(Icons.Filled.AutoAwesome, contentDescription = null) },
                    selected = screen == "Mixtape",
                    onClick = {
                        closeDrawer()
                        navigate("Mixtape")
                    },
                    colors = itemColors,
                    modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                )

                NavigationDrawerItem(
                    label = { Text("Settings") },
                    icon = { Icon(Icons.Filled.Settings, contentDescription = null) },
                    selected = screen == "Settings",
                    onClick = {
                        closeDrawer()
                        navigate("Settings")
                    },
                    colors = itemColors,
                    modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                )

                if (core.friends.available) {
                    HorizontalDivider(color = Palette.border, modifier = Modifier.padding(vertical = 8.dp))
                    FriendsDrawerSection(
                        friends = core.friends,
                        onSelectFriend = { index, _ -> selectFriend(index) },
                        onConnect = Core::friendsLogin,
                        onCancelConnect = Core::friendsCancelLogin,
                        onRefresh = Core::friendsRefresh,
                    )
                }

                if (core.friends.available && core.friends.connected) {
                    MessagesDrawer(messages, core.friends, showMessages)
                }

                Spacer(Modifier.weight(1f))
                Box(Modifier.fillMaxWidth().height(1.dp).background(Palette.border.copy(alpha = 0.45f)))
                Row(
                    Modifier
                        .fillMaxWidth()
                        .height(58.dp)
                        .pressable(label = "Log out") {
                            closeDrawer()
                            logOut()
                        }
                        .padding(horizontal = 24.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Icon(Icons.AutoMirrored.Filled.Logout, contentDescription = null, tint = Palette.muted)
                    Text("Log out", style = MaterialTheme.typography.labelLarge, color = Palette.muted)
                }
            }
        }

        Box(
            Modifier
                .fillMaxSize()
                .graphicsLayer {
                    translationX = drawerPx * drawerProgress
                },
        ) {
            content()

            if (drawerProgress > 0.001f) {
                Box(
                    Modifier
                        .fillMaxSize()
                        .background(Palette.body.copy(alpha = 0.45f * drawerProgress))
                        .clickable(
                            interactionSource = remember { MutableInteractionSource() },
                            indication = null,
                        ) { closeDrawer() },
                )
            }
        }

        overlays()
    }
}
