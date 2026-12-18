package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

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
