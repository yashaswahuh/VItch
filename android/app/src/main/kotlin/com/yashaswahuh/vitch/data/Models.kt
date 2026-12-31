package com.yashaswahuh.vitch.data

import kotlinx.serialization.Serializable

@Serializable
data class DiscoveredHost(
    val name: String = "VItch",
    val version: String = "",
    val host: String = "",
    val port: Int = 47620,
    val pairingActive: Boolean = false,
    val connected: Boolean = false,
    val ip: String = "",
)

@Serializable
data class PairRequest(
    val code: String,
    val deviceName: String,
)

@Serializable
data class PairResponse(
    val ok: Boolean = false,
    val token: String = "",
    val version: String = "",
    val host: String = "",
    val build: String = "",
    val error: String = "",
    val attemptsLeft: Int = 0,
)

@Serializable
data class ActionRequest(
    val kind: String,
    val sub: String = "",
    val str: String = "",
    val i: Long = 0,
    val f: Double = 0.0,
    val b: Boolean = false,
    val x: Double = 0.0,
    val y: Double = 0.0,
    val z: Double = 0.0,
)

@Serializable
data class ActionResponse(
    val ok: Boolean = false,
    val error: String = "",
)

@Serializable
data class SaveGuardState(
    val mode: Int = 0,
    val engaged: Boolean = false,
    val reason: String = "",
)

@Serializable
data class TogglesState(
    val godMode: Boolean = false,
    val noClip: Boolean = false,
    val cleanRecording: Boolean = false,
    val neverWanted: Boolean = false,
    val superJump: Boolean = false,
    val infiniteStamina: Boolean = false,
    val fastRegen: Boolean = false,
    val noRagdoll: Boolean = false,
    val invisible: Boolean = false,
    val walkOnWater: Boolean = false,
    val policeIgnore: Boolean = false,
    val everyoneIgnore: Boolean = false,
    val bigHead: Boolean = false,
    val alwaysCleanPlayer: Boolean = false,
    val infiniteConsumables: Boolean = false,
    val cameraViewLock: Int = -1,
    val freecam: Boolean = false,
    val ghostObserver: Boolean = false,
    val moveSpeedMult: Float = 1f,
    val noClipSpeed: Float = 24f,
    val superJumpPower: Float = 2.5f,
    val nightVision: Boolean = false,
    val freezeClock: Boolean = false,
    val followPcClock: Boolean = false,
    val weatherLocked: Boolean = false,
    val selectedWeatherIdx: Int = 0,
    val randomWeather: Boolean = false,
    val timecycleIdx: Int = 0,
    val timeScale: Float = 1f,
    val snowActive: Boolean = false,
    val snowLevel: Float = 0f,
    val rainActive: Boolean = false,
    val rainIntensity: Float = 0f,
    val windActive: Boolean = false,
    val windSpeed: Float = 0f,
    val wetnessActive: Boolean = false,
    val wetnessLevel: Float = 0f,
    val waveActive: Boolean = false,
    val waveHeightScale: Float = 1f,
    val trafficDensity: Float = 1f,
    val pedDensity: Float = 1f,
)

@Serializable
data class TelemetryState(
    val valid: Boolean = false,
    val inVehicle: Boolean = false,
    val speedoUseMph: Boolean = false,
    val x: Float = 0f,
    val y: Float = 0f,
    val z: Float = 0f,
    val heading: Float = 0f,
    val health: Int = 200,
    val maxHealth: Int = 200,
    val armor: Int = 0,
    val wanted: Int = 0,
    val speedKmh: Float = 0f,
    val engineRpm: Int = 0,
    val redlineRpm: Int = 7000,
    val currentGear: Int = 1,
    val wheelspin: Boolean = false,
    val hour: Int = 12,
    val minute: Int = 0,
)

@Serializable
data class PhoneAppTile(
    val id: String = "",
    val slug: String = "",
    val name: String = "",
    val badge: Boolean = false,
)

@Serializable
data class PhoneCallState(
    val state: Int = 0,
    val stateName: String = "idle",
    val contact: String = "",
    val contactName: String = "",
    val direction: Int = 0,
    val end: Int = 0,
    val phase: Int = -1,
) {
    val isActive: Boolean get() = state in 1..3
}

@Serializable
data class PhoneSim(
    val id: String = "",
    val lead: String = "other",
    val leadName: String = "SIM",
    val newestThread: String = "",
)

@Serializable
data class PhoneThreadSummary(
    val id: String = "",
    val simId: String = "",
    val messages: Int = 0,
    val unread: Int = 0,
    val title: String = "",
    val preview: String = "",
)

@Serializable
data class PhoneMessage(
    val key: String = "",
    val text: String = "",
    val unread: Boolean = false,
    val replyState: String = "none",
    val choice: Int = 0,
    val asksReply: Boolean = false,
)

@Serializable
data class ThreadMessagesResponse(
    val threadId: String = "",
    val title: String = "",
    val messages: List<PhoneMessage> = emptyList(),
)

@Serializable
data class PhoneContact(
    val id: String = "",
    val name: String = "",
    val sims: List<String> = emptyList(),
)

@Serializable
data class PhoneReminder(
    val source: String = "",
    val kind: String = "other",
    val title: String = "",
    val action: String = "",
)

@Serializable
data class PhoneState(
    val open: Boolean = false,
    val focusedApp: String = "",
    val generation: Int = 0,
    val homeApps: List<PhoneAppTile> = emptyList(),
    val call: PhoneCallState = PhoneCallState(),
    val sims: List<PhoneSim> = emptyList(),
    val threads: List<PhoneThreadSummary> = emptyList(),
    val contacts: List<PhoneContact> = emptyList(),
    val reminders: List<PhoneReminder> = emptyList(),
)

@Serializable
data class BankBalances(
    val wallet: Long = 0,
    val stash: Long = 0,
    val checking: Long = 0,
    val savings: Long = 0,
    val modAddedWallet: Long = 0,
    val modAddedChecking: Long = 0,
    val modAddedStash: Long = 0,
)

@Serializable
data class RadioStationItem(
    val idx: Int = 0,
    val id: String = "",
    val name: String = "",
    val sourceType: String = "folder",
    val source: String = "",
    val resolvedPath: String = "",
    val trackCount: Int = 0,
    val builtin: Boolean = false,
    val hasCustomIcon: Boolean = false,
    val iconRev: Int = 0,
)

@Serializable
data class GameRadioStationItem(
    val idx: Int = 0,
    val hash: String = "",
    val name: String = "",
)

@Serializable
data class RadioState(
    val activeIdx: Int = -1,
    val nowPlaying: String = "",
    val nowPlayingHash: String = "",
    val nowPlayingIdx: Int = -1,
    val nowTrackTitle: String = "",
    val nowTrackArtist: String = "",
    val gameStations: List<GameRadioStationItem> = emptyList(),
    val radioRootDir: String = "",
    val streamPlaying: Boolean = false,
    val streamVolume: Float = 0.75f,
    val stations: List<RadioStationItem> = emptyList(),
    val boomboxActive: Boolean = false,
    val boomboxAttach: Boolean = true,
    val boomboxTrack: String = "",
    val boomboxVolume: Float = 0.8f,
    val boomboxRange: Float = 45f,
)

@Serializable
data class RadioStationUpsertRequest(
    val id: String = "",
    val name: String,
    val sourceType: String,
    val source: String = "",
)

@Serializable
data class RadioStationUpsertResponse(
    val ok: Boolean = false,
    val id: String = "",
    val error: String = "",
)

@Serializable
data class BodyControlItem(
    val idx: Int = 0,
    val id: String = "",
    val label: String = "",
    val value: Float = 0f,
)

@Serializable
data class OutfitItem(
    val idx: Int = 0,
    val name: String = "",
)

@Serializable
data class FitnessState(
    val controls: List<BodyControlItem> = emptyList(),
    val bodyPresetIdx: Int = 0,
    val stripped: Boolean = false,
    val modelSwapped: Boolean = false,
    val isAnimal: Boolean = false,
    val isBird: Boolean = false,
    val activeModelName: String = "",
    val outfits: List<OutfitItem> = emptyList(),
)

@Serializable
data class BookmarkItem(
    val idx: Int = 0,
    val name: String = "",
    val x: Float = 0f,
    val y: Float = 0f,
    val z: Float = 0f,
)

@Serializable
data class GpsState(
    val favoriteVehicle: String = "",
    val bookmarks: List<BookmarkItem> = emptyList(),
    val mapPinCount: Int = 0,
    val waypointActive: Boolean = false,
    val waypointX: Float = 0f,
    val waypointY: Float = 0f,
)

@Serializable
data class GarageVehicleItem(
    val idx: Int = 0,
    val name: String = "",
)

@Serializable
data class LoadoutItem(
    val idx: Int = 0,
    val name: String = "",
)

@Serializable
data class ArsenalState(
    val zeroRecoil: Boolean = false,
    val infiniteAmmo: Boolean = false,
    val infiniteClip: Boolean = false,
    val oneShotKill: Boolean = false,
    val aimAssist: Boolean = false,
    val aimAssistHeadshot: Boolean = true,
    val aimAssistFov: Float = 0.14f,
    val gunMode: Int = 0,
)

@Serializable
data class VehicleQuickState(
    val autoDrive: Boolean = false,
    val godMode: Boolean = false,
    val autoRepair: Boolean = false,
    val alwaysClean: Boolean = false,
    val infiniteFuel: Boolean = false,
    val armourInstalled: Boolean = false,
    val sirenKitInstalled: Boolean = false,
    val seatbelt: Boolean = false,
    val nitrous: Boolean = false,
    val hornBoost: Boolean = false,
    val lowGravity: Boolean = false,
    val flyMode: Boolean = false,
    val noBurstTyres: Boolean = false,
    val autoFlip: Boolean = false,
    val vehJump: Boolean = false,
    val doorsLocked: Boolean = false,
    val sirenTraffic: Boolean = false,
    val lightsMode: Int = 0,
    val sirenMode: Int = 0,
    val handlingPresetIdx: Int = 0,
    val paintIdx: Int = 0,
    val enginePower: Float = 1f,
    val grip: Float = 1f,
    val brake: Float = 0.65f,
    val customPlate: String = "VITCH 6",
)

@Serializable
data class DirectorState(
    val orbitCam: Boolean = false,
    val dollyPlaying: Boolean = false,
    val dollyLoop: Boolean = false,
    val dollyKeyframes: Int = 0,
    val freecamSpeed: Float = 18f,
    val freecamFov: Float = 65f,
    val orbitRadius: Float = 6f,
    val orbitHeight: Float = 2f,
    val orbitSpeed: Float = 28f,
    val dollyDuration: Float = 10f,
)

@Serializable
data class SpoonerState(
    val camActive: Boolean = false,
    val propCount: Int = 0,
    val selectedIdx: Int = -1,
    val scenes: List<String> = emptyList(),
)

@Serializable
data class StoryFlowState(
    val known: Boolean = false,
    val running: Boolean = false,
    val ticking: Boolean = false,
    val busy: Boolean = false,
    val activeNodes: Int = 0,
)

@Serializable
data class SafetyState(
    val autoBackupBeforeMods: Boolean = true,
    val sessionAutoBackedUp: Boolean = false,
    val rememberOptions: Boolean = true,
    val showSpeedometer: Boolean = false,
    val showMicroHud: Boolean = false,
    val espVehicles: Boolean = false,
    val espPeds: Boolean = false,
    val aimInspector: Boolean = false,
)

@Serializable
data class FavoriteItem(
    val idx: Int = 0,
    val kind: String = "",
    val label: String = "",
)

@Serializable
data class SandboxState(
    val blackHole: Boolean = false,
    val vortex: Boolean = false,
    val repulsor: Boolean = false,
    val superPunch: Boolean = false,
    val freezeTraffic: Boolean = false,
    val streetRiot: Boolean = false,
    val pedsFlee: Boolean = false,
    val groundSlam: Boolean = false,
    val gravityInvert: Boolean = false,
    val carRain: Boolean = false,
    val fireTrail: Boolean = false,
    val earthquake: Boolean = false,
)

@Serializable
data class SquadState(
    val count: Int = 0,
)

@Serializable
data class GameSnapshot(
    val version: String = "0.5.0",
    val build: String = "GTA VI",
    val host: String = "",
    val themeId: Int = 0,
    val saveGuard: SaveGuardState = SaveGuardState(),
    val toggles: TogglesState = TogglesState(),
    val telemetry: TelemetryState = TelemetryState(),
    val phone: PhoneState = PhoneState(),
    val bank: BankBalances = BankBalances(),
    val radio: RadioState = RadioState(),
    val fitness: FitnessState = FitnessState(),
    val gps: GpsState = GpsState(),
    val garage: List<GarageVehicleItem> = emptyList(),
    val loadouts: List<LoadoutItem> = emptyList(),
    val arsenal: ArsenalState = ArsenalState(),
    val vehicle: VehicleQuickState = VehicleQuickState(),
    val director: DirectorState = DirectorState(),
    val spooner: SpoonerState = SpoonerState(),
    val storyFlow: StoryFlowState = StoryFlowState(),
    val safety: SafetyState = SafetyState(),
    val favorites: List<FavoriteItem> = emptyList(),
    val sandbox: SandboxState = SandboxState(),
    val squad: SquadState = SquadState(),
)

@Serializable
data class PropCatalogItem(
    val idx: Int = 0,
    val name: String = "",
    val category: String = "",
)

@Serializable
data class VehiclePartItem(
    val id: Long = 0,
    val name: String = "",
    val installed: Boolean = false,
)

@Serializable
data class VehiclePartsResponse(
    val parts: List<VehiclePartItem> = emptyList(),
)

@Serializable
data class WornPieceItem(
    val id: Long = 0,
    val name: String = "",
    val removed: Boolean = false,
)

@Serializable
data class WornPiecesResponse(
    val pieces: List<WornPieceItem> = emptyList(),
)

@Serializable
data class NearbyEntityItem(
    val handle: Long = 0,
    val kind: String = "ped",
    val dist: Float = 0f,
    val x: Float = 0f,
    val y: Float = 0f,
    val dead: Boolean = false,
)

@Serializable
data class NearbyEntitiesResponse(
    val entities: List<NearbyEntityItem> = emptyList(),
)

@Serializable
data class SaveBackupItem(
    val id: String = "",
    val before: Boolean = false,
    val time: String = "",
    val runner: String = "",
    val bytes: Long = 0,
)

@Serializable
data class SaveBackupsResponse(
    val backups: List<SaveBackupItem> = emptyList(),
)

@Serializable
data class NamedPreset(
    val idx: Int = 0,
    val name: String = "",
)

@Serializable
data class PaintCatalogItem(
    val idx: Int = 0,
    val name: String = "",
    val rgb: Long = 0,
)

@Serializable
data class WeatherPreset(
    val idx: Int = 0,
    val name: String = "",
)

@Serializable
data class Landmark(
    val idx: Int = 0,
    val name: String = "",
    val x: Float = 0f,
    val y: Float = 0f,
    val z: Float = 0f,
)

@Serializable
data class VehicleCatalogItem(
    val idx: Int = 0,
    val name: String = "",
    val category: String = "",
    val id: String = "",
    val addon: Boolean = false,
)

@Serializable
data class CatalogResponse(
    val weathers: List<WeatherPreset> = emptyList(),
    val landmarks: List<Landmark> = emptyList(),
    val vehicles: List<VehicleCatalogItem> = emptyList(),
    val timecycles: List<NamedPreset> = emptyList(),
    val handlingPresets: List<NamedPreset> = emptyList(),
    val paints: List<PaintCatalogItem> = emptyList(),
    val peds: List<NamedPreset> = emptyList(),
    val scenarios: List<NamedPreset> = emptyList(),
    val animScenes: List<NamedPreset> = emptyList(),
    val props: List<PropCatalogItem> = emptyList(),
)

@Serializable
data class GalleryPhoto(
    val name: String = "",
    val size: Long = 0,
    val modifiedMs: Long = 0,
)

@Serializable
data class GalleryListResponse(
    val photos: List<GalleryPhoto> = emptyList(),
)

@Serializable
data class ToastEvent(
    val message: String = "",
)

@Serializable
data class ScreenshotReadyEvent(
    val name: String = "",
)
