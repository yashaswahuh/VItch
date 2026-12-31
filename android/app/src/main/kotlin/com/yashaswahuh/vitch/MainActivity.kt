package com.yashaswahuh.vitch

import android.app.Application
import android.content.Intent
import android.os.Bundle
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.animation.Crossfade
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Dashboard
import androidx.compose.material.icons.rounded.DirectionsCar
import androidx.compose.material.icons.rounded.Map
import androidx.compose.material.icons.rounded.Public
import androidx.compose.material.icons.rounded.Smartphone
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import androidx.core.view.WindowCompat
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import androidx.lifecycle.viewmodel.compose.viewModel
import com.yashaswahuh.vitch.data.SessionStore
import com.yashaswahuh.vitch.data.UpdateManager
import com.yashaswahuh.vitch.data.VItchRepository
import com.yashaswahuh.vitch.ui.apps.GpsScreen
import com.yashaswahuh.vitch.ui.apps.HelpScreen
import com.yashaswahuh.vitch.ui.apps.OpsWorkspaceScreen
import com.yashaswahuh.vitch.ui.apps.PhoneWorkspaceScreen
import com.yashaswahuh.vitch.ui.apps.SettingsScreen
import com.yashaswahuh.vitch.ui.apps.VItchGuideScreen
import com.yashaswahuh.vitch.ui.apps.WorldWorkspaceScreen
import com.yashaswahuh.vitch.ui.components.DeckNavItem
import com.yashaswahuh.vitch.ui.components.FloatingDeckNavBar
import com.yashaswahuh.vitch.ui.components.UpdateAvailableDialog
import com.yashaswahuh.vitch.ui.components.WhatsNewDialog
import com.yashaswahuh.vitch.ui.connect.LockConnectScreen
import com.yashaswahuh.vitch.ui.home.CommandDeckScreen
import com.yashaswahuh.vitch.ui.home.DeckTab
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import com.yashaswahuh.vitch.ui.theme.VItchTheme

class VItchAppViewModel(application: Application) : AndroidViewModel(application) {
    val prefs = SessionStore(application)
    val repo = VItchRepository(prefs = prefs)
    val updater = UpdateManager(application)

    init {
        repo.tryResumeSavedSession()
    }

    override fun onCleared() {
        repo.close()
        super.onCleared()
    }
}

class MainActivity : ComponentActivity() {
    private val pendingPairUri = mutableStateOf<String?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        intent?.dataString?.let { pendingPairUri.value = it }
        enableEdgeToEdge()
        setContent {
            VItchApp(
                pendingPairUri = pendingPairUri.value,
                onConsumedPairUri = { pendingPairUri.value = null },
                onKeepScreenOn = { keep ->
                    if (keep) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                    else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                },
                onStatusBarLight = { light ->
                    WindowCompat.getInsetsController(window, window.decorView).apply {
                        isAppearanceLightStatusBars = light
                        isAppearanceLightNavigationBars = light
                    }
                },
            )
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        intent.dataString?.let { pendingPairUri.value = it }
    }
}

@Composable
fun VItchApp(
    pendingPairUri: String? = null,
    onConsumedPairUri: () -> Unit = {},
    onKeepScreenOn: (Boolean) -> Unit = {},
    onStatusBarLight: (Boolean) -> Unit = {},
    vm: VItchAppViewModel = viewModel(),
) {
    val repo = vm.repo
    val updater = vm.updater
    val scope = rememberCoroutineScope()
    val updateState by updater.state.collectAsState()
    val conn by repo.connection.collectAsState()
    val snap by repo.snapshot.collectAsState()
    val catalog by repo.catalog.collectAsState()
    val gallery by repo.gallery.collectAsState()
    val vehicleParts by repo.vehicleParts.collectAsState()
    val wornPieces by repo.wornPieces.collectAsState()
    val nearbyEntities by repo.nearbyEntities.collectAsState()
    val saveBackups by repo.saveBackups.collectAsState()
    val activeThread by repo.activeThread.collectAsState()
    val selectedSimId by repo.selectedSimId.collectAsState()
    val themeOverride by repo.themeOverride.collectAsState()
    val keepScreenAwake by repo.keepScreenAwake.collectAsState()
    val appearanceMode by repo.appearanceMode.collectAsState()
    val wallpaperId by repo.wallpaperId.collectAsState()
    val nicknames by repo.nicknames.collectAsState()
    val completedMapMarkers by repo.completedMapMarkers.collectAsState()

    var activeTabId by rememberSaveable { mutableIntStateOf(DeckTab.Command.id) }
    var opsSubTab by rememberSaveable { mutableIntStateOf(0) }
    var worldSubTab by rememberSaveable { mutableIntStateOf(0) }
    var phoneSubTab by rememberSaveable { mutableIntStateOf(0) }
    var showSettings by rememberSaveable { mutableStateOf(false) }
    var showGuide by rememberSaveable { mutableStateOf(false) }
    var showHelp by rememberSaveable { mutableStateOf(false) }
    var showWhatsNew by rememberSaveable {
        mutableStateOf(vm.prefs.load().lastSeenVersion != BuildConfig.VERSION_NAME)
    }
    val snackbar = remember { SnackbarHostState() }

    LaunchedEffect(Unit) {
        updater.checkForUpdates(silent = true)
    }

    // Pause SSE stream when backgrounded; resume immediately when returning to foreground.
    LifecycleEventEffect(Lifecycle.Event.ON_STOP) {
        repo.pauseStream()
    }
    LifecycleEventEffect(Lifecycle.Event.ON_START) {
        repo.resumeStreamIfConnected()
    }

    LaunchedEffect(pendingPairUri) {
        val uri = pendingPairUri
        if (!uri.isNullOrBlank()) {
            repo.pairFromUri(uri)
            onConsumedPairUri()
        }
    }

    LaunchedEffect(Unit) {
        repo.toasts.collectLatest { msg ->
            snackbar.currentSnackbarData?.dismiss()
            snackbar.showSnackbar(message = msg, duration = SnackbarDuration.Short)
        }
    }

    LaunchedEffect(conn.connected) {
        if (!conn.connected) {
            activeTabId = DeckTab.Command.id
            showSettings = false
            showGuide = false
            repo.clearActiveThread()
        } else {
            showHelp = false
        }
    }

    DisposableEffect(conn.connected, keepScreenAwake) {
        val holdAwake = conn.connected && keepScreenAwake
        onKeepScreenOn(holdAwake)
        onDispose { onKeepScreenOn(false) }
    }

    VItchTheme(themeId = themeOverride ?: snap.themeId, appearanceMode = appearanceMode) {
        val palette = LocalVItchPalette.current
        // Sync native Android status/nav bar icon polarity to current Dark/Light mode & full-bleed dark views
        val lightBars = !palette.isDark && conn.connected && activeTabId != DeckTab.Map.id && !showHelp
        LaunchedEffect(lightBars) {
            onStatusBarLight(lightBars)
        }

        Scaffold(
            containerColor = Color.Transparent,
            snackbarHost = {
                SnackbarHost(
                    hostState = snackbar,
                    modifier = Modifier
                        .navigationBarsPadding()
                        .padding(horizontal = 16.dp)
                        .padding(bottom = if (conn.connected && !showSettings && !showGuide && !showHelp && activeThread == null) 88.dp else 12.dp),
                ) { data ->
                    Surface(
                        shape = RoundedCornerShape(14.dp),
                        color = palette.surfaceElevated,
                        border = BorderStroke(1.dp, palette.hairline),
                        shadowElevation = 4.dp,
                    ) {
                        Row(
                            modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(9.dp),
                        ) {
                            Box(
                                modifier = Modifier
                                    .size(7.dp)
                                    .clip(CircleShape)
                                    .background(palette.accent),
                            )
                            Text(
                                text = data.visuals.message,
                                style = MaterialTheme.typography.bodySmall,
                                fontWeight = FontWeight.Medium,
                                color = palette.textPrimary,
                                maxLines = 2,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                    }
                }
            },
        ) { _ ->
            Box(modifier = Modifier.fillMaxSize()) {
                if (!conn.connected) {
                    if (showHelp) {
                        BackHandler { showHelp = false }
                        HelpScreen(onBack = { showHelp = false })
                    } else {
                        LockConnectScreen(
                            state = conn,
                            wallpaperId = wallpaperId,
                            onScanLan = repo::scanLan,
                            onSelectHost = repo::selectHost,
                            onPair = { ip, port, code -> repo.pairWithCode(ip, port, code) },
                            onRetryResume = repo::tryResumeSavedSession,
                            onOpenHelp = { showHelp = true },
                            onClearError = repo::clearError,
                            updateState = updateState,
                            onCheckUpdates = {
                                scope.launch {
                                    updater.checkForUpdates(silent = false)?.let { msg ->
                                        snackbar.currentSnackbarData?.dismiss()
                                        snackbar.showSnackbar(msg, duration = SnackbarDuration.Short)
                                    }
                                }
                            },
                            onInstallUpdate = {
                                scope.launch {
                                    updater.downloadAndInstall()?.let { msg ->
                                        snackbar.currentSnackbarData?.dismiss()
                                        snackbar.showSnackbar(msg, duration = SnackbarDuration.Short)
                                    }
                                }
                            },
                        )
                    }
                } else if (showGuide) {
                    BackHandler { showGuide = false }
                    VItchGuideScreen(onBack = { showGuide = false })
                } else if (showSettings) {
                    BackHandler { showSettings = false }
                    SettingsScreen(
                        connection = conn,
                        snapshot = snap,
                        themeOverride = themeOverride,
                        appearanceMode = appearanceMode,
                        wallpaperId = wallpaperId,
                        keepScreenAwake = keepScreenAwake,
                        onAppearanceModeChange = repo::setAppearanceMode,
                        onWallpaperChange = repo::setWallpaperId,
                        onKeepScreenAwakeChange = repo::setKeepScreenAwake,
                        onPickTheme = { id ->
                            repo.setThemeOverride(id)
                            if (id != null) {
                                repo.sendAction("theme", i = id.toLong())
                            }
                        },
                        onSaveGuardMode = { mode ->
                            val lbl = when (mode) {
                                1 -> "Save Guard: Strict"
                                2 -> "Save Guard: Off"
                                else -> "Save Guard: Unsafe Only"
                            }
                            repo.sendAction("quick", sub = "save_guard_mode", i = mode.toLong(), feedback = lbl)
                        },
                        saveBackups = saveBackups,
                        onAutoBackupToggle = { on -> repo.sendAction("saves", sub = "auto_backup", b = on) },
                        onRememberOptionsToggle = { on -> repo.sendAction("quick", sub = "remember_options", b = on) },
                        onPcSpeedoToggle = { on -> repo.sendAction("quick", sub = "pc_speedo", b = on) },
                        onPcMicroHudToggle = { on -> repo.sendAction("quick", sub = "pc_micro_hud", b = on) },
                        onSpeedoUnitToggle = { mph -> repo.sendAction("quick", sub = "speedo_unit", b = mph) },
                        onExportSupportBundle = { repo.sendAction("saves", sub = "export_support", feedback = "Exporting support bundle on PC") },
                        onCreateSaveBackup = repo::createSaveBackup,
                        onRefreshSaveBackups = repo::refreshSaveBackups,
                        onRestoreSaveBackup = { id -> repo.sendAction("saves", sub = "restore", str = id, feedback = "Queued restore $id") },
                        onOpenGuide = { showGuide = true },
                        updateState = updateState,
                        onCheckUpdates = {
                            scope.launch {
                                updater.checkForUpdates(silent = false)?.let { msg ->
                                    snackbar.currentSnackbarData?.dismiss()
                                    snackbar.showSnackbar(msg, duration = SnackbarDuration.Short)
                                }
                            }
                        },
                        onInstallUpdate = {
                            scope.launch {
                                updater.downloadAndInstall()?.let { msg ->
                                    snackbar.currentSnackbarData?.dismiss()
                                    snackbar.showSnackbar(msg, duration = SnackbarDuration.Short)
                                }
                            }
                        },
                        onOpenWhatsNew = { showWhatsNew = true },
                        onResetAllVItch = { repo.sendAction("quick", sub = "panic_reset") },
                        onRefreshAll = repo::refreshAll,
                        onDisconnect = repo::disconnect,
                        onBack = { showSettings = false },
                    )
                } else {
                    BackHandler(enabled = activeThread != null || activeTabId != DeckTab.Command.id) {
                        if (activeThread != null) {
                            repo.clearActiveThread()
                        } else {
                            activeTabId = DeckTab.Command.id
                        }
                    }

                    val activeTab = DeckTab.entries.firstOrNull { it.id == activeTabId } ?: DeckTab.Command
                    Crossfade(
                        targetState = activeTab,
                        animationSpec = tween(150),
                        label = "DeckTabCrossfade",
                    ) { tab ->
                        when (tab) {
                            DeckTab.Command -> CommandDeckScreen(
                                connection = conn,
                                snapshot = snap,
                                weathers = catalog.weathers,
                                onQuickAction = { sub, fb -> repo.sendAction("quick", sub = sub, feedback = fb) },
                                onQuickFloat = { sub, v -> repo.sendAction("quick", sub = sub, f = v.toDouble()) },
                                onApplyPreset = { preset, lbl -> repo.sendAction("quick", sub = "apply_preset", str = preset, feedback = lbl) },
                                onToggleSpeedoUnit = { mph -> repo.sendAction("quick", sub = "speedo_unit", b = mph, feedback = if (mph) "Speed -> MPH" else "Speed -> KM/H") },
                                onRunFavorite = { idx, lbl -> repo.sendAction("quick", sub = "fav_run", i = idx.toLong(), feedback = lbl) },
                                onCameraView = { mode ->
                                    val lbl = when (mode) {
                                        0 -> "Camera: 3rd Person"
                                        2 -> "Camera: 1st Person"
                                        else -> "Camera: Auto"
                                    }
                                    repo.sendAction("quick", sub = "camera_view", i = mode.toLong(), feedback = lbl)
                                },
                                onGiveArmour = { repo.sendAction("fitness", sub = "armour", feedback = "Armour vest refilled") },
                                onRefillAmmo = { repo.sendAction("arsenal", sub = "refill_ammo", feedback = "All ammo refilled") },
                                onSetWanted = { lvl ->
                                    repo.sendAction(
                                        "arsenal",
                                        sub = "set_wanted",
                                        i = lvl.toLong(),
                                        feedback = if (lvl == 0) "Wanted cleared" else "Wanted set to $lvl★",
                                    )
                                },
                                onSetInfiniteAmmo = { on -> repo.sendAction("arsenal", sub = "infinite_ammo", b = on) },
                                onRadioSkip = { repo.sendAction("radio", sub = "next_station", feedback = "Next station") },
                                onCallAction = { sub -> repo.sendAction("phone_remote", sub = sub) },
                                onJumpTab = { target, sub ->
                                    activeTabId = target.id
                                    when (target) {
                                        DeckTab.Ops -> opsSubTab = sub
                                        DeckTab.World -> worldSubTab = sub
                                        DeckTab.Phone -> phoneSubTab = sub
                                        else -> Unit
                                    }
                                },
                                onCapturePhoto = { repo.sendAction("camera", sub = "capture", b = false) },
                                onOpenSettings = { showSettings = true },
                                onResetEverything = { repo.sendAction("quick", sub = "panic_reset") },
                            )

                            DeckTab.Map -> GpsScreen(
                                snapshot = snap,
                                landmarks = catalog.landmarks,
                                nearbyEntities = nearbyEntities,
                                completedMarkers = completedMapMarkers,
                                onToggleCompleted = repo::toggleMapMarkerCompleted,
                                onScanNearby = repo::scanNearbyEntities,
                                onGps = { sub, idx, label -> repo.sendAction("gps", sub = sub, i = idx.toLong(), feedback = label) },
                                onMapCoordAction = { sub, x, y, z, label ->
                                    repo.sendAction("gps", sub = sub, x = x.toDouble(), y = y.toDouble(), z = z.toDouble(), feedback = label)
                                },
                                onAddBookmarkAt = { x, y, z, name ->
                                    repo.sendAction("gps", sub = "bookmark_add_at", str = name, x = x.toDouble(), y = y.toDouble(), z = z.toDouble(), feedback = "Bookmarked $name")
                                },
                                onBack = null,
                            )

                            DeckTab.Ops -> OpsWorkspaceScreen(
                                subTab = opsSubTab,
                                onSelectSubTab = { opsSubTab = it },
                                sseLive = conn.sseLive,
                                snapshot = snap,
                                vehicles = catalog.vehicles,
                                handlingPresets = catalog.handlingPresets,
                                paints = catalog.paints,
                                vehicleParts = vehicleParts,
                                onScanVehicleParts = repo::scanVehicleParts,
                                onToggleVehiclePart = repo::toggleVehiclePart,
                                onRestoreVehicleParts = repo::restoreVehicleParts,
                                onPaintRgb = { slot, rgb ->
                                    repo.sendAction("vehicle", sub = "paint_rgb", i = slot.toLong(), x = rgb.toDouble(), feedback = "Applied Slot $slot paint")
                                },
                                onVehicle = { sub, idx, label -> repo.sendAction("vehicle", sub = sub, i = idx.toLong(), feedback = label) },
                                onVehicleToggle = { sub, on -> repo.sendAction("vehicle", sub = sub, b = on) },
                                onVehicleFloat = { sub, v -> repo.sendAction("vehicle", sub = sub, f = v.toDouble()) },
                                onVehiclePlate = { plate -> repo.sendAction("vehicle", sub = "set_plate", str = plate, feedback = "Plate -> $plate") },
                                onArsenal = { sub, idx, bVal, label -> repo.sendAction("arsenal", sub = sub, i = idx.toLong(), b = bVal, feedback = label) },
                                onArsenalFloat = { sub, v -> repo.sendAction("arsenal", sub = sub, f = v.toDouble()) },
                                onSquad = { sub, label -> repo.sendAction("squad", sub = sub, feedback = label) },
                                onDeposit = { sub, amount, label -> repo.sendAction("bank", sub = sub, i = amount, feedback = label) },
                                onOpenSettings = { showSettings = true },
                            )

                            DeckTab.World -> WorldWorkspaceScreen(
                                subTab = worldSubTab,
                                onSelectSubTab = { worldSubTab = it },
                                sseLive = conn.sseLive,
                                snapshot = snap,
                                weathers = catalog.weathers,
                                timecycles = catalog.timecycles,
                                scenarios = catalog.scenarios,
                                animScenes = catalog.animScenes,
                                props = catalog.props,
                                nearbyEntities = nearbyEntities,
                                gallery = gallery,
                                loadPhotoBytes = repo::loadPhotoBytes,
                                loadLivePreview = repo::loadLivePreviewBytes,
                                onSetWeather = { idx, lock -> repo.sendAction("weather", sub = "set_weather", i = idx.toLong(), b = lock) },
                                onClearWeather = { repo.sendAction("weather", sub = "clear_weather", feedback = "Weather auto") },
                                onRandomWeather = { on -> repo.sendAction("weather", sub = "random_weather", b = on) },
                                onLightning = { repo.sendAction("weather", sub = "lightning") },
                                onSetTime = { h, m -> repo.sendAction("weather", sub = "set_time", i = h.toLong(), f = m.toDouble()) },
                                onFreezeClock = { on -> repo.sendAction("weather", sub = "freeze_clock", b = on) },
                                onPcClock = { on -> repo.sendAction("weather", sub = "pc_clock", b = on) },
                                onSnow = { on, lvl -> repo.sendAction("weather", sub = "snow", b = on, f = lvl.toDouble()) },
                                onRain = { on, lvl -> repo.sendAction("weather", sub = "rain", b = on, f = lvl.toDouble()) },
                                onWind = { on, spd -> repo.sendAction("weather", sub = "wind", b = on, f = spd.toDouble()) },
                                onWetness = { on, lvl -> repo.sendAction("weather", sub = "wetness", b = on, f = lvl.toDouble()) },
                                onWaves = { on, scl -> repo.sendAction("weather", sub = "waves", b = on, f = scl.toDouble()) },
                                onTrafficDensity = { d -> repo.sendAction("weather", sub = "traffic_density", f = d.toDouble()) },
                                onPedDensity = { d -> repo.sendAction("weather", sub = "ped_density", f = d.toDouble()) },
                                onTimecycle = { idx -> repo.sendAction("weather", sub = "timecycle", i = idx.toLong()) },
                                onWipePoliceLook = { repo.sendAction("weather", sub = "wipe_police_look", feedback = "Wiped police description") },
                                onTimeScale = { spd -> repo.sendAction("weather", sub = "time_scale", f = spd.toDouble()) },
                                onNightVision = { on -> repo.sendAction("weather", sub = "night_vision", b = on) },
                                onSandbox = { sub, on -> repo.sendAction("sandbox", sub = sub, b = on) },
                                onClearArea = { mode -> repo.sendAction("sandbox", sub = "clear_area", i = mode.toLong(), feedback = "Cleared area") },
                                onResetWeather = { repo.sendAction("weather", sub = "reset", feedback = "Weather & clock reset") },
                                onRadioAction = { sub, idx, fVal, label ->
                                    repo.sendAction("radio", sub = sub, i = idx.toLong(), f = fVal.toDouble(), feedback = label)
                                },
                                loadRadioIcon = repo::loadRadioIconBytes,
                                onSaveRadioStation = repo::saveCustomRadioStation,
                                onDeleteRadioStation = repo::deleteCustomRadioStation,
                                onCapture = { includeOverlay -> repo.sendAction("camera", sub = "capture", b = includeOverlay) },
                                onSnapmaticShutter = { repo.sendAction("camera", sub = "snapmatic_shutter") },
                                onToggleCleanRecording = { repo.sendAction("camera", sub = "clean_recording") },
                                onOpenInGameCamera = {
                                    repo.sendAction("phone_remote", sub = "open_app", str = repo.resolveAppHex("camera", "25584db6"), feedback = "Opening Camera in-game")
                                },
                                onDirector = { sub, iVal, bVal, label ->
                                    repo.sendAction("director", sub = sub, i = iVal.toLong(), b = bVal, feedback = label)
                                },
                                onDirectorFloat = { sub, fVal ->
                                    repo.sendAction("director", sub = sub, f = fVal.toDouble())
                                },
                                onHudBroadcast = { sub, text, isTip ->
                                    repo.sendAction("hud", sub = sub, str = text, b = isTip, feedback = if (sub == "objective_clear") "Cleared objective" else "Broadcast sent")
                                },
                                onScanNearby = repo::scanNearbyEntities,
                                onNpcAction = { sub, handle, label ->
                                    repo.sendAction("npc", sub = sub, i = handle, feedback = label)
                                },
                                onDeleteNpcEntity = repo::deleteNpcEntity,
                                onSpoonerAction = { sub, idx, bVal, label ->
                                    repo.sendAction("spooner", sub = sub, i = idx.toLong(), b = bVal, feedback = label)
                                },
                                onSpoonerNudge = { sub, x, y, z ->
                                    repo.sendAction("spooner", sub = sub, x = x, y = y, z = z)
                                },
                                onQuickOverlay = { sub, enabled, lbl ->
                                    repo.sendAction("quick", sub = sub, b = enabled, feedback = lbl)
                                },
                                onSetAsWallpaper = { fname -> repo.setWallpaperId("gallery:$fname") },
                                onRefreshGallery = repo::refreshGallery,
                                onDeletePhoto = repo::deletePhoto,
                                onOpenSettings = { showSettings = true },
                            )

                            DeckTab.Phone -> PhoneWorkspaceScreen(
                                subTab = phoneSubTab,
                                onSelectSubTab = { phoneSubTab = it },
                                sseLive = conn.sseLive,
                                snapshot = snap,
                                selectedSimId = selectedSimId,
                                activeThread = activeThread,
                                nicknames = nicknames,
                                onSetNickname = repo::setNickname,
                                onSelectSim = repo::selectSim,
                                onOpenThread = repo::loadThread,
                                onCloseThread = repo::clearActiveThread,
                                onSendTextCard = { sender, body ->
                                    repo.sendAction("textcard", sub = sender, str = body, feedback = "Text card sent")
                                },
                                onOpenInGameApp = { slug, hex, label ->
                                    repo.sendAction("phone_remote", sub = "open_app", str = repo.resolveAppHex(slug, hex), feedback = label)
                                },
                                onRemote = { sub, hex -> repo.sendAction("phone_remote", sub = sub, str = hex) },
                                onHeal = { repo.sendAction("fitness", sub = "heal", feedback = "Player healed") },
                                onClean = { repo.sendAction("fitness", sub = "clean", feedback = "Player cleaned") },
                                onPreset = { idx -> repo.sendAction("fitness", sub = "preset", i = idx.toLong(), feedback = "Body preset applied") },
                                onAdjustBodyControl = { idx, v -> repo.sendAction("fitness", sub = "set_control", i = idx.toLong(), f = v.toDouble()) },
                                onResetBody = { repo.sendAction("fitness", sub = "reset_body", feedback = "Body morphs reset") },
                                onRefreshBody = { repo.sendAction("fitness", sub = "refresh") },
                                onFitnessAction = { sub, idx, label -> repo.sendAction("fitness", sub = sub, i = idx.toLong(), feedback = label) },
                                peds = catalog.peds,
                                wornPieces = wornPieces,
                                onScanWornPieces = repo::scanWornPieces,
                                onRemoveWornPiece = repo::removeWornPiece,
                                onPedAction = { sub, idx, beh, label ->
                                    repo.sendAction("ped", sub = sub, i = idx.toLong(), x = beh.toDouble(), feedback = label)
                                },
                                onOpenSettings = { showSettings = true },
                            )
                        }
                    }

                    // Slim 1-tap reconnect pill if LAN SSE stream temporarily drops
                    if (!conn.demoMode && !conn.sseLive && activeTabId != DeckTab.Map.id) {
                        Surface(
                            onClick = { repo.resumeStreamIfConnected(); repo.refreshAll() },
                            shape = RoundedCornerShape(999.dp),
                            color = palette.surfaceElevated,
                            border = BorderStroke(1.dp, palette.warn.copy(alpha = 0.7f)),
                            shadowElevation = 4.dp,
                            modifier = Modifier
                                .align(Alignment.TopCenter)
                                .statusBarsPadding()
                                .padding(top = 6.dp),
                        ) {
                            Text(
                                text = "Reconnecting to PC · Tap to Retry",
                                style = MaterialTheme.typography.labelMedium,
                                color = palette.warn,
                                modifier = Modifier.padding(horizontal = 14.dp, vertical = 6.dp),
                            )
                        }
                    }

                    // Subtle non-invasive update pill when a newer release is available on GitHub
                    if (updateState.available && !updateState.dismissedBanner && activeTabId != DeckTab.Map.id) {
                        Surface(
                            onClick = { showSettings = true },
                            shape = RoundedCornerShape(999.dp),
                            color = palette.surfaceElevated,
                            border = BorderStroke(1.dp, palette.accent.copy(alpha = 0.7f)),
                            shadowElevation = 4.dp,
                            modifier = Modifier
                                .align(Alignment.TopCenter)
                                .statusBarsPadding()
                                .padding(top = if (!conn.demoMode && !conn.sseLive) 42.dp else 6.dp),
                        ) {
                            Text(
                                text = "Update ${updateState.latestVersion} available · Tap to Install",
                                style = MaterialTheme.typography.labelMedium,
                                color = palette.accent,
                                modifier = Modifier.padding(horizontal = 14.dp, vertical = 6.dp),
                            )
                        }
                    }

                    // 5-Tab Floating Bottom Navigation Rail (hidden when reading a full-screen message thread)
                    if (activeThread == null) {
                        val unreadPhone = snap.phone.threads.any { it.unread > 0 } || snap.phone.call.isActive
                        FloatingDeckNavBar(
                            items = listOf(
                                DeckNavItem(DeckTab.Command.id, "Command", Icons.Rounded.Dashboard),
                                DeckNavItem(DeckTab.Map.id, "Map", Icons.Rounded.Map),
                                DeckNavItem(DeckTab.Ops.id, "Ops", Icons.Rounded.DirectionsCar),
                                DeckNavItem(DeckTab.World.id, "World", Icons.Rounded.Public),
                                DeckNavItem(DeckTab.Phone.id, "Phone", Icons.Rounded.Smartphone, badge = unreadPhone),
                            ),
                            selectedId = activeTabId,
                            onSelect = { next ->
                                if (next == DeckTab.World.id && worldSubTab == 2) repo.refreshGallery()
                                activeTabId = next
                            },
                            modifier = Modifier.align(Alignment.BottomCenter),
                        )
                    }
                }
            }
            if (showWhatsNew) {
                WhatsNewDialog(
                    onDismiss = {
                        showWhatsNew = false
                        vm.prefs.saveLastSeenVersion(BuildConfig.VERSION_NAME)
                    },
                )
            }
            if (updateState.available && !updateState.dismissedBanner && !showWhatsNew) {
                UpdateAvailableDialog(
                    state = updateState,
                    onInstall = {
                        scope.launch {
                            updater.downloadAndInstall()?.let { msg ->
                                snackbar.currentSnackbarData?.dismiss()
                                snackbar.showSnackbar(msg, duration = SnackbarDuration.Short)
                            }
                        }
                    },
                    onDismiss = { updater.dismissBanner() },
                )
            }
        }
    }
}
