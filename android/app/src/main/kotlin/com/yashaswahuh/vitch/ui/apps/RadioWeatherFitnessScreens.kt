package com.yashaswahuh.vitch.ui.apps

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.DirectionsRun
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Air
import androidx.compose.material.icons.rounded.ArrowDownward
import androidx.compose.material.icons.rounded.ArrowUpward
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.CellTower
import androidx.compose.material.icons.rounded.Cyclone
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.DirectionsCar
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.Image
import androidx.compose.material.icons.rounded.LocalFireDepartment
import androidx.compose.material.icons.rounded.Vibration
import androidx.compose.material.icons.rounded.Waves
import androidx.compose.material.icons.rounded.FastForward
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.Groups
import androidx.compose.material.icons.rounded.Radio
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material.icons.rounded.Sensors
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.SkipNext
import androidx.compose.material.icons.rounded.SkipPrevious
import androidx.compose.material.icons.rounded.SportsMma
import androidx.compose.material.icons.rounded.Stop
import androidx.compose.material.icons.rounded.Traffic
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.TextButton
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.yashaswahuh.vitch.R
import com.yashaswahuh.vitch.data.GalleryPhoto
import com.yashaswahuh.vitch.data.GameSnapshot
import com.yashaswahuh.vitch.data.NamedPreset
import com.yashaswahuh.vitch.data.NearbyEntityItem
import com.yashaswahuh.vitch.data.PropCatalogItem
import com.yashaswahuh.vitch.data.RadioStationItem
import com.yashaswahuh.vitch.data.WeatherPreset
import com.yashaswahuh.vitch.data.WornPieceItem
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.ByteArrayOutputStream
import com.yashaswahuh.vitch.ui.components.ActionRow
import com.yashaswahuh.vitch.ui.components.ConfirmActionDialog
import com.yashaswahuh.vitch.ui.components.DeckAmbientCanvas
import com.yashaswahuh.vitch.ui.components.DeckWorkspaceHeader
import com.yashaswahuh.vitch.ui.components.DividerLine
import com.yashaswahuh.vitch.ui.components.DragGuardedSlider
import com.yashaswahuh.vitch.ui.components.ExpandableSectionCard
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.SegmentedDeckTabs
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.ToggleTile
import com.yashaswahuh.vitch.ui.components.SurfaceCard
import com.yashaswahuh.vitch.ui.components.TactileSwitchRow
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import java.util.Locale

/** Unified World Workspace: Sky & Clock | Radio & Boombox | Camera & Gallery */
@Composable
fun WorldWorkspaceScreen(
    subTab: Int,
    onSelectSubTab: (Int) -> Unit,
    sseLive: Boolean,
    snapshot: GameSnapshot,
    weathers: List<WeatherPreset>,
    timecycles: List<NamedPreset> = emptyList(),
    scenarios: List<NamedPreset> = emptyList(),
    animScenes: List<NamedPreset> = emptyList(),
    props: List<PropCatalogItem> = emptyList(),
    nearbyEntities: List<NearbyEntityItem> = emptyList(),
    gallery: List<GalleryPhoto>,
    loadPhotoBytes: suspend (String) -> ByteArray?,
    loadLivePreview: suspend () -> ByteArray?,
    onSetWeather: (idx: Int, lock: Boolean) -> Unit,
    onClearWeather: () -> Unit,
    onRandomWeather: (Boolean) -> Unit = {},
    onLightning: () -> Unit,
    onSetTime: (hour: Int, minute: Int) -> Unit,
    onFreezeClock: (Boolean) -> Unit,
    onPcClock: (Boolean) -> Unit,
    onSnow: (Boolean, Float) -> Unit,
    onRain: (Boolean, Float) -> Unit,
    onWind: (Boolean, Float) -> Unit,
    onWetness: (Boolean, Float) -> Unit = { _, _ -> },
    onWaves: (Boolean, Float) -> Unit = { _, _ -> },
    onTrafficDensity: (Float) -> Unit = {},
    onPedDensity: (Float) -> Unit = {},
    onTimecycle: (Int) -> Unit = {},
    onWipePoliceLook: () -> Unit = {},
    onTimeScale: (Float) -> Unit,
    onNightVision: (Boolean) -> Unit,
    onSandbox: (sub: String, enabled: Boolean) -> Unit,
    onClearArea: (mode: Int) -> Unit = {},
    onResetWeather: () -> Unit,
    onRadioAction: (sub: String, idx: Int, fVal: Float, label: String?) -> Unit,
    loadRadioIcon: suspend (stationId: String) -> ByteArray?,
    onSaveRadioStation: suspend (id: String, name: String, sourceType: String, source: String, iconBytes: ByteArray?, iconIsJpeg: Boolean, removeIcon: Boolean) -> String?,
    onDeleteRadioStation: suspend (stationId: String) -> Unit,
    onCapture: (includeOverlay: Boolean) -> Unit,
    onSnapmaticShutter: () -> Unit,
    onToggleCleanRecording: () -> Unit,
    onOpenInGameCamera: () -> Unit,
    onDirector: (sub: String, iVal: Int, bVal: Boolean, label: String?) -> Unit = { _, _, _, _ -> },
    onDirectorFloat: (sub: String, fVal: Float) -> Unit = { _, _ -> },
    onHudBroadcast: (sub: String, text: String, isTip: Boolean) -> Unit = { _, _, _ -> },
    onScanNearby: () -> Unit = {},
    onNpcAction: (sub: String, handle: Long, label: String?) -> Unit = { _, _, _ -> },
    onDeleteNpcEntity: (handle: Long) -> Unit = {},
    onSpoonerAction: (sub: String, idx: Int, bVal: Boolean, label: String?) -> Unit = { _, _, _, _ -> },
    onSpoonerNudge: (sub: String, x: Double, y: Double, z: Double) -> Unit = { _, _, _, _ -> },
    onQuickOverlay: (sub: String, enabled: Boolean, label: String?) -> Unit = { _, _, _ -> },
    onSetAsWallpaper: (String) -> Unit,
    onRefreshGallery: () -> Unit,
    onDeletePhoto: (String) -> Unit,
    onOpenSettings: () -> Unit,
) {
    val p = LocalVItchPalette.current
    var pendingReset by remember { mutableStateOf<String?>(null) }

    DeckAmbientCanvas {
        Column(modifier = Modifier.fillMaxSize()) {
            DeckWorkspaceHeader(
                title = "World & Media",
                subtitle = when (subTab) {
                    0 -> String.format(Locale.US, "%02d:%02d · Weather & Clock", snapshot.telemetry.hour, snapshot.telemetry.minute)
                    1 -> snapshot.radio.nowPlaying.ifBlank { "${snapshot.radio.stations.size} VItch FM stations" }
                    2 -> "${gallery.size} captures · Director"
                    else -> "${nearbyEntities.size} nearby · ${snapshot.spooner.propCount} props"
                },
                sseLive = sseLive,
                trailing = {
                    if (subTab == 0 || subTab == 1) {
                        IconButton(onClick = { pendingReset = if (subTab == 0) "weather" else "radio" }) {
                            Icon(Icons.Rounded.RestartAlt, contentDescription = "Reset", tint = p.textSecondary)
                        }
                    } else if (subTab == 2) {
                        IconButton(onClick = onRefreshGallery) {
                            Icon(Icons.Rounded.Refresh, contentDescription = "Refresh Gallery", tint = p.textSecondary)
                        }
                    } else {
                        IconButton(onClick = onScanNearby) {
                            Icon(Icons.Rounded.Refresh, contentDescription = "Scan Nearby", tint = p.textSecondary)
                        }
                    }
                    Surface(
                        onClick = onOpenSettings,
                        shape = CircleShape,
                        color = p.surfaceElevated,
                        border = BorderStroke(0.75.dp, p.hairline),
                        modifier = Modifier.size(36.dp),
                    ) {
                        Box(contentAlignment = Alignment.Center) {
                            Icon(Icons.Rounded.Settings, contentDescription = "Settings", tint = p.textPrimary, modifier = Modifier.size(18.dp))
                        }
                    }
                },
            )

            SegmentedDeckTabs(
                tabs = listOf("Sky", "Radio", "Camera", "Studio"),
                selectedIndex = subTab.coerceIn(0, 3),
                onSelect = { next ->
                    if (next == 2) onRefreshGallery()
                    if (next == 3) onScanNearby()
                    onSelectSubTab(next)
                },
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
            )

            Box(modifier = Modifier.weight(1f).fillMaxWidth()) {
                when (subTab) {
                    0 -> SkyClockContent(
                        snapshot = snapshot,
                        weathers = weathers,
                        timecycles = timecycles,
                        onSetWeather = onSetWeather,
                        onClearWeather = onClearWeather,
                        onRandomWeather = onRandomWeather,
                        onLightning = onLightning,
                        onSetTime = onSetTime,
                        onFreezeClock = onFreezeClock,
                        onPcClock = onPcClock,
                        onSnow = onSnow,
                        onRain = onRain,
                        onWind = onWind,
                        onWetness = onWetness,
                        onWaves = onWaves,
                        onTrafficDensity = onTrafficDensity,
                        onPedDensity = onPedDensity,
                        onTimecycle = onTimecycle,
                        onWipePoliceLook = onWipePoliceLook,
                        onTimeScale = onTimeScale,
                        onNightVision = onNightVision,
                        onSandbox = onSandbox,
                        onClearArea = onClearArea,
                    )
                    1 -> RadioBoomboxContent(
                        snapshot = snapshot,
                        onAction = onRadioAction,
                        loadRadioIcon = loadRadioIcon,
                        onSaveStation = onSaveRadioStation,
                        onDeleteStation = onDeleteRadioStation,
                    )
                    2 -> CameraGalleryContent(
                        snapshot = snapshot,
                        gallery = gallery,
                        scenarios = scenarios,
                        animScenes = animScenes,
                        loadPhotoBytes = loadPhotoBytes,
                        loadLivePreview = loadLivePreview,
                        onCapture = onCapture,
                        onSnapmaticShutter = onSnapmaticShutter,
                        onToggleCleanRecording = onToggleCleanRecording,
                        onOpenInGameCamera = onOpenInGameCamera,
                        onDirector = onDirector,
                        onDirectorFloat = onDirectorFloat,
                        onHudBroadcast = onHudBroadcast,
                        onSetAsWallpaper = onSetAsWallpaper,
                        onDeletePhoto = onDeletePhoto,
                    )
                    else -> WorldStudioContent(
                        snapshot = snapshot,
                        nearbyEntities = nearbyEntities,
                        props = props,
                        onScanNearby = onScanNearby,
                        onNpcAction = onNpcAction,
                        onDeleteNpcEntity = onDeleteNpcEntity,
                        onSpoonerAction = onSpoonerAction,
                        onSpoonerNudge = onSpoonerNudge,
                        onQuickOverlay = onQuickOverlay,
                    )
                }
            }
        }
    }

    if (pendingReset != null) {
        val isSky = pendingReset == "weather"
        ConfirmActionDialog(
            title = if (isSky) "Reset Weather & Clock?" else "Reset Radio & Boombox?",
            message = if (isSky) {
                "Restores dynamic weather, unfreezes the clock, and clears rain/snow/wind overrides."
            } else {
                "Stops the 3D Boombox and returns radio tuning to stock game control."
            },
            confirmLabel = "Reset",
            destructive = false,
            onConfirm = {
                if (isSky) onResetWeather()
                else onRadioAction("reset", 0, 0f, "Radio & boombox reset")
            },
            onDismiss = { pendingReset = null },
        )
    }
}

@Composable
private fun SkyClockContent(
    snapshot: GameSnapshot,
    weathers: List<WeatherPreset>,
    timecycles: List<NamedPreset>,
    onSetWeather: (idx: Int, lock: Boolean) -> Unit,
    onClearWeather: () -> Unit,
    onRandomWeather: (Boolean) -> Unit,
    onLightning: () -> Unit,
    onSetTime: (hour: Int, minute: Int) -> Unit,
    onFreezeClock: (Boolean) -> Unit,
    onPcClock: (Boolean) -> Unit,
    onSnow: (Boolean, Float) -> Unit,
    onRain: (Boolean, Float) -> Unit,
    onWind: (Boolean, Float) -> Unit,
    onWetness: (Boolean, Float) -> Unit,
    onWaves: (Boolean, Float) -> Unit,
    onTrafficDensity: (Float) -> Unit,
    onPedDensity: (Float) -> Unit,
    onTimecycle: (Int) -> Unit,
    onWipePoliceLook: () -> Unit,
    onTimeScale: (Float) -> Unit,
    onNightVision: (Boolean) -> Unit,
    onSandbox: (sub: String, enabled: Boolean) -> Unit,
    onClearArea: (mode: Int) -> Unit,
) {
    val p = LocalVItchPalette.current
    var previewHour by remember { mutableIntStateOf(-1) }
    val shownHour = if (previewHour >= 0) previewHour else snapshot.telemetry.hour
    val shownMin = if (previewHour >= 0) 0 else snapshot.telemetry.minute
    val activePresetName = weathers.firstOrNull { it.idx == snapshot.toggles.selectedWeatherIdx }?.name

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(11.dp),
    ) {
        // Live Clock Hero with Live Scrub Preview
        item {
            SurfaceCard(accentEdge = true) {
                Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Column {
                            Text("IN-GAME TIME", style = MaterialTheme.typography.titleSmall, color = p.accent)
                            Text(
                                text = String.format(Locale.US, "%02d:%02d", shownHour, shownMin),
                                fontFamily = FontFamily.Monospace,
                                fontSize = 36.sp,
                                fontWeight = FontWeight.Black,
                                color = p.textPrimary,
                            )
                        }
                        StatusChip(
                            text = when {
                                snapshot.toggles.followPcClock -> "PC SYNC"
                                snapshot.toggles.freezeClock -> "FROZEN"
                                else -> "LIVE"
                            },
                            color = if (snapshot.toggles.freezeClock || snapshot.toggles.followPcClock) p.accent else p.ok,
                        )
                    }

                    DragGuardedSlider(
                        label = "Scrub Time of Day",
                        externalValue = snapshot.telemetry.hour.toFloat(),
                        valueRange = 0f..23f,
                        formatValue = { String.format(Locale.US, "%02d:00", it.toInt()) },
                        onLivePreview = { previewHour = it.toInt() },
                        onCommit = {
                            previewHour = -1
                            onSetTime(it.toInt(), 0)
                        },
                    )

                    Row(horizontalArrangement = Arrangement.spacedBy(4.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("-1h", modifier = Modifier.weight(0.78f)) { onSetTime((shownHour + 23) % 24, shownMin) }
                        PillToggle("Dawn", selected = shownHour in 5..8, modifier = Modifier.weight(0.95f)) { onSetTime(6, 30) }
                        PillToggle("Noon", selected = shownHour in 11..14, modifier = Modifier.weight(0.95f)) { onSetTime(12, 0) }
                        PillToggle("Sunset", selected = shownHour in 17..19, modifier = Modifier.weight(1.15f)) { onSetTime(18, 30) }
                        PillToggle("Night", selected = shownHour >= 21 || shownHour <= 3, modifier = Modifier.weight(0.95f)) { onSetTime(23, 0) }
                        PillToggle("+1h", modifier = Modifier.weight(0.78f)) { onSetTime((shownHour + 1) % 24, shownMin) }
                    }
                }
            }
        }

        // Clock Locks & Random Weather
        item {
            SurfaceCard {
                TactileSwitchRow("Freeze Clock", "Hold exact sun angle", snapshot.toggles.freezeClock, onFreezeClock)
                DividerLine()
                TactileSwitchRow("Match Real PC Clock", "Syncs in-game time to your Windows clock", snapshot.toggles.followPcClock, onPcClock)
                DividerLine()
                TactileSwitchRow("Random Weather Cycle", "Periodically shifts weather automatically", snapshot.toggles.randomWeather, onRandomWeather)
            }
        }

        // Weather Presets
        item {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                SectionLabel("WEATHER" + if (snapshot.toggles.weatherLocked && activePresetName != null) " · $activePresetName" else "")
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    PillToggle("Auto", selected = !snapshot.toggles.weatherLocked) { onClearWeather() }
                    Surface(
                        onClick = onLightning,
                        shape = CircleShape,
                        color = p.surfaceElevated,
                        border = BorderStroke(0.85.dp, p.hairline),
                        modifier = Modifier.size(34.dp),
                    ) {
                        Box(contentAlignment = Alignment.Center) {
                            Icon(Icons.Rounded.Bolt, contentDescription = "Lightning Strike", tint = p.warn, modifier = Modifier.size(18.dp))
                        }
                    }
                }
            }
        }

        item {
            val presets = weathers.ifEmpty {
                listOf(
                    WeatherPreset(0, "Extra Sunny"),
                    WeatherPreset(1, "Clear"),
                    WeatherPreset(2, "Clouds"),
                    WeatherPreset(4, "Rain"),
                    WeatherPreset(5, "Thunder"),
                    WeatherPreset(7, "Foggy"),
                )
            }
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                presets.chunked(2).forEach { pair ->
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        pair.forEach { w ->
                            val active = snapshot.toggles.weatherLocked && snapshot.toggles.selectedWeatherIdx == w.idx
                            PillToggle(
                                text = w.name,
                                selected = active,
                                modifier = Modifier.weight(1f),
                            ) { onSetWeather(w.idx, true) }
                        }
                        if (pair.size == 1) Box(modifier = Modifier.weight(1f))
                    }
                }
            }
        }

        // Drag-Guarded Atmosphere Sliders
        item { SectionLabel("WEATHER OVERRIDES") }
        item {
            SurfaceCard {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    DragGuardedSlider(
                        label = "Rain Intensity",
                        externalValue = if (snapshot.toggles.rainActive) snapshot.toggles.rainIntensity else 0f,
                        valueRange = 0f..1f,
                        formatValue = { "${(it * 100).toInt()}%" },
                        onCommit = { onRain(it > 0.02f, it) },
                    )
                    DragGuardedSlider(
                        label = "Snow Coverage",
                        externalValue = if (snapshot.toggles.snowActive) snapshot.toggles.snowLevel else 0f,
                        valueRange = 0f..1f,
                        formatValue = { "${(it * 100).toInt()}%" },
                        onCommit = { onSnow(it > 0.02f, it) },
                    )
                    DragGuardedSlider(
                        label = "Wind Speed",
                        externalValue = if (snapshot.toggles.windActive) snapshot.toggles.windSpeed else 0f,
                        valueRange = 0f..12f,
                        formatValue = { String.format(Locale.US, "%.1f m/s", it) },
                        onCommit = { onWind(it > 0.2f, it) },
                    )
                    DragGuardedSlider(
                        label = "Game Speed (Slow-Mo)",
                        externalValue = snapshot.toggles.timeScale,
                        valueRange = 0.1f..1.0f,
                        formatValue = { String.format(Locale.US, "%.2fx", it) },
                        onCommit = { onTimeScale(it) },
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                        listOf(0.25f to "0.25x", 0.5f to "0.5x", 0.75f to "0.75x", 1.0f to "1.0x").forEach { (spd, lbl) ->
                            val selected = kotlin.math.abs(snapshot.toggles.timeScale - spd) < 0.04f
                            PillToggle(lbl, selected = selected, modifier = Modifier.weight(1f)) { onTimeScale(spd) }
                        }
                    }
                }
                DividerLine()
                TactileSwitchRow(
                    title = "Night Vision",
                    subtitle = "Toggle thermal/night optics",
                    checked = snapshot.toggles.nightVision,
                    onCheckedChange = onNightVision,
                )
            }
        }

        // Collapsible Living World, Surface & Cinema Look Controls
        item {
            ExpandableSectionCard(
                title = "Living World & Surface",
                subtitle = "Traffic/ped density, road wetness, ocean waves",
            ) {
                DragGuardedSlider(
                    label = "Traffic Density",
                    externalValue = snapshot.toggles.trafficDensity,
                    valueRange = 0f..2f,
                    formatValue = { String.format(Locale.US, "%.2fx", it) },
                    onCommit = onTrafficDensity,
                )
                DragGuardedSlider(
                    label = "Pedestrian Density",
                    externalValue = snapshot.toggles.pedDensity,
                    valueRange = 0f..2f,
                    formatValue = { String.format(Locale.US, "%.2fx", it) },
                    onCommit = onPedDensity,
                )
                DragGuardedSlider(
                    label = "Road Wetness",
                    externalValue = if (snapshot.toggles.wetnessActive) snapshot.toggles.wetnessLevel else 0f,
                    valueRange = 0f..1f,
                    formatValue = { "${(it * 100).toInt()}%" },
                    onCommit = { onWetness(it > 0.02f, it) },
                )
                DragGuardedSlider(
                    label = "Ocean Wave Height",
                    externalValue = if (snapshot.toggles.waveActive) snapshot.toggles.waveHeightScale else 1f,
                    valueRange = 0.2f..5f,
                    formatValue = { String.format(Locale.US, "%.1fx", it) },
                    onCommit = { onWaves(kotlin.math.abs(it - 1f) > 0.08f, it) },
                )
                PillToggle("Wipe Police Known Look", modifier = Modifier.fillMaxWidth()) {
                    onWipePoliceLook()
                }
            }
        }

        item {
            val tcList = timecycles.ifEmpty {
                listOf(
                    NamedPreset(0, "Default"),
                    NamedPreset(1, "Vice Neon"),
                    NamedPreset(2, "Golden Hour"),
                    NamedPreset(3, "Noir"),
                )
            }
            val activeTcName = tcList.firstOrNull { it.idx == snapshot.toggles.timecycleIdx }?.name
            ExpandableSectionCard(
                title = "Cinema Look (Timecycle)",
                subtitle = "Real-time color grading filter",
                badge = if (snapshot.toggles.timecycleIdx > 0 && activeTcName != null) activeTcName else null,
            ) {
                tcList.chunked(2).forEach { pair ->
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        pair.forEach { tc ->
                            PillToggle(tc.name, selected = snapshot.toggles.timecycleIdx == tc.idx, modifier = Modifier.weight(1f)) {
                                onTimecycle(tc.idx)
                            }
                        }
                        if (pair.size == 1) Box(modifier = Modifier.weight(1f))
                    }
                }
            }
        }

        // Collapsible Sandbox Toys & Filtered Clear Area
        item {
            val activeToys = listOf(
                snapshot.sandbox.blackHole,
                snapshot.sandbox.vortex,
                snapshot.sandbox.repulsor,
                snapshot.sandbox.superPunch,
                snapshot.sandbox.freezeTraffic,
                snapshot.sandbox.streetRiot,
                snapshot.sandbox.pedsFlee,
                snapshot.sandbox.groundSlam,
                snapshot.sandbox.gravityInvert,
                snapshot.sandbox.carRain,
                snapshot.sandbox.fireTrail,
                snapshot.sandbox.earthquake,
            ).count { it }
            ExpandableSectionCard(
                title = "Sandbox Chaos Toys",
                subtitle = "Black hole, vortex, super punch, car rain & more",
                badge = if (activeToys > 0) "$activeToys ON" else null,
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Black Hole", Icons.Rounded.Cyclone, snapshot.sandbox.blackHole, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                        onSandbox("black_hole", !snapshot.sandbox.blackHole)
                    }
                    ToggleTile("Vortex", Icons.Rounded.Air, snapshot.sandbox.vortex, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                        onSandbox("vortex", !snapshot.sandbox.vortex)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Repulsor", Icons.Rounded.Sensors, snapshot.sandbox.repulsor, accentColor = p.accentWarm, modifier = Modifier.weight(1f)) {
                        onSandbox("repulsor", !snapshot.sandbox.repulsor)
                    }
                    ToggleTile("Super Punch", Icons.Rounded.SportsMma, snapshot.sandbox.superPunch, accentColor = p.accentWarm, modifier = Modifier.weight(1f)) {
                        onSandbox("super_punch", !snapshot.sandbox.superPunch)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Freeze Traffic", Icons.Rounded.Traffic, snapshot.sandbox.freezeTraffic, accentColor = p.warn, modifier = Modifier.weight(1f)) {
                        onSandbox("freeze_traffic", !snapshot.sandbox.freezeTraffic)
                    }
                    ToggleTile("Street Riot", Icons.Rounded.Groups, snapshot.sandbox.streetRiot, accentColor = p.danger, modifier = Modifier.weight(1f)) {
                        onSandbox("street_riot", !snapshot.sandbox.streetRiot)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Peds Flee", Icons.AutoMirrored.Rounded.DirectionsRun, snapshot.sandbox.pedsFlee, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                        onSandbox("peds_flee", !snapshot.sandbox.pedsFlee)
                    }
                    ToggleTile("Shockwave", Icons.Rounded.Waves, active = false, subtitle = "Radial blast", accentColor = p.accentWarm, modifier = Modifier.weight(1f)) {
                        onSandbox("shockwave", true)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Ground Slam", Icons.Rounded.ArrowDownward, snapshot.sandbox.groundSlam, accentColor = p.danger, modifier = Modifier.weight(1f)) {
                        onSandbox("ground_slam", !snapshot.sandbox.groundSlam)
                    }
                    ToggleTile("Gravity Invert", Icons.Rounded.ArrowUpward, snapshot.sandbox.gravityInvert, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                        onSandbox("gravity_invert", !snapshot.sandbox.gravityInvert)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Car Rain", Icons.Rounded.DirectionsCar, snapshot.sandbox.carRain, accentColor = p.warn, modifier = Modifier.weight(1f)) {
                        onSandbox("car_rain", !snapshot.sandbox.carRain)
                    }
                    ToggleTile("Fire Trail", Icons.Rounded.LocalFireDepartment, snapshot.sandbox.fireTrail, accentColor = p.danger, modifier = Modifier.weight(1f)) {
                        onSandbox("fire_trail", !snapshot.sandbox.fireTrail)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Earthquake", Icons.Rounded.Vibration, snapshot.sandbox.earthquake, accentColor = p.accentWarm, modifier = Modifier.weight(1f)) {
                        onSandbox("earthquake", !snapshot.sandbox.earthquake)
                    }
                    ToggleTile("Reset Toys", Icons.Rounded.RestartAlt, active = false, subtitle = "Clear all active", accentColor = p.textSecondary, modifier = Modifier.weight(1f)) {
                        onSandbox("reset", false)
                    }
                }
            }
        }

        item {
            ExpandableSectionCard(
                title = "Filtered Clear Area",
                subtitle = "Clear nearby cars, peds, cops, or all entities",
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    PillToggle("Cars", modifier = Modifier.weight(1f)) { onClearArea(0) }
                    PillToggle("Peds", modifier = Modifier.weight(1f)) { onClearArea(1) }
                    PillToggle("Cops", modifier = Modifier.weight(1f)) { onClearArea(2) }
                    PillToggle("All", accentColor = p.danger, modifier = Modifier.weight(1f)) { onClearArea(3) }
                }
            }
        }
    }
}

@Composable
private fun RadioStationAvatar(
    station: RadioStationItem?,
    loadRadioIcon: suspend (String) -> ByteArray?,
    size: Dp = 42.dp,
    isBoombox: Boolean = false,
) {
    val p = LocalVItchPalette.current
    val isVitchFm = station?.builtin == true || station?.id == "vitch_fm"
    var customBmp by remember(station?.id, station?.iconRev, station?.hasCustomIcon) { mutableStateOf<ImageBitmap?>(null) }

    LaunchedEffect(station?.id, station?.iconRev, station?.hasCustomIcon) {
        if (station != null && !isVitchFm && station.hasCustomIcon) {
            val bytes = loadRadioIcon(station.id)
            customBmp = if (bytes != null) {
                withContext(Dispatchers.Default) {
                    runCatching { BitmapFactory.decodeByteArray(bytes, 0, bytes.size)?.asImageBitmap() }.getOrNull()
                }
            } else null
        } else {
            customBmp = null
        }
    }

    Surface(
        shape = RoundedCornerShape(12.dp),
        color = p.surfaceElevated,
        border = BorderStroke(0.75.dp, p.hairline),
        modifier = Modifier.size(size),
    ) {
        Box(contentAlignment = Alignment.Center) {
            when {
                isBoombox -> Icon(Icons.Rounded.GraphicEq, contentDescription = null, tint = p.accent, modifier = Modifier.size(size * 0.52f))
                isVitchFm -> Image(
                    painter = painterResource(id = R.drawable.vitch_logo),
                    contentDescription = "VItch FM",
                    contentScale = ContentScale.Fit,
                    modifier = Modifier.size(size * 0.80f),
                )
                customBmp != null -> Image(
                    bitmap = customBmp!!,
                    contentDescription = station?.name,
                    contentScale = ContentScale.Crop,
                    modifier = Modifier.fillMaxSize().clip(RoundedCornerShape(12.dp)),
                )
                station?.sourceType == "stream" -> Icon(
                    Icons.Rounded.CellTower,
                    contentDescription = null,
                    tint = p.accentWarm,
                    modifier = Modifier.size(size * 0.52f),
                )
                station != null -> Icon(
                    Icons.Rounded.Folder,
                    contentDescription = null,
                    tint = p.accent,
                    modifier = Modifier.size(size * 0.52f),
                )
                else -> Icon(
                    Icons.Rounded.Radio,
                    contentDescription = null,
                    tint = p.accent,
                    modifier = Modifier.size(size * 0.52f),
                )
            }
        }
    }
}

@Composable
private fun RadioBoomboxContent(
    snapshot: GameSnapshot,
    onAction: (sub: String, idx: Int, fVal: Float, label: String?) -> Unit,
    loadRadioIcon: suspend (String) -> ByteArray?,
    onSaveStation: suspend (id: String, name: String, sourceType: String, source: String, iconBytes: ByteArray?, iconIsJpeg: Boolean, removeIcon: Boolean) -> String?,
    onDeleteStation: suspend (String) -> Unit,
) {
    val p = LocalVItchPalette.current
    val scope = rememberCoroutineScope()
    var editingStation by remember { mutableStateOf<RadioStationItem?>(null) }
    var showCreateDialog by remember { mutableStateOf(false) }

    val activeStation = snapshot.radio.stations.firstOrNull { it.idx == snapshot.radio.activeIdx }
        ?: snapshot.radio.stations.firstOrNull { it.name.equals(snapshot.radio.nowPlaying, ignoreCase = true) }
    val hasAnyStream = snapshot.radio.streamPlaying || snapshot.radio.stations.any { it.sourceType == "stream" }
    val nowPlaying = snapshot.radio.nowPlaying.ifBlank {
        if (snapshot.radio.boomboxActive) snapshot.radio.boomboxTrack.ifBlank { "3D Boombox" } else "Radio Idle"
    }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(11.dp),
    ) {
        // Now Playing Deck
        item {
            SurfaceCard(accentEdge = true) {
                Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        RadioStationAvatar(
                            station = activeStation,
                            loadRadioIcon = loadRadioIcon,
                            size = 46.dp,
                            isBoombox = snapshot.radio.boomboxActive,
                        )
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = when {
                                    snapshot.radio.boomboxActive -> "3D BOOMBOX STREAMING"
                                    snapshot.radio.streamPlaying -> "IRL STREAM LIVE"
                                    else -> "IN-GAME TUNER"
                                },
                                style = MaterialTheme.typography.titleSmall,
                                color = if (snapshot.radio.streamPlaying) p.ok else p.accent,
                            )
                            Text(
                                text = nowPlaying,
                                style = MaterialTheme.typography.headlineSmall,
                                color = p.textPrimary,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                            if (!snapshot.radio.boomboxActive && (snapshot.radio.nowTrackTitle.isNotBlank() || snapshot.radio.nowTrackArtist.isNotBlank())) {
                                val trackLine = buildString {
                                    if (snapshot.radio.nowTrackTitle.isNotBlank()) append(snapshot.radio.nowTrackTitle)
                                    if (snapshot.radio.nowTrackArtist.isNotBlank()) {
                                        if (isNotEmpty()) append(" — ")
                                        append(snapshot.radio.nowTrackArtist)
                                    }
                                }
                                Text(
                                    text = trackLine,
                                    style = MaterialTheme.typography.bodySmall,
                                    color = p.textSecondary,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                )
                            }
                        }
                        if (snapshot.radio.streamPlaying) {
                            Surface(
                                onClick = { onAction("stream_stop", 0, 0f, "Stream stopped") },
                                shape = CircleShape,
                                color = p.surfaceElevated,
                                border = BorderStroke(0.85.dp, p.danger.copy(alpha = 0.65f)),
                                modifier = Modifier.size(36.dp),
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(Icons.Rounded.Stop, contentDescription = "Stop Stream", tint = p.danger, modifier = Modifier.size(18.dp))
                                }
                            }
                        }
                    }

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceEvenly,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        IconButton(onClick = { onAction("prev_station", 0, 0f, "Previous station") }) {
                            Icon(Icons.Rounded.SkipPrevious, contentDescription = "Prev", tint = p.textPrimary, modifier = Modifier.size(28.dp))
                        }
                        IconButton(onClick = { onAction("skip_track", 0, 0f, "Skipped +30s") }) {
                            Icon(Icons.Rounded.FastForward, contentDescription = "Skip", tint = p.textPrimary, modifier = Modifier.size(26.dp))
                        }
                        IconButton(onClick = { onAction("next_station", 0, 0f, "Next station") }) {
                            Icon(Icons.Rounded.SkipNext, contentDescription = "Next", tint = p.textPrimary, modifier = Modifier.size(28.dp))
                        }
                        PillToggle("Auto") { onAction("radio_auto", 0, 0f, "Returned to game radio") }
                    }

                    if (hasAnyStream) {
                        DragGuardedSlider(
                            label = "IRL Stream Volume",
                            externalValue = snapshot.radio.streamVolume,
                            valueRange = 0f..1f,
                            formatValue = { "${(it * 100).toInt()}%" },
                            onCommit = { onAction("stream_volume", 0, it, null) },
                        )
                    }
                }
            }
        }

        // In-Game GTA VI Radio Stations & Podcasts selector
        if (snapshot.radio.gameStations.isNotEmpty()) {
            item {
                var stationFilter by remember { mutableStateOf("") }
                ExpandableSectionCard(
                    title = "In-Game Radio & Podcasts",
                    subtitle = "Tune any GTA VI station or podcast directly",
                    badge = "${snapshot.radio.gameStations.size}",
                ) {
                    if (snapshot.radio.gameStations.size > 10) {
                        OutlinedTextField(
                            value = stationFilter,
                            onValueChange = { stationFilter = it },
                            placeholder = { Text("Search stations & podcasts...") },
                            singleLine = true,
                            shape = RoundedCornerShape(12.dp),
                            modifier = Modifier.fillMaxWidth(),
                        )
                    }
                    val shown = remember(snapshot.radio.gameStations, stationFilter) {
                        val q = stationFilter.trim().lowercase()
                        if (q.isEmpty()) snapshot.radio.gameStations
                        else snapshot.radio.gameStations.filter { it.name.lowercase().contains(q) }
                    }
                    shown.forEach { st ->
                        val isCurrent = (st.idx == snapshot.radio.nowPlayingIdx) ||
                            (st.hash.isNotBlank() && st.hash.equals(snapshot.radio.nowPlayingHash, ignoreCase = true))
                        SurfaceCard(
                            cornerRadius = 12.dp,
                            color = p.surfaceElevated,
                            borderColor = if (isCurrent) p.accent else p.hairline,
                        ) {
                            ActionRow(
                                title = st.name,
                                trailing = if (isCurrent) "PLAYING" else "TUNE",
                                trailingColor = if (isCurrent) p.ok else p.accent,
                                onClick = { onAction("tune_game", st.idx, 0f, "Tuned ${st.name}") },
                            )
                        }
                    }
                }
            }
        }

        // Custom Radio Stations (VItch FM + user-created IRL streams & local music folders)
        item {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                SectionLabel("RADIO STATIONS (${snapshot.radio.stations.size})")
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    PillToggle("+ New", selected = true) { showCreateDialog = true }
                    PillToggle("Rescan") { onAction("scan", 0, 0f, "Scanning VItch\\radio") }
                }
            }
        }
        if (snapshot.radio.stations.isEmpty()) {
            item {
                SurfaceCard {
                    ActionRow(
                        title = "No custom stations yet",
                        subtitle = "Tap + New to add an IRL stream URL or local music folder.",
                    )
                }
            }
        } else {
            items(snapshot.radio.stations, key = { "st_${it.id}_${it.idx}_${it.iconRev}" }) { st ->
                val active = snapshot.radio.activeIdx == st.idx
                val subText = if (st.sourceType == "stream") {
                    val liveTag = if (active && snapshot.radio.streamPlaying) "LIVE · " else ""
                    "${liveTag}IRL Stream · ${st.source}"
                } else {
                    val tracks = if (st.trackCount > 0) "${st.trackCount} track${if (st.trackCount == 1) "" else "s"}" else "Drop MP3/WAV/FLAC in folder"
                    "$tracks · ${st.resolvedPath.ifBlank { "mods\\VItch\\radio\\" }}"
                }
                SurfaceCard(
                    cornerRadius = 14.dp,
                    borderColor = if (active) p.accent else p.hairline,
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable { onAction("tune", st.idx, 0f, "Tuned ${st.name}") }
                            .padding(horizontal = 12.dp, vertical = 10.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(11.dp),
                    ) {
                        RadioStationAvatar(station = st, loadRadioIcon = loadRadioIcon, size = 40.dp)
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = st.name,
                                style = MaterialTheme.typography.titleMedium,
                                color = p.textPrimary,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                            Text(
                                text = subText,
                                style = MaterialTheme.typography.bodySmall,
                                color = if (active && snapshot.radio.streamPlaying) p.ok else p.textSecondary,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                        IconButton(
                            onClick = { editingStation = st },
                            modifier = Modifier.size(32.dp),
                        ) {
                            Icon(Icons.Rounded.Edit, contentDescription = "Edit Station", tint = p.textSecondary, modifier = Modifier.size(17.dp))
                        }
                        Text(
                            text = if (active) "TUNED" else "TUNE",
                            style = MaterialTheme.typography.labelMedium,
                            fontWeight = FontWeight.Bold,
                            color = if (active) p.ok else p.accent,
                        )
                    }
                }
            }
        }

        // 3D Boombox Controls
        item { SectionLabel("BOOMBOX") }
        item {
            SurfaceCard {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Attach to Car", selected = snapshot.radio.boomboxActive && snapshot.radio.boomboxAttach, modifier = Modifier.weight(1f)) {
                            onAction("boombox_car", 0, 0f, "Boombox attached to car")
                        }
                        PillToggle("Drop in World", selected = snapshot.radio.boomboxActive && !snapshot.radio.boomboxAttach, modifier = Modifier.weight(1f)) {
                            onAction("boombox_world", 0, 0f, "Boombox dropped in world")
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Next Track", modifier = Modifier.weight(1f)) {
                            onAction("boombox_next", 0, 0f, "Next boombox track")
                        }
                        Surface(
                            onClick = { onAction("boombox_stop", 0, 0f, "Boombox stopped") },
                            shape = CircleShape,
                            color = p.surfaceElevated,
                            border = BorderStroke(0.85.dp, p.danger.copy(alpha = 0.65f)),
                            modifier = Modifier.size(40.dp),
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(Icons.Rounded.Stop, contentDescription = "Stop Boombox", tint = p.danger, modifier = Modifier.size(20.dp))
                            }
                        }
                    }

                    DragGuardedSlider(
                        label = "Boombox Volume",
                        externalValue = snapshot.radio.boomboxVolume,
                        valueRange = 0f..1f,
                        formatValue = { "${(it * 100).toInt()}%" },
                        onCommit = { onAction("boombox_volume", 0, it, null) },
                    )
                    DragGuardedSlider(
                        label = "3D Audio Range",
                        externalValue = snapshot.radio.boomboxRange,
                        valueRange = 15f..80f,
                        formatValue = { "${it.toInt()} m" },
                        onCommit = { onAction("boombox_range", 0, it, null) },
                    )
                }
            }
        }
    }

    if (showCreateDialog || editingStation != null) {
        RadioStationEditorDialog(
            existing = editingStation,
            radioRootDir = snapshot.radio.radioRootDir.ifBlank { "mods\\VItch\\radio" },
            loadRadioIcon = loadRadioIcon,
            onDismiss = {
                showCreateDialog = false
                editingStation = null
            },
            onSave = { id, name, sourceType, source, iconBytes, isJpeg, removeIcon ->
                scope.launch {
                    onSaveStation(id, name, sourceType, source, iconBytes, isJpeg, removeIcon)
                }
                showCreateDialog = false
                editingStation = null
            },
            onDelete = { id ->
                scope.launch { onDeleteStation(id) }
                showCreateDialog = false
                editingStation = null
            },
        )
    }
}

@Composable
private fun RadioStationEditorDialog(
    existing: RadioStationItem?,
    radioRootDir: String,
    loadRadioIcon: suspend (String) -> ByteArray?,
    onDismiss: () -> Unit,
    onSave: (id: String, name: String, sourceType: String, source: String, iconBytes: ByteArray?, isJpeg: Boolean, removeIcon: Boolean) -> Unit,
    onDelete: (id: String) -> Unit,
) {
    val p = LocalVItchPalette.current
    val context = LocalContext.current
    val isBuiltin = existing?.builtin == true || existing?.id == "vitch_fm"

    var name by remember(existing) { mutableStateOf(existing?.name ?: "") }
    var sourceType by remember(existing) { mutableStateOf(if (existing?.sourceType == "stream") "stream" else "folder") }
    var source by remember(existing) { mutableStateOf(existing?.source ?: "") }
    var pickedIconBytes by remember(existing) { mutableStateOf<ByteArray?>(null) }
    var pickedIconBmp by remember(existing) { mutableStateOf<ImageBitmap?>(null) }
    var removeIcon by remember(existing) { mutableStateOf(false) }

    LaunchedEffect(existing?.id, existing?.iconRev) {
        if (existing != null && !isBuiltin && existing.hasCustomIcon) {
            val bytes = loadRadioIcon(existing.id)
            if (bytes != null) {
                pickedIconBmp = withContext(Dispatchers.Default) {
                    runCatching { BitmapFactory.decodeByteArray(bytes, 0, bytes.size)?.asImageBitmap() }.getOrNull()
                }
            }
        }
    }

    val iconPicker = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri ->
        if (uri != null) {
            runCatching {
                context.contentResolver.openInputStream(uri)?.use { stream ->
                    val raw = BitmapFactory.decodeStream(stream) ?: return@use
                    val maxDim = 256
                    val scale = minOf(maxDim.toFloat() / raw.width, maxDim.toFloat() / raw.height, 1f)
                    val scaled = if (scale < 1f) {
                        Bitmap.createScaledBitmap(raw, (raw.width * scale).toInt().coerceAtLeast(1), (raw.height * scale).toInt().coerceAtLeast(1), true)
                    } else raw
                    val baos = ByteArrayOutputStream()
                    scaled.compress(Bitmap.CompressFormat.PNG, 92, baos)
                    pickedIconBytes = baos.toByteArray()
                    pickedIconBmp = scaled.asImageBitmap()
                    removeIcon = false
                }
            }
        }
    }

    val streamValid = sourceType != "stream" || source.trim().startsWith("http://", ignoreCase = true) || source.trim().startsWith("https://", ignoreCase = true)
    val canSave = name.trim().isNotEmpty() && streamValid

    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = p.surface,
        title = {
            Text(
                text = when {
                    isBuiltin -> "Configure VItch FM"
                    existing != null -> "Edit Custom Radio"
                    else -> "New Custom Radio"
                },
                color = p.textPrimary,
            )
        },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                if (!isBuiltin) {
                    OutlinedTextField(
                        value = name,
                        onValueChange = { if (it.length <= 64) name = it },
                        label = { Text("Station Name") },
                        placeholder = { Text("e.g. Nightwave Plaza or My Cruise Mix") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth(),
                    )
                }

                // Source type selector: IRL Stream vs Local Music Folder
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Local Folder", selected = sourceType == "folder", modifier = Modifier.weight(1f)) {
                        sourceType = "folder"
                    }
                    PillToggle("IRL Stream URL", selected = sourceType == "stream", modifier = Modifier.weight(1f)) {
                        sourceType = "stream"
                    }
                }

                if (sourceType == "stream") {
                    OutlinedTextField(
                        value = source,
                        onValueChange = { source = it },
                        label = { Text("Stream URL (http:// or https://)") },
                        placeholder = { Text("https://radio.plaza.one/mp3") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth(),
                    )
                    Text(
                        text = "Supports direct MP3/AAC/OGG/Icecast/Shoutcast, HLS (.m3u8), and .m3u / .pls links.",
                        style = MaterialTheme.typography.bodySmall,
                        color = p.textSecondary,
                    )
                } else {
                    OutlinedTextField(
                        value = source,
                        onValueChange = { source = it },
                        label = { Text("Folder Name or PC Path (optional)") },
                        placeholder = { Text(if (isBuiltin) "Default: VItch\\radio\\" else "Leave blank to auto-create subfolder") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth(),
                    )
                    Text(
                        text = "Drop MP3/WAV/FLAC/OGG/M4A/AAC files in $radioRootDir\\${source.trim().ifBlank { if (isBuiltin) "" else "<station>" }}",
                        style = MaterialTheme.typography.bodySmall,
                        color = p.textSecondary,
                    )
                }

                // Custom Icon Picker (VItch FM always keeps the official VItch logo)
                if (isBuiltin) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        Image(
                            painter = painterResource(id = R.drawable.vitch_logo),
                            contentDescription = "VItch FM Logo",
                            contentScale = ContentScale.Fit,
                            modifier = Modifier.size(36.dp),
                        )
                        Text("VItch FM uses the official VItch logo.", style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                    }
                } else {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        Surface(
                            shape = RoundedCornerShape(12.dp),
                            color = p.surfaceElevated,
                            border = BorderStroke(0.75.dp, p.hairline),
                            modifier = Modifier.size(44.dp),
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                if (pickedIconBmp != null && !removeIcon) {
                                    Image(
                                        bitmap = pickedIconBmp!!,
                                        contentDescription = "Station Icon",
                                        contentScale = ContentScale.Crop,
                                        modifier = Modifier.fillMaxSize().clip(RoundedCornerShape(12.dp)),
                                    )
                                } else {
                                    Icon(Icons.Rounded.Image, contentDescription = null, tint = p.textTertiary, modifier = Modifier.size(20.dp))
                                }
                            }
                        }
                        PillToggle("Pick Icon", modifier = Modifier.weight(1f)) {
                            iconPicker.launch("image/*")
                        }
                        if (pickedIconBmp != null && !removeIcon) {
                            IconButton(
                                onClick = {
                                    pickedIconBytes = null
                                    pickedIconBmp = null
                                    removeIcon = true
                                },
                            ) {
                                Icon(Icons.Rounded.Delete, contentDescription = "Remove Icon", tint = p.danger, modifier = Modifier.size(18.dp))
                            }
                        }
                    }
                }
            }
        },
        confirmButton = {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                if (existing != null && !isBuiltin) {
                    TextButton(onClick = { onDelete(existing.id) }) {
                        Text("Delete", color = p.danger)
                    }
                }
                TextButton(
                    enabled = canSave,
                    onClick = {
                        onSave(
                            existing?.id ?: "",
                            if (isBuiltin) "VItch FM" else name.trim(),
                            sourceType,
                            source.trim(),
                            pickedIconBytes,
                            false,
                            removeIcon,
                        )
                    },
                ) {
                    Text("Save", color = if (canSave) p.accent else p.textTertiary, fontWeight = FontWeight.Bold)
                }
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text("Cancel", color = p.textSecondary) }
        },
    )
}

/** World Studio sub-tab: Live Nearby Entity / NPC Controller + Spooner Prop & Scene Remote. */
@Composable
private fun WorldStudioContent(
    snapshot: GameSnapshot,
    nearbyEntities: List<NearbyEntityItem>,
    props: List<PropCatalogItem>,
    onScanNearby: () -> Unit,
    onNpcAction: (sub: String, handle: Long, label: String?) -> Unit,
    onDeleteNpcEntity: (handle: Long) -> Unit,
    onSpoonerAction: (sub: String, idx: Int, bVal: Boolean, label: String?) -> Unit,
    onSpoonerNudge: (sub: String, x: Double, y: Double, z: Double) -> Unit,
    onQuickOverlay: (sub: String, enabled: Boolean, label: String?) -> Unit,
) {
    val p = LocalVItchPalette.current
    var selectedHandle by remember { mutableStateOf(0L) }
    var propSearch by remember { mutableStateOf("") }
    var showClearPropsConfirm by remember { mutableStateOf(false) }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(11.dp),
    ) {
        item { SectionLabel("NEARBY WORLD RADAR & NPC CONTROLLER") }
        item {
            SurfaceCard(accentEdge = true) {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text(
                            text = if (selectedHandle > 0L) "Target #$selectedHandle selected" else "Crosshair / Nearest Target",
                            style = MaterialTheme.typography.titleMedium,
                            color = p.textPrimary,
                        )
                        PillToggle("Scan Nearby", selected = true) { onScanNearby() }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Freeze", modifier = Modifier.weight(1f)) { onNpcAction("freeze", selectedHandle, "Toggled freeze") }
                        PillToggle("Recruit", modifier = Modifier.weight(1f)) { onNpcAction("recruit", selectedHandle, "Recruited to squad") }
                        PillToggle("Become", modifier = Modifier.weight(1f)) { onNpcAction("become", selectedHandle, "Becoming target model") }
                        PillToggle("Delete", accentColor = p.danger, modifier = Modifier.weight(0.9f)) {
                            onDeleteNpcEntity(selectedHandle)
                            selectedHandle = 0L
                        }
                    }
                    if (nearbyEntities.isNotEmpty()) {
                        DividerLine()
                        if (nearbyEntities.size > 10) {
                            Text(
                                text = "Showing 10 closest of ${nearbyEntities.size} entities",
                                style = MaterialTheme.typography.bodySmall,
                                color = p.textTertiary,
                            )
                        }
                        nearbyEntities.take(10).forEach { ent ->
                            val picked = selectedHandle == ent.handle
                            SurfaceCard(
                                cornerRadius = 12.dp,
                                color = p.surfaceElevated,
                                borderColor = if (picked) p.accent else p.hairline,
                            ) {
                                ActionRow(
                                    title = "${if (ent.kind == "veh") "Vehicle" else "Ped"} #${ent.handle}${if (ent.dead) " (Dead)" else ""}",
                                    subtitle = String.format(Locale.US, "%.1f m away", ent.dist),
                                    trailing = if (picked) "LOCKED" else "SELECT",
                                    trailingColor = if (picked) p.ok else p.accent,
                                    onClick = { selectedHandle = if (picked) 0L else ent.handle },
                                )
                            }
                        }
                    }
                }
            }
        }

        item {
            val espActive = snapshot.safety.espVehicles || snapshot.safety.espPeds || snapshot.safety.aimInspector
            ExpandableSectionCard(
                title = "More NPC Actions & ESP",
                subtitle = "Flee, attack, ignite, launch, clone fit, repair & ESP",
                badge = if (espActive) "ESP ON" else null,
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Flee", modifier = Modifier.weight(1f)) { onNpcAction("flee", selectedHandle, "Made flee") }
                    PillToggle("Attack", modifier = Modifier.weight(1f)) { onNpcAction("attack", selectedHandle, "Attacking nearby") }
                    PillToggle("Ignite", accentColor = p.accentWarm, modifier = Modifier.weight(1f)) { onNpcAction("ignite", selectedHandle, "Ignited target") }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Launch", accentColor = p.warn, modifier = Modifier.weight(1f)) { onNpcAction("launch", selectedHandle, "Launched target") }
                    PillToggle("Clone Fit", modifier = Modifier.weight(1f)) { onNpcAction("clone_outfit", selectedHandle, "Cloned outfit") }
                    PillToggle("Repair Car", modifier = Modifier.weight(1f)) { onNpcAction("repair_veh", selectedHandle, "Repaired target vehicle") }
                }
                DividerLine()
                Text("PC ESP & AIM INSPECTOR", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Veh ESP", selected = snapshot.safety.espVehicles, modifier = Modifier.weight(1f)) {
                        onQuickOverlay("esp_vehicles", !snapshot.safety.espVehicles, null)
                    }
                    PillToggle("Ped ESP", selected = snapshot.safety.espPeds, modifier = Modifier.weight(1f)) {
                        onQuickOverlay("esp_peds", !snapshot.safety.espPeds, null)
                    }
                    PillToggle("Aim Laser", selected = snapshot.safety.aimInspector, modifier = Modifier.weight(1f)) {
                        onQuickOverlay("aim_inspector", !snapshot.safety.aimInspector, null)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("TP to Aim", modifier = Modifier.weight(1f)) { onQuickOverlay("inspector_tp", false, "Warped to aim point") }
                    PillToggle("Enter Aim Car", modifier = Modifier.weight(1f)) { onQuickOverlay("inspector_enter_veh", false, "Entering aimed vehicle") }
                }
            }
        }

        item { SectionLabel("SPOONER PROP & SCENE REMOTE (${snapshot.spooner.propCount} PROPS)") }
        item {
            SurfaceCard {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Spooner Cam", selected = snapshot.spooner.camActive, modifier = Modifier.weight(1.1f)) {
                            onSpoonerAction("toggle_cam", 0, !snapshot.spooner.camActive, "Spooner Cam toggled")
                        }
                        PillToggle("Save Scene", modifier = Modifier.weight(0.95f)) {
                            onSpoonerAction("save_scene", 0, false, "Saved .vscene")
                        }
                        PillToggle("Refresh", modifier = Modifier.weight(0.75f)) {
                            onSpoonerAction("refresh_scenes", 0, false, "Refreshed scenes")
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Undo", modifier = Modifier.weight(1f)) { onSpoonerAction("undo", 0, false, "Undid last prop") }
                        PillToggle("Delete Selected", accentColor = p.warn, modifier = Modifier.weight(1.2f)) {
                            onSpoonerAction("delete_selected", 0, false, "Deleted selected prop")
                        }
                        PillToggle("Clear All", accentColor = p.danger, modifier = Modifier.weight(0.9f)) { showClearPropsConfirm = true }
                    }
                    if (snapshot.spooner.scenes.isNotEmpty()) {
                        DividerLine()
                        Text("SAVED SCENES", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                        snapshot.spooner.scenes.forEachIndexed { idx, sceneName ->
                            SurfaceCard(cornerRadius = 12.dp, color = p.surfaceElevated) {
                                ActionRow(
                                    title = sceneName,
                                    trailing = "LOAD",
                                    trailingColor = p.accent,
                                    onClick = { onSpoonerAction("load_scene", idx, false, "Loaded $sceneName") },
                                )
                            }
                        }
                    }
                }
            }
        }

        item {
            ExpandableSectionCard(
                title = "Transform & Precision Nudge",
                subtitle = "Snap, level, freeze, clone, attach & X/Y/Z/Yaw D-Pad",
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Snap Floor", modifier = Modifier.weight(1f)) { onSpoonerAction("snap_ground", 0, false, "Snapped to ground") }
                    PillToggle("Level", modifier = Modifier.weight(0.8f)) { onSpoonerAction("level_upright", 0, false, "Leveled upright") }
                    PillToggle("Freeze", modifier = Modifier.weight(0.9f)) { onSpoonerAction("toggle_freeze", 0, false, "Toggled prop freeze") }
                    PillToggle("Clone", modifier = Modifier.weight(0.85f)) { onSpoonerAction("clone", 0, false, "Cloned prop") }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Attach", modifier = Modifier.weight(1f)) { onSpoonerAction("attach", 0, false, "Attached prop") }
                    PillToggle("Detach", modifier = Modifier.weight(1f)) { onSpoonerAction("detach", 0, false, "Detached prop") }
                }
                DividerLine()
                Text("PRECISION NUDGE (±0.25m / ±15°)", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("X -", modifier = Modifier.weight(1f)) { onSpoonerNudge("nudge_pos", -0.25, 0.0, 0.0) }
                    PillToggle("X +", modifier = Modifier.weight(1f)) { onSpoonerNudge("nudge_pos", 0.25, 0.0, 0.0) }
                    PillToggle("Y -", modifier = Modifier.weight(1f)) { onSpoonerNudge("nudge_pos", 0.0, -0.25, 0.0) }
                    PillToggle("Y +", modifier = Modifier.weight(1f)) { onSpoonerNudge("nudge_pos", 0.0, 0.25, 0.0) }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Z -", modifier = Modifier.weight(1f)) { onSpoonerNudge("nudge_pos", 0.0, 0.0, -0.25) }
                    PillToggle("Z +", modifier = Modifier.weight(1f)) { onSpoonerNudge("nudge_pos", 0.0, 0.0, 0.25) }
                    PillToggle("Yaw -", modifier = Modifier.weight(1f)) { onSpoonerNudge("nudge_rot", 0.0, 0.0, -15.0) }
                    PillToggle("Yaw +", modifier = Modifier.weight(1f)) { onSpoonerNudge("nudge_rot", 0.0, 0.0, 15.0) }
                }
            }
        }

        if (props.isNotEmpty()) {
            item {
                ExpandableSectionCard(
                    title = "Spawn Curated Props",
                    subtitle = "${props.size} ramps, barriers, furniture & stunt props",
                ) {
                    OutlinedTextField(
                        value = propSearch,
                        onValueChange = { propSearch = it },
                        placeholder = { Text("Search props...") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth(),
                        shape = RoundedCornerShape(12.dp),
                    )
                    val filteredProps = remember(props, propSearch) {
                        val q = propSearch.trim().lowercase()
                        (if (q.isEmpty()) props else props.filter { it.name.lowercase().contains(q) || it.category.lowercase().contains(q) }).take(24)
                    }
                    filteredProps.forEach { pr ->
                        SurfaceCard(cornerRadius = 12.dp, color = p.surfaceElevated) {
                            ActionRow(
                                title = pr.name,
                                subtitle = pr.category,
                                trailing = "SPAWN",
                                trailingColor = p.accent,
                                onClick = { onSpoonerAction("spawn_prop", pr.idx, false, "Spawned ${pr.name}") },
                            )
                        }
                    }
                }
            }
        }
    }

    if (showClearPropsConfirm) {
        ConfirmActionDialog(
            title = "Clear All Spawned Props?",
            message = "Deletes all ${snapshot.spooner.propCount} props spawned by Spooner from the world.",
            confirmLabel = "Clear All",
            destructive = true,
            onConfirm = { onSpoonerAction("clear_all", 0, false, "Cleared props") },
            onDismiss = { showClearPropsConfirm = false },
        )
    }
}

/** Body, Ped Studio & Wardrobe sub-tab (hosted inside Phone workspace). */
@Composable
fun FitnessContent(
    snapshot: GameSnapshot,
    peds: List<NamedPreset> = emptyList(),
    wornPieces: List<WornPieceItem> = emptyList(),
    onScanWornPieces: () -> Unit = {},
    onRemoveWornPiece: (id: Long, name: String) -> Unit = { _, _ -> },
    onPedAction: (sub: String, idx: Int, behavior: Int, label: String?) -> Unit = { _, _, _, _ -> },
    onHeal: () -> Unit,
    onClean: () -> Unit,
    onPreset: (Int) -> Unit,
    onAdjustControl: (idx: Int, value: Float) -> Unit,
    onResetBody: () -> Unit,
    onRefreshBody: () -> Unit,
    onOpenInGame: () -> Unit,
    onFitnessAction: (sub: String, idx: Int, label: String?) -> Unit = { _, _, _ -> },
) {
    val p = LocalVItchPalette.current
    val hpMax = snapshot.telemetry.maxHealth.coerceAtLeast(100)
    val hpFrac = (snapshot.telemetry.health.toFloat() / hpMax.toFloat()).coerceIn(0f, 1f)
    val animHpFrac by animateFloatAsState(targetValue = hpFrac, animationSpec = tween(260), label = "FitHpRing")
    val ringTrack = p.hairline.copy(alpha = 0.55f)
    var showStripConfirm by remember { mutableStateOf(false) }

    if (showStripConfirm) {
        AlertDialog(
            onDismissRequest = { showStripConfirm = false },
            title = { Text("Strip All Clothes [18+]", color = p.danger) },
            text = {
                Text(
                    "This strips your character of all their clothes. Are you sure you want to continue?",
                    color = p.textSecondary,
                )
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        showStripConfirm = false
                        onFitnessAction("strip", 0, "Stripping clothes")
                    },
                ) {
                    Text("Yes, Strip All", color = p.danger, fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(onClick = { showStripConfirm = false }) {
                    Text("Cancel", color = p.textSecondary)
                }
            },
            containerColor = p.surfaceElevated,
        )
    }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(11.dp),
    ) {
        if (snapshot.fitness.modelSwapped) {
            item {
                SurfaceCard(accentEdge = true, color = p.surfaceElevated) {
                    Column(
                        modifier = Modifier.fillMaxWidth().padding(14.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        Text(
                            text = "Active Model: ${snapshot.fitness.activeModelName.ifBlank { "Swapped" }}",
                            style = MaterialTheme.typography.titleSmall,
                            color = p.warn,
                        )
                        PillToggle(
                            text = "Restore Original Character",
                            selected = true,
                            accentColor = p.warn,
                            modifier = Modifier.fillMaxWidth(),
                        ) {
                            onPedAction("restore_lead", 0, 0, "Restoring character")
                        }
                    }
                }
            }
        }
        item {
            SurfaceCard(accentEdge = true) {
                Row(
                    modifier = Modifier.fillMaxWidth().padding(18.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(18.dp),
                ) {
                    Box(modifier = Modifier.size(84.dp), contentAlignment = Alignment.Center) {
                        Canvas(modifier = Modifier.fillMaxSize()) {
                            drawArc(
                                color = ringTrack,
                                startAngle = 0f,
                                sweepAngle = 360f,
                                useCenter = false,
                                style = Stroke(width = 9.dp.toPx(), cap = StrokeCap.Round),
                            )
                            drawArc(
                                color = p.ok,
                                startAngle = -90f,
                                sweepAngle = 360f * animHpFrac,
                                useCenter = false,
                                style = Stroke(width = 9.dp.toPx(), cap = StrokeCap.Round),
                            )
                        }
                        Column(horizontalAlignment = Alignment.CenterHorizontally) {
                            Text("${(hpFrac * 100).toInt()}%", fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Black, fontSize = 16.sp, color = p.textPrimary)
                            Text("HP", fontSize = 9.sp, fontWeight = FontWeight.Bold, color = p.textTertiary)
                        }
                    }
                    Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text("${snapshot.telemetry.health} / $hpMax Health", style = MaterialTheme.typography.titleMedium, color = p.textPrimary)
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                            PillToggle("Heal", selected = true, modifier = Modifier.weight(1f), onClick = onHeal)
                            PillToggle("Armour", modifier = Modifier.weight(1f)) { onFitnessAction("armour", 0, "Armour refilled") }
                            PillToggle("Clean", modifier = Modifier.weight(0.9f), onClick = onClean)
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                            PillToggle("Consumables", modifier = Modifier.weight(1f)) { onFitnessAction("fill_consumables", 0, "Consumables topped up") }
                            PillToggle("Dash", modifier = Modifier.weight(0.75f)) { onFitnessAction("dash", 0, "Dash!") }
                        }
                        if (snapshot.fitness.modelSwapped) {
                            PillToggle("Restore Story Lead (${snapshot.fitness.activeModelName.ifBlank { "Swapped" }})", selected = true, accentColor = p.warn, modifier = Modifier.fillMaxWidth()) {
                                onPedAction("restore_lead", 0, 0, "Restoring story character")
                            }
                        }
                        if (snapshot.fitness.isAnimal || snapshot.fitness.isBird) {
                            Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                                PillToggle("Leap", selected = true, modifier = Modifier.weight(1f)) { onPedAction("animal_jump", 0, 0, "Animal leap") }
                                PillToggle("Attack", accentColor = p.danger, modifier = Modifier.weight(1f)) { onPedAction("animal_attack", 0, 0, "Animal attack") }
                                if (snapshot.fitness.isBird) {
                                    PillToggle("Fly", modifier = Modifier.weight(0.9f)) { onPedAction("animal_fly", 0, 0, "Bird flight") }
                                }
                            }
                        }
                        PillToggle("Open Fitness In-Game", modifier = Modifier.fillMaxWidth(), onClick = onOpenInGame)
                    }
                }
            }
        }

        // Collapsible Model Changer & Ped Spawner
        item {
            var pedMode by remember { mutableIntStateOf(0) } // 0=Become, 1=Neutral, 2=Guard, 3=Hostile
            var pedQuery by remember { mutableStateOf("") }
            ExpandableSectionCard(
                title = "Model Changer & Ped Spawner",
                subtitle = "Become any NPC/animal or spawn peds in world",
                badge = if (snapshot.fitness.modelSwapped) "SWAPPED" else null,
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Become", selected = pedMode == 0, modifier = Modifier.weight(1f)) { pedMode = 0 }
                    PillToggle("Neutral", selected = pedMode == 1, modifier = Modifier.weight(1f)) { pedMode = 1 }
                    PillToggle("Guard", selected = pedMode == 2, modifier = Modifier.weight(1f)) { pedMode = 2 }
                    PillToggle("Hostile", selected = pedMode == 3, accentColor = p.danger, modifier = Modifier.weight(1f)) { pedMode = 3 }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Become Nearest NPC", modifier = Modifier.weight(1f)) {
                        onPedAction("become_nearest", 0, 0, "Swapping to nearest NPC")
                    }
                    PillToggle("Restore Lead", modifier = Modifier.weight(0.9f)) {
                        onPedAction("restore_lead", 0, 0, "Restoring story lead")
                    }
                }
                if (peds.isNotEmpty()) {
                    OutlinedTextField(
                        value = pedQuery,
                        onValueChange = { pedQuery = it },
                        placeholder = { Text("Search ${peds.size} characters, NPCs & animals...") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth(),
                        shape = RoundedCornerShape(12.dp),
                    )
                    val matchingPeds = remember(peds, pedQuery) {
                        val q = pedQuery.trim().lowercase()
                        if (q.isEmpty()) peds else peds.filter { it.name.lowercase().contains(q) }
                    }
                    val shownPeds = remember(matchingPeds) { matchingPeds.take(20) }
                    if (matchingPeds.size > shownPeds.size) {
                        Text(
                            text = "Showing ${shownPeds.size} of ${matchingPeds.size} models — search to narrow",
                            style = MaterialTheme.typography.bodySmall,
                            color = p.textTertiary,
                        )
                    }
                    shownPeds.forEach { ped ->
                        SurfaceCard(cornerRadius = 12.dp, color = p.surfaceElevated) {
                            ActionRow(
                                title = ped.name,
                                trailing = if (pedMode == 0) "BECOME" else "SPAWN",
                                trailingColor = p.accent,
                                onClick = {
                                    if (pedMode == 0) onPedAction("become", ped.idx, 0, "Becoming ${ped.name}")
                                    else onPedAction("spawn", ped.idx, pedMode - 1, "Spawning ${ped.name}")
                                },
                            )
                        }
                    }
                }
            }
        }

        // Collapsible Piece-by-Piece Wardrobe
        item {
            ExpandableSectionCard(
                title = "Piece-by-Piece Wardrobe",
                subtitle = "Scan, remove & re-add individual clothing items",
                badge = if (wornPieces.isNotEmpty()) "${wornPieces.size}" else null,
            ) {
                PillToggle("Scan Worn Pieces", selected = true, modifier = Modifier.fillMaxWidth()) { onScanWornPieces() }
                if (wornPieces.isNotEmpty()) {
                    wornPieces.forEach { piece ->
                        SurfaceCard(cornerRadius = 12.dp, color = p.surfaceElevated) {
                            ActionRow(
                                title = piece.name,
                                subtitle = if (piece.removed) "Removed — tap to re-equip" else null,
                                trailing = if (piece.removed) "ADD BACK" else "REMOVE",
                                trailingColor = if (piece.removed) p.ok else p.warn,
                                onClick = { onRemoveWornPiece(piece.id, piece.name) },
                            )
                        }
                    }
                }
            }
        }

        item { SectionLabel("WARDROBE & OUTFITS") }
        item {
            SurfaceCard {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Save Outfit", selected = true, modifier = Modifier.weight(1f)) {
                            onFitnessAction("save_outfit", 0, "Saved outfit")
                        }
                        PillToggle("Copy NPC", modifier = Modifier.weight(1f)) {
                            onFitnessAction("copy_npc_outfit", 0, "Copying nearest NPC")
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle(
                            text = "Strip Clothes [18+]",
                            selected = snapshot.fitness.stripped,
                            accentColor = p.danger,
                            modifier = Modifier.weight(1f),
                        ) {
                            showStripConfirm = true
                        }
                        PillToggle(
                            text = "Put Back",
                            selected = snapshot.fitness.stripped,
                            accentColor = p.ok,
                            modifier = Modifier.weight(1f),
                        ) {
                            onFitnessAction("restore_clothes", 0, "Restoring clothes")
                        }
                    }
                    if (snapshot.fitness.outfits.isNotEmpty()) {
                        DividerLine()
                        snapshot.fitness.outfits.forEach { outfit ->
                            Row(
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                modifier = Modifier.fillMaxWidth(),
                            ) {
                                PillToggle(outfit.name, modifier = Modifier.weight(1f)) {
                                    onFitnessAction("apply_outfit", outfit.idx, "Equipped ${outfit.name}")
                                }
                                PillToggle("Del", accentColor = p.danger) {
                                    onFitnessAction("delete_outfit", outfit.idx, "Deleted ${outfit.name}")
                                }
                            }
                        }
                    }
                }
            }
        }

        item { SectionLabel("BODY PRESETS & PROPORTIONS") }
        item {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Default", selected = snapshot.fitness.bodyPresetIdx == 0, modifier = Modifier.weight(1f)) { onPreset(0) }
                    PillToggle("Lean", selected = snapshot.fitness.bodyPresetIdx == 1, modifier = Modifier.weight(1f)) { onPreset(1) }
                    PillToggle("Athletic", selected = snapshot.fitness.bodyPresetIdx == 2, modifier = Modifier.weight(1f)) { onPreset(2) }
                    PillToggle("Heavy", selected = snapshot.fitness.bodyPresetIdx == 3, modifier = Modifier.weight(1f)) { onPreset(3) }
                }
                PillToggle(
                    text = if (snapshot.toggles.bigHead) "Big Head (2x) — ON" else "Big Head (2x)",
                    selected = snapshot.toggles.bigHead,
                    accentColor = p.accentWarm,
                    modifier = Modifier.fillMaxWidth(),
                ) {
                    onFitnessAction("big_head", 0, if (snapshot.toggles.bigHead) "Big Head OFF" else "Big Head ON")
                }
            }
        }

        item {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                SectionLabel("BODY SLIDERS (${snapshot.fitness.controls.size})")
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    PillToggle("Scan") { onRefreshBody() }
                    PillToggle("Reset") { onResetBody() }
                }
            }
        }

        if (snapshot.fitness.controls.isEmpty()) {
            item {
                SurfaceCard {
                    ActionRow(
                        title = "Tap Scan to load body morphs",
                        subtitle = "Reads live pedBody controls for your active protagonist.",
                        onClick = onRefreshBody,
                    )
                }
            }
        } else {
            items(snapshot.fitness.controls, key = { "bc_${it.idx}_${it.id}" }) { ctrl ->
                SurfaceCard(cornerRadius = 14.dp) {
                    DragGuardedSlider(
                        label = ctrl.label.ifBlank { "Morph #${ctrl.idx + 1}" },
                        externalValue = ctrl.value,
                        valueRange = -2f..2f,
                        formatValue = { String.format(Locale.US, "%+.2f", it) },
                        onCommit = { onAdjustControl(ctrl.idx, it) },
                        modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp),
                    )
                }
            }
        }
    }
}
