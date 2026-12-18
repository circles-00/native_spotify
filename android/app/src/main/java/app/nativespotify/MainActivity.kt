package app.nativespotify

import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.activity.BackEventCompat
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.PredictiveBackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.EnterExitState
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.Logout
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.TrackChanges
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationDrawerItem
import androidx.compose.material3.NavigationDrawerItemDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import coil.Coil
import coil.ImageLoader
import kotlin.math.abs
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.launch

class MainActivity : ComponentActivity() {
    private val openIdentifyNonce = MutableStateFlow(0)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        Core.start(applicationContext)
        enableEdgeToEdge()

        if (intent?.getBooleanExtra(EXTRA_OPEN_IDENTIFY, false) == true) {
            openIdentifyNonce.value += 1
        }

        Coil.setImageLoader(ImageLoader.Builder(this).crossfade(true).build())
        setContent { NativeTheme { App() } }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        if (intent.getBooleanExtra(EXTRA_OPEN_IDENTIFY, false)) {
            openIdentifyNonce.value += 1
        }
    }

    override fun onStart() {
        super.onStart()
        ShazamController.appForeground = true
        Core.setVisible(true)
        EngineHost.ensureHealthy()
    }

    override fun onStop() {
        ShazamController.appForeground = false
        Core.setVisible(false)
        super.onStop()
    }

    @Composable
    private fun App() {
        val core by Core.state.collectAsState()
        val engineStatus by Engine.state.collectAsState()

        if (!core.started) {
            Box(Modifier.fillMaxSize().background(Palette.body))
            return
        }

        if (!core.authenticated) {
            LoginScreen(
                connecting = core.connecting,
                status = core.status,
                savedClientId = core.clientId,
                saveClientId = Core::setClientId,
                openDashboard = { openUrl("https://developer.spotify.com/dashboard") },
                login = Core::connect,
            )
            return
        }

        Shell(core, engineStatus) {
            Core.disconnect()
        }
    }

    private class Frozen(var state: CoreState)

    @Composable
    private fun Shell(core: CoreState, engineStatus: EngineStatus, logOut: () -> Unit) {
        var tab by rememberSaveable { mutableStateOf("Home") }
        var stacksText by rememberSaveable { mutableStateOf("{}") }
        val stacks = remember(stacksText) { decodeStacks(stacksText) }
        var query by rememberSaveable { mutableStateOf("") }
        var filter by rememberSaveable { mutableStateOf(BuildConfig.SEARCH_ALL) }
        var librarySection by rememberSaveable { mutableStateOf(LIBRARY_PLAYLISTS) }
        var selected by remember { mutableStateOf<Item?>(null) }
        var addingToPlaylist by remember { mutableStateOf<Item?>(null) }
        var sleepTimerOpen by rememberSaveable { mutableStateOf(false) }
        var drawerOpen by rememberSaveable { mutableStateOf(false) }
        var selectedFriendIndex by remember { mutableStateOf<Int?>(null) }
        var confirmFriendsDisconnect by remember { mutableStateOf(false) }
        var createOpen by remember { mutableStateOf(false) }
        var devicesOpen by remember { mutableStateOf(false) }
        var playerOpen by rememberSaveable { mutableStateOf(false) }
        var playerSubScreen by rememberSaveable { mutableStateOf("") }
        val homeList = rememberLazyListState()

        var backNav by remember { mutableStateOf(false) }
        var backProgress by remember { mutableStateOf(0f) }
        var backFromLeft by remember { mutableStateOf(true) }

        fun stack(name: String) = stacks[name].orEmpty()

        fun setStack(name: String, entries: List<Destination>) {
            stacksText = encodeStacks(stacks + (name to entries))
        }

        val top = stack(tab).lastOrNull()
        val screen = top?.screen.orEmpty()

        fun replayRoot(name: String) {
            if (name == "Search" && query.isNotBlank() && spotifyUri(query) == null) {
                Core.search(query.trim(), filter)
            }

            if (name == "Library" && librarySection != LIBRARY_PLAYLISTS) {
                Core.browse(if (librarySection == LIBRARY_ALBUMS) BuildConfig.BROWSE_SAVED_ALBUMS else BuildConfig.BROWSE_FOLLOWED_ARTISTS)
            }
        }

        fun restore(destination: Destination?) {
            if (destination == null) {
                replayRoot(tab)
                return
            }

            if (!showing(destination, Core.state.value.list)) {
                destination.replay()
            }
        }

        fun push(destination: Destination) {
            backNav = false
            setStack(tab, stack(tab) + destination)
            destination.replay()
        }

        fun navigate(name: String) = push(Destination(name))

        fun openItem(item: Item) {
            push(Destination(if (item.kind == BuildConfig.ITEM_ARTIST) "Artist" else "Collection", "open", item.json))
        }

        fun back() {
            backNav = true
            val entries = stack(tab)

            if (entries.isEmpty()) {
                tab = "Home"
                restore(stack("Home").lastOrNull())
                return
            }

            val rest = entries.dropLast(1)
            setStack(tab, rest)
            restore(rest.lastOrNull())
        }

        fun selectTab(name: String) {
            backNav = false

            if (name == tab) {
                if (stack(name).isNotEmpty()) {
                    setStack(name, emptyList())
                    replayRoot(name)
                }
                return
            }

            tab = name
            restore(stack(name).lastOrNull())
        }

        fun playLink(uri: String) {
            val (kind, id) = uri.split(':').let { it[1] to it[2] }

            when (kind) {
                "track" -> Core.play(itemStub(BuildConfig.ITEM_TRACK, id, "", ""))
                "episode" -> Core.play(itemStub(BuildConfig.ITEM_EPISODE, id, "", ""))
                "album" -> openItem(itemStub(BuildConfig.ITEM_ALBUM, id, "", ""))
                else -> openItem(itemStub(BuildConfig.ITEM_PLAYLIST, id, "", ""))
            }
        }

        val actions = SongActions(play = Core::play, more = { selected = it })

        val openIdentify by openIdentifyNonce.collectAsState()
        LaunchedEffect(openIdentify) {
            if (openIdentify > 0) {
                drawerOpen = false
                playerOpen = false
                playerSubScreen = ""
                ShazamController.clearBanner()
                if (screen != "Identify") {
                    navigate("Identify")
                }
            }
        }

        val bannerMatch by ShazamController.bannerMatch.collectAsState()
        LaunchedEffect(bannerMatch) {
            if (bannerMatch != null) {
                delay(5_500)
                ShazamController.clearBanner()
            }
        }

        LaunchedEffect(drawerOpen, core.authenticated) {
            if (core.authenticated) {
                Core.friendsVisible(drawerOpen)
            }
        }

        PredictiveBackHandler(!playerOpen && (stack(tab).isNotEmpty() || tab != "Home")) { events ->
            try {
                events.collect { event ->
                    backFromLeft = event.swipeEdge == BackEventCompat.EDGE_LEFT
                    backProgress = event.progress
                }
                back()
            } finally {
                backProgress = 0f
            }
        }

        BackHandler(enabled = drawerOpen && !playerOpen) {
            drawerOpen = false
        }

        BackHandler(enabled = playerOpen) {
            if (playerSubScreen.isNotEmpty()) {
                playerSubScreen = ""
            } else {
                playerOpen = false
            }
        }

        selected?.let { item ->
            val currentList = core.list
            val currentOwner = core.details.item?.ownerId?.ifBlank { null }
                ?: core.playlistsPage.items.find { it.id == currentList.id }?.ownerId
            val canRemoveFromPlaylist = screen == "Collection" &&
                currentList.kind == BuildConfig.BROWSE_PLAYLIST_TRACKS &&
                core.profile.id.isNotEmpty() &&
                currentOwner == core.profile.id &&
                currentList.id.isNotEmpty()

            TrackActions(
                track = item,
                dismiss = { selected = null },
                addToQueue = { Core.enqueue(item) },
                addToPlaylist = { addingToPlaylist = item },
                removeFromPlaylist = if (canRemoveFromPlaylist) {
                    { Core.playlistRemoveTrack(currentList.id, item.id) }
                } else {
                    null
                },
                toggleLiked = { Core.toggleLike(item) },
                startMix = {
                    playerOpen = false
                    playerSubScreen = ""
                    push(Destination("Collection", "radio", item.json))
                },
                openAlbum = item.albumId.takeIf { it.isNotEmpty() }?.let { id ->
                    {
                        playerOpen = false
                        playerSubScreen = ""
                        openItem(itemStub(BuildConfig.ITEM_ALBUM, id, item.albumTitle, item.artwork))
                    }
                },
                openArtist = item.artistId.takeIf { it.isNotEmpty() }?.let { id ->
                    {
                        playerOpen = false
                        playerSubScreen = ""
                        openItem(itemStub(BuildConfig.ITEM_ARTIST, id, item.detail, ""))
                    }
                },
                sleepTimer = { sleepTimerOpen = true },
                share = {
                    startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).setType("text/plain")
                        .putExtra(Intent.EXTRA_TEXT, "https://open.spotify.com/${kindName(item.kind)}/${item.id}"), null))
                },
            )
        }

        addingToPlaylist?.let { track ->
            AddToPlaylistSheet(core, track) { addingToPlaylist = null }
        }

        if (sleepTimerOpen) {
            SleepTimerDialog(Core.sleepTimer) { sleepTimerOpen = false }
        }

        selectedFriendIndex?.let { idx ->
            val friend = core.friends.items.getOrNull(idx)
            if (friend != null) {
                FriendActivitySheet(
                    friend = friend,
                    onDismiss = { selectedFriendIndex = null },
                    onPlay = { Core.friendsPlay(idx) },
                    onEnqueue = { Core.enqueue(it) },
                    onOpenItem = { item ->
                        drawerOpen = false
                        openItem(item)
                    },
                    onOpenProfile = { userId ->
                        runCatching {
                            startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://open.spotify.com/user/$userId")))
                        }
                    },
                )
            } else {
                selectedFriendIndex = null
            }
        }

        if (confirmFriendsDisconnect) {
            FriendsDisconnectDialog(
                onConfirm = {
                    confirmFriendsDisconnect = false
                    Core.friendsLogout()
                },
                onDismiss = { confirmFriendsDisconnect = false },
            )
        }

        val playback = core.playback

        if (createOpen) {
            CreateSheet(
                dismiss = { createOpen = false },
                onMixtape = { navigate("Mixtape") },
                onIdentify = { navigate("Identify") },
                onRefreshMixes = {
                    Core.regenerateHome()
                    selectTab("Home")
                },
            )
        }

        if (devicesOpen) {
            DeviceSheet(core, engineStatus.step == EngineStep.Ready, openSetup = {
                devicesOpen = false
                Core.transferHere()
            }, dismiss = { devicesOpen = false })
        }

        val drawerWidth = 292.dp
        val drawerPx = with(LocalDensity.current) { drawerWidth.toPx() }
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
                                drawerOpen = false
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
                        .padding(top = 12.dp),
                ) {
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .pressable(label = "View profile") {
                                drawerOpen = false
                                push(Destination("Profile", "browse:${BuildConfig.BROWSE_PROFILE_PLAYLISTS}"))
                            }
                            .padding(horizontal = 16.dp, vertical = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Avatar(core.profile, size = 48.dp) {
                            drawerOpen = false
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
                            drawerOpen = false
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
                            drawerOpen = false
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
                            drawerOpen = false
                            navigate("Settings")
                        },
                        colors = itemColors,
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                    )

                    if (core.friends.available) {
                        HorizontalDivider(color = Palette.border, modifier = Modifier.padding(vertical = 8.dp))
                        FriendsDrawerSection(
                            friends = core.friends,
                            onSelectFriend = { index, _ -> selectedFriendIndex = index },
                            onConnect = Core::friendsLogin,
                            onCancelConnect = Core::friendsCancelLogin,
                            onRefresh = Core::friendsRefresh,
                        )
                    }

                    Spacer(Modifier.weight(1f))
                    Box(Modifier.fillMaxWidth().height(1.dp).background(Palette.border.copy(alpha = 0.45f)))
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .height(58.dp)
                            .pressable(label = "Log out") {
                                drawerOpen = false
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
            Scaffold(containerColor = Palette.body, contentWindowInsets = WindowInsets(0), bottomBar = {
                Column {
                    if (playback.uri.isNotEmpty()) {
                        val position = livePosition(playback, step = 1_000)
                        val device = currentDevice(core)
                        val remote = playback.hasDevice && device?.here != true && playback.deviceId != core.devices.engineId
                        MiniPlayer(
                            uri = playback.uri,
                            title = playback.title,
                            subtitle = if (remote) deviceName(core, device) else miniSubtitle(core),
                            image = playback.artwork,
                            nextTrack = core.queue.items.firstOrNull(),
                            playing = playback.playing,
                            preparing = core.playbackPreparing,
                            liked = playback.liked,
                            canLike = playback.item() != null,
                            progress = if (playback.durationMs > 0) position.toFloat() / playback.durationMs else 0f,
                            changingTrack = playback.changingTrack,
                            deviceIcon = deviceIcon(device),
                            remote = remote,
                            open = {
                                playerSubScreen = ""
                                playerOpen = true
                            },
                            toggleLike = { playback.item()?.let(Core::toggleLike) },
                            devices = { devicesOpen = true },
                            toggle = { Core.action(BuildConfig.ACTION_TOGGLE_PLAYBACK) },
                            onNext = { Core.action(BuildConfig.ACTION_NEXT) },
                            onPrevious = { Core.action(BuildConfig.ACTION_PREVIOUS) },
                            onRestart = {
                                Core.seek(0)
                                if (!playback.playing) {
                                    Core.action(BuildConfig.ACTION_TOGGLE_PLAYBACK)
                                }
                            },
                        )
                        Spacer(Modifier.height(4.dp))
                    }
                    BottomTabs(tab, ::selectTab, onCreate = { createOpen = true })
                }
            }) { insets ->
                SideEffect { backNav = false }
                val density = LocalDensity.current

                AnimatedContent(Nav(tab, screen, stack(tab).size), Modifier.fillMaxSize().padding(insets).graphicsLayer {
                    val shrink = 1f - 0.08f * backProgress
                    scaleX = shrink
                    scaleY = shrink
                    translationX = (if (backFromLeft) 1f else -1f) * backProgress * with(density) { 24.dp.toPx() }
                    shape = RoundedCornerShape(28.dp * backProgress)
                    clip = backProgress > 0f
                }, transitionSpec = { navTransition(initialState, targetState, backNav) }, label = "screen") { nav ->
                    val frozen = remember { Frozen(core) }

                    if (transition.targetState == EnterExitState.Visible) {
                        frozen.state = core
                    }

                    val page = frozen.state

                    Column(Modifier.fillMaxSize().background(Palette.body).statusBarsPadding()
                        .padding(horizontal = 16.dp)) {
                        Row(Modifier.fillMaxWidth().height(64.dp), verticalAlignment = Alignment.CenterVertically) {
                            if (nav.depth > 0) {
                                IconButton(onClick = ::back) {
                                    Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back")
                                }
                            } else {
                                Avatar(page.profile) { drawerOpen = true }
                            }
                            val title = when {
                                nav.screen in setOf("Collection", "Artist", "Profile") -> ""
                                nav.screen.isNotEmpty() -> nav.screen
                                nav.tab == "Home" -> greeting()
                                nav.tab == "Library" -> "Your Library"
                                else -> nav.tab
                            }
                            Text(title, Modifier.weight(1f).padding(start = 8.dp), style = MaterialTheme.typography.headlineSmall,
                                maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }

                        when (nav.screen) {
                            "Queue" -> QueueScreen(page, actions)
                            "Lyrics" -> LyricsScreen(page)
                            "Mixtape" -> MixtapeScreen(page)
                            "Identify" -> ShazamScreen(
                                onPlayUri = ::playLink,
                                onSearchTrack = { q ->
                                    query = q
                                    filter = BuildConfig.SEARCH_ALL
                                    setStack("Search", emptyList())
                                    tab = "Search"
                                    Core.search(q, BuildConfig.SEARCH_ALL)
                                },
                                onAddToPlaylist = { addingToPlaylist = it },
                                onStartRadio = { push(Destination("Collection", "radio", it.json)) },
                                onShare = { text ->
                                    startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).setType("text/plain")
                                        .putExtra(Intent.EXTRA_TEXT, text), null))
                                },
                            )
                            "Settings" -> Settings(
                                page,
                                engineStatus,
                                page.searchRadio,
                                Core::setSearchRadio,
                                logOut,
                                onDisconnectFriends = { confirmFriendsDisconnect = true },
                            )
                            "Profile" -> ProfileScreen(page, actions, ::openItem)
                            "Artist" -> ArtistScreen(page, actions, ::openItem,
                                openLikes = { push(Destination("Collection", "likes", it.json)) })
                            "Collection" -> CollectionScreen(page, actions, ::openItem, onDeleted = ::back)
                            else -> when (nav.tab) {
                                "Search" -> SearchScreen(page, query, { query = it }, filter, { filter = it }, actions, ::openItem,
                                    playLink = ::playLink)
                                "Library" -> LibraryScreen(page, librarySection, { librarySection = it },
                                    openLiked = { push(Destination("Collection", "browse:${BuildConfig.BROWSE_SAVED_TRACKS}")) },
                                    actions, ::openItem)
                                else -> HomeScreen(
                                    core = page,
                                    list = homeList,
                                    openLiked = { push(Destination("Collection", "browse:${BuildConfig.BROWSE_SAVED_TRACKS}")) },
                                    open = ::openItem,
                                    openMix = { push(Destination("Collection", "radio", it.json)) },
                                    openTab = ::selectTab,
                                    openMixtape = { navigate("Mixtape") },
                                    openCustomMix = { index ->
                                        Core.openCustomMix(index)
                                        push(Destination("Collection"))
                                    },
                                    actions = actions,
                                )
                            }
                        }
                    }
                }
            }
            if (drawerProgress > 0.001f) {
                Box(
                    Modifier
                        .fillMaxSize()
                        .background(Color.Black.copy(alpha = 0.45f * drawerProgress))
                        .clickable(
                            interactionSource = remember { MutableInteractionSource() },
                            indication = null,
                        ) { drawerOpen = false },
                )
            }
            }

            ShazamFoundToast(
                match = bannerMatch,
                onOpen = {
                    ShazamController.clearBanner()
                    drawerOpen = false
                    playerOpen = false
                    playerSubScreen = ""
                    if (screen != "Identify") {
                        navigate("Identify")
                    }
                },
                onDismiss = ShazamController::clearBanner,
                modifier = Modifier
                    .align(Alignment.BottomCenter)
                    .navigationBarsPadding()
                    .padding(horizontal = 12.dp, vertical = if (playback.uri.isNotEmpty()) 128.dp else 70.dp),
            )

            AnimatedVisibility(
                visible = playerOpen,
                enter = slideInVertically(tween(340, easing = emphasizedEasing)) { it },
                exit = slideOutVertically(tween(300, easing = emphasizedEasing)) { it },
            ) {
                Surface(Modifier.fillMaxSize(), color = Color.Transparent, contentColor = Palette.text) {
                    Box(Modifier.fillMaxSize()) {
                        NowPlayingScreen(
                            core = core,
                            back = { playerOpen = false },
                            openArtist = { item ->
                                playerOpen = false
                                openItem(item)
                            },
                            openScreen = { dest -> playerSubScreen = dest },
                            more = { selected = it },
                            devices = { devicesOpen = true },
                        )

                        AnimatedVisibility(
                            visible = playerSubScreen == "Lyrics",
                            enter = slideInVertically(tween(340, easing = emphasizedEasing)) { it },
                            exit = slideOutVertically(tween(300, easing = emphasizedEasing)) { it },
                        ) {
                            Surface(Modifier.fillMaxSize(), color = Palette.body, contentColor = Palette.text) {
                                LyricsScreen(core, back = { playerSubScreen = "" })
                            }
                        }

                        AnimatedVisibility(
                            visible = playerSubScreen == "Queue",
                            enter = slideInVertically(tween(340, easing = emphasizedEasing)) { it },
                            exit = slideOutVertically(tween(300, easing = emphasizedEasing)) { it },
                        ) {
                            Surface(Modifier.fillMaxSize(), color = Palette.body, contentColor = Palette.text) {
                                Column(
                                    Modifier
                                        .fillMaxSize()
                                        .background(Palette.body)
                                        .statusBarsPadding()
                                        .navigationBarsPadding()
                                        .padding(horizontal = 16.dp),
                                ) {
                                    Row(Modifier.fillMaxWidth().height(64.dp), verticalAlignment = Alignment.CenterVertically) {
                                        IconButton(onClick = { playerSubScreen = "" }) {
                                            Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back", tint = Palette.text)
                                        }
                                        Text(
                                            "Queue",
                                            Modifier.weight(1f).padding(start = 8.dp),
                                            style = MaterialTheme.typography.headlineSmall,
                                            color = Palette.text,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis,
                                        )
                                    }
                                    QueueScreen(core, actions)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    @Composable
    private fun SettingsCard(content: @Composable () -> Unit) {
        Box(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(10.dp))
                .background(Palette.tile)
                .padding(horizontal = 16.dp, vertical = 14.dp),
        ) {
            content()
        }
    }

    @Composable
    private fun SettingsActionRow(
        title: String,
        subtitle: String,
        actionLabel: String,
        accent: Boolean = false,
        onClick: () -> Unit,
    ) {
        SettingsCard {
            Row(
                Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Column(Modifier.weight(1f)) {
                    Text(title, style = MaterialTheme.typography.titleSmall, color = Palette.text)
                    Spacer(Modifier.height(2.dp))
                    Text(subtitle, style = MaterialTheme.typography.bodySmall, color = Palette.muted)
                }
                PillButton(actionLabel, filled = accent, onClick = onClick)
            }
        }
    }

    @Composable
    private fun Settings(
        core: CoreState,
        engineStatus: EngineStatus,
        searchRadio: Boolean,
        setSearchRadio: (Boolean) -> Unit,
        logOut: () -> Unit,
        onDisconnectFriends: () -> Unit,
    ) {
        val switchColors = SwitchDefaults.colors(
            checkedThumbColor = Palette.body,
            checkedTrackColor = Palette.accent,
            uncheckedThumbColor = Palette.text,
            uncheckedTrackColor = Palette.control,
            uncheckedBorderColor = Color.Transparent,
        )

        LazyColumn(
            verticalArrangement = Arrangement.spacedBy(10.dp),
            contentPadding = PaddingValues(top = 8.dp, bottom = 28.dp),
        ) {
            item {
                Text("Playback", style = MaterialTheme.typography.titleMedium, color = Palette.text,
                    modifier = Modifier.padding(bottom = 2.dp))
            }
            item {
                SettingsCard {
                    Row(
                        Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Column(Modifier.weight(1f)) {
                            Text("Autoplay song radio from search", style = MaterialTheme.typography.titleSmall, color = Palette.text)
                            Spacer(Modifier.height(2.dp))
                            Text(
                                "Queue similar songs when you play a search result with repeat off or turn it off during playback.",
                                style = MaterialTheme.typography.bodySmall,
                                color = Palette.muted,
                            )
                        }
                        Switch(checked = searchRadio, onCheckedChange = setSearchRadio, colors = switchColors)
                    }
                }
            }
            item {
                val summary = engineStatus.message.ifBlank {
                    when (engineStatus.step) {
                        EngineStep.Ready -> "Ready. Music plays on this phone."
                        EngineStep.Starting -> "Starting in-app playback…"
                        EngineStep.Failed -> "In-app playback failed."
                        EngineStep.Idle -> "In-app playback starts automatically when you play."
                    }
                }
                SettingsCard {
                    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        Column {
                            Text("Playback on this phone", style = MaterialTheme.typography.titleSmall, color = Palette.text)
                            Spacer(Modifier.height(2.dp))
                            Text(
                                summary,
                                style = MaterialTheme.typography.bodySmall,
                                color = if (engineStatus.error) Palette.error else Palette.muted,
                            )
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            if (engineStatus.reLoginRequired) {
                                PillButton("Log out and sign in again", filled = true, onClick = logOut)
                            } else {
                                PillButton("Start on this phone", filled = false, onClick = Core::transferHere)
                                if (engineStatus.step == EngineStep.Ready || engineStatus.step == EngineStep.Starting) {
                                    TextButton(onClick = Core::engineStop) {
                                        Text("Stop engine", color = Palette.muted)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            item {
                Spacer(Modifier.height(6.dp))
                Text("Home", style = MaterialTheme.typography.titleMedium, color = Palette.text,
                    modifier = Modifier.padding(bottom = 2.dp))
                if (core.status.isNotBlank()) {
                    Text(core.status, style = MaterialTheme.typography.bodySmall, color = Palette.accent,
                        modifier = Modifier.padding(top = 2.dp))
                }
            }
            item {
                SettingsActionRow(
                    title = "Daily mixes",
                    subtitle = "Mixes based on artists you’ve played recently.",
                    actionLabel = "Refresh",
                    onClick = { Core.regenerateHome(1) },
                )
            }
            item {
                SettingsActionRow(
                    title = "Suggested playlists",
                    subtitle = "Playlists featuring artists you listen to.",
                    actionLabel = "Refresh",
                    onClick = { Core.regenerateHome(2) },
                )
            }
            item {
                SettingsActionRow(
                    title = "Recommended songs",
                    subtitle = "Songs based on your recent listening.",
                    actionLabel = "Refresh",
                    onClick = { Core.regenerateHome(4) },
                )
            }
            item {
                SettingsActionRow(
                    title = "All Home suggestions",
                    subtitle = "Refresh all suggestions before the next daily update.",
                    actionLabel = "Refresh all",
                    accent = true,
                    onClick = { Core.regenerateHome(7) },
                )
            }

            if (core.friends.available) {
                item {
                    Spacer(Modifier.height(6.dp))
                    Text("Social", style = MaterialTheme.typography.titleMedium, color = Palette.text,
                        modifier = Modifier.padding(bottom = 2.dp))
                }
                item {
                    val friends = core.friends
                    val waiting = !friends.connected && friends.state == BuildConfig.FRIENDS_LOADING
                    val subtitle = when {
                        waiting -> "Waiting for Spotify sign-in in your browser..."
                        friends.connected -> "Connected. Showing your friends' live listening activity."
                        else -> "Requires an extra Spotify sign-in with additional permissions to show friends' live activity."
                    }
                    val actionLabel = when {
                        waiting -> "Cancel"
                        friends.connected -> "Disconnect"
                        else -> "Connect"
                    }

                    SettingsActionRow(
                        title = "Listening activity",
                        subtitle = subtitle,
                        actionLabel = actionLabel,
                        accent = !friends.connected && !waiting,
                        onClick = {
                            when {
                                waiting -> Core.friendsCancelLogin()
                                friends.connected -> onDisconnectFriends()
                                else -> Core.friendsLogin()
                            }
                        },
                    )
                }
            }

            item {
                Spacer(Modifier.height(6.dp))
                Text("Account", style = MaterialTheme.typography.titleMedium, color = Palette.text,
                    modifier = Modifier.padding(bottom = 2.dp))
            }
            item {
                SettingsCard {
                    Row(
                        Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Avatar(core.profile, size = 40.dp) {}
                        Column(Modifier.weight(1f)) {
                            Text(
                                core.profile.name.ifBlank { "Spotify account" },
                                style = MaterialTheme.typography.titleSmall,
                                color = Palette.text,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                            Text("Signed in", style = MaterialTheme.typography.bodySmall, color = Palette.muted)
                        }
                        PillButton("Log out", filled = false, onClick = logOut)
                    }
                }
            }
        }
    }

    @Composable
    private fun ShazamFoundToast(
        match: ShazamMatch?,
        onOpen: () -> Unit,
        onDismiss: () -> Unit,
        modifier: Modifier = Modifier,
    ) {
        val scope = rememberCoroutineScope()
        val density = LocalDensity.current
        val dismissThreshold = with(density) { 72.dp.toPx() }
        val offsetX = remember(match?.id) { Animatable(0f) }

        AnimatedVisibility(
            visible = match != null,
            enter = slideInVertically(tween(240)) { it / 2 } + fadeIn(tween(220)),
            exit = slideOutVertically(tween(180)) { it / 2 } + fadeOut(tween(160)),
            modifier = modifier,
        ) {
            if (match != null) {
                val alpha = (1f - abs(offsetX.value) / (dismissThreshold * 2.2f)).coerceIn(0.15f, 1f)
                Row(
                    Modifier
                        .fillMaxWidth()
                        .graphicsLayer {
                            translationX = offsetX.value
                            this.alpha = alpha
                        }
                        .pointerInput(match.id) {
                            detectHorizontalDragGestures(
                                onHorizontalDrag = { _, delta ->
                                    scope.launch { offsetX.snapTo(offsetX.value + delta) }
                                },
                                onDragCancel = {
                                    scope.launch { offsetX.animateTo(0f, spring()) }
                                },
                                onDragEnd = {
                                    if (abs(offsetX.value) >= dismissThreshold) {
                                        val target = if (offsetX.value > 0f) dismissThreshold * 3f else -dismissThreshold * 3f
                                        scope.launch {
                                            offsetX.animateTo(target, tween(140))
                                            onDismiss()
                                        }
                                    } else {
                                        scope.launch { offsetX.animateTo(0f, spring()) }
                                    }
                                },
                            )
                        }
                        .shadow(16.dp, RoundedCornerShape(14.dp))
                        .clip(RoundedCornerShape(14.dp))
                        .background(Palette.sheet)
                        .pressable(label = "Open identified song", onClick = onOpen)
                        .padding(horizontal = 12.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Cover(match.artwork, Icons.Filled.MusicNote, Modifier.size(44.dp), radius = 6.dp)
                    Column(Modifier.weight(1f)) {
                        Text("Song identified", style = MaterialTheme.typography.labelSmall, color = Palette.accent)
                        Text(
                            match.title,
                            style = MaterialTheme.typography.titleSmall,
                            color = Palette.text,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                        if (match.artist.isNotBlank()) {
                            Text(
                                match.artist,
                                style = MaterialTheme.typography.bodySmall,
                                color = Palette.muted,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                    }
                    Text("View", style = MaterialTheme.typography.labelLarge, color = Palette.accent,
                        modifier = Modifier.padding(horizontal = 6.dp))
                }
            }
        }
    }

    private fun openUrl(url: String) {
        startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
    }
}

private fun showing(destination: Destination, list: ListState): Boolean {
    val item = itemFromJson(destination.item)

    return when (destination.request) {
        "" -> true
        "likes" -> list.kind == BuildConfig.BROWSE_ARTIST_LIKES && list.id == item?.id
        "radio" -> list.kind == BuildConfig.BROWSE_SONG_RADIO && list.id == item?.id
        "open" -> list.id == item?.id && list.kind != BuildConfig.BROWSE_ARTIST_LIKES && list.kind != BuildConfig.BROWSE_SONG_RADIO
        else -> list.kind == destination.request.removePrefix("browse:").toIntOrNull()
    }
}

internal fun spotifyUri(input: String): String? {
    val value = input.trim()
    if (value.matches(Regex("spotify:(track|album|playlist|episode):[a-zA-Z0-9]{22}"))) return value
    val uri = Uri.parse(value)
    if (uri.scheme != "https" || uri.host != "open.spotify.com") return null
    val path = uri.pathSegments.takeLast(2)
    if (path.size != 2 || path[0] !in setOf("track", "album", "playlist", "episode") ||
        !path[1].matches(Regex("[a-zA-Z0-9]{22}"))) return null
    return "spotify:${path[0]}:${path[1]}"
}
