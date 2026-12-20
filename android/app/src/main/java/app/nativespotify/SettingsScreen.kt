package app.nativespotify

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

private const val HOME_MASK_MIXES = 1
private const val HOME_MASK_PLAYLISTS = 2
private const val HOME_MASK_TRACKS = 4
private const val HOME_MASK_ALL = 7

@Composable
internal fun SpinningRefreshIcon(
    spinning: Boolean,
    tint: Color,
    contentDescription: String? = null,
    modifier: Modifier = Modifier.size(16.dp),
) {
    val angle = if (spinning) {
        val transition = rememberInfiniteTransition(label = "refreshSpin")
        val value by transition.animateFloat(
            initialValue = 0f,
            targetValue = 360f,
            animationSpec = infiniteRepeatable(
                animation = tween(durationMillis = 900, easing = LinearEasing),
                repeatMode = RepeatMode.Restart,
            ),
            label = "refreshAngle",
        )
        value
    } else {
        0f
    }

    Icon(
        Icons.Filled.Refresh,
        contentDescription = contentDescription,
        tint = tint,
        modifier = modifier.graphicsLayer { rotationZ = angle },
    )
}

@Composable
private fun SettingsPillButton(
    label: String,
    accent: Boolean,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    icon: ImageVector? = null,
    spinning: Boolean = false,
    onClick: () -> Unit,
) {
    val background = when {
        !enabled -> Palette.control.copy(alpha = 0.55f)
        accent -> Palette.accent
        else -> Palette.control
    }
    val foreground = when {
        !enabled -> Palette.muted
        accent -> Palette.body
        else -> Palette.text
    }

    Row(
        modifier
            .heightIn(min = 40.dp)
            .then(if (enabled) Modifier.pressable(label = label, onClick = onClick) else Modifier)
            .clip(CircleShape)
            .background(background)
            .padding(horizontal = 16.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally),
    ) {
        if (icon == Icons.Filled.Refresh) {
            SpinningRefreshIcon(spinning = spinning, tint = foreground, modifier = Modifier.size(16.dp))
        } else if (icon != null) {
            Icon(icon, contentDescription = null, tint = foreground, modifier = Modifier.size(16.dp))
        }

        Text(
            label,
            style = MaterialTheme.typography.labelLarge,
            fontWeight = FontWeight.SemiBold,
            color = foreground,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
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
    icon: ImageVector? = null,
    spinning: Boolean = false,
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
            SettingsPillButton(
                label = actionLabel,
                accent = accent,
                icon = icon,
                spinning = spinning,
                onClick = onClick,
            )
        }
    }
}

@Composable
private fun SectionHeading(title: String) {
    Spacer(Modifier.height(6.dp))
    Text(
        title,
        style = MaterialTheme.typography.titleMedium,
        color = Palette.text,
        modifier = Modifier.padding(bottom = 2.dp),
    )
}

private val sourceLabels = listOf("Automatic", "Built-in", "Spotify")

@Composable
private fun SourceChoiceCard(choice: Int, bridgeAvailable: Boolean, signedIn: Boolean, onChoose: (Int) -> Unit) {
    val summary = when {
        !bridgeAvailable -> "Spotify radio needs the Spotify bridge, which is not part of this build."
        choice == 1 -> "Always uses the built-in engine, which builds radio from public playlists."
        choice == 2 && signedIn -> "Uses Spotify's own radio and your Daily Mixes."
        choice == 2 -> "Sign in under Spotify connection; the built-in engine is used until then."
        signedIn -> "Now using Spotify's own radio and your Daily Mixes."
        else -> "Now using the built-in engine. Sign in below to switch to Spotify radio."
    }

    SettingsCard {
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Column {
                Text("Where radio and mixes come from", style = MaterialTheme.typography.titleSmall, color = Palette.text)
                Spacer(Modifier.height(2.dp))
                Text(summary, style = MaterialTheme.typography.bodySmall, color = Palette.muted)
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                sourceLabels.forEachIndexed { index, label ->
                    SettingsPillButton(
                        label = label,
                        accent = choice == index,
                        modifier = Modifier.weight(1f),
                        enabled = index != 2 || bridgeAvailable,
                        onClick = { onChoose(index) },
                    )
                }
            }
        }
    }
}

@Composable
internal fun Settings(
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
    val refreshMask = core.homeRefreshMask

    LazyColumn(
        verticalArrangement = Arrangement.spacedBy(10.dp),
        contentPadding = PaddingValues(top = 8.dp, bottom = 28.dp),
    ) {
        item {
            Text(
                "Playback",
                style = MaterialTheme.typography.titleMedium,
                color = Palette.text,
                modifier = Modifier.padding(bottom = 2.dp),
            )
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
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                        if (engineStatus.reLoginRequired) {
                            SettingsPillButton("Log out and sign in again", accent = true, onClick = logOut)
                        } else {
                            SettingsPillButton("Start on this phone", accent = false, onClick = Core::transferHere)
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
            SectionHeading("Radio & mixes")
            if (core.status.isNotBlank()) {
                Text(
                    core.status,
                    style = MaterialTheme.typography.bodySmall,
                    color = Palette.accent,
                    modifier = Modifier.padding(top = 2.dp),
                )
            }
        }
        item {
            SourceChoiceCard(
                choice = core.recProvider,
                bridgeAvailable = core.friends.available,
                signedIn = core.friends.connected,
                onChoose = Core::setRecProvider,
            )
        }
        item {
            SettingsActionRow(
                title = "Daily mixes",
                subtitle = "Your Daily Mixes and top mixes, or mixes from artists you played.",
                actionLabel = "Refresh",
                icon = Icons.Filled.Refresh,
                spinning = (refreshMask and HOME_MASK_MIXES) == HOME_MASK_MIXES,
                onClick = { Core.regenerateHome(HOME_MASK_MIXES) },
            )
        }
        item {
            SettingsActionRow(
                title = "Suggested playlists",
                subtitle = "Playlists featuring artists you listen to.",
                actionLabel = "Refresh",
                icon = Icons.Filled.Refresh,
                spinning = (refreshMask and HOME_MASK_PLAYLISTS) == HOME_MASK_PLAYLISTS,
                onClick = { Core.regenerateHome(HOME_MASK_PLAYLISTS) },
            )
        }
        item {
            SettingsActionRow(
                title = "Recommended songs",
                subtitle = "Songs based on your recent listening.",
                actionLabel = "Refresh",
                icon = Icons.Filled.Refresh,
                spinning = (refreshMask and HOME_MASK_TRACKS) == HOME_MASK_TRACKS,
                onClick = { Core.regenerateHome(HOME_MASK_TRACKS) },
            )
        }
        item {
            SettingsActionRow(
                title = "All Home suggestions",
                subtitle = "Refresh all suggestions before the next daily update.",
                actionLabel = "Refresh",
                accent = true,
                icon = Icons.Filled.Refresh,
                spinning = (refreshMask and HOME_MASK_ALL) == HOME_MASK_ALL,
                onClick = { Core.regenerateHome(HOME_MASK_ALL) },
            )
        }

        if (core.friends.available) {
            item { SectionHeading("Spotify connection") }
            item {
                val friends = core.friends
                val waiting = !friends.connected && friends.state == BuildConfig.FRIENDS_LOADING
                val subtitle = when {
                    waiting -> "Waiting for Spotify sign-in in your browser…"
                    friends.connected -> "Connected: Spotify radio, Daily Mixes, Listening activity and credits."
                    else -> "Sign in for Spotify radio, Daily Mixes, Listening activity and credits."
                }
                val actionLabel = when {
                    waiting -> "Cancel"
                    friends.connected -> "Disconnect"
                    else -> "Connect"
                }

                SettingsActionRow(
                    title = "Spotify sign-in",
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

        item { SectionHeading("Account") }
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
                    SettingsPillButton("Log out", accent = false, onClick = logOut)
                }
            }
        }
    }
}
