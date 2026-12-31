package com.yashaswahuh.vitch.ui.components

import android.graphics.BitmapFactory
import androidx.annotation.DrawableRes
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import com.yashaswahuh.vitch.R
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

data class WallpaperPreset(
    val id: String,
    val label: String,
    @param:DrawableRes val drawableRes: Int?,
)

val BuiltInWallpapers = listOf(
    WallpaperPreset("gtavi_official", "GTA VI Official", R.drawable.wp_gtavi_official),
    WallpaperPreset("vice_sunset", "Vice Sunset", R.drawable.wp_vice_sunset),
    WallpaperPreset("leonida_keys", "Keys", R.drawable.wp_leonida_keys),
    WallpaperPreset("midnight_drive", "Midnight", R.drawable.wp_midnight_drive),
    WallpaperPreset("minimal_matte", "Obsidian", null),
)

fun normalizeWallpaperId(raw: String): String = when (raw) {
    "" -> "gtavi_official"
    "vice_dusk" -> "vice_sunset"
    "leonida_gold" -> "leonida_keys"
    "ocean_night" -> "midnight_drive"
    else -> raw
}

/** Full-bleed smartphone wallpaper renderer with subtle legibility scrim for clock, widgets & icons. */
@Composable
fun WallpaperBackdrop(
    wallpaperId: String,
    loadPhotoBytes: (suspend (String) -> ByteArray?)? = null,
    scrimAlpha: Float = 1f,
    modifier: Modifier = Modifier,
) {
    val normId = normalizeWallpaperId(wallpaperId)
    var galleryBitmap by remember(normId) { mutableStateOf<ImageBitmap?>(null) }

    LaunchedEffect(normId) {
        if (normId.startsWith("gallery:") && loadPhotoBytes != null) {
            val fname = normId.removePrefix("gallery:")
            val bytes = loadPhotoBytes(fname)
            galleryBitmap = if (bytes != null) {
                withContext(Dispatchers.Default) {
                    BitmapFactory.decodeByteArray(bytes, 0, bytes.size)?.asImageBitmap()
                }
            } else null
        } else {
            galleryBitmap = null
        }
    }

    Box(modifier = modifier.fillMaxSize()) {
        val gBmp = galleryBitmap
        val preset = BuiltInWallpapers.firstOrNull { it.id == normId }
        when {
            gBmp != null -> {
                Image(
                    bitmap = gBmp,
                    contentDescription = null,
                    contentScale = ContentScale.Crop,
                    modifier = Modifier.fillMaxSize(),
                )
            }
            preset?.drawableRes != null -> {
                Image(
                    painter = painterResource(id = preset.drawableRes),
                    contentDescription = null,
                    contentScale = ContentScale.Crop,
                    modifier = Modifier.fillMaxSize(),
                )
            }
            normId == "minimal_matte" -> {
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(
                            Brush.verticalGradient(
                                listOf(Color(0xFF0A0A0C), Color(0xFF121316), Color(0xFF09090B)),
                            ),
                        ),
                )
            }
            else -> {
                Image(
                    painter = painterResource(id = R.drawable.wp_gtavi_official),
                    contentDescription = null,
                    contentScale = ContentScale.Crop,
                    modifier = Modifier.fillMaxSize(),
                )
            }
        }

        // Clean neutral dark vignette so matte cards & header text stay crisp over any wallpaper
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(
                    Brush.verticalGradient(
                        0f to Color(0xFF09090B).copy(alpha = (0.50f * scrimAlpha).coerceAtMost(0.85f)),
                        0.45f to Color(0xFF09090B).copy(alpha = (0.30f * scrimAlpha).coerceAtMost(0.75f)),
                        0.82f to Color(0xFF09090B).copy(alpha = (0.58f * scrimAlpha).coerceAtMost(0.88f)),
                        1f to Color(0xFF09090B).copy(alpha = (0.78f * scrimAlpha).coerceAtMost(0.92f)),
                    ),
                ),
        )
    }
}
