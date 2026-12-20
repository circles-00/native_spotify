package app.nativespotify

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.ChevronRight
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun CreditsSheet(
    track: Item,
    credits: TrackCreditsInfo,
    onOpenArtist: (Item) -> Unit,
    onDismiss: () -> Unit,
) {
    val state = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val matching = credits.trackId == track.id
    val displayTitle = (if (matching) credits.trackTitle else "").ifBlank { track.title }.ifBlank { "Song" }
    val displayArtist = (if (matching) credits.trackArtist else "").ifBlank { subtitle(track) }
    val displayArtwork = (if (matching) credits.trackArtwork else "").ifBlank { track.artwork }
    val displayState = if (matching && credits.state != BuildConfig.CREDITS_IDLE) {
        credits.state
    } else {
        BuildConfig.CREDITS_LOADING
    }

    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = state,
        containerColor = Palette.sheet,
        contentColor = Palette.text,
        shape = RoundedCornerShape(topStart = 20.dp, topEnd = 20.dp),
        dragHandle = { SpotifySheetHandle() },
    ) {
        Column(
            Modifier
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .navigationBarsPadding()
                .padding(horizontal = 20.dp)
                .padding(bottom = 24.dp),
        ) {
            Text(
                "Credits",
                style = MaterialTheme.typography.titleLarge,
                fontWeight = FontWeight.Bold,
                color = Palette.text,
            )

            Spacer(Modifier.height(14.dp))

            Row(
                Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Cover(displayArtwork, Icons.Filled.MusicNote, Modifier.size(48.dp), radius = 6.dp)
                Column(Modifier.weight(1f)) {
                    Text(
                        displayTitle,
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.SemiBold,
                        color = Palette.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )

                    if (displayArtist.isNotBlank()) {
                        Spacer(Modifier.height(2.dp))
                        Text(
                            displayArtist,
                            style = MaterialTheme.typography.bodySmall,
                            color = Palette.muted,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
            }

            HorizontalDivider(
                color = Palette.border.copy(alpha = 0.5f),
                modifier = Modifier.padding(vertical = 16.dp),
            )

            when (displayState) {
                BuildConfig.CREDITS_LOADING -> {
                    if (matching && credits.signingIn) {
                        CreditsCard(
                            title = "Waiting for Spotify sign-in…",
                            body = "Complete the sign-in in your browser to load song credits.",
                            buttonLabel = "Cancel",
                            primary = false,
                            onAction = Core::creditsCancelLogin,
                        )
                    } else {
                        CreditsSkeleton()
                    }
                }

                BuildConfig.CREDITS_NEEDS_LOGIN -> {
                    if (displayArtist.isNotBlank()) {
                        Text(
                            "Performed by",
                            style = MaterialTheme.typography.titleSmall,
                            fontWeight = FontWeight.SemiBold,
                            color = Palette.text,
                        )
                        Spacer(Modifier.height(4.dp))
                        Text(
                            displayArtist,
                            style = MaterialTheme.typography.bodyMedium,
                            color = Palette.text,
                        )
                        Spacer(Modifier.height(16.dp))
                    }

                    CreditsCard(
                        title = "Sign in to load full song credits",
                        body = "Writer, producer, and source credits use the same Spotify connection as Listening Activity and Spotify radio.",
                        buttonLabel = if (credits.available) "Continue with Spotify" else null,
                        primary = true,
                        onAction = Core::creditsLogin,
                    )
                }

                BuildConfig.CREDITS_ERROR -> {
                    CreditsCard(
                        title = "Song credits unavailable",
                        body = credits.error.ifBlank { "Could not load song credits right now." },
                        buttonLabel = if (credits.available) "Try again" else null,
                        primary = false,
                        onAction = Core::creditsRetry,
                    )
                }

                BuildConfig.CREDITS_READY -> {
                    if (credits.roles.isEmpty() && credits.sources.isEmpty()) {
                        Text(
                            "No credits available for this song.",
                            style = MaterialTheme.typography.bodyMedium,
                            color = Palette.muted,
                        )
                    } else {
                        credits.roles.forEachIndexed { index, role ->
                            if (index > 0) {
                                Spacer(Modifier.height(18.dp))
                            }

                            Text(
                                role.title,
                                style = MaterialTheme.typography.titleSmall,
                                fontWeight = FontWeight.SemiBold,
                                color = Palette.text,
                            )

                            Spacer(Modifier.height(6.dp))

                            role.artists.forEach { artist ->
                                val linked = artist.artistId.isNotEmpty()
                                Row(
                                    Modifier
                                        .fillMaxWidth()
                                        .clip(RoundedCornerShape(8.dp))
                                        .then(
                                            if (linked) {
                                                Modifier.pressable(label = "Open ${artist.name}") {
                                                    onDismiss()
                                                    onOpenArtist(
                                                        itemStub(
                                                            BuildConfig.ITEM_ARTIST,
                                                            artist.artistId,
                                                            artist.name,
                                                            "",
                                                        ),
                                                    )
                                                }
                                            } else {
                                                Modifier
                                            },
                                        )
                                        .padding(vertical = 6.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                ) {
                                    Column(Modifier.weight(1f)) {
                                        Text(
                                            artist.name,
                                            style = MaterialTheme.typography.bodyMedium,
                                            color = Palette.text,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis,
                                        )

                                        if (artist.subroles.isNotBlank()) {
                                            Text(
                                                artist.subroles,
                                                style = MaterialTheme.typography.bodySmall,
                                                color = Palette.muted,
                                                maxLines = 1,
                                                overflow = TextOverflow.Ellipsis,
                                            )
                                        }
                                    }

                                    if (linked) {
                                        Icon(
                                            Icons.Filled.ChevronRight,
                                            contentDescription = "Open ${artist.name}",
                                            tint = Palette.muted,
                                            modifier = Modifier.size(18.dp),
                                        )
                                    }
                                }
                            }
                        }

                        if (credits.sources.isNotEmpty()) {
                            HorizontalDivider(
                                color = Palette.border.copy(alpha = 0.5f),
                                modifier = Modifier.padding(vertical = 16.dp),
                            )

                            Text(
                                "Source",
                                style = MaterialTheme.typography.titleSmall,
                                fontWeight = FontWeight.SemiBold,
                                color = Palette.text,
                            )
                            Spacer(Modifier.height(4.dp))
                            credits.sources.forEach { source ->
                                Text(
                                    source,
                                    style = MaterialTheme.typography.bodySmall,
                                    color = Palette.muted,
                                )
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun CreditsCard(
    title: String,
    body: String,
    buttonLabel: String?,
    primary: Boolean,
    onAction: () -> Unit,
) {
    Column(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .background(Palette.tile)
            .padding(16.dp),
    ) {
        Text(
            title,
            style = MaterialTheme.typography.titleSmall,
            fontWeight = FontWeight.SemiBold,
            color = Palette.text,
        )
        Spacer(Modifier.height(6.dp))
        Text(body, style = MaterialTheme.typography.bodySmall, color = Palette.muted)

        if (buttonLabel != null) {
            Spacer(Modifier.height(14.dp))
            Button(
                onClick = onAction,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(999.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = if (primary) Palette.accent else Palette.control,
                    contentColor = if (primary) Palette.body else Palette.text,
                ),
            ) {
                Text(buttonLabel, fontWeight = FontWeight.SemiBold)
            }
        }
    }
}

@Composable
private fun CreditsSkeleton() {
    Column(verticalArrangement = Arrangement.spacedBy(18.dp)) {
        repeat(3) { index ->
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Box(
                    Modifier
                        .fillMaxWidth(if (index == 0) 0.34f else 0.28f)
                        .height(12.dp)
                        .clip(RoundedCornerShape(4.dp))
                        .background(Palette.hover),
                )
                Box(
                    Modifier
                        .fillMaxWidth(if (index == 1) 0.62f else 0.48f)
                        .height(10.dp)
                        .clip(RoundedCornerShape(4.dp))
                        .background(Palette.tile),
                )
                Box(
                    Modifier
                        .fillMaxWidth(0.42f)
                        .height(10.dp)
                        .clip(RoundedCornerShape(4.dp))
                        .background(Palette.tile),
                )
            }
        }
    }
}
