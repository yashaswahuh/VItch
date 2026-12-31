package com.yashaswahuh.vitch.ui.apps

import android.graphics.BitmapFactory
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.animation.expandVertically
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkVertically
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
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material.icons.rounded.KeyboardArrowUp
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.style.TextOverflow
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AcUnit
import androidx.compose.material.icons.rounded.AccessibilityNew
import androidx.compose.material.icons.rounded.AirlineSeatReclineNormal
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.AutoFixHigh
import androidx.compose.material.icons.rounded.LocalGasStation
import androidx.compose.material.icons.rounded.BlurOn
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.Build
import androidx.compose.material.icons.rounded.Campaign
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.DeleteForever
import androidx.compose.material.icons.rounded.DirectionsCar
import androidx.compose.material.icons.rounded.FlashOn
import androidx.compose.material.icons.rounded.Flight
import androidx.compose.material.icons.rounded.GpsFixed
import androidx.compose.material.icons.rounded.LocalFireDepartment
import androidx.compose.material.icons.rounded.NearMe
import androidx.compose.material.icons.rounded.OpenWith
import androidx.compose.material.icons.rounded.Public
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Shield
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.StarBorder
import androidx.compose.material.icons.rounded.StopCircle
import androidx.compose.material.icons.rounded.Sync
import androidx.compose.material.icons.rounded.TireRepair
import androidx.compose.material.icons.rounded.Whatshot
import androidx.compose.ui.graphics.Color
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.yashaswahuh.vitch.data.GameSnapshot
import com.yashaswahuh.vitch.data.NamedPreset
import com.yashaswahuh.vitch.data.PaintCatalogItem
import com.yashaswahuh.vitch.data.VehicleCatalogItem
import com.yashaswahuh.vitch.data.VehiclePartItem
import com.yashaswahuh.vitch.ui.components.ActionRow
import com.yashaswahuh.vitch.ui.components.ConfirmActionDialog
import com.yashaswahuh.vitch.ui.components.ToggleTile
import com.yashaswahuh.vitch.ui.components.DeckAmbientCanvas
import com.yashaswahuh.vitch.ui.components.DeckWorkspaceHeader
import com.yashaswahuh.vitch.ui.components.DividerLine
import com.yashaswahuh.vitch.ui.components.DragGuardedSlider
import com.yashaswahuh.vitch.ui.components.ExpandableSectionCard
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.SegmentedDeckTabs
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.SurfaceCard
import com.yashaswahuh.vitch.ui.components.TactileSwitchRow
import com.yashaswahuh.vitch.ui.components.bounceClick
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import java.util.Locale

/** Unified Ops Workspace: Garage | Arsenal & Squad | BuckMe Bank */
@Composable
fun OpsWorkspaceScreen(
    subTab: Int,
    onSelectSubTab: (Int) -> Unit,
    sseLive: Boolean,
    snapshot: GameSnapshot,
    vehicles: List<VehicleCatalogItem>,
    handlingPresets: List<NamedPreset> = emptyList(),
    paints: List<PaintCatalogItem> = emptyList(),
    vehicleParts: List<VehiclePartItem> = emptyList(),
    onScanVehicleParts: () -> Unit = {},
    onToggleVehiclePart: (id: Long, name: String) -> Unit = { _, _ -> },
    onRestoreVehicleParts: () -> Unit = {},
    onPaintRgb: (slot: Int, rgb: Int) -> Unit = { _, _ -> },
    onVehicle: (sub: String, idx: Int, label: String?) -> Unit,
    onVehicleToggle: (sub: String, enabled: Boolean) -> Unit,
    onVehicleFloat: (sub: String, value: Float) -> Unit = { _, _ -> },
    onVehiclePlate: (plate: String) -> Unit = {},
    onArsenal: (sub: String, idx: Int, bVal: Boolean, label: String?) -> Unit,
    onArsenalFloat: (sub: String, value: Float) -> Unit = { _, _ -> },
    onSquad: (sub: String, label: String?) -> Unit,
    onDeposit: (sub: String, amount: Long, label: String?) -> Unit,
    onOpenSettings: () -> Unit,
) {
    val p = LocalVItchPalette.current
    var pendingResetKind by remember { mutableStateOf<String?>(null) }

    DeckAmbientCanvas {
        Column(modifier = Modifier.fillMaxSize()) {
            DeckWorkspaceHeader(
                title = "Garage & Gear",
                subtitle = when (subTab) {
                    0 -> "${vehicles.size} vehicles · ${snapshot.garage.size} saved"
                    1 -> "Wanted ${snapshot.telemetry.wanted}★ · ${snapshot.squad.count} squad"
                    else -> "BuckMe Banking"
                },
                sseLive = sseLive,
                trailing = {
                    if (subTab == 0 || subTab == 1) {
                        IconButton(onClick = { pendingResetKind = if (subTab == 0) "vehicle" else "arsenal" }) {
                            Icon(Icons.Rounded.RestartAlt, contentDescription = "Reset Section", tint = p.textSecondary)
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
                tabs = listOf("Garage", "Arsenal", "BuckMe"),
                selectedIndex = subTab.coerceIn(0, 2),
                onSelect = onSelectSubTab,
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
            )

            Box(modifier = Modifier.weight(1f).fillMaxWidth()) {
                when (subTab) {
                    0 -> GarageContent(
                        snapshot = snapshot,
                        vehicles = vehicles,
                        handlingPresets = handlingPresets,
                        paints = paints,
                        vehicleParts = vehicleParts,
                        onScanVehicleParts = onScanVehicleParts,
                        onToggleVehiclePart = onToggleVehiclePart,
                        onRestoreVehicleParts = onRestoreVehicleParts,
                        onPaintRgb = onPaintRgb,
                        onVehicle = onVehicle,
                        onVehicleToggle = onVehicleToggle,
                        onVehicleFloat = onVehicleFloat,
                        onVehiclePlate = onVehiclePlate,
                    )
                    1 -> ArsenalSquadContent(snapshot = snapshot, onArsenal = onArsenal, onArsenalFloat = onArsenalFloat, onSquad = onSquad)
                    else -> BuckMeContent(snapshot = snapshot, onDeposit = onDeposit)
                }
            }
        }
    }

    if (pendingResetKind != null) {
        val isVeh = pendingResetKind == "vehicle"
        ConfirmActionDialog(
            title = if (isVeh) "Reset Vehicle Changes?" else "Reset Arsenal & Squad?",
            message = if (isVeh) {
                "Stops Auto-Drive, resets custom handling, and deletes VItch-spawned vehicles."
            } else {
                "Disables Infinite Ammo / Zero Recoil, clears Wanted heat, and dismisses your active squad."
            },
            confirmLabel = "Reset",
            destructive = true,
            onConfirm = {
                if (isVeh) onVehicle("reset", 0, "Vehicle changes reset")
                else onArsenal("reset", 0, false, "Arsenal & squad reset")
            },
            onDismiss = { pendingResetKind = null },
        )
    }
}

@Composable
private fun GarageContent(
    snapshot: GameSnapshot,
    vehicles: List<VehicleCatalogItem>,
    handlingPresets: List<NamedPreset>,
    paints: List<PaintCatalogItem>,
    vehicleParts: List<VehiclePartItem>,
    onScanVehicleParts: () -> Unit,
    onToggleVehiclePart: (id: Long, name: String) -> Unit,
    onRestoreVehicleParts: () -> Unit,
    onPaintRgb: (slot: Int, rgb: Int) -> Unit,
    onVehicle: (sub: String, idx: Int, label: String?) -> Unit,
    onVehicleToggle: (sub: String, enabled: Boolean) -> Unit,
    onVehicleFloat: (sub: String, value: Float) -> Unit,
    onVehiclePlate: (plate: String) -> Unit,
) {
    val p = LocalVItchPalette.current
    var search by remember { mutableStateOf("") }
    var selectedCategory by remember { mutableStateOf("All") }
    var expandedVehicleIdx by remember { mutableStateOf<Int?>(null) }
    var partSearch by remember { mutableStateOf("") }
    var paintSlot by remember { mutableStateOf(1) }
    var paintTone by remember { mutableStateOf(1) } // 0=Dark, 1=Vibrant, 2=Pastel
    var customHue by remember { mutableStateOf(340f) }
    var plateDraft by remember(snapshot.vehicle.customPlate) { mutableStateOf(snapshot.vehicle.customPlate) }
    var showDeleteCarConfirm by remember { mutableStateOf(false) }

    val categories = remember(vehicles) {
        val unique = vehicles.map { it.category.ifBlank { "Vehicles" } }.distinct()
        listOf("All") + unique
    }
    val quickMatches = remember(vehicles, search) {
        val q = search.trim().lowercase()
        if (q.isEmpty()) emptyList()
        else vehicles.filter { it.name.lowercase().contains(q) || it.id.lowercase().contains(q) || it.category.lowercase().contains(q) }
    }
    val filtered = remember(vehicles, search, selectedCategory) {
        val q = search.trim().lowercase()
        vehicles.filter { v ->
            val catOk = selectedCategory == "All" || v.category.ifBlank { "Vehicles" } == selectedCategory
            val qOk = q.isEmpty() || v.name.lowercase().contains(q) || v.id.lowercase().contains(q) || v.category.lowercase().contains(q)
            catOk && qOk
        }
    }

    LazyColumn(
        modifier = Modifier.fillMaxSize().imePadding(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(11.dp),
    ) {
        // Live Telemetry & Instant Keyfob
        item {
            SurfaceCard(accentEdge = true) {
                Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Column {
                            Text("CURRENT VEHICLE", style = MaterialTheme.typography.titleSmall, color = p.accent)
                            val speedVal = if (snapshot.telemetry.speedoUseMph) (snapshot.telemetry.speedKmh * 0.621371f).toInt() else snapshot.telemetry.speedKmh.toInt()
                            val speedUnit = if (snapshot.telemetry.speedoUseMph) "MPH" else "KM/H"
                            Text(
                                text = if (snapshot.telemetry.inVehicle) "$speedVal $speedUnit" else "ON FOOT",
                                fontFamily = FontFamily.Monospace,
                                fontSize = 30.sp,
                                fontWeight = FontWeight.Black,
                                color = p.textPrimary,
                            )
                        }
                        StatusChip(
                            text = if (snapshot.vehicle.autoDrive) "AUTOPILOT" else if (snapshot.telemetry.inVehicle) "DRIVING" else "PARKED",
                            color = if (snapshot.vehicle.autoDrive) p.accent else if (snapshot.telemetry.inVehicle) p.ok else p.textTertiary,
                        )
                    }

                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        KeyfobBtn("Repair", Icons.Rounded.Build, Modifier.weight(1f)) { onVehicle("repair", 0, "Repaired") }
                        KeyfobBtn("Flip", Icons.Rounded.Sync, Modifier.weight(1f)) { onVehicle("flip", 0, "Flipped") }
                        KeyfobBtn("Boost", Icons.Rounded.Bolt, Modifier.weight(1f)) { onVehicle("boost", 0, "Boosted") }
                        KeyfobBtn("Brake", Icons.Rounded.StopCircle, Modifier.weight(1f)) { onVehicle("stop", 0, "Stopped") }
                    }

                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        if (snapshot.gps.favoriteVehicle.isNotBlank()) {
                            PillToggle(
                                text = "Deliver ${snapshot.gps.favoriteVehicle}",
                                selected = true,
                                modifier = Modifier.weight(1.2f),
                            ) { onVehicle("deliver_favorite", 0, "Delivering favorite") }
                        }
                        PillToggle("Save Current Car", selected = snapshot.gps.favoriteVehicle.isBlank(), modifier = Modifier.weight(0.8f)) {
                            onVehicle("save_garage", 0, "Saved to Garage")
                        }
                    }
                }
            }
        }

        // Essential Vehicle Protection Row (always 1-tap)
        item {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                ToggleTile("Vehicle God", Icons.Rounded.Shield, snapshot.vehicle.godMode, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                    onVehicleToggle("god_mode", !snapshot.vehicle.godMode)
                }
                ToggleTile("Auto-Repair", Icons.Rounded.AutoFixHigh, snapshot.vehicle.autoRepair, accentColor = p.ok, modifier = Modifier.weight(1f)) {
                    onVehicleToggle("auto_repair", !snapshot.vehicle.autoRepair)
                }
            }
        }

        // Instant Top-of-Garage Car Spawn Search (0-scroll spawn)
        if (vehicles.isNotEmpty()) {
            item {
                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    OutlinedTextField(
                        value = search,
                        onValueChange = { search = it },
                        placeholder = { Text("Quick spawn from ${vehicles.size} vehicles...") },
                        leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null, tint = p.textTertiary) },
                        singleLine = true,
                        shape = RoundedCornerShape(14.dp),
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedBorderColor = p.accent,
                            unfocusedBorderColor = p.hairline,
                            focusedContainerColor = p.surface,
                            unfocusedContainerColor = p.surface,
                        ),
                        modifier = Modifier.fillMaxWidth(),
                    )
                    if (search.isNotBlank()) {
                        quickMatches.take(6).forEach { v ->
                            SurfaceCard(cornerRadius = 12.dp, color = p.surfaceElevated) {
                                ActionRow(
                                    title = v.name,
                                    trailing = "SPAWN",
                                    trailingColor = p.accent,
                                    onClick = { onVehicle("spawn", v.idx, "Spawning ${v.name}") },
                                )
                            }
                        }
                    }
                }
            }
        }

        // Collapsible Driving, Autopilot & Cabin
        item {
            ExpandableSectionCard(
                title = "Driving & Cabin",
                subtitle = "Auto-Drive, doors, windows, headlights & siren",
                badge = if (snapshot.vehicle.autoDrive) "AUTOPILOT" else null,
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Drive to WP", selected = snapshot.vehicle.autoDrive, modifier = Modifier.weight(1f)) {
                        onVehicle("autodrive_wp", 0, "Auto-Drive to WP")
                    }
                    PillToggle("Cruise", modifier = Modifier.weight(1f)) {
                        onVehicle("autodrive_cruise", 0, "Auto-Cruise")
                    }
                    PillToggle("Stop", modifier = Modifier.weight(0.8f)) {
                        onVehicle("autodrive_stop", 0, "Stopped Auto-Drive")
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Open Doors", modifier = Modifier.weight(1f)) { onVehicle("doors_open", 0, "Opened doors") }
                    PillToggle("Shut Doors", modifier = Modifier.weight(1f)) { onVehicle("doors_shut", 0, "Shut doors") }
                    PillToggle("Engine", modifier = Modifier.weight(0.9f)) { onVehicle("engine", 0, "Engine started") }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Windows Down", modifier = Modifier.weight(1f)) { onVehicle("windows_down", 0, "Windows rolled down") }
                    PillToggle("Windows Up", modifier = Modifier.weight(1f)) { onVehicle("windows_up", 0, "Windows rolled up") }
                }
                DividerLine()
                Text("HEADLIGHTS", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Auto", selected = snapshot.vehicle.lightsMode == 0, modifier = Modifier.weight(1f)) {
                        onVehicle("lights", 0, "Headlights: Auto")
                    }
                    PillToggle("Forced On", selected = snapshot.vehicle.lightsMode == 1, modifier = Modifier.weight(1f)) {
                        onVehicle("lights", 1, "Headlights: On")
                    }
                    PillToggle("Forced Off", selected = snapshot.vehicle.lightsMode == 2, modifier = Modifier.weight(1f)) {
                        onVehicle("lights", 2, "Headlights: Off")
                    }
                }
                Text("SIREN", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Off", selected = snapshot.vehicle.sirenMode == 0, modifier = Modifier.weight(1f)) {
                        onVehicle("siren", 0, "Siren: Off")
                    }
                    PillToggle("Lights Only", selected = snapshot.vehicle.sirenMode == 1, modifier = Modifier.weight(1f)) {
                        onVehicle("siren", 1, "Siren: Lights Only")
                    }
                    PillToggle("Full Siren", selected = snapshot.vehicle.sirenMode == 2, modifier = Modifier.weight(1f)) {
                        onVehicle("siren", 2, "Siren: Lights + Sound")
                    }
                }
            }
        }

        // Collapsible Vehicle Mods (12 toggles with live active badge)
        item {
            val activeVehMods = listOf(
                snapshot.vehicle.seatbelt,
                snapshot.vehicle.noBurstTyres,
                snapshot.vehicle.nitrous,
                snapshot.vehicle.hornBoost,
                snapshot.vehicle.lowGravity,
                snapshot.vehicle.flyMode,
                snapshot.vehicle.alwaysClean,
                snapshot.vehicle.infiniteFuel,
                snapshot.vehicle.autoFlip,
                snapshot.vehicle.vehJump,
                snapshot.vehicle.doorsLocked,
                snapshot.vehicle.sirenTraffic,
            ).count { it }
            ExpandableSectionCard(
                title = "Vehicle Mods",
                subtitle = "Nitrous, fly, jump, tires, fuel, clean & stunts",
                badge = if (activeVehMods > 0) "$activeVehMods ON" else null,
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Seatbelt", Icons.Rounded.AirlineSeatReclineNormal, snapshot.vehicle.seatbelt, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("seatbelt", !snapshot.vehicle.seatbelt)
                    }
                    ToggleTile("No-Burst Tires", Icons.Rounded.TireRepair, snapshot.vehicle.noBurstTyres, accentColor = p.accentWarm, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("no_burst", !snapshot.vehicle.noBurstTyres)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Nitrous", Icons.Rounded.LocalFireDepartment, snapshot.vehicle.nitrous, accentColor = p.danger, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("nitrous", !snapshot.vehicle.nitrous)
                    }
                    ToggleTile("Horn Boost", Icons.Rounded.Campaign, snapshot.vehicle.hornBoost, accentColor = p.accentWarm, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("horn_boost", !snapshot.vehicle.hornBoost)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Low Gravity", Icons.Rounded.Public, snapshot.vehicle.lowGravity, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("low_gravity", !snapshot.vehicle.lowGravity)
                    }
                    ToggleTile("Vehicle Fly", Icons.Rounded.Flight, snapshot.vehicle.flyMode, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("fly_mode", !snapshot.vehicle.flyMode)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Always Clean", Icons.Rounded.AutoAwesome, snapshot.vehicle.alwaysClean, accentColor = p.ok, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("always_clean", !snapshot.vehicle.alwaysClean)
                    }
                    ToggleTile("Infinite Fuel", Icons.Rounded.LocalGasStation, snapshot.vehicle.infiniteFuel, accentColor = p.accentWarm, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("infinite_fuel", !snapshot.vehicle.infiniteFuel)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Auto-Flip", Icons.Rounded.Sync, snapshot.vehicle.autoFlip, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("auto_flip", !snapshot.vehicle.autoFlip)
                    }
                    ToggleTile("Car Jump", Icons.Rounded.FlashOn, snapshot.vehicle.vehJump, accentColor = p.accentWarm, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("veh_jump", !snapshot.vehicle.vehJump)
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    ToggleTile("Lock Doors", Icons.Rounded.Shield, snapshot.vehicle.doorsLocked, accentColor = p.textSecondary, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("doors_locked", !snapshot.vehicle.doorsLocked)
                    }
                    ToggleTile("Siren Traffic", Icons.Rounded.Campaign, snapshot.vehicle.sirenTraffic, accentColor = p.accent, modifier = Modifier.weight(1f)) {
                        onVehicleToggle("siren_traffic", !snapshot.vehicle.sirenTraffic)
                    }
                }
            }
        }

        // Collapsible Paint, Plate & Handling Studio
        item {
            ExpandableSectionCard(
                title = "Paint, Plate & Handling Studio",
                subtitle = "5-slot paint, armour/siren kit, tuning & plate",
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Full Upgrade", selected = true, modifier = Modifier.weight(1f)) {
                        onVehicle("full_upgrade", 0, "Full Upgrade fitted")
                    }
                    PillToggle(if (snapshot.vehicle.armourInstalled) "Remove Armour" else "Armour Kit", selected = snapshot.vehicle.armourInstalled, modifier = Modifier.weight(1f)) {
                        onVehicle(if (snapshot.vehicle.armourInstalled) "armour_remove" else "armour_install", 0, "Armour updated")
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Police Siren Kit", selected = snapshot.vehicle.sirenKitInstalled, modifier = Modifier.weight(1f)) {
                        onVehicle("siren_kit", 0, "Siren Kit toggled")
                    }
                    PillToggle("Refuel", modifier = Modifier.weight(0.75f)) {
                        onVehicle("refuel", 0, "Refueled 100%")
                    }
                    PillToggle("Unlock", modifier = Modifier.weight(0.75f)) {
                        onVehicle("unlock", 0, "Unlocked")
                    }
                }
                DragGuardedSlider(
                    label = "Engine Power",
                    externalValue = snapshot.vehicle.enginePower,
                    valueRange = 1f..25f,
                    formatValue = { String.format(Locale.US, "%.1fx", it) },
                    onCommit = { onVehicleFloat("set_power", it) },
                )
                DragGuardedSlider(
                    label = "Tire Grip / Downforce",
                    externalValue = snapshot.vehicle.grip,
                    valueRange = 0.2f..4.0f,
                    formatValue = { String.format(Locale.US, "%.2fx", it) },
                    onCommit = { onVehicleFloat("set_grip", it) },
                )
                DragGuardedSlider(
                    label = "Brake Force",
                    externalValue = snapshot.vehicle.brake,
                    valueRange = 0.1f..2.5f,
                    formatValue = { String.format(Locale.US, "%.2f", it) },
                    onCommit = { onVehicleFloat("set_brake", it) },
                )
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Ejector", accentColor = p.danger, modifier = Modifier.weight(0.9f)) {
                        onVehicle("ejector_seat", 0, "Ejector Seat!")
                    }
                    PillToggle("Save Model", selected = true, modifier = Modifier.weight(1.1f)) {
                        onVehicle("save_model_handling", 0, "Saved handling for model")
                    }
                    PillToggle("Reset", modifier = Modifier.weight(0.8f)) {
                        onVehicle("reset_handling", 0, "Stock handling restored")
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Random Look", modifier = Modifier.weight(1f)) {
                        onVehicle("random_look", 0, "Randomized vehicle look")
                    }
                    PillToggle("Set Favorite", modifier = Modifier.weight(1f)) {
                        onVehicle("set_favorite", 0, "Saved as favorite car")
                    }
                    PillToggle("Delete", accentColor = p.danger, modifier = Modifier.weight(0.75f)) {
                        showDeleteCarConfirm = true
                    }
                }
                DividerLine()
                Text("HANDLING PRESETS", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                val presetList = handlingPresets.ifEmpty {
                    listOf(
                        NamedPreset(0, "Stock"),
                        NamedPreset(1, "Drift"),
                        NamedPreset(2, "Grip"),
                        NamedPreset(3, "Rally"),
                        NamedPreset(4, "Super"),
                    )
                }
                presetList.chunked(3).forEach { row ->
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                        row.forEach { hp ->
                            PillToggle(hp.name, selected = snapshot.vehicle.handlingPresetIdx == hp.idx, modifier = Modifier.weight(1f)) {
                                onVehicle("handling_preset", hp.idx, "Handling: ${hp.name}")
                            }
                        }
                        repeat(3 - row.size) { Box(modifier = Modifier.weight(1f)) }
                    }
                }
                DividerLine()
                Text("5-SLOT PAINT STUDIO", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                Row(horizontalArrangement = Arrangement.spacedBy(5.dp), modifier = Modifier.fillMaxWidth()) {
                    listOf(1 to "Body", 2 to "Trim", 3 to "Pearl", 4 to "Slot 4", 5 to "Slot 5").forEach { (slot, lbl) ->
                        PillToggle(lbl, selected = paintSlot == slot, modifier = Modifier.weight(1f)) { paintSlot = slot }
                    }
                }
                val paintSwatches = if (paints.isNotEmpty()) {
                    paints.take(16).map { it.idx to Color((0xFF000000L or (it.rgb and 0xFFFFFFL)).toInt()) }
                } else {
                    listOf(
                        0 to Color(0xFF141418),
                        1 to Color(0xFFF2F2F5),
                        2 to Color(0xFFE53935),
                        3 to Color(0xFFFF3E72),
                        4 to Color(0xFF29B6F6),
                        5 to Color(0xFF43A047),
                        6 to Color(0xFFFFB300),
                        7 to Color(0xFFAB47BC),
                    )
                }
                paintSwatches.chunked(8).forEach { swatchRow ->
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        swatchRow.forEach { (pIdx, swatchColor) ->
                            val picked = paintSlot == 1 && snapshot.vehicle.paintIdx == pIdx
                            Surface(
                                onClick = {
                                    if (paintSlot == 1) {
                                        onVehicle("set_paint", pIdx, "Paint applied")
                                    } else {
                                        val rgbInt = ((swatchColor.red * 255).toInt() shl 16) or
                                            ((swatchColor.green * 255).toInt() shl 8) or
                                            (swatchColor.blue * 255).toInt()
                                        onPaintRgb(paintSlot, rgbInt)
                                    }
                                },
                                shape = CircleShape,
                                color = swatchColor,
                                border = BorderStroke(if (picked) 2.5.dp else 1.5.dp, if (picked) p.accent else p.hairline),
                                modifier = Modifier.size(32.dp),
                            ) {}
                        }
                    }
                }
                val toneSat = when (paintTone) { 0 -> 0.78f; 2 -> 0.42f; else -> 0.88f }
                val toneVal = when (paintTone) { 0 -> 0.45f; 2 -> 0.98f; else -> 0.95f }
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.fillMaxWidth()) {
                    listOf(0 to "Deep", 1 to "Vibrant", 2 to "Pastel").forEach { (tIdx, tLbl) ->
                        PillToggle(tLbl, selected = paintTone == tIdx, modifier = Modifier.weight(1f)) {
                            paintTone = tIdx
                            val s = when (tIdx) { 0 -> 0.78f; 2 -> 0.42f; else -> 0.88f }
                            val v = when (tIdx) { 0 -> 0.45f; 2 -> 0.98f; else -> 0.95f }
                            val c = Color.hsv(customHue, s, v)
                            val rgbInt = ((c.red * 255).toInt() shl 16) or ((c.green * 255).toInt() shl 8) or (c.blue * 255).toInt()
                            onPaintRgb(paintSlot, rgbInt)
                        }
                    }
                }
                DragGuardedSlider(
                    label = "Custom Hue (Slot $paintSlot)",
                    externalValue = customHue,
                    valueRange = 0f..360f,
                    formatValue = { "${it.toInt()}°" },
                    accentColor = Color.hsv(customHue, toneSat, toneVal),
                    onLivePreview = { customHue = it },
                    onCommit = { h ->
                        customHue = h
                        val c = Color.hsv(h, toneSat, toneVal)
                        val rgbInt = ((c.red * 255).toInt() shl 16) or ((c.green * 255).toInt() shl 8) or (c.blue * 255).toInt()
                        onPaintRgb(paintSlot, rgbInt)
                    },
                )
                Row(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier.fillMaxWidth(),
                ) {
                    OutlinedTextField(
                        value = plateDraft,
                        onValueChange = { plateDraft = it.uppercase().take(8) },
                        singleLine = true,
                        label = { Text("License Plate") },
                        shape = RoundedCornerShape(12.dp),
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedBorderColor = p.accent,
                            unfocusedBorderColor = p.hairline,
                        ),
                        modifier = Modifier.weight(1f),
                    )
                    PillToggle("Set Plate", selected = true) {
                        val clean = plateDraft.trim().take(8)
                        if (clean.isNotEmpty()) onVehiclePlate(clean)
                    }
                }
            }
        }

        // Live Vehicle Mod Shop (compatible parts for current car)
        item {
            ExpandableSectionCard(
                title = "Live Mod Shop",
                subtitle = "Install or remove spoilers, rims, neon, liveries & upgrades",
                badge = if (vehicleParts.isNotEmpty()) "${vehicleParts.size}" else null,
            ) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle("Scan Current Car", selected = true, modifier = Modifier.weight(1.2f)) { onScanVehicleParts() }
                    PillToggle("Restore Stock", modifier = Modifier.weight(1f)) { onRestoreVehicleParts() }
                }
                if (vehicleParts.isNotEmpty()) {
                    OutlinedTextField(
                        value = partSearch,
                        onValueChange = { partSearch = it },
                        placeholder = { Text("Filter ${vehicleParts.size} compatible parts...") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth(),
                        shape = RoundedCornerShape(12.dp),
                    )
                    val matchingParts = remember(vehicleParts, partSearch) {
                        val q = partSearch.trim().lowercase()
                        if (q.isEmpty()) vehicleParts else vehicleParts.filter { it.name.lowercase().contains(q) }
                    }
                    val shownParts = remember(matchingParts) { matchingParts.take(30) }
                    if (matchingParts.size > shownParts.size) {
                        Text(
                            text = "Showing ${shownParts.size} of ${matchingParts.size} parts — type above to filter",
                            style = MaterialTheme.typography.bodySmall,
                            color = p.textTertiary,
                        )
                    }
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        shownParts.forEach { pt ->
                            SurfaceCard(
                                cornerRadius = 12.dp,
                                color = p.surfaceElevated,
                                borderColor = if (pt.installed) p.ok else p.hairline,
                            ) {
                                ActionRow(
                                    title = pt.name,
                                    trailing = if (pt.installed) "FITTED" else "INSTALL",
                                    trailingColor = if (pt.installed) p.ok else p.accent,
                                    onClick = { onToggleVehiclePart(pt.id, pt.name) },
                                )
                            }
                        }
                    }
                }
            }
        }

        // Saved Garage Builds (true lazy items)
        if (snapshot.garage.isNotEmpty()) {
            item { SectionLabel("SAVED GARAGE (${snapshot.garage.size})") }
            items(snapshot.garage, key = { "gar_${it.idx}_${it.name}" }) { item ->
                SurfaceCard(cornerRadius = 14.dp) {
                    ActionRow(
                        title = item.name,
                        trailing = "DELIVER",
                        trailingColor = p.accent,
                        showChevron = true,
                        onClick = { onVehicle("spawn_garage", item.idx, "Delivering ${item.name}") },
                    )
                }
            }
        }

        // Full Categorized & Searchable Showroom (1:1 PC categories + on-demand vehicle preview dropdown)
        item { SectionLabel("SHOWROOM (${filtered.size} / ${vehicles.size})") }
        if (categories.size > 2) {
            item {
                LazyRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    items(categories, key = { "vcat_$it" }) { cat ->
                        PillToggle(
                            text = cat,
                            selected = selectedCategory == cat,
                        ) {
                            selectedCategory = cat
                            expandedVehicleIdx = null
                        }
                    }
                }
            }
        }
        item {
            OutlinedTextField(
                value = search,
                onValueChange = { search = it },
                placeholder = { Text("Search all ${vehicles.size} GTA VI & add-on vehicles...") },
                leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null, modifier = Modifier.size(18.dp)) },
                trailingIcon = if (search.isNotEmpty()) {
                    {
                        IconButton(onClick = { search = "" }) {
                            Icon(Icons.Rounded.Close, contentDescription = "Clear search", modifier = Modifier.size(18.dp))
                        }
                    }
                } else null,
                singleLine = true,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(14.dp),
                colors = OutlinedTextFieldDefaults.colors(
                    focusedBorderColor = p.accent,
                    unfocusedBorderColor = p.hairline,
                    focusedContainerColor = p.surface,
                    unfocusedContainerColor = p.surface,
                ),
            )
        }

        if (filtered.isEmpty()) {
            item {
                SurfaceCard {
                    ActionRow(
                        title = if (vehicles.isEmpty()) "Catalog syncing..." else "No matching vehicles",
                        subtitle = if (vehicles.isEmpty()) "Vehicle list loads automatically once connected." else "Try a different model name or category.",
                    )
                }
            }
        } else {
            items(filtered, key = { "veh_${it.idx}" }) { v ->
                val isExpanded = expandedVehicleIdx == v.idx
                ShowroomVehicleRow(
                    vehicle = v,
                    expanded = isExpanded,
                    onToggleExpand = {
                        expandedVehicleIdx = if (isExpanded) null else v.idx
                    },
                    onSpawn = { onVehicle("spawn", v.idx, "Spawning ${v.name}") },
                )
            }
        }
    }

    if (showDeleteCarConfirm) {
        ConfirmActionDialog(
            title = "Delete Current Vehicle?",
            message = "Removes the vehicle you are currently inside from the world.",
            confirmLabel = "Delete Vehicle",
            destructive = true,
            onConfirm = { onVehicle("delete_current", 0, "Deleted vehicle") },
            onDismiss = { showDeleteCarConfirm = false },
        )
    }
}

private data class VehiclePreviewResult(
    val bitmap: ImageBitmap? = null,
    val wikiTitle: String = "",
    val loaded: Boolean = false,
)

private object VehicleWikiCache {
    private val cache = object : LinkedHashMap<String, VehiclePreviewResult>(32, 0.75f, true) {
        override fun removeEldestEntry(eldest: MutableMap.MutableEntry<String, VehiclePreviewResult>?): Boolean = size > 32
    }

    @Synchronized
    fun peek(key: String): VehiclePreviewResult? = cache[key]

    @Synchronized
    private fun put(key: String, value: VehiclePreviewResult) {
        cache[key] = value
    }

    suspend fun fetch(name: String): VehiclePreviewResult = withContext(Dispatchers.IO) {
        val key = name.trim().lowercase(Locale.US)
        peek(key)?.let { return@withContext it }

        fun queryWiki(searchTerm: String): Pair<String, String>? {
            return try {
                val q = URLEncoder.encode(searchTerm, "UTF-8")
                val url = URL("https://gta.fandom.com/api.php?action=query&generator=search&gsrsearch=$q&gsrlimit=1&prop=pageimages&pithumbsize=512&format=json")
                val conn = (url.openConnection() as HttpURLConnection).apply {
                    connectTimeout = 4500
                    readTimeout = 4500
                    setRequestProperty("User-Agent", "VItchCompanion/0.5.1")
                }
                val body = conn.inputStream.bufferedReader().use { it.readText() }
                conn.disconnect()
                val pages = JSONObject(body).optJSONObject("query")?.optJSONObject("pages") ?: return null
                val keys = pages.keys()
                while (keys.hasNext()) {
                    val page = pages.optJSONObject(keys.next()) ?: continue
                    val thumb = page.optJSONObject("thumbnail")?.optString("source").orEmpty()
                    if (thumb.isNotBlank()) return page.optString("title", "") to thumb
                }
                null
            } catch (_: Throwable) {
                null
            }
        }

        val hit = queryWiki("$name GTA VI") ?: queryWiki("$name vehicle")
        var bmp: ImageBitmap? = null
        if (hit != null) {
            try {
                val conn = (URL(hit.second).openConnection() as HttpURLConnection).apply {
                    connectTimeout = 5000
                    readTimeout = 5000
                    setRequestProperty("User-Agent", "VItchCompanion/0.5.1")
                }
                val bytes = conn.inputStream.use { it.readBytes() }
                conn.disconnect()
                bmp = BitmapFactory.decodeByteArray(bytes, 0, bytes.size)?.asImageBitmap()
            } catch (_: Throwable) {}
        }
        val res = VehiclePreviewResult(bitmap = bmp, wikiTitle = hit?.first.orEmpty(), loaded = true)
        put(key, res)
        res
    }
}

@Composable
private fun ShowroomVehicleRow(
    vehicle: VehicleCatalogItem,
    expanded: Boolean,
    onToggleExpand: () -> Unit,
    onSpawn: () -> Unit,
) {
    val p = LocalVItchPalette.current
    val haptic = LocalHapticFeedback.current
    var preview by remember(vehicle.name) {
        mutableStateOf(VehicleWikiCache.peek(vehicle.name.trim().lowercase(Locale.US)) ?: VehiclePreviewResult())
    }

    LaunchedEffect(expanded, vehicle.name) {
        if (expanded && !preview.loaded) {
            preview = VehicleWikiCache.fetch(vehicle.name)
        }
    }

    SurfaceCard(
        cornerRadius = 14.dp,
        borderColor = if (expanded) p.accent.copy(alpha = 0.6f) else p.hairline,
    ) {
        Column {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clickable {
                        haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                        onToggleExpand()
                    }
                    .padding(horizontal = 14.dp, vertical = 11.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = vehicle.name,
                        style = MaterialTheme.typography.titleMedium,
                        color = p.textPrimary,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    if (vehicle.category.isNotBlank()) {
                        Text(
                            text = vehicle.category + if (vehicle.addon) " · Add-On" else "",
                            style = MaterialTheme.typography.bodySmall,
                            color = p.textSecondary,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
                Icon(
                    imageVector = if (expanded) Icons.Rounded.KeyboardArrowUp else Icons.Rounded.KeyboardArrowDown,
                    contentDescription = if (expanded) "Collapse" else "Details",
                    tint = p.textTertiary,
                    modifier = Modifier.size(18.dp),
                )
                PillToggle(
                    text = "SPAWN",
                    selected = false,
                    accentColor = p.accent,
                    onClick = onSpawn,
                )
            }

            AnimatedVisibility(
                visible = expanded,
                enter = expandVertically(tween(100, easing = FastOutSlowInEasing)) + fadeIn(tween(80)),
                exit = shrinkVertically(tween(85, easing = FastOutSlowInEasing)) + fadeOut(tween(65)),
            ) {
                Column(
                    modifier = Modifier.padding(start = 14.dp, end = 14.dp, bottom = 14.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    DividerLine()
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .aspectRatio(16f / 9f)
                            .clip(RoundedCornerShape(12.dp))
                            .background(p.surfaceElevated),
                        contentAlignment = Alignment.Center,
                    ) {
                        val bmp = preview.bitmap
                        when {
                            !preview.loaded -> {
                                CircularProgressIndicator(
                                    modifier = Modifier.size(22.dp),
                                    strokeWidth = 2.dp,
                                    color = p.accent,
                                )
                            }
                            bmp != null -> {
                                Image(
                                    bitmap = bmp,
                                    contentDescription = vehicle.name,
                                    contentScale = ContentScale.Crop,
                                    modifier = Modifier.fillMaxSize(),
                                )
                            }
                            else -> {
                                Column(
                                    horizontalAlignment = Alignment.CenterHorizontally,
                                    verticalArrangement = Arrangement.spacedBy(4.dp),
                                ) {
                                    Icon(Icons.Rounded.DirectionsCar, contentDescription = null, tint = p.textTertiary, modifier = Modifier.size(28.dp))
                                    Text("No online preview image", style = MaterialTheme.typography.bodySmall, color = p.textTertiary)
                                }
                            }
                        }
                    }

                    Row(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        if (vehicle.category.isNotBlank()) {
                            StatusChip(text = vehicle.category.uppercase(), color = p.accent)
                        }
                        if (vehicle.id.isNotBlank()) {
                            StatusChip(text = vehicle.id, color = p.textSecondary)
                        }
                        StatusChip(
                            text = if (vehicle.addon) "ADD-ON" else "GTA VI",
                            color = if (vehicle.addon) p.accentWarm else p.ok,
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun KeyfobBtn(label: String, icon: ImageVector, modifier: Modifier = Modifier, onClick: () -> Unit) {
    val p = LocalVItchPalette.current
    Surface(
        modifier = modifier.bounceClick(scaleDown = 0.92f, onClick = onClick),
        shape = RoundedCornerShape(13.dp),
        color = p.surfaceElevated,
        border = BorderStroke(0.7.dp, p.hairline),
    ) {
        Column(
            modifier = Modifier.padding(vertical = 10.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            Icon(icon, contentDescription = label, tint = p.accent, modifier = Modifier.size(19.dp))
            Text(label, style = MaterialTheme.typography.labelMedium, color = p.textPrimary)
        }
    }
}

@Composable
private fun ArsenalSquadContent(
    snapshot: GameSnapshot,
    onArsenal: (sub: String, idx: Int, bVal: Boolean, label: String?) -> Unit,
    onArsenalFloat: (sub: String, value: Float) -> Unit,
    onSquad: (sub: String, label: String?) -> Unit,
) {
    val p = LocalVItchPalette.current
    val haptic = LocalHapticFeedback.current
    var showChaosConfirm by remember { mutableStateOf(false) }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(11.dp),
    ) {
        // Interactive 5-Star Heat Card
        item {
            SurfaceCard(accentEdge = true) {
                Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text("WANTED LEVEL", style = MaterialTheme.typography.titleSmall, color = p.accent)
                        StatusChip(
                            text = if (snapshot.telemetry.wanted > 0) "${snapshot.telemetry.wanted} STARS" else "CLEAR",
                            color = if (snapshot.telemetry.wanted > 0) p.warn else p.ok,
                        )
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceEvenly,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        for (star in 1..5) {
                            val lit = star <= snapshot.telemetry.wanted
                            Icon(
                                imageVector = if (lit) Icons.Rounded.Star else Icons.Rounded.StarBorder,
                                contentDescription = "Set $star Stars",
                                tint = if (lit) p.warn else p.textTertiary,
                                modifier = Modifier
                                    .size(34.dp)
                                    .clip(CircleShape)
                                    .clickable {
                                        haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                        val next = if (lit && star == snapshot.telemetry.wanted) 0 else star
                                        onArsenal("set_wanted", next, false, if (next == 0) "Cleared wanted" else "Wanted $next★")
                                    }
                                    .padding(3.dp),
                            )
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Clear Heat", selected = snapshot.telemetry.wanted > 0, modifier = Modifier.weight(1f)) {
                            onArsenal("wanted_clear", 0, false, "Cleared wanted & heat")
                        }
                        PillToggle("+1 Star", modifier = Modifier.weight(1f)) {
                            onArsenal("wanted_up", 0, false, "Raised wanted")
                        }
                    }
                }
            }
        }

        item { SectionLabel("WEAPONS & AMMO") }
        item {
            SurfaceCard {
                TactileSwitchRow(
                    title = "Infinite Ammo",
                    subtitle = "Unlimited reserves across all equipped weapons",
                    checked = snapshot.arsenal.infiniteAmmo,
                    onCheckedChange = { onArsenal("infinite_ammo", 0, it, null) },
                )
                DividerLine()
                TactileSwitchRow(
                    title = "Zero Recoil (Sticky)",
                    subtitle = "No recoil across all weapons",
                    checked = snapshot.arsenal.zeroRecoil,
                    onCheckedChange = { onArsenal("zero_recoil", 0, it, null) },
                )
                DividerLine()
                TactileSwitchRow(
                    title = "Infinite Clip",
                    subtitle = "Never reload while firing",
                    checked = snapshot.arsenal.infiniteClip,
                    onCheckedChange = { onArsenal("infinite_clip", 0, it, null) },
                )
                DividerLine()
                TactileSwitchRow(
                    title = "One-Shot Kill",
                    subtitle = "Instant takedown on hit",
                    checked = snapshot.arsenal.oneShotKill,
                    onCheckedChange = { onArsenal("one_shot", 0, it, null) },
                )
                DividerLine()
                TactileSwitchRow(
                    title = "Aim Assist (Soft Lock)",
                    subtitle = "Redirects aimed shots inside FOV circle",
                    checked = snapshot.arsenal.aimAssist,
                    onCheckedChange = { onArsenal("aim_assist", 0, it, null) },
                )
                if (snapshot.arsenal.aimAssist) {
                    DividerLine()
                    TactileSwitchRow(
                        title = "Headshot Priority",
                        subtitle = "Bias soft lock toward head bone",
                        checked = snapshot.arsenal.aimAssistHeadshot,
                        onCheckedChange = { onArsenal("aim_assist_headshot", 0, it, null) },
                    )
                    DragGuardedSlider(
                        label = "Aim Assist FOV",
                        externalValue = snapshot.arsenal.aimAssistFov,
                        valueRange = 0.05f..0.40f,
                        formatValue = { "${(it * 100).toInt()}%" },
                        onCommit = { onArsenalFloat("aim_assist_fov", it) },
                        modifier = Modifier.padding(horizontal = 14.dp, vertical = 4.dp),
                    )
                }
                DividerLine()
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Tactical Kit", selected = true, modifier = Modifier.weight(1f)) {
                            onArsenal("tactical", 0, false, "Tactical loadout equipped")
                        }
                        PillToggle("All Combat", modifier = Modifier.weight(1f)) {
                            onArsenal("combat", 0, false, "Equipping combat arsenal")
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Street", modifier = Modifier.weight(1f)) { onArsenal("preset_loadout", 0, false, "Street kit") }
                        PillToggle("Stealth", modifier = Modifier.weight(1f)) { onArsenal("preset_loadout", 1, false, "Stealth kit") }
                        PillToggle("Heavy", modifier = Modifier.weight(1f)) { onArsenal("preset_loadout", 2, false, "Heavy kit") }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Refill Ammo", modifier = Modifier.weight(1f)) {
                            onArsenal("refill_ammo", 0, false, "Refilled ammo")
                        }
                        PillToggle("Save Loadout", modifier = Modifier.weight(1f)) {
                            onArsenal("save_loadout", 0, false, "Saved loadout")
                        }
                        PillToggle("Unfreeze", modifier = Modifier.weight(0.85f)) {
                            onArsenal("cleanup_frozen", 0, false, "Released frozen entities")
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Empty Ammo", accentColor = p.warn, modifier = Modifier.weight(1f)) {
                            onArsenal("remove_ammo", 0, false, "Emptied ammo")
                        }
                    }
                }
            }
        }

        item { SectionLabel("10-MODE GUN LAB") }
        item {
            val modes = listOf(
                Triple("Normal", Icons.Rounded.GpsFixed, p.textSecondary),
                Triple("Explosive", Icons.Rounded.Whatshot, p.danger),
                Triple("Teleport", Icons.Rounded.NearMe, Color(0xFF4DA8F0)),
                Triple("Delete", Icons.Rounded.DeleteForever, p.warn),
                Triple("Push", Icons.Rounded.OpenWith, Color(0xFF3CC4B2)),
                Triple("Freeze", Icons.Rounded.AcUnit, Color(0xFF7AD7F0)),
                Triple("Ignite", Icons.Rounded.LocalFireDepartment, p.accentWarm),
                Triple("Gravity", Icons.Rounded.BlurOn, Color(0xFF9C7CF2)),
                Triple("Vehicle Gun", Icons.Rounded.DirectionsCar, p.accent),
                Triple("Ragdoll Gun", Icons.Rounded.AccessibilityNew, p.ok),
            )
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                modes.chunked(2).forEachIndexed { rIdx, row ->
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        row.forEachIndexed { cIdx, (label, icon, tint) ->
                            val modeIdx = rIdx * 2 + cIdx
                            val isSelected = snapshot.arsenal.gunMode == modeIdx
                            ToggleTile(
                                title = label,
                                subtitle = if (isSelected) "Equipped" else "Tap to select",
                                icon = icon,
                                active = isSelected,
                                accentColor = if (modeIdx == 0) p.accent else tint,
                                modifier = Modifier.weight(1f),
                            ) {
                                onArsenal("gun_mode", modeIdx, false, "Gun Mode: $label")
                            }
                        }
                    }
                }
            }
        }

        if (snapshot.loadouts.isNotEmpty()) {
            item { SectionLabel("SAVED LOADOUTS (${snapshot.loadouts.size})") }
            items(snapshot.loadouts, key = { "lo_${it.idx}_${it.name}" }) { lo ->
                SurfaceCard(cornerRadius = 14.dp) {
                    ActionRow(
                        title = lo.name,
                        trailing = "EQUIP",
                        trailingColor = p.accent,
                        showChevron = true,
                        onClick = { onArsenal("saved_loadout", lo.idx, false, "Equipped ${lo.name}") },
                    )
                }
            }
        }

        item { SectionLabel("BODYGUARD SQUAD (${snapshot.squad.count} ACTIVE)") }
        item {
            SurfaceCard {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Deploy Guard", selected = true, modifier = Modifier.weight(1f)) {
                            onSquad("spawn_guard", "Deploying bodyguard")
                        }
                        PillToggle("Escort Convoy", modifier = Modifier.weight(1f)) {
                            onSquad("spawn_convoy", "Deploying escort convoy")
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Rally Squad", modifier = Modifier.weight(1f)) {
                            onSquad("warp", "Rallied squad")
                        }
                        PillToggle("Heal Squad", modifier = Modifier.weight(1f)) {
                            onSquad("heal", "Healed squad")
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Dismiss All", modifier = Modifier.weight(1f)) {
                            onSquad("dismiss", "Squad dismissed")
                        }
                        PillToggle("Clear Area Chaos", accentColor = p.danger, modifier = Modifier.weight(1f)) {
                            showChaosConfirm = true
                        }
                    }
                }
            }
        }
    }

    if (showChaosConfirm) {
        ConfirmActionDialog(
            title = "Clear Area Chaos?",
            message = "Removes nearby wrecked vehicles, fires, and hostile clutter around your player.",
            confirmLabel = "Clear Area",
            destructive = true,
            onConfirm = { onSquad("clear_chaos", "Cleared area chaos") },
            onDismiss = { showChaosConfirm = false },
        )
    }
}
