package app.nativespotify

import android.graphics.Bitmap
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** Desktop palette roles, generated from src/ui/dark_palette.h at build time. */
internal object Palette {
    val body = Color(BuildConfig.DARK_BODY)
    val chrome = Color(BuildConfig.DARK_CHROME)
    val tile = Color(BuildConfig.DARK_TILE)
    val sheet = Color(BuildConfig.DARK_SHEET)
    val hover = Color(BuildConfig.DARK_HOVER)
    val selected = Color(BuildConfig.DARK_SELECTED)
    val textSelection = Color(BuildConfig.DARK_TEXT_SELECTION)
    val border = Color(BuildConfig.DARK_BORDER)
    val control = Color(BuildConfig.DARK_CONTROL)
    val controlHover = Color(BuildConfig.DARK_CONTROL_HOVER)
    val outline = Color(BuildConfig.DARK_OUTLINE)
    val track = Color(BuildConfig.DARK_TRACK)
    val text = Color(BuildConfig.DARK_TEXT)
    val muted = Color(BuildConfig.DARK_MUTED)
    val disabled = Color(BuildConfig.DARK_DISABLED)
    val error = Color(BuildConfig.DARK_ERROR)
    val accent = Color(BuildConfig.DARK_ACCENT)
    val accentHover = Color(BuildConfig.DARK_ACCENT_HOVER)
    val accentTint = Color(BuildConfig.DARK_ACCENT_TINT)
    val accentTintHover = Color(BuildConfig.DARK_ACCENT_TINT_HOVER)
    val brand = Color(BuildConfig.DARK_BRAND)
    val brandHover = Color(BuildConfig.DARK_BRAND_HOVER)
    val progress = Color(BuildConfig.DARK_PROGRESS)
    val artTint = Color(BuildConfig.DARK_ART_TINT)
    val likedHeader = Color(BuildConfig.DARK_LIKED_HEADER)
    val likedFrom = Color(BuildConfig.DARK_LIKED_FROM)
    val likedTo = Color(BuildConfig.DARK_LIKED_TO)
    val coverPlaylist = Color(BuildConfig.DARK_COVER_PLAYLIST)
    val coverAlbum = Color(BuildConfig.DARK_COVER_ALBUM)
    val coverNeutral = Color(BuildConfig.DARK_COVER_NEUTRAL)
}

/** Shared bundled Inter typeface, matching the desktop client. */
internal val AppFont = FontFamily(
    Font(R.font.inter_regular, FontWeight.Normal),
    Font(R.font.inter_regular, FontWeight.Medium),
    Font(R.font.inter_bold, FontWeight.SemiBold),
    Font(R.font.inter_bold, FontWeight.Bold),
)

@Composable
internal fun NativeTheme(content: @Composable () -> Unit) {
    val colors = darkColorScheme(
        primary = Palette.accent, onPrimary = Palette.body,
        primaryContainer = Palette.selected, onPrimaryContainer = Palette.accent,
        surfaceTint = Palette.accent,
        secondary = Palette.text, onSecondary = Color.Black,
        background = Palette.body, onBackground = Palette.text,
        surface = Palette.chrome, onSurface = Palette.text,
        surfaceVariant = Palette.tile, onSurfaceVariant = Palette.muted,
        secondaryContainer = Palette.selected, onSecondaryContainer = Palette.text,
        outline = Palette.outline, outlineVariant = Palette.border,
        // Material 3 surface tiers, from the darkest page to raised sheets and menus.
        surfaceContainerLowest = Palette.body, surfaceContainerLow = Palette.chrome,
        surfaceContainer = Palette.chrome, surfaceContainerHigh = Palette.tile,
        surfaceContainerHighest = Palette.hover,
        error = Palette.error, onError = Color.Black,
    )
    val base = Typography()
    val type = Typography(
        displayLarge = base.displayLarge.copy(fontFamily = AppFont, letterSpacing = (-0.5).sp),
        displayMedium = base.displayMedium.copy(fontFamily = AppFont, letterSpacing = (-0.4).sp),
        displaySmall = base.displaySmall.copy(fontFamily = AppFont, letterSpacing = (-0.3).sp),
        headlineLarge = base.headlineLarge.copy(fontFamily = AppFont, fontWeight = FontWeight.Bold, letterSpacing = (-0.4).sp),
        headlineMedium = base.headlineMedium.copy(fontFamily = AppFont, fontWeight = FontWeight.Bold, letterSpacing = (-0.35).sp),
        headlineSmall = base.headlineSmall.copy(fontFamily = AppFont, fontWeight = FontWeight.Bold, letterSpacing = (-0.3).sp),
        titleLarge = base.titleLarge.copy(fontFamily = AppFont, fontWeight = FontWeight.Bold, letterSpacing = (-0.25).sp),
        titleMedium = base.titleMedium.copy(fontFamily = AppFont, fontWeight = FontWeight.SemiBold, letterSpacing = (-0.15).sp),
        titleSmall = base.titleSmall.copy(fontFamily = AppFont, fontWeight = FontWeight.SemiBold, letterSpacing = (-0.1).sp),
        bodyLarge = base.bodyLarge.copy(fontFamily = AppFont, letterSpacing = 0.sp),
        bodyMedium = base.bodyMedium.copy(fontFamily = AppFont, letterSpacing = 0.sp),
        bodySmall = base.bodySmall.copy(fontFamily = AppFont, letterSpacing = 0.sp),
        labelLarge = base.labelLarge.copy(fontFamily = AppFont, fontWeight = FontWeight.SemiBold, letterSpacing = 0.sp),
        labelMedium = base.labelMedium.copy(fontFamily = AppFont, fontWeight = FontWeight.Medium, letterSpacing = 0.1.sp),
        labelSmall = base.labelSmall.copy(fontFamily = AppFont, fontWeight = FontWeight.Medium, letterSpacing = 0.1.sp),
    )
    MaterialTheme(colorScheme = colors, typography = type, content = content)
}

internal object NativeBrand {
    init { System.loadLibrary("native_spotify_android") }

    /** The desktop window icon, rasterized by the shared C code as ARGB rows. */
    external fun pixels(size: Int): IntArray?
}

@Composable
internal fun BrandLogo(size: Dp) {
    val pixels = with(LocalDensity.current) { size.roundToPx() }.coerceIn(16, 1024)
    val image = remember(pixels) {
        NativeBrand.pixels(pixels)?.let {
            Bitmap.createBitmap(it, pixels, pixels, Bitmap.Config.ARGB_8888).asImageBitmap()
        }
    }

    if (image == null) {
        Box(Modifier.size(size).clip(CircleShape).background(Palette.brand))
        return
    }

    Image(image, contentDescription = null, modifier = Modifier.size(size))
}

private fun style(size: Int, bold: Boolean = false, color: Color = Palette.text) = TextStyle(
    fontFamily = AppFont, fontSize = size.sp, fontWeight = if (bold) FontWeight.Bold else FontWeight.Normal,
    color = color, textAlign = TextAlign.Center)

/** Shown while the saved session is checked and the first page loads, like the desktop intro. */
@Composable
internal fun IntroScreen(authenticated: Boolean) {
    val label = if (authenticated) "Loading your music…" else "Connecting to Spotify…"

    Box(Modifier.fillMaxSize().background(Palette.body).semantics(mergeDescendants = true) {
        contentDescription = "${BuildConfig.APP_NAME}. $label"
    }, contentAlignment = Alignment.Center) {
        Column(Modifier.widthIn(max = 360.dp).fillMaxWidth().padding(horizontal = 16.dp)
            .clip(RoundedCornerShape(20.dp)).background(lerp(Palette.body, Palette.tile, 0.35f))
            .padding(vertical = 36.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            BrandLogo(92.dp)
            Spacer(Modifier.height(18.dp))
            Text(BuildConfig.APP_NAME, style = style(26, bold = true))
            Spacer(Modifier.height(6.dp))
            Text(label, style = style(13, color = Palette.muted))
            Spacer(Modifier.height(28.dp))
            LoadingBar()
        }
    }
}

/** The desktop's sliding pill. It only runs while this screen is visible. */
@Composable
private fun LoadingBar() {
    val phase by rememberInfiniteTransition(label = "intro").animateFloat(0f, 1f,
        infiniteRepeatable(tween(1300, easing = LinearEasing), RepeatMode.Restart), label = "pill")

    Canvas(Modifier.width(192.dp).height(4.dp)) {
        val radius = CornerRadius(size.height / 2)
        drawRoundRect(Palette.tile, cornerRadius = radius)

        val pill = 64.dp.toPx()
        val x = -pill / 2 + phase * (size.width + pill / 2)
        val left = x.coerceAtLeast(0f)
        val right = (x + pill).coerceAtMost(size.width)

        if (right > left) {
            drawRoundRect(Palette.progress, Offset(left, 0f), Size(right - left, size.height), radius)
        }
    }
}

@Composable
internal fun LoginScreen(
    connecting: Boolean,
    status: String,
    savedClientId: String,
    saveClientId: (String) -> Unit,
    openDashboard: () -> Unit,
    login: () -> Unit,
) {
    var draftClientId by remember(savedClientId) { mutableStateOf(savedClientId) }
    val trimmed = draftClientId.trim()
    val validClientId = trimmed.length == 32 && trimmed.all { it in '0'..'9' || it in 'a'..'f' || it in 'A'..'F' }

    Box(Modifier.fillMaxSize().background(Palette.body).safeDrawingPadding().verticalScroll(rememberScrollState()),
        contentAlignment = Alignment.Center) {
        Column(Modifier.padding(16.dp).widthIn(max = 480.dp).fillMaxWidth().clip(RoundedCornerShape(16.dp))
            .background(Brush.verticalGradient(listOf(Palette.tile, Palette.body)))
            .padding(horizontal = 28.dp, vertical = 28.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            BrandLogo(48.dp)
            Spacer(Modifier.height(8.dp))
            Text(BuildConfig.APP_NAME, style = style(21, bold = true))
            Spacer(Modifier.height(20.dp))
            Text("Log in to Spotify", Modifier.semantics { heading() }, style = style(30, bold = true))
            Spacer(Modifier.height(10.dp))
            Text("Sign in to access your music and playlists.", style = style(14, color = Palette.muted))
            Spacer(Modifier.height(20.dp))

            OutlinedTextField(
                value = draftClientId,
                onValueChange = { value ->
                    draftClientId = value
                    val clean = value.trim()
                    if (clean.length == 32 && clean.all { it in '0'..'9' || it in 'a'..'f' || it in 'A'..'F' }) {
                        saveClientId(clean)
                    }
                },
                label = { Text("Spotify Client ID (32 hex characters)") },
                singleLine = true,
                enabled = !connecting,
                modifier = Modifier.widthIn(max = 320.dp).fillMaxWidth(),
                colors = OutlinedTextFieldDefaults.colors(
                    focusedBorderColor = Palette.accent,
                    unfocusedBorderColor = Palette.outline,
                    focusedLabelColor = Palette.accent,
                    unfocusedLabelColor = Palette.muted,
                    focusedTextColor = Palette.text,
                    unfocusedTextColor = Palette.text,
                ),
            )
            Spacer(Modifier.height(6.dp))
            Text(
                "Redirect URI: http://127.0.0.1:43821/callback",
                style = style(11, color = Palette.muted),
            )
            TextButton(onClick = openDashboard) {
                Text("Open Spotify Developer Dashboard", color = Palette.accent)
            }

            Spacer(Modifier.height(16.dp))
            PillButton(
                if (connecting) "Connecting…" else "Continue with Spotify",
                filled = true,
                enabled = !connecting && validClientId,
                modifier = Modifier.widthIn(max = 320.dp).fillMaxWidth(),
                onClick = {
                    if (trimmed != savedClientId) {
                        saveClientId(trimmed)
                    }
                    login()
                },
            )
            Spacer(Modifier.height(14.dp))
            Text("Your browser will open to Spotify.", style = style(12, color = Palette.muted))

            if (status.isNotBlank()) {
                Spacer(Modifier.height(14.dp))
                Text(status, style = style(12, color = Palette.muted))
            }
        }
    }
}

/** Desktop pill buttons: white with black text when filled, otherwise a dark control pill. */
@Composable
internal fun PillButton(label: String, filled: Boolean, modifier: Modifier = Modifier, enabled: Boolean = true,
                        onClick: () -> Unit) {
    val background = when {
        !enabled -> Palette.control.copy(alpha = 0.6f)
        filled -> Palette.text
        else -> Palette.control
    }
    val foreground = when {
        !enabled -> Palette.muted
        filled -> Color.Black
        else -> Palette.text
    }

    Box(modifier.heightIn(min = 48.dp).clip(CircleShape).background(background)
        .clickable(enabled = enabled, role = Role.Button, onClick = onClick).padding(horizontal = 24.dp),
        contentAlignment = Alignment.Center) {
        Text(label, style = style(14, bold = true, color = foreground))
    }
}
