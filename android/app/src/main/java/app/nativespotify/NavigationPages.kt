package app.nativespotify

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.EnterExitState
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.grid.LazyGridState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.SaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import kotlinx.coroutines.delay

private class Frozen(var state: CoreState)

@Composable
internal fun NavigationPages(
    target: Nav,
    pages: SaveableStateHolder,
    core: CoreState,
    back: Boolean,
    modifier: Modifier,
    content: @Composable (Nav, CoreState) -> Unit,
) {
    AnimatedContent(
        target,
        modifier,
        transitionSpec = { navTransition(initialState, targetState, back) },
        label = "screen",
    ) { nav ->
        val frozen = remember { Frozen(core) }

        if (transition.targetState == EnterExitState.Visible) {
            frozen.state = core
        }

        pages.SaveableStateProvider(nav.stateKey) {
            content(nav, frozen.state)
        }
    }
}

private class PageRequest(var count: Int = -1)

internal enum class RestoreStep { Wait, LoadMore, Show }

internal fun restoreStep(
    index: Int,
    list: ListState,
    current: Boolean,
    paged: Boolean,
    requestedCount: Int = -1,
): RestoreStep {
    if (!current || (!list.loaded && list.loading)) {
        return RestoreStep.Wait
    }

    // Allow room for the visible rows below the saved position at a page boundary.
    if (paged && list.loaded && list.more && index >= list.count - 12) {
        return when {
            list.loading -> RestoreStep.Wait
            requestedCount == list.count -> RestoreStep.Show
            else -> RestoreStep.LoadMore
        }
    }

    return RestoreStep.Show
}

@Composable
internal fun waitingForRows(state: LazyListState, list: ListState, current: Boolean, paged: Boolean = true): Boolean {
    val index = remember(state) {
        state.firstVisibleItemIndex.takeIf { it > 0 || state.firstVisibleItemScrollOffset > 0 }
    } ?: return false

    return waitingForRows(state, index, list, current, paged)
}

@Composable
internal fun waitingForRows(state: LazyGridState, list: ListState, current: Boolean): Boolean {
    val index = remember(state) {
        state.firstVisibleItemIndex.takeIf { it > 0 || state.firstVisibleItemScrollOffset > 0 }
    } ?: return false

    return waitingForRows(state, index, list, current, paged = true)
}

// Measuring a restored lazy list against the previous page or a few skeleton
// rows clamps its position. Keep it unmeasured until its own rows are ready.
@Composable
private fun waitingForRows(
    state: Any,
    index: Int,
    list: ListState,
    current: Boolean,
    paged: Boolean,
): Boolean {
    var restoring by remember(state) { mutableStateOf(true) }

    if (!restoring) {
        return false
    }

    // A failed or cancelled browse must not leave the screen waiting indefinitely.
    LaunchedEffect(state, list.count) {
        delay(10_000)
        restoring = false
    }

    val request = remember(state) { PageRequest() }

    when (restoreStep(index, list, current, paged, request.count)) {
        RestoreStep.Wait -> Unit
        RestoreStep.LoadMore -> {
            // Only request each page once, including after a failed request.
            LaunchedEffect(state, list.count) {
                request.count = list.count
                Core.loadMore()
            }
        }
        RestoreStep.Show -> {
            SideEffect { restoring = false }
            return false
        }
    }

    LoadingLine(true)
    return true
}
