package com.yashaswahuh.vitch.ui.theme

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

/**
 * 1:1 synced with PC VItch `ThemeId` (src/vitch_types.hpp):
 *   0 = Vice     (Midnight obsidian + coral-magenta + sunset amber)
 *   1 = Carbon   (Matte motorsport graphite + vermilion red + tungsten)
 *   2 = Titanium (Gunmetal steel + electric ice-cyan + platinum)
 *   3 = Leonida  (Coastal espresso-night + palm gold + Keys aqua)
 *   4 = Apex     (Smoked racing slate + racing emerald + lime-gold)
 */
@Immutable
data class VItchPalette(
    val id: Int,
    val name: String,
    val isDark: Boolean,
    val bg: Color,
    val surface: Color,
    val surfaceElevated: Color,
    val hairline: Color,
    val accent: Color,
    val onAccent: Color,
    val accentWarm: Color,
    val textPrimary: Color,
    val textSecondary: Color,
    val textTertiary: Color,
    val ok: Color,
    val warn: Color,
    val danger: Color,
    val glass: Color,
    val glassStrong: Color,
    val glassBorder: Color,
)

fun contrastTextOn(background: Color): Color =
    if (background.luminance() > 0.44f) Color(0xFF0A090F) else Color(0xFFFFFFFF)

val VItchPalettes = listOf(
    VItchPalette(
        id = 0, name = "Vice", isDark = true,
        bg = Color(0xFF09090C), surface = Color(0xFF121217), surfaceElevated = Color(0xFF1B1B23),
        hairline = Color(0xFF272733), accent = Color(0xFFFF4D7D), onAccent = Color(0xFFFFFFFF),
        accentWarm = Color(0xFFFF9F43),
        textPrimary = Color(0xFFF6F6F9), textSecondary = Color(0xFFA1A1B2), textTertiary = Color(0xFF6B6B7E),
        ok = Color(0xFF22C55E), warn = Color(0xFFF59E0B), danger = Color(0xFFEF4444),
        glass = Color(0xFF121217), glassStrong = Color(0xFF1A1A22), glassBorder = Color(0xFF2A2A38),
    ),
    VItchPalette(
        id = 1, name = "Carbon", isDark = true,
        bg = Color(0xFF090A0C), surface = Color(0xFF121317), surfaceElevated = Color(0xFF1B1D24),
        hairline = Color(0xFF272A33), accent = Color(0xFFF43F5E), onAccent = Color(0xFFFFFFFF),
        accentWarm = Color(0xFFF59E0B),
        textPrimary = Color(0xFFF6F7F9), textSecondary = Color(0xFFA0A5B4), textTertiary = Color(0xFF6A7080),
        ok = Color(0xFF22C55E), warn = Color(0xFFF59E0B), danger = Color(0xFFEF4444),
        glass = Color(0xFF121317), glassStrong = Color(0xFF191B21), glassBorder = Color(0xFF292D38),
    ),
    VItchPalette(
        id = 2, name = "Titanium", isDark = true,
        bg = Color(0xFF080B10), surface = Color(0xFF11151D), surfaceElevated = Color(0xFF19202C),
        hairline = Color(0xFF252F40), accent = Color(0xFF38BDF8), onAccent = Color(0xFF06131C),
        accentWarm = Color(0xFF818CF8),
        textPrimary = Color(0xFFF4F7FB), textSecondary = Color(0xFF9AA8BC), textTertiary = Color(0xFF64748B),
        ok = Color(0xFF22C55E), warn = Color(0xFFF59E0B), danger = Color(0xFFEF4444),
        glass = Color(0xFF11151D), glassStrong = Color(0xFF171E29), glassBorder = Color(0xFF293548),
    ),
    VItchPalette(
        id = 3, name = "Leonida", isDark = true,
        bg = Color(0xFF0B0A09), surface = Color(0xFF141311), surfaceElevated = Color(0xFF1E1C19),
        hairline = Color(0xFF2D2A24), accent = Color(0xFFF5B942), onAccent = Color(0xFF161004),
        accentWarm = Color(0xFF2DD4BF),
        textPrimary = Color(0xFFF8F6F2), textSecondary = Color(0xFFB0A89C), textTertiary = Color(0xFF787166),
        ok = Color(0xFF22C55E), warn = Color(0xFFF59E0B), danger = Color(0xFFEF4444),
        glass = Color(0xFF141311), glassStrong = Color(0xFF1C1A17), glassBorder = Color(0xFF332F28),
    ),
    VItchPalette(
        id = 4, name = "Apex", isDark = true,
        bg = Color(0xFF080C0A), surface = Color(0xFF101613), surfaceElevated = Color(0xFF18221D),
        hairline = Color(0xFF24332C), accent = Color(0xFF34D399), onAccent = Color(0xFF04170F),
        accentWarm = Color(0xFFA3E635),
        textPrimary = Color(0xFFF3F9F6), textSecondary = Color(0xFF99B2A6), textTertiary = Color(0xFF647D72),
        ok = Color(0xFF22C55E), warn = Color(0xFFF59E0B), danger = Color(0xFFEF4444),
        glass = Color(0xFF101613), glassStrong = Color(0xFF16201B), glassBorder = Color(0xFF283931),
    ),
)

val VItchLightPalettes = listOf(
    VItchPalette(
        id = 0, name = "Vice", isDark = false,
        bg = Color(0xFFF6F7F9), surface = Color(0xFFFFFFFF), surfaceElevated = Color(0xFFEEF0F4),
        hairline = Color(0xFFDFE3EB), accent = Color(0xFFD42A5B), onAccent = Color(0xFFFFFFFF),
        accentWarm = Color(0xFFC4651B),
        textPrimary = Color(0xFF111318), textSecondary = Color(0xFF525866), textTertiary = Color(0xFF818898),
        ok = Color(0xFF16A34A), warn = Color(0xFFB45309), danger = Color(0xFFDC2626),
        glass = Color(0xFFFFFFFF), glassStrong = Color(0xFFFFFFFF), glassBorder = Color(0xFFDFE3EB),
    ),
    VItchPalette(
        id = 1, name = "Carbon", isDark = false,
        bg = Color(0xFFF5F6F8), surface = Color(0xFFFFFFFF), surfaceElevated = Color(0xFFECEEF2),
        hairline = Color(0xFFDCE0E8), accent = Color(0xFFC81E3E), onAccent = Color(0xFFFFFFFF),
        accentWarm = Color(0xFFB45309),
        textPrimary = Color(0xFF111317), textSecondary = Color(0xFF505562), textTertiary = Color(0xFF7D8392),
        ok = Color(0xFF16A34A), warn = Color(0xFFB45309), danger = Color(0xFFDC2626),
        glass = Color(0xFFFFFFFF), glassStrong = Color(0xFFFFFFFF), glassBorder = Color(0xFFDCE0E8),
    ),
    VItchPalette(
        id = 2, name = "Titanium", isDark = false,
        bg = Color(0xFFF4F6F9), surface = Color(0xFFFFFFFF), surfaceElevated = Color(0xFFE9EEF5),
        hairline = Color(0xFFD7E0EC), accent = Color(0xFF0284C7), onAccent = Color(0xFFFFFFFF),
        accentWarm = Color(0xFF4F46E5),
        textPrimary = Color(0xFF0F172A), textSecondary = Color(0xFF475569), textTertiary = Color(0xFF7A889B),
        ok = Color(0xFF16A34A), warn = Color(0xFFB45309), danger = Color(0xFFDC2626),
        glass = Color(0xFFFFFFFF), glassStrong = Color(0xFFFFFFFF), glassBorder = Color(0xFFD7E0EC),
    ),
    VItchPalette(
        id = 3, name = "Leonida", isDark = false,
        bg = Color(0xFFF7F5F2), surface = Color(0xFFFFFFFF), surfaceElevated = Color(0xFFEEEAE3),
        hairline = Color(0xFFE0D9CE), accent = Color(0xFFB46E10), onAccent = Color(0xFFFFFFFF),
        accentWarm = Color(0xFF0F766E),
        textPrimary = Color(0xFF181512), textSecondary = Color(0xFF5C544B), textTertiary = Color(0xFF8A8176),
        ok = Color(0xFF16A34A), warn = Color(0xFFB45309), danger = Color(0xFFDC2626),
        glass = Color(0xFFFFFFFF), glassStrong = Color(0xFFFFFFFF), glassBorder = Color(0xFFE0D9CE),
    ),
    VItchPalette(
        id = 4, name = "Apex", isDark = false,
        bg = Color(0xFFF4F7F5), surface = Color(0xFFFFFFFF), surfaceElevated = Color(0xFFE9F0EC),
        hairline = Color(0xFFD5E2DA), accent = Color(0xFF059669), onAccent = Color(0xFFFFFFFF),
        accentWarm = Color(0xFF4D7C0F),
        textPrimary = Color(0xFF0F1A14), textSecondary = Color(0xFF475E52), textTertiary = Color(0xFF738B7E),
        ok = Color(0xFF16A34A), warn = Color(0xFFB45309), danger = Color(0xFFDC2626),
        glass = Color(0xFFFFFFFF), glassStrong = Color(0xFFFFFFFF), glassBorder = Color(0xFFD5E2DA),
    ),
)

val LocalVItchPalette = staticCompositionLocalOf { VItchPalettes.first() }

val MonoStyle = TextStyle(
    fontFamily = FontFamily.Monospace,
    fontFeatureSettings = "tnum",
)

private val VItchTypography = Typography(
    displayMedium = TextStyle(fontSize = 38.sp, fontWeight = FontWeight.Black, letterSpacing = (-1.4).sp),
    headlineLarge = TextStyle(fontSize = 26.sp, fontWeight = FontWeight.ExtraBold, letterSpacing = (-0.6).sp),
    headlineSmall = TextStyle(fontSize = 20.sp, fontWeight = FontWeight.Bold, letterSpacing = (-0.3).sp),
    titleMedium = TextStyle(fontSize = 15.sp, fontWeight = FontWeight.SemiBold, letterSpacing = (-0.15).sp),
    titleSmall = TextStyle(fontSize = 11.sp, fontWeight = FontWeight.Bold, letterSpacing = 1.15.sp),
    bodyMedium = TextStyle(fontSize = 14.sp, fontWeight = FontWeight.Normal, lineHeight = 20.sp),
    bodySmall = TextStyle(fontSize = 12.sp, fontWeight = FontWeight.Normal, lineHeight = 17.sp),
    labelMedium = TextStyle(fontSize = 11.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 0.4.sp),
)

/** appearanceMode: 0 = System, 1 = Dark, 2 = Light */
@Composable
fun VItchTheme(
    themeId: Int = 0,
    appearanceMode: Int = 1,
    content: @Composable () -> Unit,
) {
    val useDark = when (appearanceMode) {
        0 -> isSystemInDarkTheme()
        2 -> false
        else -> true
    }
    val list = if (useDark) VItchPalettes else VItchLightPalettes
    val palette = list.getOrElse(themeId.coerceIn(0, list.lastIndex)) { list.first() }

    val scheme = if (useDark) {
        darkColorScheme(
            primary = palette.accent,
            onPrimary = palette.onAccent,
            primaryContainer = palette.accent.copy(alpha = 0.20f),
            onPrimaryContainer = palette.accent,
            secondary = palette.accentWarm,
            onSecondary = contrastTextOn(palette.accentWarm),
            secondaryContainer = palette.surfaceElevated,
            onSecondaryContainer = palette.textPrimary,
            background = palette.bg,
            surface = palette.bg,
            surfaceContainerLowest = palette.bg,
            surfaceContainerLow = palette.surface,
            surfaceContainer = palette.surface,
            surfaceContainerHigh = palette.surfaceElevated,
            surfaceVariant = palette.surfaceElevated,
            outline = palette.textTertiary,
            outlineVariant = palette.hairline,
            onBackground = palette.textPrimary,
            onSurface = palette.textPrimary,
            onSurfaceVariant = palette.textSecondary,
            error = palette.danger,
            errorContainer = palette.danger.copy(alpha = 0.16f),
            onErrorContainer = palette.danger,
        )
    } else {
        lightColorScheme(
            primary = palette.accent,
            onPrimary = palette.onAccent,
            primaryContainer = palette.accent.copy(alpha = 0.14f),
            onPrimaryContainer = palette.accent,
            secondary = palette.accentWarm,
            onSecondary = contrastTextOn(palette.accentWarm),
            secondaryContainer = palette.surfaceElevated,
            onSecondaryContainer = palette.textPrimary,
            background = palette.bg,
            surface = palette.bg,
            surfaceContainerLowest = palette.bg,
            surfaceContainerLow = palette.surface,
            surfaceContainer = palette.surface,
            surfaceContainerHigh = palette.surfaceElevated,
            surfaceVariant = palette.surfaceElevated,
            outline = palette.textTertiary,
            outlineVariant = palette.hairline,
            onBackground = palette.textPrimary,
            onSurface = palette.textPrimary,
            onSurfaceVariant = palette.textSecondary,
            error = palette.danger,
            errorContainer = palette.danger.copy(alpha = 0.14f),
            onErrorContainer = palette.danger,
        )
    }

    CompositionLocalProvider(LocalVItchPalette provides palette) {
        MaterialTheme(
            colorScheme = scheme,
            typography = VItchTypography,
            content = content,
        )
    }
}
