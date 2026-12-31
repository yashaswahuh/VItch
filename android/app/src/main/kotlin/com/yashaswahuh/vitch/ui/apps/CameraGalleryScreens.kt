package com.yashaswahuh.vitch.ui.apps

import android.content.ContentValues
import android.content.Context
import android.graphics.BitmapFactory
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CameraAlt
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Download
import androidx.compose.material.icons.rounded.PhotoLibrary
import androidx.compose.material.icons.rounded.Wallpaper
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import com.yashaswahuh.vitch.data.GalleryPhoto
import com.yashaswahuh.vitch.data.GameSnapshot
import com.yashaswahuh.vitch.data.NamedPreset
import com.yashaswahuh.vitch.ui.components.ActionRow
import com.yashaswahuh.vitch.ui.components.ConfirmActionDialog
import com.yashaswahuh.vitch.ui.components.DragGuardedSlider
import com.yashaswahuh.vitch.ui.components.ExpandableSectionCard
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.SurfaceCard
import com.yashaswahuh.vitch.ui.components.TactileSwitchRow
import com.yashaswahuh.vitch.ui.components.bounceClick
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.util.Locale

/**
 * Combined Live Camera Viewfinder + Snapmatic Gallery (hosted inside World tab):
 * - Lifecycle-safe preview polling: automatically pauses when app is backgrounded (ON_STOP)
 * - Clean single-toast capture feedback
 * - Full-screen photo viewer with proper BackHandler + confirmed Delete + Download + Wallpaper
 */
@Composable
fun CameraGalleryContent(
    snapshot: GameSnapshot,
    gallery: List<GalleryPhoto>,
    scenarios: List<NamedPreset> = emptyList(),
    animScenes: List<NamedPreset> = emptyList(),
    loadPhotoBytes: suspend (String) -> ByteArray?,
    loadLivePreview: suspend () -> ByteArray?,
    onCapture: (includeOverlay: Boolean) -> Unit,
    onSnapmaticShutter: () -> Unit,
    onToggleCleanRecording: () -> Unit,
    onOpenInGameCamera: () -> Unit,
    onDirector: (sub: String, iVal: Int, bVal: Boolean, label: String?) -> Unit = { _, _, _, _ -> },
    onDirectorFloat: (sub: String, fVal: Float) -> Unit = { _, _ -> },
    onHudBroadcast: (sub: String, text: String, isTip: Boolean) -> Unit = { _, _, _ -> },
    onSetAsWallpaper: (String) -> Unit,
    onDeletePhoto: (String) -> Unit,
) {
    val p = LocalVItchPalette.current
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val lifecycleOwner = LocalLifecycleOwner.current

    var includeOverlay by remember { mutableStateOf(false) }
    var liveFeedEnabled by remember { mutableStateOf(false) }
    var previewBitmap by remember { mutableStateOf<ImageBitmap?>(null) }
    var activePhoto by remember { mutableStateOf<GalleryPhoto?>(null) }
    var pendingDelete by remember { mutableStateOf<GalleryPhoto?>(null) }

    // Lifecycle-aware live viewfinder polling (stops immediately when backgrounded or toggled off!)
    LaunchedEffect(lifecycleOwner, liveFeedEnabled, activePhoto) {
        if (!liveFeedEnabled || activePhoto != null) return@LaunchedEffect
        lifecycleOwner.lifecycle.repeatOnLifecycle(Lifecycle.State.RESUMED) {
            while (isActive) {
                val bytes = loadLivePreview()
                if (bytes != null && bytes.isNotEmpty()) {
                    val bmp = withContext(Dispatchers.Default) {
                        BitmapFactory.decodeByteArray(bytes, 0, bytes.size)?.asImageBitmap()
                    }
                    if (bmp != null) previewBitmap = bmp
                }
                delay(1000)
            }
        }
    }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        // Live Viewfinder Card
        item {
            SurfaceCard(accentEdge = true) {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .aspectRatio(16f / 9f)
                            .clip(RoundedCornerShape(14.dp))
                            .background(Color(0xFF0A0A10)),
                        contentAlignment = Alignment.Center,
                    ) {
                        val bmp = previewBitmap
                        if (bmp != null && liveFeedEnabled) {
                            Image(
                                bitmap = bmp,
                                contentDescription = "Live PC Viewfinder",
                                contentScale = ContentScale.Crop,
                                modifier = Modifier.fillMaxSize(),
                            )
                        } else {
                            Column(
                                horizontalAlignment = Alignment.CenterHorizontally,
                                verticalArrangement = Arrangement.spacedBy(6.dp),
                            ) {
                                Icon(Icons.Rounded.CameraAlt, contentDescription = null, tint = p.textTertiary, modifier = Modifier.size(28.dp))
                                Text(
                                    text = if (liveFeedEnabled) "Waiting for PC frame..." else "Live viewfinder paused",
                                    style = MaterialTheme.typography.bodySmall,
                                    color = p.textSecondary,
                                )
                            }
                        }

                        Row(
                            modifier = Modifier
                                .align(Alignment.TopStart)
                                .padding(10.dp),
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            StatusChip(
                                text = if (liveFeedEnabled) "VIEWFINDER" else "PAUSED",
                                color = if (liveFeedEnabled) p.ok else p.textTertiary,
                            )
                            if (snapshot.toggles.cleanRecording) {
                                StatusChip("F9 CLEAN", p.accent)
                            }
                        }
                    }

                    // Capture Shutter Controls
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        PillToggle(
                            text = if (includeOverlay) "Capture (HUD)" else "Capture Clean",
                            selected = true,
                            modifier = Modifier.weight(1.3f),
                        ) { onCapture(includeOverlay) }
                        PillToggle("Snapmatic", modifier = Modifier.weight(1f), onClick = onSnapmaticShutter)
                        PillToggle(if (liveFeedEnabled) "Pause" else "Live", modifier = Modifier.weight(0.75f)) {
                            liveFeedEnabled = !liveFeedEnabled
                        }
                    }

                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Include HUD", selected = includeOverlay, modifier = Modifier.weight(1f)) {
                            includeOverlay = !includeOverlay
                        }
                        PillToggle("Open In-Game Cam", modifier = Modifier.weight(1f), onClick = onOpenInGameCamera)
                    }
                }
            }
        }

        item {
            SurfaceCard {
                TactileSwitchRow(
                    title = "Clean Recording Mode (F9)",
                    subtitle = "Hide all VItch menus & overlays for OBS or screenshots",
                    checked = snapshot.toggles.cleanRecording,
                    onCheckedChange = { onToggleCleanRecording() },
                )
            }
        }

        // Collapsible Director & Freecam Remote
        item {
            val dirActive = snapshot.toggles.freecam || snapshot.director.orbitCam || snapshot.director.dollyPlaying
            ExpandableSectionCard(
                title = "Director & Freecam",
                subtitle = "Freecam, Orbit Cam, Dolly keyframes & poses",
                badge = if (dirActive) "LIVE" else if (snapshot.director.dollyKeyframes > 0) "${snapshot.director.dollyKeyframes} KF" else null,
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Freecam", selected = snapshot.toggles.freecam, modifier = Modifier.weight(1f)) {
                        onDirector("freecam", 0, !snapshot.toggles.freecam, if (!snapshot.toggles.freecam) "Freecam ON" else "Freecam OFF")
                    }
                    PillToggle("TP to Cam", modifier = Modifier.weight(1f)) {
                        onDirector("tp_to_freecam", 0, false, "Warped to freecam")
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Orbit Cam", selected = snapshot.director.orbitCam, modifier = Modifier.weight(1f)) {
                        onDirector("orbit_cam", 0, !snapshot.director.orbitCam, "Orbit Cam toggled")
                    }
                    PillToggle("Ghost Mode", selected = snapshot.toggles.ghostObserver, modifier = Modifier.weight(1f)) {
                        onDirector("ghost_observer", 0, !snapshot.toggles.ghostObserver, "Ghost Observer toggled")
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("+ Keyframe (${snapshot.director.dollyKeyframes})", modifier = Modifier.weight(1.1f)) {
                        onDirector("dolly_record", 0, false, "Recorded dolly keyframe")
                    }
                    PillToggle(if (snapshot.director.dollyPlaying) "Stop Dolly" else "Play Dolly", selected = snapshot.director.dollyPlaying, modifier = Modifier.weight(1f)) {
                        onDirector("dolly_play", 0, !snapshot.director.dollyPlaying, null)
                    }
                    PillToggle("Clear", modifier = Modifier.weight(0.7f)) {
                        onDirector("dolly_clear", 0, false, "Cleared keyframes")
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Stop Anims", modifier = Modifier.weight(1f)) {
                        onDirector("stop_anims", 0, false, "Stopped animations")
                    }
                    PillToggle("Reset Pose", modifier = Modifier.weight(1f)) {
                        onDirector("reset_pose", 0, false, "Reset pose")
                    }
                }
                DragGuardedSlider(
                    label = "Freecam Speed",
                    externalValue = snapshot.director.freecamSpeed,
                    valueRange = 2f..80f,
                    formatValue = { "${it.toInt()}" },
                    onCommit = { onDirectorFloat("freecam_speed", it) },
                )
                DragGuardedSlider(
                    label = "Freecam FOV",
                    externalValue = snapshot.director.freecamFov,
                    valueRange = 25f..110f,
                    formatValue = { "${it.toInt()}°" },
                    onCommit = { onDirectorFloat("freecam_fov", it) },
                )
                DragGuardedSlider(
                    label = "Orbit Radius",
                    externalValue = snapshot.director.orbitRadius,
                    valueRange = 2f..30f,
                    formatValue = { "${it.toInt()} m" },
                    onCommit = { onDirectorFloat("orbit_radius", it) },
                )
                DragGuardedSlider(
                    label = "Orbit Height",
                    externalValue = snapshot.director.orbitHeight,
                    valueRange = -5f..15f,
                    formatValue = { String.format(Locale.US, "%+.1f m", it) },
                    onCommit = { onDirectorFloat("orbit_height", it) },
                )
                DragGuardedSlider(
                    label = "Orbit Speed",
                    externalValue = snapshot.director.orbitSpeed,
                    valueRange = -90f..90f,
                    formatValue = { "${it.toInt()}°/s" },
                    onCommit = { onDirectorFloat("orbit_speed", it) },
                )
                DragGuardedSlider(
                    label = "Dolly Duration",
                    externalValue = snapshot.director.dollyDuration,
                    valueRange = 2f..60f,
                    formatValue = { "${it.toInt()} s" },
                    onCommit = { onDirectorFloat("dolly_duration", it) },
                )
                TactileSwitchRow(
                    title = "Loop Dolly Playback",
                    subtitle = "Continuously repeat keyframe spline",
                    checked = snapshot.director.dollyLoop,
                    onCheckedChange = { onDirector("dolly_loop", 0, it, null) },
                )
                Text("POSE PRESETS", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    listOf(0 to "Salute", 1 to "Hands Up", 2 to "Crossed").forEach { (idx, lbl) ->
                        PillToggle(lbl, modifier = Modifier.weight(1f)) {
                            onDirector("pose_preset", idx, false, "Pose: $lbl")
                        }
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    listOf(3 to "Hero Pose", 4 to "Chill Lean").forEach { (idx, lbl) ->
                        PillToggle(lbl, modifier = Modifier.weight(1f)) {
                            onDirector("pose_preset", idx, false, "Pose: $lbl")
                        }
                    }
                }
                if (scenarios.isNotEmpty()) {
                    Text("SCENARIOS", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                    scenarios.take(8).chunked(2).forEach { pair ->
                        Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                            pair.forEach { sc ->
                                PillToggle(sc.name, modifier = Modifier.weight(1f)) {
                                    onDirector("play_scenario", sc.idx, false, "Scenario: ${sc.name}")
                                }
                            }
                            if (pair.size == 1) Box(modifier = Modifier.weight(1f))
                        }
                    }
                }
                if (animScenes.isNotEmpty()) {
                    Text("ANIM SCENES", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                    animScenes.take(6).chunked(2).forEach { pair ->
                        Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                            pair.forEach { an ->
                                PillToggle(an.name, modifier = Modifier.weight(1f)) {
                                    onDirector("play_anim_scene", an.idx, false, "Scene: ${an.name}")
                                }
                            }
                            if (pair.size == 1) Box(modifier = Modifier.weight(1f))
                        }
                    }
                }
            }
        }

        // Collapsible Native GTA VI HUD Broadcaster
        item {
            var hudKind by remember { mutableStateOf("objective") }
            var hudText by remember { mutableStateOf("") }
            ExpandableSectionCard(
                title = "In-Game HUD Broadcaster",
                subtitle = "Send native GTA VI objectives, subtitles, hints, toasts & text cards",
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Objective", selected = hudKind == "objective", modifier = Modifier.weight(1f)) { hudKind = "objective" }
                    PillToggle("Subtitle", selected = hudKind == "subtitle", modifier = Modifier.weight(1f)) { hudKind = "subtitle" }
                    PillToggle("Hint", selected = hudKind == "hint", modifier = Modifier.weight(0.8f)) { hudKind = "hint" }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Toast", selected = hudKind == "toast", modifier = Modifier.weight(1f)) { hudKind = "toast" }
                    PillToggle("Tip", selected = hudKind == "tip", modifier = Modifier.weight(1f)) { hudKind = "tip" }
                    PillToggle("Text Card", selected = hudKind == "textcard", modifier = Modifier.weight(1.1f)) { hudKind = "textcard" }
                }
                OutlinedTextField(
                    value = hudText,
                    onValueChange = { if (it.length <= 200) hudText = it },
                    placeholder = { Text("Enter message to display in GTA VI...") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(12.dp),
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Broadcast to Game", selected = hudText.isNotBlank(), modifier = Modifier.weight(1.3f)) {
                        val clean = hudText.trim()
                        if (clean.isNotEmpty()) {
                            val wireSub = if (hudKind == "tip") "toast" else hudKind
                            onHudBroadcast(wireSub, clean, hudKind == "tip")
                            hudText = ""
                        }
                    }
                    PillToggle("Clear Obj", modifier = Modifier.weight(0.8f)) {
                        onHudBroadcast("objective_clear", "", false)
                    }
                }
            }
        }

        // Gallery Grid
        item { SectionLabel("GALLERY (${gallery.size} PHOTOS)") }
        if (gallery.isEmpty()) {
            item {
                SurfaceCard {
                    ActionRow(
                        title = "No captures yet",
                        subtitle = "Tap Capture Clean above to snap a lossless frame from GTA VI.",
                    )
                }
            }
        } else {
            val rows = gallery.chunked(3)
            items(rows.size, key = { idx -> "gal_row_${rows[idx].first().name}" }) { rIdx ->
                val chunk = rows[rIdx]
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    chunk.forEach { photo ->
                        GalleryThumbCard(
                            photo = photo,
                            loadPhotoBytes = loadPhotoBytes,
                            modifier = Modifier.weight(1f),
                            onClick = { activePhoto = photo },
                        )
                    }
                    repeat(3 - chunk.size) {
                        Box(modifier = Modifier.weight(1f))
                    }
                }
            }
        }
    }

    // Full-Screen Photo Viewer Dialog (intercepts Back cleanly back to gallery!)
    val viewing = activePhoto
    if (viewing != null) {
        Dialog(
            onDismissRequest = { activePhoto = null },
            properties = DialogProperties(usePlatformDefaultWidth = false),
        ) {
            BackHandler { activePhoto = null }
            var fullBmp by remember(viewing.name) { mutableStateOf<ImageBitmap?>(null) }
            var fullBytes by remember(viewing.name) { mutableStateOf<ByteArray?>(null) }

            LaunchedEffect(viewing.name) {
                val b = loadPhotoBytes(viewing.name)
                fullBytes = b
                if (b != null) {
                    fullBmp = withContext(Dispatchers.Default) {
                        BitmapFactory.decodeByteArray(b, 0, b.size)?.asImageBitmap()
                    }
                }
            }

            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Color(0xF507070C)),
            ) {
                val bmp = fullBmp
                if (bmp != null) {
                    Image(
                        bitmap = bmp,
                        contentDescription = viewing.name,
                        contentScale = ContentScale.Fit,
                        modifier = Modifier.fillMaxSize().padding(vertical = 64.dp),
                    )
                } else {
                    CircularProgressIndicator(modifier = Modifier.align(Alignment.Center), color = p.accent)
                }

                // Top bar
                Row(
                    modifier = Modifier
                        .align(Alignment.TopCenter)
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 18.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Text(
                        text = viewing.name,
                        style = MaterialTheme.typography.titleMedium,
                        color = Color.White,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f),
                    )
                    IconButton(onClick = { activePhoto = null }) {
                        Icon(Icons.Rounded.Close, contentDescription = "Close", tint = Color.White)
                    }
                }

                // Bottom actions
                Row(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .padding(horizontal = 16.dp, vertical = 22.dp),
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    PillToggle("Save to Phone", selected = true, modifier = Modifier.weight(1f)) {
                        val data = fullBytes
                        if (data != null) {
                            scope.launch {
                                val ok = savePngToMediaStore(context, viewing.name, data)
                                Toast.makeText(
                                    context,
                                    if (ok) "Saved to Pictures/VItch" else "Could not save photo",
                                    Toast.LENGTH_SHORT,
                                ).show()
                            }
                        }
                    }
                    Surface(
                        onClick = {
                            onSetAsWallpaper(viewing.name)
                            Toast.makeText(context, "Set as Lock Wallpaper", Toast.LENGTH_SHORT).show()
                        },
                        shape = RoundedCornerShape(12.dp),
                        color = p.surfaceElevated,
                        border = BorderStroke(0.85.dp, p.hairline),
                        modifier = Modifier.height(42.dp),
                    ) {
                        Box(modifier = Modifier.padding(horizontal = 14.dp), contentAlignment = Alignment.Center) {
                            Icon(Icons.Rounded.Wallpaper, contentDescription = "Set Wallpaper", tint = p.textPrimary, modifier = Modifier.size(19.dp))
                        }
                    }
                    Surface(
                        onClick = { pendingDelete = viewing },
                        shape = RoundedCornerShape(12.dp),
                        color = p.surfaceElevated,
                        border = BorderStroke(0.85.dp, p.danger.copy(alpha = 0.65f)),
                        modifier = Modifier.height(42.dp),
                    ) {
                        Box(modifier = Modifier.padding(horizontal = 14.dp), contentAlignment = Alignment.Center) {
                            Icon(Icons.Rounded.Delete, contentDescription = "Delete", tint = p.danger, modifier = Modifier.size(19.dp))
                        }
                    }
                }
            }
        }
    }

    val toDel = pendingDelete
    if (toDel != null) {
        ConfirmActionDialog(
            title = "Delete Capture?",
            message = "Permanently deletes ${toDel.name} from your PC screenshots folder.",
            confirmLabel = "Delete",
            destructive = true,
            onConfirm = {
                onDeletePhoto(toDel.name)
                if (activePhoto?.name == toDel.name) activePhoto = null
            },
            onDismiss = { pendingDelete = null },
        )
    }
}

@Composable
private fun GalleryThumbCard(
    photo: GalleryPhoto,
    loadPhotoBytes: suspend (String) -> ByteArray?,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
) {
    val p = LocalVItchPalette.current
    var bmp by remember(photo.name) { mutableStateOf<ImageBitmap?>(null) }

    LaunchedEffect(photo.name) {
        val bytes = loadPhotoBytes(photo.name)
        if (bytes != null) {
            bmp = withContext(Dispatchers.Default) {
                val opts = BitmapFactory.Options().apply { inSampleSize = 4 }
                BitmapFactory.decodeByteArray(bytes, 0, bytes.size, opts)?.asImageBitmap()
            }
        }
    }

    Box(
        modifier = modifier
            .aspectRatio(1f)
            .clip(RoundedCornerShape(12.dp))
            .background(p.surfaceElevated)
            .bounceClick(scaleDown = 0.94f, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        val img = bmp
        if (img != null) {
            Image(
                bitmap = img,
                contentDescription = photo.name,
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize(),
            )
        } else {
            Icon(Icons.Rounded.PhotoLibrary, contentDescription = null, tint = p.textTertiary, modifier = Modifier.size(20.dp))
        }
    }
}

private suspend fun savePngToMediaStore(context: Context, filename: String, bytes: ByteArray): Boolean =
    withContext(Dispatchers.IO) {
        runCatching {
            val resolver = context.contentResolver
            val cv = ContentValues().apply {
                put(MediaStore.Images.Media.DISPLAY_NAME, filename)
                put(MediaStore.Images.Media.MIME_TYPE, "image/png")
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                    put(MediaStore.Images.Media.RELATIVE_PATH, "${Environment.DIRECTORY_PICTURES}/VItch")
                    put(MediaStore.Images.Media.IS_PENDING, 1)
                }
            }
            val uri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, cv) ?: return@runCatching false
            resolver.openOutputStream(uri)?.use { it.write(bytes) } ?: return@runCatching false
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                cv.clear()
                cv.put(MediaStore.Images.Media.IS_PENDING, 0)
                resolver.update(uri, cv, null, null)
            }
            true
        }.getOrDefault(false)
    }
