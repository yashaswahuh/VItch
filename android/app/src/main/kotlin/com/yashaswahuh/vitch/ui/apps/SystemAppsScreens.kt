package com.yashaswahuh.vitch.ui.apps

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.KeyboardArrowLeft
import androidx.compose.material.icons.automirrored.rounded.KeyboardArrowRight
import androidx.compose.material.icons.rounded.Apps
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material.icons.rounded.KeyboardArrowUp
import androidx.compose.material.icons.rounded.Smartphone
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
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
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.yashaswahuh.vitch.BuildConfig
import com.yashaswahuh.vitch.data.AppUpdateState
import com.yashaswahuh.vitch.data.ConnectionUiState
import com.yashaswahuh.vitch.data.GameSnapshot
import com.yashaswahuh.vitch.data.SaveBackupItem
import com.yashaswahuh.vitch.ui.components.ActionRow
import com.yashaswahuh.vitch.ui.components.BuiltInWallpapers
import com.yashaswahuh.vitch.ui.components.ConfirmActionDialog
import com.yashaswahuh.vitch.ui.components.DividerLine
import com.yashaswahuh.vitch.ui.components.ExpandableSectionCard
import com.yashaswahuh.vitch.ui.components.PhoneAppShell
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.SurfaceCard
import com.yashaswahuh.vitch.ui.components.TactileSwitchRow
import com.yashaswahuh.vitch.ui.components.bounceClick
import com.yashaswahuh.vitch.ui.components.normalizeWallpaperId
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import com.yashaswahuh.vitch.ui.theme.VItchLightPalettes
import com.yashaswahuh.vitch.ui.theme.VItchPalettes

/** In-Game Phone D-Pad Remote + Stock App Launcher (hosted inside Phone tab). */
@Composable
fun PhoneRemoteContent(
    snapshot: GameSnapshot,
    onRemote: (sub: String, appHex: String) -> Unit,
) {
    val p = LocalVItchPalette.current
    val focusedName = snapshot.phone.homeApps
        .firstOrNull { it.id.equals(snapshot.phone.focusedApp, ignoreCase = true) }
        ?.name
        ?.ifBlank { snapshot.phone.focusedApp }
        ?: snapshot.phone.focusedApp.ifBlank { "Home Grid" }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        // Live Phone State & D-Pad
        item {
            SurfaceCard(accentEdge = true) {
                Column(
                    modifier = Modifier.fillMaxWidth().padding(16.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Column {
                            Text("PHONE REMOTE", style = MaterialTheme.typography.titleSmall, color = p.accent)
                            Text(
                                text = if (snapshot.phone.open) "Focused: $focusedName" else "Phone Closed",
                                style = MaterialTheme.typography.titleMedium,
                                color = p.textPrimary,
                            )
                        }
                        StatusChip(
                            text = if (snapshot.phone.open) "OPEN" else "IDLE",
                            color = if (snapshot.phone.open) p.ok else p.textTertiary,
                        )
                    }

                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Toggle Phone", selected = true, modifier = Modifier.weight(1f)) {
                            onRemote("open", "")
                        }
                        PillToggle("Back / Close", modifier = Modifier.weight(1f)) {
                            onRemote("back", "")
                        }
                    }

                    // Tactile D-Pad Cross (contrast-safe OK button using p.onAccent!)
                    Column(
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        RemotePadKey(Icons.Rounded.KeyboardArrowUp, "Up") { onRemote("up", "") }
                        Row(
                            horizontalArrangement = Arrangement.spacedBy(12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            RemotePadKey(Icons.AutoMirrored.Rounded.KeyboardArrowLeft, "Left") { onRemote("left", "") }
                            Surface(
                                modifier = Modifier
                                    .size(64.dp)
                                    .bounceClick(scaleDown = 0.90f) { onRemote("accept", "") },
                                shape = CircleShape,
                                color = p.accent,
                                border = BorderStroke(1.dp, p.accent),
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Text("OK", fontWeight = FontWeight.Black, fontSize = 15.sp, color = p.onAccent)
                                }
                            }
                            RemotePadKey(Icons.AutoMirrored.Rounded.KeyboardArrowRight, "Right") { onRemote("right", "") }
                        }
                        RemotePadKey(Icons.Rounded.KeyboardArrowDown, "Down") { onRemote("down", "") }
                    }
                }
            }
        }

        // Stock In-Game App Launcher (folded here so no separate stub screen is needed)
        item { SectionLabel("LAUNCH STOCK PHONE APPS (${snapshot.phone.homeApps.size})") }
        if (snapshot.phone.homeApps.isEmpty()) {
            item {
                SurfaceCard {
                    ActionRow(
                        title = "No stock apps reported yet",
                        subtitle = "Press Toggle Phone above to open your in-game phone once.",
                    )
                }
            }
        } else {
            val chunks = snapshot.phone.homeApps.chunked(2)
            items(chunks.size, key = { idx -> "apps_row_${idx}_${chunks[idx].first().id}" }) { rIdx ->
                val pair = chunks[rIdx]
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    pair.forEach { app ->
                        Surface(
                            modifier = Modifier
                                .weight(1f)
                                .bounceClick(scaleDown = 0.95f) { onRemote("open_app", app.id) },
                            shape = RoundedCornerShape(14.dp),
                            color = p.surface,
                            border = BorderStroke(0.75.dp, if (app.badge) p.accent else p.hairline),
                        ) {
                            Row(
                                modifier = Modifier.padding(horizontal = 12.dp, vertical = 12.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                            ) {
                                Icon(
                                    imageVector = if (app.id.equals(snapshot.phone.focusedApp, ignoreCase = true)) Icons.Rounded.Smartphone else Icons.Rounded.Apps,
                                    contentDescription = null,
                                    tint = if (app.badge) p.accent else p.textSecondary,
                                    modifier = Modifier.size(18.dp),
                                )
                                Text(
                                    text = app.name.ifBlank { app.slug.ifBlank { app.id } },
                                    style = MaterialTheme.typography.bodySmall,
                                    fontWeight = FontWeight.SemiBold,
                                    color = p.textPrimary,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                    modifier = Modifier.weight(1f),
                                )
                                if (app.badge) {
                                    Box(modifier = Modifier.size(7.dp).clip(CircleShape).background(p.accent))
                                }
                            }
                        }
                    }
                    if (pair.size == 1) Box(modifier = Modifier.weight(1f))
                }
            }
        }
    }
}

@Composable
private fun RemotePadKey(icon: ImageVector, desc: String, onClick: () -> Unit) {
    val p = LocalVItchPalette.current
    Surface(
        modifier = Modifier
            .size(56.dp)
            .bounceClick(scaleDown = 0.90f, onClick = onClick),
        shape = RoundedCornerShape(16.dp),
        color = p.surfaceElevated,
        border = BorderStroke(0.8.dp, p.hairline),
    ) {
        Box(contentAlignment = Alignment.Center) {
            Icon(icon, contentDescription = desc, tint = p.textPrimary, modifier = Modifier.size(26.dp))
        }
    }
}

/** Companion Settings: Connection, 1:1 PC-Synced Themes (+ Follow PC), Appearance, Safety, About v0.5.0. */
@Composable
fun SettingsScreen(
    connection: ConnectionUiState,
    snapshot: GameSnapshot,
    themeOverride: Int?,
    appearanceMode: Int,
    wallpaperId: String,
    keepScreenAwake: Boolean,
    onAppearanceModeChange: (Int) -> Unit,
    onWallpaperChange: (String) -> Unit,
    onKeepScreenAwakeChange: (Boolean) -> Unit,
    onPickTheme: (Int?) -> Unit,
    onSaveGuardMode: (Int) -> Unit = {},
    saveBackups: List<SaveBackupItem> = emptyList(),
    onAutoBackupToggle: (Boolean) -> Unit = {},
    onRememberOptionsToggle: (Boolean) -> Unit = {},
    onPcSpeedoToggle: (Boolean) -> Unit = {},
    onPcMicroHudToggle: (Boolean) -> Unit = {},
    onSpeedoUnitToggle: (Boolean) -> Unit = {},
    onExportSupportBundle: () -> Unit = {},
    onCreateSaveBackup: () -> Unit = {},
    onRefreshSaveBackups: () -> Unit = {},
    onRestoreSaveBackup: (id: String) -> Unit = {},
    onOpenGuide: () -> Unit,
    updateState: AppUpdateState = AppUpdateState(),
    onCheckUpdates: () -> Unit = {},
    onInstallUpdate: () -> Unit = {},
    onOpenWhatsNew: () -> Unit = {},
    onResetAllVItch: () -> Unit,
    onRefreshAll: () -> Unit,
    onDisconnect: () -> Unit,
    onBack: () -> Unit,
) {
    val p = LocalVItchPalette.current
    val swatches = if (p.isDark) VItchPalettes else VItchLightPalettes
    val normWp = normalizeWallpaperId(wallpaperId)
    var showDisconnectConfirm by remember { mutableStateOf(false) }
    var showPanicConfirm by remember { mutableStateOf(false) }
    var pendingRestoreId by remember { mutableStateOf<String?>(null) }

    val hostDisplay = when {
        connection.hostName.isBlank() -> connection.hostIp
        connection.hostName == connection.hostIp -> connection.hostIp
        else -> "${connection.hostName} · ${connection.hostIp}"
    }

    PhoneAppShell(
        title = "Settings",
        subtitle = "v${BuildConfig.VERSION_NAME}",
        onBack = onBack,
    ) {
        LazyColumn(
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 12.dp, bottom = 36.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            // Connection Card
            item { SectionLabel("CONNECTION") }
            item {
                SurfaceCard(accentEdge = true) {
                    Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Column(modifier = Modifier.weight(1f)) {
                                Text(hostDisplay, style = MaterialTheme.typography.titleMedium, color = p.textPrimary)
                                Text(
                                    text = "Port ${connection.port} · ${snapshot.build.ifBlank { "GTA VI" }}",
                                    fontFamily = FontFamily.Monospace,
                                    fontSize = 11.sp,
                                    color = p.textSecondary,
                                )
                            }
                            StatusChip(if (connection.sseLive) "LIVE" else "RECONNECTING", if (connection.sseLive) p.ok else p.warn)
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                            PillToggle("Force Sync", modifier = Modifier.weight(1f), onClick = onRefreshAll)
                            PillToggle("Disconnect", accentColor = p.danger, modifier = Modifier.weight(1f)) {
                                showDisconnectConfirm = true
                            }
                        }
                    }
                }
            }

            // 1:1 PC-Synced Themes
            item { SectionLabel("THEME") }
            item {
                SurfaceCard {
                    Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(
                                text = if (themeOverride == null) "Following PC Theme (${swatches.getOrElse(snapshot.themeId) { swatches.first() }.name})" else "Custom Theme (also synced to PC)",
                                style = MaterialTheme.typography.bodySmall,
                                color = p.textSecondary,
                            )
                            if (themeOverride != null) {
                                PillToggle("Follow PC") { onPickTheme(null) }
                            }
                        }
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                        ) {
                            swatches.forEach { pal ->
                                val active = (themeOverride ?: snapshot.themeId) == pal.id
                                Column(
                                    modifier = Modifier
                                        .weight(1f)
                                        .clip(RoundedCornerShape(12.dp))
                                        .clickable { onPickTheme(pal.id) }
                                        .padding(vertical = 4.dp),
                                    horizontalAlignment = Alignment.CenterHorizontally,
                                    verticalArrangement = Arrangement.spacedBy(4.dp),
                                ) {
                                    Surface(
                                        shape = CircleShape,
                                        color = pal.accent,
                                        border = BorderStroke(
                                            width = if (active) 2.5.dp else 1.dp,
                                            color = if (active) p.textPrimary else p.hairline,
                                        ),
                                        modifier = Modifier.size(34.dp),
                                    ) {
                                        if (active) {
                                            Box(contentAlignment = Alignment.Center) {
                                                Icon(Icons.Rounded.Check, contentDescription = null, tint = pal.onAccent, modifier = Modifier.size(16.dp))
                                            }
                                        }
                                    }
                                    Text(
                                        text = pal.name,
                                        fontSize = 10.sp,
                                        fontWeight = if (active) FontWeight.Bold else FontWeight.Medium,
                                        color = if (active) p.textPrimary else p.textSecondary,
                                        maxLines = 1,
                                    )
                                }
                            }
                        }
                    }
                }
            }

            // Appearance Mode & Pairing Wallpaper
            item { SectionLabel("DISPLAY") }
            item {
                SurfaceCard {
                    Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        Text("Appearance", style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                            PillToggle("System", selected = appearanceMode == 0, modifier = Modifier.weight(1f)) { onAppearanceModeChange(0) }
                            PillToggle("Dark", selected = appearanceMode == 1, modifier = Modifier.weight(1f)) { onAppearanceModeChange(1) }
                            PillToggle("Light", selected = appearanceMode == 2, modifier = Modifier.weight(1f)) { onAppearanceModeChange(2) }
                        }
                        Spacer(Modifier.height(2.dp))
                        Text("Pairing Screen Backdrop", style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                        LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            items(BuiltInWallpapers, key = { it.id }) { wp ->
                                PillToggle(wp.label, selected = normWp == wp.id) { onWallpaperChange(wp.id) }
                            }
                        }
                    }
                    DividerLine()
                    TactileSwitchRow(
                        title = "Keep Screen Awake",
                        subtitle = "Prevents phone sleep while actively connected to GTA VI",
                        checked = keepScreenAwake,
                        onCheckedChange = onKeepScreenAwakeChange,
                    )
                }
            }

            // PC Overlay & Sync (collapsible so Safety & Diagnostics stays focused)
            item {
                ExpandableSectionCard(
                    title = "PC Overlay & Sync",
                    subtitle = "Speedometer, Status HUD, MPH & Remember Options",
                ) {
                    TactileSwitchRow(
                        title = "Remember Options Across Restarts",
                        subtitle = "Auto-restore safe PC cheats 3s after GTA VI starts",
                        checked = snapshot.safety.rememberOptions,
                        onCheckedChange = onRememberOptionsToggle,
                    )
                    DividerLine()
                    TactileSwitchRow(
                        title = "PC Digital Speedometer",
                        subtitle = "Show RPM/Gear racing cluster on PC while driving",
                        checked = snapshot.safety.showSpeedometer,
                        onCheckedChange = onPcSpeedoToggle,
                    )
                    DividerLine()
                    TactileSwitchRow(
                        title = "PC Status Bar HUD",
                        subtitle = "Show speed, clock & coordinates at bottom-left on PC",
                        checked = snapshot.safety.showMicroHud,
                        onCheckedChange = onPcMicroHudToggle,
                    )
                    DividerLine()
                    TactileSwitchRow(
                        title = "Use MPH Speed Units",
                        subtitle = "Synced 1:1 between PC speedometer & Android deck",
                        checked = snapshot.telemetry.speedoUseMph,
                        onCheckedChange = onSpeedoUnitToggle,
                    )
                }
            }

            // Safety & Diagnostics
            item { SectionLabel("SAFETY & DIAGNOSTICS") }
            item {
                SurfaceCard {
                    Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text("Save Guard Mode", style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                            StatusChip(
                                text = if (snapshot.saveGuard.engaged) "ENGAGED" else "CLEAR",
                                color = if (snapshot.saveGuard.engaged) p.warn else p.ok,
                            )
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                            PillToggle("Unsafe Only", selected = snapshot.saveGuard.mode == 0, modifier = Modifier.weight(1f)) { onSaveGuardMode(0) }
                            PillToggle("Strict", selected = snapshot.saveGuard.mode == 1, modifier = Modifier.weight(1f)) { onSaveGuardMode(1) }
                            PillToggle("Off", selected = snapshot.saveGuard.mode == 2, accentColor = p.warn, modifier = Modifier.weight(0.8f)) { onSaveGuardMode(2) }
                        }
                    }
                    DividerLine()
                    TactileSwitchRow(
                        title = "Auto-Backup Before Mods",
                        subtitle = if (snapshot.safety.sessionAutoBackedUp) "Session backup saved" else "Creates save backup once before first mod",
                        checked = snapshot.safety.autoBackupBeforeMods,
                        onCheckedChange = onAutoBackupToggle,
                    )
                    DividerLine()
                    ActionRow(
                        title = "Reset All VItch Cheats (F8)",
                        subtitle = "Reverts all mods, clears spawned entities & releases Save Guard",
                        trailing = "RESET",
                        trailingColor = p.danger,
                        onClick = { showPanicConfirm = true },
                    )
                    DividerLine()
                    ActionRow(
                        title = "Export Support Bundle",
                        subtitle = "Saves diagnostic zip beside ViceHook.dll on PC",
                        trailing = "EXPORT",
                        trailingColor = p.accent,
                        onClick = onExportSupportBundle,
                    )
                    DividerLine()
                    ActionRow(
                        title = "Complete VItch Guide",
                        subtitle = "12-page manual for every app & PC mod feature",
                        showChevron = true,
                        onClick = onOpenGuide,
                    )
                }
            }

            // Save Backups Manager
            item {
                ExpandableSectionCard(
                    title = "Save Backup Manager",
                    subtitle = "Create & restore GTA VI story save snapshots",
                    badge = if (saveBackups.isNotEmpty()) "${saveBackups.size}" else null,
                ) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Backup Now", selected = true, modifier = Modifier.weight(1.2f), onClick = onCreateSaveBackup)
                        PillToggle("Refresh", modifier = Modifier.weight(0.8f), onClick = onRefreshSaveBackups)
                    }
                    if (saveBackups.isEmpty()) {
                        Text(
                            text = "Tap Refresh to list existing ViceHook backups or Backup Now to snapshot your saves.",
                            style = MaterialTheme.typography.bodySmall,
                            color = p.textSecondary,
                        )
                    } else {
                        saveBackups.take(8).forEach { bk ->
                            SurfaceCard(cornerRadius = 12.dp, color = p.surfaceElevated) {
                                ActionRow(
                                    title = bk.time.ifBlank { bk.id },
                                    subtitle = "${bk.runner.ifBlank { "save" }} · ${bk.bytes / 1024} KB",
                                    trailing = "RESTORE",
                                    trailingColor = p.warn,
                                    onClick = { pendingRestoreId = bk.id },
                                )
                            }
                        }
                    }
                }
            }

            // About Versions & Updates
            item { SectionLabel("ABOUT & UPDATES") }
            item {
                val uriHandler = LocalUriHandler.current
                SurfaceCard {
                    ActionRow("Android Companion", trailing = "v${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})")
                    DividerLine()
                    ActionRow("PC Trainer Mod", trailing = "v${snapshot.version.ifBlank { "0.5.1" }}")
                    DividerLine()
                    ActionRow(
                        title = if (updateState.available) "Install Update (${updateState.latestVersion})" else "Check for Updates",
                        subtitle = if (updateState.downloading) {
                            "Downloading ${(updateState.downloadProgress * 100).toInt()}%..."
                        } else {
                            updateState.statusText
                        },
                        trailing = when {
                            updateState.downloading -> "${(updateState.downloadProgress * 100).toInt()}%"
                            updateState.checking -> "..."
                            updateState.available -> "INSTALL"
                            else -> "CHECK"
                        },
                        trailingColor = if (updateState.available) p.accent else p.textSecondary,
                        onClick = if (updateState.available) onInstallUpdate else onCheckUpdates,
                    )
                    DividerLine()
                    ActionRow(
                        title = "What's New in v${BuildConfig.VERSION_NAME}",
                        subtitle = "View release highlights for this version",
                        showChevron = true,
                        onClick = onOpenWhatsNew,
                    )
                    DividerLine()
                    ActionRow(
                        title = "Join Fluxer Community",
                        subtitle = "fluxer.gg/ATqgp30o",
                        trailing = "OPEN",
                        trailingColor = p.accent,
                        onClick = { uriHandler.openUri("https://fluxer.gg/ATqgp30o") },
                    )
                }
            }
        }
    }

    if (showDisconnectConfirm) {
        ConfirmActionDialog(
            title = "Disconnect from PC?",
            message = "Revokes this device's pairing token and returns to the Pairing Deck.",
            confirmLabel = "Disconnect",
            destructive = true,
            onConfirm = onDisconnect,
            onDismiss = { showDisconnectConfirm = false },
        )
    }

    if (showPanicConfirm) {
        ConfirmActionDialog(
            title = "Reset All VItch Cheats?",
            message = "Executes F8 Sanitize in GTA VI to restore a clean, save-safe game state.",
            confirmLabel = "Reset All (F8)",
            destructive = true,
            onConfirm = onResetAllVItch,
            onDismiss = { showPanicConfirm = false },
        )
    }

    val restoreTarget = pendingRestoreId
    if (restoreTarget != null) {
        ConfirmActionDialog(
            title = "Queue Save Restore?",
            message = "Queues backup $restoreTarget to be restored on your next GTA VI launch. Your current saves are backed up automatically before restoring.",
            confirmLabel = "Queue Restore",
            destructive = true,
            onConfirm = { onRestoreSaveBackup(restoreTarget) },
            onDismiss = { pendingRestoreId = null },
        )
    }
}

@Composable
fun HelpScreen(onBack: () -> Unit) {
    PhoneAppShell(
        title = "Connection Guide",
        subtitle = "LAN Wi-Fi, Hotspot & USB ADB",
        onBack = onBack,
    ) {
        LazyColumn(
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 12.dp, bottom = 36.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            item {
                SurfaceCard(accentEdge = true) {
                    ActionRow(
                        title = "1. Enable Companion Bridge in GTA VI",
                        subtitle = "Press F6 → Settings → Android Phone → Pair Android Phone. A 6-digit one-time code and your PC LAN IP appear in-game.",
                    )
                    DividerLine()
                    ActionRow(
                        title = "2. Same Wi-Fi Network or Hotspot",
                        subtitle = "Ensure your phone and gaming PC share the same LAN/Wi-Fi. Set your Windows network profile to Private and allow TCP 47620 + UDP 47621 through Windows Firewall.",
                    )
                    DividerLine()
                    ActionRow(
                        title = "3. Zero-Latency USB Cable Mode (ADB)",
                        subtitle = "Plug your phone via USB, enable USB Debugging, run:\nadb reverse tcp:47620 tcp:47620\nThen select Use USB (127.0.0.1) in the PC selector.",
                    )
                    DividerLine()
                    ActionRow(
                        title = "4. Security & Privacy",
                        subtitle = "All requests require a 256-bit Bearer token minted from a single-use 6-digit OTP (120s TTL, 5-attempt lockout). Tokens are excluded from Android cloud backups.",
                    )
                }
            }
        }
    }
}
