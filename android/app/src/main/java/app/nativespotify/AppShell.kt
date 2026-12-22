package app.nativespotify

import android.content.Intent
import android.net.Uri
import androidx.activity.BackEventCompat
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.PredictiveBackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.key
import androidx.compose.runtime.rememberCoroutineScope
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.repeatOnLifecycle
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.StateFlow

internal data class QueueObservation(val watching: Boolean, val refreshOnOpen: Boolean)

internal fun queueObservation(core: CoreState, screen: String, playerOpen: Boolean, playerSubScreen: String): QueueObservation {
    val open = screen == "Queue" || (playerOpen && playerSubScreen == "Queue")
    val miniPlayer = core.playback.uri.isNotEmpty()

    return QueueObservation(open || miniPlayer, open && !core.jam.active)
}

internal fun showingLyrics(screen: String, playerOpen: Boolean, playerSubScreen: String): Boolean =
    if (playerOpen) playerSubScreen == "Lyrics" else screen == "Lyrics"

@Composable
internal fun ComponentActivity.Shell(
    core: CoreState,
    engineStatus: EngineStatus,
    openIdentifyNonce: StateFlow<Int>,
    logOut: () -> Unit,
) {
    var tab by rememberSaveable { mutableStateOf("Home") }
    var stacksText by rememberSaveable { mutableStateOf("{}") }
    val pages = rememberSaveableStateHolder()
    var nextEntry by rememberSaveable { mutableStateOf(1) }
    val stacks = remember(stacksText) { decodeStacks(stacksText) }
    var query by rememberSaveable { mutableStateOf("") }
    var filter by rememberSaveable { mutableStateOf(BuildConfig.SEARCH_ALL) }
    var librarySection by rememberSaveable { mutableStateOf(LIBRARY_PLAYLISTS) }
    var selected by remember { mutableStateOf<Item?>(null) }
    var addingToPlaylist by remember { mutableStateOf<Item?>(null) }
    var creditsTrack by remember { mutableStateOf<Item?>(null) }
    var sharingItem by remember { mutableStateOf<Item?>(null) }
    var sleepTimerOpen by rememberSaveable { mutableStateOf(false) }
    var drawerOpen by rememberSaveable { mutableStateOf(false) }
    var selectedFriendIndex by remember { mutableStateOf<Int?>(null) }
    var confirmFriendsDisconnect by remember { mutableStateOf(false) }
    var createOpen by remember { mutableStateOf(false) }
    var jamOpen by remember { mutableStateOf(false) }
    var devicesOpen by remember { mutableStateOf(false) }
    var playerOpen by rememberSaveable { mutableStateOf(false) }
    var playerSubScreen by rememberSaveable { mutableStateOf("") }
    val homeList = rememberLazyListState()

    var backNav by remember { mutableStateOf(false) }
    var backProgress by remember { mutableStateOf(0f) }
    var backFromLeft by remember { mutableStateOf(true) }

    fun stack(name: String) = stacks[name].orEmpty()

    fun setStack(name: String, entries: List<Destination>) {
        val previous = stack(name)

        for (index in entries.size until previous.size) {
            pages.removeState(Nav(name, index + 1, previous[index]).stateKey)
        }

        stacksText = encodeStacks(stacks + (name to entries))
    }

    val top = stack(tab).lastOrNull()
    val screen = top?.screen.orEmpty()

    if (!drawerOpen && showingLyrics(screen, playerOpen, playerSubScreen)) {
        val view = LocalView.current

        DisposableEffect(view) {
            val previous = view.keepScreenOn
            view.keepScreenOn = true

            onDispose { view.keepScreenOn = previous }
        }
    }

    // The screen and mini player share one native visibility flag. Track changes
    // already prefetch the panel in the playback worker.
    val queue = queueObservation(core, screen, playerOpen, playerSubScreen)

    if (queue.watching) {
        DisposableEffect(core.session) {
            Core.queueVisible(true)
            onDispose { Core.queueVisible(false) }
        }
    }

    LaunchedEffect(core.session, queue.refreshOnOpen) {
        if (queue.refreshOnOpen) {
            Core.action(BuildConfig.ACTION_QUEUE_PANEL)
        }
    }

    val messages = key(core.session, core.friends.connected, core.authenticated) {
        val scope = rememberCoroutineScope()
        remember { Messages(core.session, scope) }
    }
    val insideChat = screen == "Messages" && (messages.chat != null || messages.composer != null)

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
        setStack(tab, stack(tab) + destination.copy(entry = nextEntry))
        nextEntry += 1
        destination.replay()
    }

    fun navigate(name: String) = push(Destination(name))

    fun openItem(item: Item) {
        push(Destination(if (item.kind == BuildConfig.ITEM_ARTIST) "Artist" else "Collection", "open", item.json))
    }

    fun back() {
        if (insideChat) {
            messages.open()
            return
        }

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

    val watchingMessages = (drawerOpen || screen == "Messages") && core.authenticated &&
        core.friends.connected && !playerOpen

    LaunchedEffect(watchingMessages, messages, messages.refresh, drawerOpen) {
        if (watchingMessages) {
            lifecycle.repeatOnLifecycle(Lifecycle.State.RESUMED) {
                do {
                    messages.load()

                    if (messages.chat == null || messages.error.isNotEmpty()) break
                    delay(5_000)
                } while (true)
            }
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

    val confirmation = rememberActionConfirmation()

    selected?.let { item ->
        SelectedTrackActions(
            core, screen, item, confirmation,
            dismiss = { selected = null },
            addToPlaylist = { addingToPlaylist = it },
            closePlayer = {
                playerOpen = false
                playerSubScreen = ""
            },
            push = ::push,
            openItem = ::openItem,
            showCredits = { track ->
                creditsTrack = track
                Core.creditsOpen(track)
            },
            showTimer = { sleepTimerOpen = true },
            shareInMessages = if (core.friends.connected) {
                { sharingItem = it }
            } else {
                null
            },
        )
    }

    sharingItem?.let { item ->
        ShareSheet(item, messages, core.friends, dismiss = { sharingItem = null }, moreOptions = { shareLink(item) })
    }

    creditsTrack?.let { track ->
        CreditsSheet(
            track = track,
            credits = core.credits,
            onOpenArtist = { artist ->
                playerOpen = false
                playerSubScreen = ""
                openItem(artist)
            },
            onDismiss = {
                creditsTrack = null
                Core.creditsClose()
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

    CreateDialogs(core, createOpen, dismiss = { createOpen = false }, jamOpen = jamOpen, setJamOpen = { jamOpen = it },
        onAddSongs = {
            playerOpen = false
            setStack("Search", emptyList())
            tab = "Search"
        })

    if (devicesOpen) {
        DeviceSheet(core, engineStatus.step == EngineStep.Ready, openSetup = {
            devicesOpen = false
            Core.transferHere()
        }, dismiss = { devicesOpen = false })
    }

    AppDrawer(
        core, screen, drawerOpen, messages,
        showMessages = { chat, compose ->
            drawerOpen = false
            messages.open(chat, if (compose) "New message" else null)
            navigate("Messages")
        },
        closeDrawer = { drawerOpen = false },
        push = ::push,
        navigate = ::navigate,
        selectFriend = { selectedFriendIndex = it },
        logOut = logOut,
        overlays = {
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

            PlayerOverlay(
                core, actions, playerOpen, playerSubScreen,
                closePlayer = { playerOpen = false },
                openItem = ::openItem,
                selectScreen = { playerSubScreen = it },
                selectItem = { selected = it },
                showDevices = { devicesOpen = true },
            )
        },
    ) {
        Scaffold(containerColor = Palette.body, contentWindowInsets = WindowInsets(0), bottomBar = {
            Column {
                MiniPlayerBar(
                    core,
                    openPlayer = {
                        playerSubScreen = ""
                        playerOpen = true
                    },
                    openDevices = { devicesOpen = true },
                    openJam = { jamOpen = true },
                )
                BottomTabs(tab, ::selectTab, onCreate = { createOpen = true })
            }
        }) { insets ->
            SideEffect { backNav = false }
            val density = LocalDensity.current

            val target = Nav(tab, stack(tab).size, top)
            val modifier = Modifier.fillMaxSize().padding(insets).consumeWindowInsets(insets).graphicsLayer {
                val shrink = 1f - 0.08f * backProgress
                scaleX = shrink
                scaleY = shrink
                translationX = (if (backFromLeft) 1f else -1f) * backProgress * with(density) { 24.dp.toPx() }
                shape = RoundedCornerShape(28.dp * backProgress)
                clip = backProgress > 0f
            }

            NavigationPages(target, pages, core, backNav, modifier) { nav, page ->
                if (nav.screen == "Messages") {
                    MessagesScreen(messages, page.friends, page.profile, ::back) { media ->
                        val item = media.item()

                        when {
                            item == null -> CoreHost.openUrl(media.link)
                            media.playable -> Core.play(item)
                            else -> openItem(item)
                        }
                    }
                    return@NavigationPages
                }
                val currentList = remember(nav, page.list.kind, page.list.id) {
                    nav.destination == null || showing(nav.destination, page.list)
                }
                var listMode by rememberSaveable(nav) { mutableStateOf(false) }

                val profileScreen = nav.screen == "Profile"

                Column(
                    Modifier
                        .fillMaxSize()
                        .background(Palette.body)
                        .statusBarsPadding()
                        .padding(horizontal = if (profileScreen) 0.dp else 16.dp),
                ) {
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .height(64.dp)
                            .background(if (profileScreen) Palette.artTint else Palette.body)
                            .padding(horizontal = if (profileScreen) 16.dp else 0.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        if (nav.depth > 0) {
                            IconButton(onClick = ::back) {
                                Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back")
                            }
                        } else {
                            Avatar(page.profile) { drawerOpen = true }
                        }
                        val title = when {
                            nav.screen in setOf("Collection", "Artist", "Profile") -> ""
                            nav.screen == "Top" -> "Top this month"
                            nav.screen.isNotEmpty() -> nav.screen
                            nav.tab == "Home" -> greeting()
                            nav.tab == "Library" -> "Your Library"
                            else -> nav.tab
                        }
                        Text(title, Modifier.weight(1f).padding(start = 8.dp), style = MaterialTheme.typography.headlineSmall,
                            maxLines = 1, overflow = TextOverflow.Ellipsis)

                        if (nav.tab == "Home" && isHomeCategory(nav.screen)) {
                            IconButton(onClick = { listMode = !listMode }) {
                                CategoryViewIcon(showList = !listMode)
                            }
                        }
                    }

                    page.announcement?.let {
                        Column(Modifier.padding(horizontal = if (profileScreen) 16.dp else 0.dp)) {
                            AnnouncementBanner(it)
                        }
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
                        "Profile" -> ProfileScreen(
                            page,
                            actions,
                            ::openItem,
                            targetUser = nav.destination?.request
                                ?.takeIf { it.startsWith("profile:") }
                                ?.removePrefix("profile:")
                                .orEmpty(),
                            openFollowers = { user ->
                                push(Destination("Followers", peopleRequest(BuildConfig.BROWSE_PROFILE_FOLLOWERS, user)))
                            },
                            openFollowing = { user ->
                                push(Destination("Following", peopleRequest(BuildConfig.BROWSE_PROFILE_FOLLOWING, user)))
                            },
                            openTop = { kind ->
                                push(Destination("Top", "browse:$kind"))
                            },
                        )
                        "Followers", "Following" -> {
                            val expected = parsePeopleDestination(nav.destination?.request.orEmpty())
                            ProfilePeopleScreen(page, expected?.first ?: -1, expected?.second ?: "") { person ->
                            when (person.kind) {
                                BuildConfig.PROFILE_PERSON_ARTIST -> openItem(itemStub(
                                    BuildConfig.ITEM_ARTIST, person.user, person.name, person.image,
                                ))
                                BuildConfig.PROFILE_PERSON_PLAYLIST -> openItem(itemStub(
                                    BuildConfig.ITEM_PLAYLIST, person.user, person.name, person.image,
                                ))
                                else -> push(Destination("Profile", "profile:${person.user}"))
                            }
                            }
                        }
                        "Top" -> {
                            val expected = parsePeopleDestination(nav.destination?.request.orEmpty())?.first ?: -1
                            TopScreen(page, actions, ::openItem, expected)
                        }
                        "Artist" -> ArtistScreen(page, actions, ::openItem, currentList,
                            openLikes = { push(Destination("Collection", "likes", it.json)) })
                        "Collection" -> CollectionScreen(page, actions, ::openItem, currentList, onDeleted = ::back)
                        else -> when (nav.tab) {
                            "Search" -> SearchScreen(page, query, { query = it }, filter, { filter = it }, actions, ::openItem,
                                playLink = ::playLink)
                            "Library" -> LibraryScreen(page, librarySection, { librarySection = it },
                                openLiked = { push(Destination("Collection", "browse:${BuildConfig.BROWSE_SAVED_TRACKS}")) },
                                actions, ::openItem, onCreate = { createOpen = true })
                            else -> HomeScreen(
                                core = page,
                                list = homeList,
                                category = nav.screen,
                                listMode = listMode,
                                seeAll = { push(homeCategoryDestination(it)) },
                                openLiked = { push(Destination("Collection", "browse:${BuildConfig.BROWSE_SAVED_TRACKS}")) },
                                open = ::openItem,
                                // NOTE: Spotify's own mixes are playlists; built-in mixes are seed radios.
                                openMix = {
                                    if (it.kind == BuildConfig.ITEM_PLAYLIST) {
                                        openItem(it)
                                    } else {
                                        push(Destination("Collection", "radio", it.json))
                                    }
                                },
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
    }
}

private fun showing(destination: Destination, list: ListState): Boolean {
    val item = itemFromJson(destination.item)

    if (destination.request.startsWith("profile:")) {
        return list.kind == BuildConfig.BROWSE_PROFILE_PLAYLISTS &&
            list.query == destination.request.removePrefix("profile:")
    }

    if (destination.request.startsWith("browseProfile:")) {
        val parsed = parsePeopleDestination(destination.request)
        return parsed != null && list.kind == parsed.first && list.query == parsed.second
    }

    if (destination.request == "browse:${BuildConfig.BROWSE_PROFILE_PLAYLISTS}") {
        return list.kind == BuildConfig.BROWSE_PROFILE_PLAYLISTS && list.query.isBlank()
    }

    if (destination.request == "browse:${BuildConfig.BROWSE_PROFILE_FOLLOWERS}" ||
        destination.request == "browse:${BuildConfig.BROWSE_PROFILE_FOLLOWING}") {
        return false
    }

    return when (destination.request) {
        "" -> true
        "likes" -> list.kind == BuildConfig.BROWSE_ARTIST_LIKES && list.id == item?.id
        "radio" -> list.kind == BuildConfig.BROWSE_SONG_RADIO && list.id == item?.id
        "open" -> list.id == item?.id && list.kind != BuildConfig.BROWSE_ARTIST_LIKES && list.kind != BuildConfig.BROWSE_SONG_RADIO
        else -> list.kind == destination.request.removePrefix("browse:").toIntOrNull()
    }
}
