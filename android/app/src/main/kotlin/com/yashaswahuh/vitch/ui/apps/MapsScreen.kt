package com.yashaswahuh.vitch.ui.apps

import android.annotation.SuppressLint
import android.graphics.Color as AndroidColor
import android.os.Handler
import android.os.Looper
import android.view.ViewGroup
import android.webkit.JavascriptInterface
import android.webkit.WebChromeClient
import android.webkit.WebResourceError
import android.webkit.WebResourceRequest
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBackIos
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.BookmarkAdd
import androidx.compose.material.icons.rounded.BookmarkRemove
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.DarkMode
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.GpsFixed
import androidx.compose.material.icons.rounded.LightMode
import androidx.compose.material.icons.rounded.MyLocation
import androidx.compose.material.icons.rounded.Place
import androidx.compose.material.icons.rounded.Remove
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import com.yashaswahuh.vitch.data.GameSnapshot
import com.yashaswahuh.vitch.data.Landmark
import com.yashaswahuh.vitch.data.NearbyEntityItem
import com.yashaswahuh.vitch.ui.components.ConfirmActionDialog
import com.yashaswahuh.vitch.ui.components.GlassCard
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.SurfaceCard
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import java.util.Locale
import kotlin.math.hypot
import org.json.JSONArray
import org.json.JSONObject

private data class MapSelection(
    val x: Float,
    val y: Float,
    val z: Float,
    val label: String,
    val category: String = "",
    val desc: String = "",
    val bookmarkIdx: Int = -1,
)

private data class MapPlaceEntry(
    val name: String,
    val category: String,
    val desc: String,
    val x: Float,
    val y: Float,
    val z: Float,
    val isRobbery: Boolean,
)

private fun mapMarkerKey(label: String, x: Float, y: Float): String =
    "${label.trim().lowercase(Locale.US)}|${kotlin.math.round(x).toInt()}|${kotlin.math.round(y).toInt()}"

private fun mapMarkActionLabel(category: String, done: Boolean): String {
    val c = category.lowercase(Locale.US)
    return when {
        c.contains("collect") || c.contains("hidden") || c.contains("cache") || c.contains("letter") || c.contains("package") || c.contains("figurine") || c.contains("card") ->
            if (done) "Collected ✓" else "Mark Collected"
        c.contains("safe") || c.contains("chest") || c.contains("stash") || c.contains("crate") || c.contains("box") || c.contains("vault") ->
            if (done) "Opened ✓" else "Mark Opened"
        c.contains("robber") || c.contains("bank") || c.contains("heist") || c.contains("pawn") || c.contains("liquor") || c.contains("store") || c.contains("gas") ->
            if (done) "Robbed ✓" else "Mark Robbed"
        else -> if (done) "Done ✓" else "Mark Done"
    }
}

/**
 * Full-bleed Leonida Live Interactive Map:
 * All GTA VI shops, robbery targets, activities, collectibles, vehicles, landmarks, and bookmarks
 * with real in-game names, high-DPI rendering, and 1-tap Teleport / Waypoint / Bookmark / Pin.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun GpsScreen(
    snapshot: GameSnapshot,
    landmarks: List<Landmark>,
    nearbyEntities: List<NearbyEntityItem> = emptyList(),
    completedMarkers: Set<String> = emptySet(),
    onToggleCompleted: (key: String, label: String) -> Unit = { _, _ -> },
    onScanNearby: () -> Unit = {},
    onGps: (sub: String, idx: Int, label: String?) -> Unit,
    onMapCoordAction: (sub: String, x: Float, y: Float, z: Float, label: String) -> Unit,
    onAddBookmarkAt: (x: Float, y: Float, z: Float, name: String) -> Unit,
    onBack: (() -> Unit)? = null,
) {
    val p = LocalVItchPalette.current
    val haptic = LocalHapticFeedback.current
    var dayTiles by remember { mutableStateOf(snapshot.telemetry.hour in 6..18) }
    var showLabels by remember { mutableStateOf(true) }
    var showShops by remember { mutableStateOf(true) }
    var showRobberies by remember { mutableStateOf(true) }
    var showActivities by remember { mutableStateOf(false) }
    var showCollectibles by remember { mutableStateOf(false) }
    var showVehicles by remember { mutableStateOf(false) }
    var showLandmarks by remember { mutableStateOf(true) }
    var showRadar by remember { mutableStateOf(false) }
    var followPlayer by remember { mutableStateOf(false) }
    var selection by remember { mutableStateOf<MapSelection?>(null) }
    var bookmarkDialogTarget by remember { mutableStateOf<MapSelection?>(null) }
    var mapPlaces by remember { mutableStateOf<List<MapPlaceEntry>>(emptyList()) }
    var showPlacesSheet by remember { mutableStateOf(false) }
    var showResetConfirm by remember { mutableStateOf(false) }
    var mapReady by remember { mutableStateOf(false) }
    var mapError by remember { mutableStateOf<String?>(null) }
    var reloadNonce by remember { mutableIntStateOf(0) }
    var webViewRef by remember { mutableStateOf<WebView?>(null) }

    // Push live player & waypoint telemetry into MapLibre JS bridge
    LaunchedEffect(
        mapReady,
        snapshot.telemetry.x,
        snapshot.telemetry.y,
        snapshot.telemetry.heading,
        snapshot.telemetry.valid,
        snapshot.gps.waypointActive,
        snapshot.gps.waypointX,
        snapshot.gps.waypointY,
    ) {
        if (mapReady) {
            val js = String.format(
                Locale.US,
                "window.vitchUpdateLive && window.vitchUpdateLive(%.2f, %.2f, %.2f, %s, %s, %.2f, %.2f);",
                snapshot.telemetry.x,
                snapshot.telemetry.y,
                snapshot.telemetry.heading,
                if (snapshot.telemetry.valid) "true" else "false",
                if (snapshot.gps.waypointActive) "true" else "false",
                snapshot.gps.waypointX,
                snapshot.gps.waypointY,
            )
            webViewRef?.evaluateJavascript(js, null)
        }
    }

    // Sync Day/Night tiles
    LaunchedEffect(dayTiles, mapReady) {
        if (mapReady) {
            val mode = if (dayTiles) "day" else "night"
            webViewRef?.evaluateJavascript("window.vitchSetTheme && window.vitchSetTheme('$mode');", null)
        }
    }

    // Sync Layer Visibility toggles (all Full Atlas categories inside Live Map)
    LaunchedEffect(showLabels, showShops, showRobberies, showActivities, showCollectibles, showVehicles, showLandmarks, mapReady) {
        if (mapReady) {
            webViewRef?.evaluateJavascript(
                "window.vitchSetLayers && window.vitchSetLayers($showLabels, $showShops, $showRobberies, $showActivities, $showCollectibles, $showVehicles, $showLandmarks);",
                null,
            )
        }
    }

    // Push verified VItch landmarks to map
    LaunchedEffect(landmarks, mapReady) {
        if (mapReady && landmarks.isNotEmpty()) {
            val arr = JSONArray()
            landmarks.forEach { lm ->
                arr.put(
                    JSONObject().apply {
                        put("name", lm.name)
                        put("x", lm.x.toDouble())
                        put("y", lm.y.toDouble())
                        put("z", lm.z.toDouble())
                    },
                )
            }
            webViewRef?.evaluateJavascript("window.vitchSetLandmarks && window.vitchSetLandmarks($arr);", null)
        }
    }

    // Live nearby radar polling when Radar chip is active
    LaunchedEffect(showRadar, mapReady) {
        if (!mapReady) return@LaunchedEffect
        if (!showRadar) {
            webViewRef?.evaluateJavascript("window.vitchSetRadar && window.vitchSetRadar([]);", null)
            return@LaunchedEffect
        }
        while (isActive) {
            onScanNearby()
            delay(1800)
        }
    }

    LaunchedEffect(nearbyEntities, showRadar, mapReady) {
        if (!mapReady) return@LaunchedEffect
        val arr = JSONArray()
        if (showRadar) {
            nearbyEntities.forEach { ent ->
                arr.put(
                    JSONObject().apply {
                        put("handle", ent.handle)
                        put("kind", ent.kind)
                        put("x", ent.x.toDouble())
                        put("y", ent.y.toDouble())
                    },
                )
            }
        }
        webViewRef?.evaluateJavascript("window.vitchSetRadar && window.vitchSetRadar($arr);", null)
    }

    // Push user's saved bookmarks (with idx for 1-tap delete on map)
    LaunchedEffect(snapshot.gps.bookmarks, mapReady) {
        if (mapReady) {
            val arr = JSONArray()
            snapshot.gps.bookmarks.forEach { bm ->
                arr.put(
                    JSONObject().apply {
                        put("idx", bm.idx)
                        put("name", bm.name)
                        put("x", bm.x.toDouble())
                        put("y", bm.y.toDouble())
                        put("z", bm.z.toDouble())
                    },
                )
            }
            webViewRef?.evaluateJavascript("window.vitchSetBookmarks && window.vitchSetBookmarks($arr);", null)
        }
    }

    // Sync persistent completed/collected/opened markers to the live MapLibre canvas
    LaunchedEffect(mapReady, completedMarkers, mapPlaces) {
        if (mapReady) {
            val arr = JSONArray()
            completedMarkers.forEach { arr.put(it) }
            webViewRef?.evaluateJavascript("window.vitchSetCompleted && window.vitchSetCompleted($arr);", null)
        }
    }

    Box(modifier = Modifier.fillMaxSize().background(Color(0xFF0A1220))) {
        // 1. Edge-to-Edge Live Map Canvas Layer (all Full Atlas data + real names)
        LeonidaPmTilesWebView(
            modifier = Modifier.fillMaxSize(),
            reloadNonce = reloadNonce,
            onWebViewCreated = { webViewRef = it },
            onReady = {
                mapReady = true
                mapError = null
            },
            onError = { err ->
                mapError = err
            },
            onFollowChanged = { locked ->
                followPlayer = locked
            },
            onPlacesLoaded = { list ->
                mapPlaces = list
            },
            onTapWorld = { gx, gy, gz, name, category, desc, bmIdx ->
                haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                val resolvedLabel = if (name.isNotBlank()) {
                    name
                } else {
                    val nearest = landmarks.minByOrNull { hypot(it.x - gx, it.y - gy) }
                    if (nearest != null && hypot(nearest.x - gx, nearest.y - gy) <= 220f) {
                        nearest.name
                    } else {
                        String.format(Locale.US, "Leonida (%.0f, %.0f)", gx, gy)
                    }
                }
                selection = MapSelection(
                    x = gx,
                    y = gy,
                    z = gz,
                    label = resolvedLabel,
                    category = category,
                    desc = desc,
                    bookmarkIdx = bmIdx,
                )
            },
        )

        // Loading / Error Overlay for Live Map
        if (!mapReady && mapError == null) {
            Box(
                modifier = Modifier.align(Alignment.Center),
                contentAlignment = Alignment.Center,
            ) {
                GlassCard(cornerRadius = 20.dp, strong = true) {
                    Row(
                        modifier = Modifier.padding(horizontal = 18.dp, vertical = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        CircularProgressIndicator(modifier = Modifier.size(18.dp), strokeWidth = 2.dp, color = p.accent)
                        Text("Loading Leonida GPS...", color = p.textPrimary, fontSize = 13.sp, fontWeight = FontWeight.Medium)
                    }
                }
            }
        }

        if (mapError != null) {
            Box(
                modifier = Modifier.align(Alignment.Center).padding(24.dp),
                contentAlignment = Alignment.Center,
            ) {
                GlassCard(cornerRadius = 22.dp, strong = true) {
                    Column(
                        modifier = Modifier.padding(20.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        Text("Map Tiles Offline", style = MaterialTheme.typography.titleMedium, color = p.textPrimary)
                        Text(
                            text = mapError ?: "Check phone internet connection",
                            style = MaterialTheme.typography.bodySmall,
                            color = p.textSecondary,
                        )
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            PillToggle("Retry", selected = true) {
                                mapError = null
                                mapReady = false
                                reloadNonce++
                            }
                            PillToggle("Places List") { showPlacesSheet = true }
                        }
                    }
                }
            }
        }

        // 2. Floating Glass Top HUD Bar (Back + Search/Coords + Day/Night + Reset + Layer Chips)
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .statusBarsPadding()
                .padding(horizontal = 12.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                if (onBack != null) {
                    Surface(
                        onClick = onBack,
                        shape = CircleShape,
                        color = Color(0xF5141519),
                        border = BorderStroke(1.dp, Color(0xFF2B2D36)),
                        shadowElevation = 4.dp,
                        modifier = Modifier.size(40.dp),
                    ) {
                        Box(contentAlignment = Alignment.Center) {
                            Icon(
                                imageVector = Icons.AutoMirrored.Rounded.ArrowBackIos,
                                contentDescription = "Back",
                                tint = Color(0xFFF3F3F6),
                                modifier = Modifier.size(16.dp).padding(start = 4.dp),
                            )
                        }
                    }
                }

                // Tappable Search & Live Coords Pill
                Surface(
                    onClick = { showPlacesSheet = true },
                    shape = CircleShape,
                    color = Color(0xF5141519),
                    border = BorderStroke(1.dp, Color(0xFF2B2D36)),
                    shadowElevation = 4.dp,
                    modifier = Modifier.weight(1f).height(40.dp),
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        Icon(Icons.Rounded.Search, contentDescription = null, tint = Color(0xFFA1A1AD), modifier = Modifier.size(17.dp))
                        Text(
                            text = if (snapshot.telemetry.valid) {
                                String.format(Locale.US, "X %.0f · Y %.0f · Search", snapshot.telemetry.x, snapshot.telemetry.y)
                            } else {
                                "Search ${landmarks.size} Leonida Places"
                            },
                            fontSize = 12.sp,
                            fontWeight = FontWeight.Medium,
                            color = Color(0xFFF3F3F6),
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }

                Surface(
                    onClick = { dayTiles = !dayTiles },
                    shape = CircleShape,
                    color = Color(0xF5141519),
                    border = BorderStroke(1.dp, Color(0xFF2B2D36)),
                    shadowElevation = 4.dp,
                    modifier = Modifier.size(40.dp),
                ) {
                    Box(contentAlignment = Alignment.Center) {
                        Icon(
                            imageVector = if (dayTiles) Icons.Rounded.LightMode else Icons.Rounded.DarkMode,
                            contentDescription = "Day/Night Map",
                            tint = if (dayTiles) Color(0xFFD9B262) else Color(0xFF8AB4E0),
                            modifier = Modifier.size(18.dp),
                        )
                    }
                }

                Surface(
                    onClick = { showResetConfirm = true },
                    shape = CircleShape,
                    color = Color(0xF5141519),
                    border = BorderStroke(1.dp, Color(0xFF2B2D36)),
                    shadowElevation = 4.dp,
                    modifier = Modifier.size(40.dp),
                ) {
                    Box(contentAlignment = Alignment.Center) {
                        Icon(Icons.Rounded.RestartAlt, contentDescription = "Reset Map", tint = Color(0xFFF3F3F6), modifier = Modifier.size(18.dp))
                    }
                }
            }

            // Unified Live Map Layer Toggle Strip (all Full Atlas categories right inside Live Map)
            LazyRow(
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                item { MapLayerChip("Robberies", active = showRobberies, activeBorder = Color(0xFFF87171)) { showRobberies = !showRobberies } }
                item { MapLayerChip("Radar", active = showRadar) { showRadar = !showRadar } }
                item { MapLayerChip("Shops", active = showShops) { showShops = !showShops } }
                item { MapLayerChip("Names", active = showLabels) { showLabels = !showLabels } }
                item { MapLayerChip("Activities", active = showActivities) { showActivities = !showActivities } }
                item { MapLayerChip("Collectibles", active = showCollectibles) { showCollectibles = !showCollectibles } }
                item { MapLayerChip("Vehicles", active = showVehicles) { showVehicles = !showVehicles } }
                item { MapLayerChip("Landmarks", active = showLandmarks) { showLandmarks = !showLandmarks } }
                if (snapshot.gps.waypointActive) {
                    item { StatusChip("WP LIVE", Color(0xFFC084FC)) }
                }
            }
        }

        // 3. Floating Right-Side Zoom & Follow-Player Controls
        Column(
            modifier = Modifier
                .align(Alignment.CenterEnd)
                .padding(end = 12.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            MapFabIcon(Icons.Rounded.Add, "Zoom In") {
                webViewRef?.evaluateJavascript("window.vitchZoom && window.vitchZoom(1.2);", null)
            }
            MapFabIcon(Icons.Rounded.Remove, "Zoom Out") {
                webViewRef?.evaluateJavascript("window.vitchZoom && window.vitchZoom(-1.2);", null)
            }
            MapFabIcon(
                icon = if (followPlayer) Icons.Rounded.GpsFixed else Icons.Rounded.MyLocation,
                desc = if (followPlayer) "Following Player (Tap to Unlock)" else "Center & Follow Player",
                tint = if (followPlayer) p.ok else p.accent,
                highlighted = followPlayer,
            ) {
                val nextFollow = !followPlayer
                followPlayer = nextFollow
                webViewRef?.evaluateJavascript("window.vitchCenterPlayer && window.vitchCenterPlayer($nextFollow);", null)
            }
        }

        // 4. Floating Bottom Action Deck (above the 5-tab floating bottom nav rail)
        Column(
            modifier = Modifier
                .align(Alignment.BottomCenter)
                .fillMaxWidth()
                .navigationBarsPadding()
                .padding(start = 12.dp, end = 12.dp, bottom = if (onBack == null) 88.dp else 10.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            val sel = selection
            AnimatedVisibility(visible = sel != null) {
                if (sel != null) {
                    val distText = if (snapshot.telemetry.valid) {
                        val d = hypot(sel.x - snapshot.telemetry.x, sel.y - snapshot.telemetry.y)
                        if (d >= 1000f) String.format(Locale.US, "%.2f km away", d / 1000f)
                        else String.format(Locale.US, "%.0f m away", d)
                    } else null

                    GlassCard(cornerRadius = 22.dp, strong = true, modifier = Modifier.fillMaxWidth()) {
                        Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                Row(
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    modifier = Modifier.weight(1f),
                                ) {
                                    Icon(Icons.Rounded.Place, contentDescription = null, tint = p.accentWarm, modifier = Modifier.size(18.dp))
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(
                                            text = sel.label,
                                            style = MaterialTheme.typography.titleMedium,
                                            color = p.textPrimary,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis,
                                        )
                                        val meta = buildString {
                                            if (sel.category.isNotBlank()) append(sel.category).append(" · ")
                                            append(String.format(Locale.US, "%.0f, %.0f", sel.x, sel.y))
                                            if (distText != null) append(" · ").append(distText)
                                        }
                                        Text(
                                            text = meta,
                                            fontFamily = FontFamily.Monospace,
                                            fontSize = 10.5.sp,
                                            color = p.textSecondary,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis,
                                        )
                                        if (sel.desc.isNotBlank()) {
                                            Text(
                                                text = sel.desc,
                                                style = MaterialTheme.typography.bodySmall,
                                                color = p.textTertiary,
                                                maxLines = 2,
                                                overflow = TextOverflow.Ellipsis,
                                            )
                                        }
                                    }
                                }
                                IconButton(
                                    onClick = {
                                        selection = null
                                        webViewRef?.evaluateJavascript("window.vitchClearTap && window.vitchClearTap();", null)
                                    },
                                    modifier = Modifier.size(28.dp),
                                ) {
                                    Icon(Icons.Rounded.Close, contentDescription = "Close", tint = p.textSecondary, modifier = Modifier.size(16.dp))
                                }
                            }
                            Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                                PillToggle("Teleport", selected = true, modifier = Modifier.weight(1f)) {
                                    onMapCoordAction("coords", sel.x, sel.y, sel.z, "Warping to ${sel.label}")
                                }
                                PillToggle("Waypoint", modifier = Modifier.weight(1f)) {
                                    onMapCoordAction("set_waypoint", sel.x, sel.y, sel.z, "Waypoint set: ${sel.label}")
                                }
                                if (sel.bookmarkIdx >= 0) {
                                    Surface(
                                        onClick = {
                                            onGps("bookmark_del", sel.bookmarkIdx, "Removed bookmark")
                                            selection = null
                                            webViewRef?.evaluateJavascript("window.vitchClearTap && window.vitchClearTap();", null)
                                        },
                                        shape = CircleShape,
                                        color = p.surfaceElevated,
                                        border = BorderStroke(0.85.dp, p.danger.copy(alpha = 0.7f)),
                                        modifier = Modifier.size(38.dp),
                                    ) {
                                        Box(contentAlignment = Alignment.Center) {
                                            Icon(Icons.Rounded.BookmarkRemove, contentDescription = "Remove Bookmark", tint = p.danger, modifier = Modifier.size(18.dp))
                                        }
                                    }
                                } else {
                                    Surface(
                                        onClick = { bookmarkDialogTarget = sel },
                                        shape = CircleShape,
                                        color = p.surfaceElevated,
                                        border = BorderStroke(0.85.dp, p.accent.copy(alpha = 0.65f)),
                                        modifier = Modifier.size(38.dp),
                                    ) {
                                        Box(contentAlignment = Alignment.Center) {
                                            Icon(Icons.Rounded.BookmarkAdd, contentDescription = "Bookmark Spot", tint = p.accent, modifier = Modifier.size(18.dp))
                                        }
                                    }
                                }
                                PillToggle("Pin", modifier = Modifier.weight(0.55f)) {
                                    onMapCoordAction("pin_at", sel.x, sel.y, sel.z, "Pinned ${sel.label}")
                                }
                            }
                            if (sel.bookmarkIdx < 0) {
                                val mk = mapMarkerKey(sel.label, sel.x, sel.y)
                                val isDone = completedMarkers.contains(mk)
                                PillToggle(
                                    text = mapMarkActionLabel(sel.category, isDone),
                                    selected = isDone,
                                    accentColor = p.ok,
                                    modifier = Modifier.fillMaxWidth(),
                                ) {
                                    haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                    onToggleCompleted(mk, sel.label)
                                }
                            }
                        }
                    }
                }
            }

            // Quick Bottom GPS Dock
            GlassCard(cornerRadius = 22.dp, strong = true, modifier = Modifier.fillMaxWidth()) {
                Row(
                    modifier = Modifier.fillMaxWidth().padding(10.dp),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    PillToggle("Warp WP", selected = true, modifier = Modifier.weight(1f)) { onGps("waypoint", 0, "Warping to waypoint") }
                    PillToggle("Nearest Car", modifier = Modifier.weight(1f)) { onGps("nearest_car", 0, "Warping to nearest car") }
                    PillToggle("Undo", modifier = Modifier.weight(0.7f)) { onGps("undo", 0, "Undid last warp") }
                    PillToggle("Places", modifier = Modifier.weight(0.85f)) { showPlacesSheet = true }
                }
            }
        }
    }

    // 5. Landmarks, Real In-Game Places, Bookmarks & Quick Actions Bottom Sheet
    if (showPlacesSheet) {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        var query by remember { mutableStateOf("") }
        var showCoordJump by remember { mutableStateOf(false) }
        var coordX by remember { mutableStateOf("") }
        var coordY by remember { mutableStateOf("") }
        var coordZ by remember { mutableStateOf("20") }
        val filteredPlaces = remember(mapPlaces, query) {
            val q = query.trim().lowercase()
            if (q.isEmpty()) mapPlaces.take(30)
            else mapPlaces.filter {
                it.name.lowercase().contains(q) || it.category.lowercase().contains(q)
            }.take(60)
        }
        val filtered = remember(landmarks, query) {
            val q = query.trim().lowercase()
            if (q.isEmpty()) landmarks else landmarks.filter { it.name.lowercase().contains(q) }
        }

        ModalBottomSheet(
            onDismissRequest = { showPlacesSheet = false },
            sheetState = sheetState,
            containerColor = p.surface,
            contentColor = p.textPrimary,
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(max = 580.dp)
                    .imePadding()
                    .padding(horizontal = 16.dp)
                    .padding(bottom = 20.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Warp WP", selected = true, modifier = Modifier.weight(1f)) { onGps("waypoint", 0, "Warping") }
                    PillToggle("Clear WP", modifier = Modifier.weight(1f)) { onGps("clear_waypoint", 0, "Cleared WP") }
                    PillToggle("Undo", modifier = Modifier.weight(0.8f)) { onGps("undo", 0, "Undid warp") }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("+ Bookmark Here", modifier = Modifier.weight(1f)) { onGps("bookmark_add", 0, "Saved bookmark") }
                    PillToggle("Drop Pin (${snapshot.gps.mapPinCount})", modifier = Modifier.weight(1f)) { onGps("pin_drop", 0, "Dropped pin") }
                    PillToggle("Coords", selected = showCoordJump, modifier = Modifier.weight(0.8f)) { showCoordJump = !showCoordJump }
                }

                AnimatedVisibility(visible = showCoordJump) {
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        OutlinedTextField(
                            value = coordX,
                            onValueChange = { coordX = it.filter { c -> c.isDigit() || c == '-' || c == '.' }.take(8) },
                            placeholder = { Text("X") },
                            singleLine = true,
                            modifier = Modifier.weight(1f),
                            shape = RoundedCornerShape(12.dp),
                        )
                        OutlinedTextField(
                            value = coordY,
                            onValueChange = { coordY = it.filter { c -> c.isDigit() || c == '-' || c == '.' }.take(8) },
                            placeholder = { Text("Y") },
                            singleLine = true,
                            modifier = Modifier.weight(1f),
                            shape = RoundedCornerShape(12.dp),
                        )
                        OutlinedTextField(
                            value = coordZ,
                            onValueChange = { coordZ = it.filter { c -> c.isDigit() || c == '-' || c == '.' }.take(6) },
                            placeholder = { Text("Z") },
                            singleLine = true,
                            modifier = Modifier.weight(0.75f),
                            shape = RoundedCornerShape(12.dp),
                        )
                        val xVal = coordX.toFloatOrNull()
                        val yVal = coordY.toFloatOrNull()
                        val zVal = coordZ.toFloatOrNull() ?: 20f
                        PillToggle("Go", selected = xVal != null && yVal != null) {
                            if (xVal != null && yVal != null) {
                                onMapCoordAction("coords", xVal, yVal, zVal, "Warping to ${xVal.toInt()}, ${yVal.toInt()}")
                                showPlacesSheet = false
                            }
                        }
                    }
                }

                OutlinedTextField(
                    value = query,
                    onValueChange = { query = it },
                    placeholder = { Text("Search shops, robberies, landmarks...") },
                    leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null, modifier = Modifier.size(18.dp)) },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(14.dp),
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedBorderColor = p.accent,
                        unfocusedBorderColor = p.hairline,
                        focusedContainerColor = p.surfaceElevated,
                        unfocusedContainerColor = p.surfaceElevated,
                    ),
                )

                LazyColumn(
                    modifier = Modifier.weight(1f, fill = false),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    if (snapshot.gps.bookmarks.isNotEmpty() && query.isBlank()) {
                        item { SectionLabel("SAVED BOOKMARKS (${snapshot.gps.bookmarks.size})") }
                        itemsIndexed(snapshot.gps.bookmarks, key = { index, bm -> "bm_${index}_${bm.idx}_${bm.name}" }) { _, bm ->
                            SurfaceCard(color = p.surfaceElevated, cornerRadius = 14.dp) {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .clickable {
                                            onGps("bookmark_go", bm.idx, "Warping to ${bm.name}")
                                            showPlacesSheet = false
                                        }
                                        .padding(start = 14.dp, end = 6.dp, top = 8.dp, bottom = 8.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(bm.name, style = MaterialTheme.typography.titleMedium, color = p.textPrimary)
                                        Text(
                                            String.format(Locale.US, "%.0f, %.0f, %.0f", bm.x, bm.y, bm.z),
                                            fontFamily = FontFamily.Monospace,
                                            style = MaterialTheme.typography.bodySmall,
                                            color = p.textTertiary,
                                        )
                                    }
                                    if (mapReady) {
                                        IconButton(
                                            onClick = {
                                                val safeName = JSONObject.quote(bm.name)
                                                webViewRef?.evaluateJavascript(
                                                    String.format(Locale.US, "window.vitchFlyTo && window.vitchFlyTo(%.2f, %.2f, %.2f, %s, 'Saved Bookmark', '', %d);", bm.x, bm.y, bm.z, safeName, bm.idx),
                                                    null,
                                                )
                                                showPlacesSheet = false
                                            },
                                        ) {
                                            Icon(Icons.Rounded.Visibility, contentDescription = "Show on Map", tint = p.accent, modifier = Modifier.size(18.dp))
                                        }
                                    }
                                    IconButton(onClick = { onGps("bookmark_del", bm.idx, "Deleted") }) {
                                        Icon(Icons.Rounded.Delete, contentDescription = "Delete", tint = p.textTertiary, modifier = Modifier.size(18.dp))
                                    }
                                }
                            }
                        }
                    }

                    if (filteredPlaces.isNotEmpty()) {
                        item { SectionLabel(if (query.isBlank()) "SHOPS & ROBBERIES (${mapPlaces.size})" else "MATCHING PLACES (${filteredPlaces.size})") }
                        itemsIndexed(filteredPlaces, key = { index, pl -> "poi_${index}_${pl.name}_${pl.x}_${pl.y}" }) { _, pl ->
                            SurfaceCard(
                                color = p.surfaceElevated,
                                cornerRadius = 14.dp,
                                borderColor = if (pl.isRobbery) Color(0x66F87171) else p.hairline,
                            ) {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .clickable {
                                            onMapCoordAction("coords", pl.x, pl.y, pl.z, "Warping to ${pl.name}")
                                            showPlacesSheet = false
                                        }
                                        .padding(start = 14.dp, end = 6.dp, top = 9.dp, bottom = 9.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(pl.name, style = MaterialTheme.typography.bodyMedium, fontWeight = FontWeight.SemiBold, color = p.textPrimary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                        Text(
                                            "${pl.category} · ${pl.x.toInt()}, ${pl.y.toInt()}",
                                            fontFamily = FontFamily.Monospace,
                                            style = MaterialTheme.typography.bodySmall,
                                            color = if (pl.isRobbery) Color(0xFFFCA5A5) else p.textTertiary,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis,
                                        )
                                    }
                                    if (mapReady) {
                                        IconButton(
                                            onClick = {
                                                val safeName = JSONObject.quote(pl.name)
                                                val safeCat = JSONObject.quote(pl.category)
                                                val safeDesc = JSONObject.quote(pl.desc)
                                                webViewRef?.evaluateJavascript(
                                                    String.format(Locale.US, "window.vitchFlyTo && window.vitchFlyTo(%.2f, %.2f, %.2f, %s, %s, %s, -1);", pl.x, pl.y, pl.z, safeName, safeCat, safeDesc),
                                                    null,
                                                )
                                                showPlacesSheet = false
                                            },
                                        ) {
                                            Icon(Icons.Rounded.Visibility, contentDescription = "Show on Map", tint = p.accent, modifier = Modifier.size(18.dp))
                                        }
                                    }
                                }
                            }
                        }
                    }

                    item { SectionLabel("LANDMARKS (${filtered.size})") }

                    itemsIndexed(filtered, key = { index, lm -> "lm_${index}_${lm.idx}" }) { _, lm ->
                        SurfaceCard(color = p.surfaceElevated, cornerRadius = 14.dp) {
                            Row(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .clickable {
                                        onGps("landmark", lm.idx, "Teleporting to ${lm.name}")
                                        showPlacesSheet = false
                                    }
                                    .padding(start = 14.dp, end = 6.dp, top = 10.dp, bottom = 10.dp),
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                Column(modifier = Modifier.weight(1f)) {
                                    Text(lm.name, style = MaterialTheme.typography.bodyMedium, fontWeight = FontWeight.Medium, color = p.textPrimary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                    Text(
                                        String.format(Locale.US, "%.0f, %.0f", lm.x, lm.y),
                                        fontFamily = FontFamily.Monospace,
                                        style = MaterialTheme.typography.bodySmall,
                                        color = p.textTertiary,
                                    )
                                }
                                if (mapReady) {
                                    IconButton(
                                        onClick = {
                                            val safeName = JSONObject.quote(lm.name)
                                            webViewRef?.evaluateJavascript(
                                                String.format(Locale.US, "window.vitchFlyTo && window.vitchFlyTo(%.2f, %.2f, %.2f, %s, 'Landmark', '', -1);", lm.x, lm.y, lm.z, safeName),
                                                null,
                                            )
                                            showPlacesSheet = false
                                        },
                                    ) {
                                        Icon(Icons.Rounded.Visibility, contentDescription = "Show on Map", tint = p.accent, modifier = Modifier.size(18.dp))
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    val bmTarget = bookmarkDialogTarget
    if (bmTarget != null) {
        var bmName by remember(bmTarget) { mutableStateOf(bmTarget.label) }
        AlertDialog(
            onDismissRequest = { bookmarkDialogTarget = null },
            containerColor = p.surface,
            title = { Text("Save Bookmark", color = p.textPrimary) },
            text = {
                OutlinedTextField(
                    value = bmName,
                    onValueChange = { if (it.length <= 48) bmName = it },
                    label = { Text("Bookmark Name") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        val finalName = bmName.trim().ifBlank { bmTarget.label }
                        onAddBookmarkAt(bmTarget.x, bmTarget.y, bmTarget.z, finalName)
                        bookmarkDialogTarget = null
                    },
                ) { Text("Save", color = p.accent, fontWeight = FontWeight.Bold) }
            },
            dismissButton = {
                TextButton(onClick = { bookmarkDialogTarget = null }) { Text("Cancel", color = p.textSecondary) }
            },
        )
    }

    if (showResetConfirm) {
        ConfirmActionDialog(
            title = "Clear Waypoint & Pins?",
            message = "Removes your active GPS waypoint and all custom VItch map pins.",
            confirmLabel = "Clear Map",
            destructive = true,
            onConfirm = {
                onGps("clear_waypoint", 0, "Cleared waypoint")
                onGps("reset", 0, null)
            },
            onDismiss = { showResetConfirm = false },
        )
    }
}

@Composable
private fun MapLayerChip(
    label: String,
    active: Boolean,
    activeBorder: Color = LocalVItchPalette.current.accent,
    onClick: () -> Unit,
) {
    Surface(
        onClick = onClick,
        shape = CircleShape,
        color = if (active) Color(0xFF1F222A) else Color(0xF5141519),
        border = BorderStroke(1.dp, if (active) activeBorder else Color(0xFF2B2D36)),
        shadowElevation = 3.dp,
    ) {
        Text(
            text = label,
            fontSize = 10.5.sp,
            fontWeight = if (active) FontWeight.Bold else FontWeight.Medium,
            color = if (active) Color(0xFFF3F3F6) else Color(0xFFA1A1AD),
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.5.dp),
        )
    }
}

@Composable
private fun MapFabIcon(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    desc: String,
    tint: Color = Color(0xFFF3F3F6),
    highlighted: Boolean = false,
    onClick: () -> Unit,
) {
    Surface(
        onClick = onClick,
        shape = CircleShape,
        color = if (highlighted) Color(0xFF1C231E) else Color(0xF5141519),
        border = BorderStroke(if (highlighted) 1.25.dp else 1.dp, if (highlighted) tint else Color(0xFF2B2D36)),
        shadowElevation = 4.dp,
        modifier = Modifier.size(40.dp),
    ) {
        Box(contentAlignment = Alignment.Center) {
            Icon(icon, contentDescription = desc, tint = tint, modifier = Modifier.size(20.dp))
        }
    }
}

@SuppressLint("SetJavaScriptEnabled")
@Composable
private fun LeonidaPmTilesWebView(
    modifier: Modifier = Modifier,
    reloadNonce: Int = 0,
    onWebViewCreated: (WebView) -> Unit,
    onReady: () -> Unit,
    onError: (String) -> Unit,
    onFollowChanged: (Boolean) -> Unit,
    onPlacesLoaded: (List<MapPlaceEntry>) -> Unit,
    onTapWorld: (Float, Float, Float, String, String, String, Int) -> Unit,
) {
    val context = LocalContext.current
    val mainHandler = remember { Handler(Looper.getMainLooper()) }
    val htmlAsset = remember(context) {
        runCatching { context.assets.open("leonida_map.html").bufferedReader().use { it.readText() } }
            .getOrDefault("<html><body style='background:#0A1220'></body></html>")
    }
    var lastLoadedNonce by remember { mutableIntStateOf(reloadNonce) }

    AndroidView(
        modifier = modifier,
        update = { view ->
            if (lastLoadedNonce != reloadNonce) {
                lastLoadedNonce = reloadNonce
                view.loadDataWithBaseURL("https://vitch.local/", htmlAsset, "text/html", "utf-8", null)
            }
        },
        factory = { ctx ->
            WebView(ctx).apply {
                layoutParams = ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT,
                )
                setBackgroundColor(AndroidColor.parseColor("#0A1220"))
                setLayerType(android.view.View.LAYER_TYPE_HARDWARE, null)
                settings.javaScriptEnabled = true
                settings.domStorageEnabled = true
                settings.mixedContentMode = WebSettings.MIXED_CONTENT_ALWAYS_ALLOW
                settings.cacheMode = WebSettings.LOAD_CACHE_ELSE_NETWORK
                settings.userAgentString =
                    "Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Mobile Safari/537.36"
                webChromeClient = WebChromeClient()
                webViewClient = object : WebViewClient() {
                    override fun onReceivedError(view: WebView?, request: WebResourceRequest?, error: WebResourceError?) {
                        if (request?.isForMainFrame == true) {
                            mainHandler.post { onError(error?.description?.toString() ?: "Map load failed") }
                        }
                    }
                }
                addJavascriptInterface(
                    object {
                        @JavascriptInterface
                        fun onMapReady() {
                            mainHandler.post { onReady() }
                        }

                        @JavascriptInterface
                        fun onMapError(msg: String) {
                            mainHandler.post { onError(msg) }
                        }

                        @JavascriptInterface
                        fun onFollowChanged(locked: Boolean) {
                            mainHandler.post { onFollowChanged(locked) }
                        }

                        @JavascriptInterface
                        fun onPlacesLoaded(jsonStr: String?) {
                            if (jsonStr.isNullOrBlank()) return
                            val parsed = runCatching {
                                val arr = JSONArray(jsonStr)
                                buildList(arr.length()) {
                                    for (i in 0 until arr.length()) {
                                        val o = arr.optJSONObject(i) ?: continue
                                        add(
                                            MapPlaceEntry(
                                                name = o.optString("n"),
                                                category = o.optString("c"),
                                                desc = o.optString("d"),
                                                x = o.optDouble("x").toFloat(),
                                                y = o.optDouble("y").toFloat(),
                                                z = o.optDouble("z", 20.0).toFloat(),
                                                isRobbery = o.optInt("r", 0) == 1,
                                            ),
                                        )
                                    }
                                }
                            }.getOrDefault(emptyList())
                            mainHandler.post { onPlacesLoaded(parsed) }
                        }

                        @JavascriptInterface
                        fun onMapTap(
                            gx: Double,
                            gy: Double,
                            gz: Double,
                            name: String?,
                            category: String?,
                            desc: String?,
                            bmIdx: Int,
                        ) {
                            mainHandler.post {
                                onTapWorld(
                                    gx.toFloat(),
                                    gy.toFloat(),
                                    gz.toFloat(),
                                    name.orEmpty(),
                                    category.orEmpty(),
                                    desc.orEmpty(),
                                    bmIdx,
                                )
                            }
                        }
                    },
                    "AndroidBridge",
                )
                loadDataWithBaseURL("https://vitch.local/", htmlAsset, "text/html", "utf-8", null)
                onWebViewCreated(this)
            }
        },
        onRelease = { view ->
            runCatching {
                view.stopLoading()
                view.removeJavascriptInterface("AndroidBridge")
                view.destroy()
            }
        },
    )
}
