package com.yashaswahuh.vitch.ui.home

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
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
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AccessibilityNew
import androidx.compose.material.icons.rounded.Air
import androidx.compose.material.icons.rounded.ArrowUpward
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.Build
import androidx.compose.material.icons.rounded.Call
import androidx.compose.material.icons.rounded.CallEnd
import androidx.compose.material.icons.rounded.CameraAlt
import androidx.compose.material.icons.rounded.DirectionsCar
import androidx.compose.material.icons.rounded.Favorite
import androidx.compose.material.icons.rounded.GpsFixed
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.Healing
import androidx.compose.material.icons.rounded.LocalPolice
import androidx.compose.material.icons.rounded.NearMe
import androidx.compose.material.icons.rounded.Policy
import androidx.compose.material.icons.rounded.PowerSettingsNew
import androidx.compose.material.icons.rounded.Radio
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Shield
import androidx.compose.material.icons.rounded.SkipNext
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.StarBorder
import androidx.compose.material.icons.rounded.VideocamOff
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material.icons.rounded.Water
import androidx.compose.material.icons.rounded.WbCloudy
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.yashaswahuh.vitch.R
import com.yashaswahuh.vitch.data.ConnectionUiState
import com.yashaswahuh.vitch.data.GameSnapshot
import com.yashaswahuh.vitch.data.WeatherPreset
import com.yashaswahuh.vitch.ui.components.ConfirmActionDialog
import com.yashaswahuh.vitch.ui.components.DeckAmbientCanvas
import com.yashaswahuh.vitch.ui.components.DividerLine
import com.yashaswahuh.vitch.ui.components.DragGuardedSlider
import com.yashaswahuh.vitch.ui.components.ExpandableSectionCard
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.SurfaceCard
import com.yashaswahuh.vitch.ui.components.ToggleTile
import com.yashaswahuh.vitch.ui.components.bounceClick
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import com.yashaswahuh.vitch.ui.theme.contrastTextOn
import java.util.Locale

enum class DeckTab(val id: Int, val label: String) {
    Command(0, "Command"),
    Map(1, "Map"),
    Ops(2, "Ops"),
    World(3, "World"),
    Phone(4, "Phone"),
}

/**
 * Primary Command Deck landing screen:
 * Real live telemetry (HP, interactive 5-star heat, Save Guard, real clock & active weather preset,
 * vehicle speed & coords), contextual Call / Radio bar, 2-col instant cheat tiles, and quick ops.
 */
@Composable
fun CommandDeckScreen(
    connection: ConnectionUiState,
    snapshot: GameSnapshot,
    weathers: List<WeatherPreset>,
    onQuickAction: (sub: String, feedback: String?) -> Unit,
    onQuickFloat: (sub: String, value: Float) -> Unit = { _, _ -> },
    onApplyPreset: (preset: String, label: String) -> Unit = { _, _ -> },
    onToggleSpeedoUnit: (useMph: Boolean) -> Unit = {},
    onRunFavorite: (idx: Int, label: String) -> Unit = { _, _ -> },
    onCameraView: (mode: Int) -> Unit = {},
    onGiveArmour: () -> Unit,
    onRefillAmmo: () -> Unit,
    onSetWanted: (level: Int) -> Unit,
    onSetInfiniteAmmo: (enabled: Boolean) -> Unit,
    onRadioSkip: () -> Unit,
    onCallAction: (sub: String) -> Unit,
    onJumpTab: (DeckTab, Int) -> Unit,
    onCapturePhoto: () -> Unit,
    onOpenSettings: () -> Unit,
    onResetEverything: () -> Unit,
) {
    val p = LocalVItchPalette.current
    val haptic = LocalHapticFeedback.current
    var showPanicConfirm by remember { mutableStateOf(false) }

    val hpMax = snapshot.telemetry.maxHealth.coerceAtLeast(100)
    val hpFrac = (snapshot.telemetry.health.toFloat() / hpMax.toFloat()).coerceIn(0f, 1f)
    val animHpFrac by animateFloatAsState(targetValue = hpFrac.coerceAtLeast(0.03f), animationSpec = tween(260), label = "HpBar")
    val hpPct = (hpFrac * 100f).toInt()
    val clockStr = String.format(Locale.US, "%02d:%02d", snapshot.telemetry.hour, snapshot.telemetry.minute)
    val activeWeatherName = when {
        snapshot.toggles.snowActive -> "Snow ${(snapshot.toggles.snowLevel * 100).toInt()}%"
        snapshot.toggles.rainActive -> "Rain ${(snapshot.toggles.rainIntensity * 100).toInt()}%"
        snapshot.toggles.weatherLocked -> weathers.firstOrNull { it.idx == snapshot.toggles.selectedWeatherIdx }?.name ?: "Locked"
        else -> "Auto"
    }

    DeckAmbientCanvas {
        LazyColumn(
            modifier = Modifier.fillMaxSize().statusBarsPadding(),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 104.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            if (snapshot.fitness.modelSwapped) {
                item {
                    SurfaceCard(accentEdge = true, color = p.surfaceElevated) {
                        Column(
                            modifier = Modifier.fillMaxWidth().padding(14.dp),
                            verticalArrangement = Arrangement.spacedBy(8.dp),
                        ) {
                            Text(
                                text = "Swapped Model: ${snapshot.fitness.activeModelName.ifBlank { "Custom" }}",
                                style = MaterialTheme.typography.titleSmall,
                                color = p.warn,
                            )
                            PillToggle(
                                text = "Restore Original Character",
                                selected = true,
                                accentColor = p.warn,
                                modifier = Modifier.fillMaxWidth(),
                            ) {
                                onQuickAction("restore_lead", "Restoring character")
                            }
                        }
                    }
                }
            }

            // 1. Clean Top Header with Real VItch Logo + Live Sync Pill + Settings
            item {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(top = 10.dp, bottom = 2.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        Image(
                            painter = painterResource(id = R.drawable.vitch_logo),
                            contentDescription = "VItch",
                            contentScale = ContentScale.Fit,
                            modifier = Modifier.height(28.dp),
                        )
                        StatusChip(
                            text = when {
                                connection.demoMode -> "PREVIEW"
                                connection.sseLive && connection.pingMs != null -> "LIVE · ${connection.pingMs}ms"
                                connection.sseLive -> "LIVE"
                                else -> "SYNC"
                            },
                            color = when {
                                connection.demoMode -> p.accent
                                connection.sseLive -> p.ok
                                else -> p.warn
                            },
                        )
                    }
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        Text(
                            text = connection.hostName.ifBlank { connection.hostIp },
                            style = MaterialTheme.typography.bodySmall,
                            color = p.textSecondary,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                        Surface(
                            onClick = onOpenSettings,
                            shape = CircleShape,
                            color = p.surfaceElevated,
                            border = BorderStroke(0.75.dp, p.hairline),
                            modifier = Modifier.size(38.dp),
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(Icons.Rounded.Settings, contentDescription = "Settings", tint = p.textPrimary, modifier = Modifier.size(19.dp))
                            }
                        }
                    }
                }
            }

            // 2. Hero Live Telemetry & Heat Card
            item {
                SurfaceCard(accentEdge = true) {
                    Column(
                        modifier = Modifier.padding(16.dp),
                        verticalArrangement = Arrangement.spacedBy(14.dp),
                    ) {
                        // Top row: Clock + Real Weather + Save Guard
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(10.dp),
                            ) {
                                Text(
                                    text = clockStr,
                                    fontFamily = FontFamily.Monospace,
                                    fontSize = 30.sp,
                                    fontWeight = FontWeight.Black,
                                    color = p.textPrimary,
                                )
                                Column {
                                    Row(
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(4.dp),
                                    ) {
                                        Icon(Icons.Rounded.WbCloudy, contentDescription = null, tint = p.accentWarm, modifier = Modifier.size(14.dp))
                                        Text(activeWeatherName, style = MaterialTheme.typography.labelMedium, color = p.textPrimary)
                                    }
                                    Text(
                                        text = if (snapshot.telemetry.valid) {
                                            String.format(Locale.US, "X %.0f · Y %.0f", snapshot.telemetry.x, snapshot.telemetry.y)
                                        } else {
                                            "Waiting for gameplay"
                                        },
                                        fontFamily = FontFamily.Monospace,
                                        fontSize = 11.sp,
                                        color = p.textTertiary,
                                    )
                                }
                            }
                            StatusChip(
                                text = if (snapshot.saveGuard.engaged) "GUARD ON" else "SAVE SAFE",
                                color = if (snapshot.saveGuard.engaged) p.warn else p.ok,
                            )
                        }

                        // Compact Vital Bar (HP + inline speed/armor pills)
                        Column(verticalArrangement = Arrangement.spacedBy(5.dp)) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                Row(
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                ) {
                                    Text("HEALTH", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                                    Text(
                                        text = "${snapshot.telemetry.health}/$hpMax ($hpPct%)",
                                        fontFamily = FontFamily.Monospace,
                                        fontSize = 11.sp,
                                        fontWeight = FontWeight.Bold,
                                        color = when {
                                            hpPct < 35 -> p.danger
                                            hpPct < 65 -> p.warn
                                            else -> p.ok
                                        },
                                    )
                                }
                                Row(
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                                ) {
                                    if (snapshot.telemetry.armor > 0) {
                                        Text(
                                            text = "ARM ${snapshot.telemetry.armor}",
                                            fontFamily = FontFamily.Monospace,
                                            fontSize = 10.5.sp,
                                            fontWeight = FontWeight.Bold,
                                            color = Color(0xFF4DA8F0),
                                        )
                                    }
                                    Surface(
                                        onClick = { onToggleSpeedoUnit(!snapshot.telemetry.speedoUseMph) },
                                        shape = CircleShape,
                                        color = p.surfaceElevated,
                                        border = BorderStroke(0.7.dp, p.hairline),
                                    ) {
                                        val dispSpd = if (snapshot.telemetry.speedoUseMph) {
                                            (snapshot.telemetry.speedKmh * 0.621371f).toInt()
                                        } else {
                                            snapshot.telemetry.speedKmh.toInt()
                                        }
                                        val unitLbl = if (snapshot.telemetry.speedoUseMph) "MPH" else "KM/H"
                                        Text(
                                            text = if (snapshot.telemetry.inVehicle) "$dispSpd $unitLbl" else "ON FOOT",
                                            fontFamily = FontFamily.Monospace,
                                            fontSize = 10.5.sp,
                                            fontWeight = FontWeight.Bold,
                                            color = if (snapshot.telemetry.inVehicle) p.accent else p.textSecondary,
                                            modifier = Modifier.padding(horizontal = 8.dp, vertical = 2.dp),
                                        )
                                    }
                                }
                            }
                            Box(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .height(7.dp)
                                    .clip(CircleShape)
                                    .background(p.surfaceElevated),
                            ) {
                                Box(
                                    modifier = Modifier
                                        .fillMaxWidth(animHpFrac)
                                        .height(7.dp)
                                        .clip(CircleShape)
                                        .background(
                                            when {
                                                hpPct < 35 -> p.danger
                                                hpPct < 65 -> p.warn
                                                else -> p.ok
                                            },
                                        ),
                                )
                            }
                        }

                        // Live Racing Telemetry Cluster (RPM bar, Shift Light, Gear, Wheelspin)
                        if (snapshot.telemetry.inVehicle) {
                            val redline = snapshot.telemetry.redlineRpm.coerceAtLeast(4000)
                            val rpmFrac = (snapshot.telemetry.engineRpm.toFloat() / redline.toFloat()).coerceIn(0f, 1f)
                            val animRpmFrac by animateFloatAsState(targetValue = rpmFrac.coerceAtLeast(0.02f), animationSpec = tween(180), label = "RpmBar")
                            val gearStr = if (snapshot.telemetry.currentGear == 0) "R" else "G${snapshot.telemetry.currentGear}"
                            val rpmColor = when {
                                rpmFrac > 0.88f -> p.danger
                                rpmFrac > 0.72f -> p.warn
                                else -> p.accent
                            }
                            Column(verticalArrangement = Arrangement.spacedBy(5.dp)) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                    verticalAlignment = Alignment.CenterVertically,
                                ) {
                                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                                        StatusChip(text = gearStr, color = rpmColor)
                                        Text(
                                            text = "${snapshot.telemetry.engineRpm} RPM",
                                            fontFamily = FontFamily.Monospace,
                                            fontSize = 11.sp,
                                            fontWeight = FontWeight.Bold,
                                            color = p.textPrimary,
                                        )
                                    }
                                    if (snapshot.telemetry.wheelspin) {
                                        StatusChip(text = "WHEELSPIN", color = p.warn)
                                    } else if (rpmFrac > 0.88f) {
                                        StatusChip(text = "SHIFT", color = p.danger)
                                    }
                                }
                                Box(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .height(6.dp)
                                        .clip(CircleShape)
                                        .background(p.surfaceElevated),
                                ) {
                                    Box(
                                        modifier = Modifier
                                            .fillMaxWidth(animRpmFrac)
                                            .height(6.dp)
                                            .clip(CircleShape)
                                            .background(rpmColor),
                                    )
                                }
                            }
                        }

                        // Interactive 5-Star Wanted Heat Bar
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(2.dp),
                            ) {
                                Text("WANTED", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                                Spacer(Modifier.width(6.dp))
                                for (star in 1..5) {
                                    val lit = star <= snapshot.telemetry.wanted
                                    Icon(
                                        imageVector = if (lit) Icons.Rounded.Star else Icons.Rounded.StarBorder,
                                        contentDescription = "Set $star Stars",
                                        tint = if (lit) p.warn else p.textTertiary,
                                        modifier = Modifier
                                            .size(26.dp)
                                            .clip(CircleShape)
                                            .clickable {
                                                haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                                val target = if (lit && star == snapshot.telemetry.wanted) 0 else star
                                                onSetWanted(target)
                                            }
                                            .padding(2.dp),
                                    )
                                }
                            }
                            if (snapshot.telemetry.wanted > 0) {
                                PillToggle("Clear", selected = false) { onSetWanted(0) }
                            } else {
                                Text("CLEAR", style = MaterialTheme.typography.labelMedium, color = p.ok)
                            }
                        }
                    }
                }
            }

            // 3. Contextual Active Phone Call Banner (when ringing/talking)
            if (snapshot.phone.call.isActive) {
                item {
                    SurfaceCard(
                        color = p.surfaceElevated,
                        borderColor = p.ok,
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth().padding(14.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(12.dp),
                        ) {
                            Icon(Icons.Rounded.Call, contentDescription = null, tint = p.ok)
                            Column(modifier = Modifier.weight(1f)) {
                                Text(
                                    text = snapshot.phone.call.contactName.ifBlank { "Incoming Call" },
                                    style = MaterialTheme.typography.titleMedium,
                                    color = p.textPrimary,
                                )
                                Text(
                                    text = snapshot.phone.call.stateName.uppercase(),
                                    style = MaterialTheme.typography.labelMedium,
                                    color = p.ok,
                                )
                            }
                            Surface(
                                onClick = { onCallAction("accept") },
                                shape = CircleShape,
                                color = p.ok,
                                modifier = Modifier.size(36.dp),
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(Icons.Rounded.Call, contentDescription = "Answer", tint = contrastTextOn(p.ok), modifier = Modifier.size(18.dp))
                                }
                            }
                            Surface(
                                onClick = { onCallAction("back") },
                                shape = CircleShape,
                                color = p.danger,
                                modifier = Modifier.size(36.dp),
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(Icons.Rounded.CallEnd, contentDescription = "Hang Up", tint = Color.White, modifier = Modifier.size(18.dp))
                                }
                            }
                        }
                    }
                }
            }

            // 4. Contextual Live Radio / Boombox Strip
            if (snapshot.radio.nowPlaying.isNotBlank() || snapshot.radio.boomboxActive) {
                item {
                    SurfaceCard {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clickable { onJumpTab(DeckTab.World, 1) }
                                .padding(horizontal = 14.dp, vertical = 11.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(12.dp),
                        ) {
                            Box(
                                modifier = Modifier
                                    .size(36.dp)
                                    .clip(RoundedCornerShape(10.dp))
                                    .background(p.surfaceElevated),
                                contentAlignment = Alignment.Center,
                            ) {
                                if (!snapshot.radio.boomboxActive && snapshot.radio.nowPlaying.contains("VItch FM", ignoreCase = true)) {
                                    Image(
                                        painter = painterResource(id = R.drawable.vitch_logo),
                                        contentDescription = "VItch FM",
                                        contentScale = ContentScale.Fit,
                                        modifier = Modifier.size(28.dp),
                                    )
                                } else {
                                    Icon(
                                        imageVector = if (snapshot.radio.boomboxActive) Icons.Rounded.GraphicEq else Icons.Rounded.Radio,
                                        contentDescription = null,
                                        tint = p.accent,
                                        modifier = Modifier.size(19.dp),
                                    )
                                }
                            }
                            Column(modifier = Modifier.weight(1f)) {
                                val hasTrack = !snapshot.radio.boomboxActive && snapshot.radio.nowTrackTitle.isNotBlank()
                                Text(
                                    text = when {
                                        snapshot.radio.boomboxActive -> "BOOMBOX LIVE"
                                        hasTrack -> "NOW PLAYING · ${snapshot.radio.nowPlaying}"
                                        else -> "NOW PLAYING"
                                    },
                                    style = MaterialTheme.typography.titleSmall,
                                    color = p.accent,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                )
                                Text(
                                    text = when {
                                        snapshot.radio.boomboxActive -> snapshot.radio.boomboxTrack.ifBlank { "3D Boombox" }
                                        hasTrack -> snapshot.radio.nowTrackTitle
                                        else -> snapshot.radio.nowPlaying
                                    },
                                    style = MaterialTheme.typography.titleMedium,
                                    color = p.textPrimary,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                )
                                if (hasTrack && snapshot.radio.nowTrackArtist.isNotBlank()) {
                                    Text(
                                        text = "by ${snapshot.radio.nowTrackArtist}",
                                        style = MaterialTheme.typography.bodySmall,
                                        color = p.textSecondary,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis,
                                    )
                                }
                            }
                            IconButton(onClick = onRadioSkip) {
                                Icon(Icons.Rounded.SkipNext, contentDescription = "Next Station", tint = p.textPrimary)
                            }
                        }
                    }
                }
            }

            // 5. Compact 3x2 Instant Quick Actions + 2x2 Core Toggles
            item { SectionLabel("QUICK ACTIONS") }
            item {
                val favCar = snapshot.gps.favoriteVehicle
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        QuickActionCard(
                            title = "Heal",
                            icon = Icons.Rounded.Favorite,
                            tint = p.ok,
                            modifier = Modifier.weight(1f),
                            onClick = { onQuickAction("heal", "Player restored") },
                        )
                        QuickActionCard(
                            title = "Fix Car",
                            icon = Icons.Rounded.Build,
                            tint = p.accentWarm,
                            modifier = Modifier.weight(1f),
                            onClick = { onQuickAction("repair", "Vehicle repaired") },
                        )
                        if (favCar.isNotBlank()) {
                            QuickActionCard(
                                title = "Deliver",
                                icon = Icons.Rounded.DirectionsCar,
                                tint = p.accent,
                                modifier = Modifier.weight(1f),
                                onClick = { onQuickAction("favorite_car", "Delivering $favCar") },
                            )
                        } else {
                            QuickActionCard(
                                title = "Clear Heat",
                                icon = Icons.Rounded.Policy,
                                tint = p.accent,
                                modifier = Modifier.weight(1f),
                                onClick = { onSetWanted(0) },
                            )
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        QuickActionCard(
                            title = "Warp WP",
                            icon = Icons.Rounded.NearMe,
                            tint = p.accent,
                            modifier = Modifier.weight(1f),
                            onClick = { onQuickAction("warp_wp", "Warping to waypoint") },
                        )
                        QuickActionCard(
                            title = "Armour",
                            icon = Icons.Rounded.LocalPolice,
                            tint = p.accentWarm,
                            modifier = Modifier.weight(1f),
                            onClick = onGiveArmour,
                        )
                        QuickActionCard(
                            title = "Ammo",
                            icon = Icons.Rounded.GpsFixed,
                            tint = p.accentWarm,
                            modifier = Modifier.weight(1f),
                            onClick = onRefillAmmo,
                        )
                    }
                }
            }

            item { SectionLabel("CORE TOGGLES") }
            item {
                Column(verticalArrangement = Arrangement.spacedBy(9.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(9.dp), modifier = Modifier.fillMaxWidth()) {
                        CommandTile(
                            title = "God Mode",
                            subtitle = if (snapshot.toggles.godMode) "Active" else "Off",
                            icon = Icons.Rounded.Shield,
                            active = snapshot.toggles.godMode,
                            tileTint = p.accent,
                            modifier = Modifier.weight(1f),
                            onClick = { onQuickAction("god", null) },
                        )
                        CommandTile(
                            title = "Never Wanted",
                            subtitle = if (snapshot.toggles.neverWanted) "Active" else "Off",
                            icon = Icons.Rounded.Policy,
                            active = snapshot.toggles.neverWanted,
                            tileTint = p.accent,
                            modifier = Modifier.weight(1f),
                            onClick = { onQuickAction("never_wanted", null) },
                        )
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(9.dp), modifier = Modifier.fillMaxWidth()) {
                        CommandTile(
                            title = "Infinite Ammo",
                            subtitle = if (snapshot.arsenal.infiniteAmmo) "Active" else "Off",
                            icon = Icons.Rounded.Security,
                            active = snapshot.arsenal.infiniteAmmo,
                            tileTint = p.accentWarm,
                            modifier = Modifier.weight(1f),
                            onClick = { onSetInfiniteAmmo(!snapshot.arsenal.infiniteAmmo) },
                        )
                        CommandTile(
                            title = "NoClip",
                            subtitle = if (snapshot.toggles.noClip) "Flying" else "Off",
                            icon = Icons.Rounded.Air,
                            active = snapshot.toggles.noClip,
                            tileTint = p.accentWarm,
                            modifier = Modifier.weight(1f),
                            onClick = { onQuickAction("noclip", null) },
                        )
                    }
                }
            }

            // 5b. Collapsible Player Mods & Stealth Drawer (progressive disclosure)
            item {
                val activeModsCount = listOf(
                    snapshot.toggles.superJump,
                    snapshot.toggles.infiniteStamina,
                    snapshot.toggles.fastRegen,
                    snapshot.toggles.noRagdoll,
                    snapshot.toggles.walkOnWater,
                    snapshot.toggles.invisible,
                    snapshot.toggles.policeIgnore,
                    snapshot.toggles.everyoneIgnore,
                    snapshot.toggles.bigHead,
                    snapshot.toggles.alwaysCleanPlayer,
                    snapshot.toggles.infiniteConsumables,
                ).count { it }
                ExpandableSectionCard(
                    title = "More Player Controls",
                    subtitle = "Movement, stealth, speed sliders & camera lock",
                    badge = if (activeModsCount > 0) "$activeModsCount ON" else null,
                ) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        ToggleTile(
                            title = "Super Jump",
                            icon = Icons.Rounded.ArrowUpward,
                            active = snapshot.toggles.superJump,
                            accentColor = p.accentWarm,
                            modifier = Modifier.weight(1f),
                        ) { onQuickAction("super_jump", null) }
                        ToggleTile(
                            title = "Inf. Stamina",
                            icon = Icons.Rounded.Bolt,
                            active = snapshot.toggles.infiniteStamina,
                            accentColor = p.warn,
                            modifier = Modifier.weight(1f),
                        ) { onQuickAction("infinite_stamina", null) }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        ToggleTile(
                            title = "Fast Regen",
                            icon = Icons.Rounded.Healing,
                            active = snapshot.toggles.fastRegen,
                            accentColor = p.ok,
                            modifier = Modifier.weight(1f),
                        ) { onQuickAction("fast_regen", null) }
                        ToggleTile(
                            title = "No Ragdoll",
                            icon = Icons.Rounded.AccessibilityNew,
                            active = snapshot.toggles.noRagdoll,
                            accentColor = p.accent,
                            modifier = Modifier.weight(1f),
                        ) { onQuickAction("no_ragdoll", null) }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        ToggleTile(
                            title = "Walk on Water",
                            icon = Icons.Rounded.Water,
                            active = snapshot.toggles.walkOnWater,
                            accentColor = p.accentWarm,
                            modifier = Modifier.weight(1f),
                        ) { onQuickAction("walk_on_water", null) }
                        ToggleTile(
                            title = "Invisible",
                            icon = Icons.Rounded.VisibilityOff,
                            active = snapshot.toggles.invisible,
                            accentColor = p.accent,
                            modifier = Modifier.weight(1f),
                        ) { onQuickAction("invisible", null) }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Police Ignore", selected = snapshot.toggles.policeIgnore, modifier = Modifier.weight(1f)) {
                            onQuickAction("police_ignore", null)
                        }
                        PillToggle("Everyone Ignore", selected = snapshot.toggles.everyoneIgnore, modifier = Modifier.weight(1f)) {
                            onQuickAction("everyone_ignore", null)
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Always Clean", selected = snapshot.toggles.alwaysCleanPlayer, modifier = Modifier.weight(1f)) {
                            onQuickAction("always_clean", null)
                        }
                        PillToggle("Inf. Consumables", selected = snapshot.toggles.infiniteConsumables, modifier = Modifier.weight(1f)) {
                            onQuickAction("infinite_consumables", null)
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Big Head", selected = snapshot.toggles.bigHead, modifier = Modifier.weight(1f)) {
                            onQuickAction("big_head", null)
                        }
                        PillToggle("Launch Up", accentColor = p.accentWarm, modifier = Modifier.weight(1f)) {
                            onQuickAction("launch_up", "Launched skyward")
                        }
                    }
                    DividerLine()
                    DragGuardedSlider(
                        label = "Run Speed",
                        externalValue = snapshot.toggles.moveSpeedMult,
                        valueRange = 1f..3f,
                        formatValue = { String.format(Locale.US, "%.2fx", it) },
                        onCommit = { onQuickFloat("move_speed", it) },
                    )
                    DragGuardedSlider(
                        label = "NoClip Fly Speed",
                        externalValue = snapshot.toggles.noClipSpeed,
                        valueRange = 5f..80f,
                        formatValue = { "${it.toInt()} m/s" },
                        onCommit = { onQuickFloat("noclip_speed", it) },
                    )
                    DragGuardedSlider(
                        label = "Super Jump Power",
                        externalValue = snapshot.toggles.superJumpPower,
                        valueRange = 1.5f..6f,
                        formatValue = { String.format(Locale.US, "%.1fx", it) },
                        onCommit = { onQuickFloat("super_jump_power", it) },
                    )
                    Text("CAMERA VIEW LOCK", style = MaterialTheme.typography.titleSmall, color = p.textTertiary)
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("Auto", selected = snapshot.toggles.cameraViewLock < 0, modifier = Modifier.weight(1f)) { onCameraView(-1) }
                        PillToggle("3rd Person", selected = snapshot.toggles.cameraViewLock == 0, modifier = Modifier.weight(1f)) { onCameraView(0) }
                        PillToggle("1st Person", selected = snapshot.toggles.cameraViewLock == 2, modifier = Modifier.weight(1f)) { onCameraView(2) }
                    }
                }
            }

            // 6. Capture & Safety Bar
            item { SectionLabel("CAPTURE & RESET") }
            item {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(9.dp), modifier = Modifier.fillMaxWidth()) {
                        Surface(
                            modifier = Modifier
                                .weight(1f)
                                .bounceClick(scaleDown = 0.95f) { onCapturePhoto() },
                            shape = RoundedCornerShape(16.dp),
                            color = p.surface,
                            border = BorderStroke(0.75.dp, p.hairline),
                        ) {
                            Row(
                                modifier = Modifier.padding(13.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(10.dp),
                            ) {
                                Icon(Icons.Rounded.CameraAlt, contentDescription = null, tint = p.accent, modifier = Modifier.size(19.dp))
                                Column {
                                    Text("Clean Shot", style = MaterialTheme.typography.titleMedium, color = p.textPrimary)
                                    Text("Save to Gallery", style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                                }
                            }
                        }

                        CommandTile(
                            title = "Clean Rec",
                            subtitle = if (snapshot.toggles.cleanRecording) "HUD Hidden" else "F9 Mode",
                            icon = Icons.Rounded.VideocamOff,
                            active = snapshot.toggles.cleanRecording,
                            tileTint = p.warn,
                            modifier = Modifier.weight(1f),
                            onClick = { onQuickAction("clean_rec", null) },
                        )
                    }

                    Surface(
                        modifier = Modifier
                            .fillMaxWidth()
                            .bounceClick(scaleDown = 0.97f) { showPanicConfirm = true },
                        shape = RoundedCornerShape(14.dp),
                        color = p.surface,
                        border = BorderStroke(1.dp, p.danger.copy(alpha = 0.65f)),
                    ) {
                        Row(
                            modifier = Modifier.padding(horizontal = 14.dp, vertical = 11.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                        ) {
                            Icon(Icons.Rounded.PowerSettingsNew, contentDescription = null, tint = p.danger, modifier = Modifier.size(19.dp))
                            Text("Reset All Cheats (F8)", style = MaterialTheme.typography.titleMedium, color = p.danger, modifier = Modifier.weight(1f))
                            Text("Clean Save State", style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                        }
                    }
                }
            }
        }
    }

    if (showPanicConfirm) {
        ConfirmActionDialog(
            title = "Reset All VItch Cheats?",
            message = "This runs F8 Sanitize in-game: reverts all cheats, clears spawned entities, and releases Save Guard so your game is safe to save.",
            confirmLabel = "Reset All (F8)",
            destructive = true,
            onConfirm = onResetEverything,
            onDismiss = { showPanicConfirm = false },
        )
    }
}

@Composable
private fun QuickActionCard(
    title: String,
    icon: ImageVector,
    tint: Color,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
) {
    val p = LocalVItchPalette.current
    Surface(
        modifier = modifier.bounceClick(scaleDown = 0.95f, onClick = onClick),
        shape = RoundedCornerShape(14.dp),
        color = p.surface,
        border = BorderStroke(0.85.dp, p.hairline),
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 8.dp, vertical = 10.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(5.dp),
        ) {
            Box(
                modifier = Modifier
                    .size(30.dp)
                    .clip(RoundedCornerShape(9.dp))
                    .background(tint.copy(alpha = if (p.isDark) 0.16f else 0.12f)),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = icon,
                    contentDescription = title,
                    tint = tint,
                    modifier = Modifier.size(16.dp),
                )
            }
            Text(
                text = title,
                style = MaterialTheme.typography.labelMedium,
                fontWeight = FontWeight.SemiBold,
                color = p.textPrimary,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

@Composable
private fun CommandTile(
    title: String,
    subtitle: String,
    icon: ImageVector,
    active: Boolean,
    tileTint: Color = LocalVItchPalette.current.accent,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
) {
    val p = LocalVItchPalette.current
    val bg by animateColorAsState(
        targetValue = if (active) tileTint.copy(alpha = if (p.isDark) 0.16f else 0.12f) else p.surface,
        animationSpec = tween(160),
        label = "CmdTileBg",
    )
    val border by animateColorAsState(
        targetValue = if (active) tileTint.copy(alpha = 0.72f) else p.hairline,
        animationSpec = tween(160),
        label = "CmdTileBorder",
    )
    val iconWell by animateColorAsState(
        targetValue = if (active) tileTint else tileTint.copy(alpha = if (p.isDark) 0.15f else 0.12f),
        animationSpec = tween(160),
        label = "CmdTileWell",
    )
    val iconTint by animateColorAsState(
        targetValue = if (active) contrastTextOn(tileTint) else tileTint,
        animationSpec = tween(160),
        label = "CmdTileIcon",
    )

    Surface(
        modifier = modifier.bounceClick(scaleDown = 0.96f, onClick = onClick),
        shape = RoundedCornerShape(16.dp),
        color = bg,
        border = BorderStroke(if (active) 1.2.dp else 0.85.dp, border),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 13.dp, vertical = 13.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Box(
                modifier = Modifier
                    .size(34.dp)
                    .clip(RoundedCornerShape(10.dp))
                    .background(iconWell),
                contentAlignment = Alignment.Center,
            ) {
                Icon(icon, contentDescription = null, tint = iconTint, modifier = Modifier.size(18.dp))
            }
            Column(modifier = Modifier.weight(1f)) {
                Text(title, style = MaterialTheme.typography.titleMedium, color = p.textPrimary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodySmall,
                    fontWeight = if (active) FontWeight.SemiBold else FontWeight.Normal,
                    color = if (active) tileTint else p.textSecondary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
    }
}
