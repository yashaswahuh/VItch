package com.yashaswahuh.vitch.data

import android.os.Build
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import okhttp3.sse.EventSource

data class ConnectionUiState(
    val connected: Boolean = false,
    val connecting: Boolean = false,
    val scanning: Boolean = false,
    val hostIp: String = "",
    val hostName: String = "",
    val port: Int = 47620,
    val discoveredHosts: List<DiscoveredHost> = emptyList(),
    val error: String? = null,
    val sseLive: Boolean = false,
    val pingMs: Int? = null,
    val canRetryResume: Boolean = false,
    val demoMode: Boolean = false,
)

class VItchRepository(
    private val client: VItchClient = VItchClient(),
    private val prefs: SessionPrefs = InMemorySessionPrefs(),
    private val scope: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.IO),
) {
    private val initialSaved = prefs.load()

    private val _connection = MutableStateFlow(
        ConnectionUiState(
            hostIp = initialSaved.hostIp,
            hostName = initialSaved.hostName,
            port = initialSaved.port,
            canRetryResume = initialSaved.token.isNotBlank() && initialSaved.hostIp.isNotBlank(),
        ),
    )
    val connection: StateFlow<ConnectionUiState> = _connection.asStateFlow()

    private val _snapshot = MutableStateFlow(GameSnapshot())
    val snapshot: StateFlow<GameSnapshot> = _snapshot.asStateFlow()

    private val _catalog = MutableStateFlow(CatalogResponse())
    val catalog: StateFlow<CatalogResponse> = _catalog.asStateFlow()

    private val _gallery = MutableStateFlow<List<GalleryPhoto>>(emptyList())
    val gallery: StateFlow<List<GalleryPhoto>> = _gallery.asStateFlow()

    private val _vehicleParts = MutableStateFlow<List<VehiclePartItem>>(emptyList())
    val vehicleParts: StateFlow<List<VehiclePartItem>> = _vehicleParts.asStateFlow()

    private val _wornPieces = MutableStateFlow<List<WornPieceItem>>(emptyList())
    val wornPieces: StateFlow<List<WornPieceItem>> = _wornPieces.asStateFlow()

    private val _nearbyEntities = MutableStateFlow<List<NearbyEntityItem>>(emptyList())
    val nearbyEntities: StateFlow<List<NearbyEntityItem>> = _nearbyEntities.asStateFlow()

    private val _saveBackups = MutableStateFlow<List<SaveBackupItem>>(emptyList())
    val saveBackups: StateFlow<List<SaveBackupItem>> = _saveBackups.asStateFlow()

    private val _activeThread = MutableStateFlow<ThreadMessagesResponse?>(null)
    val activeThread: StateFlow<ThreadMessagesResponse?> = _activeThread.asStateFlow()

    private val _selectedSimId = MutableStateFlow<String?>(null)
    val selectedSimId: StateFlow<String?> = _selectedSimId.asStateFlow()

    private val _themeOverride = MutableStateFlow<Int?>(initialSaved.themeOverride)
    val themeOverride: StateFlow<Int?> = _themeOverride.asStateFlow()

    private val _keepScreenAwake = MutableStateFlow(initialSaved.keepScreenAwake)
    val keepScreenAwake: StateFlow<Boolean> = _keepScreenAwake.asStateFlow()

    private val _appearanceMode = MutableStateFlow(initialSaved.appearanceMode)
    val appearanceMode: StateFlow<Int> = _appearanceMode.asStateFlow()

    private val _wallpaperId = MutableStateFlow(initialSaved.wallpaperId)
    val wallpaperId: StateFlow<String> = _wallpaperId.asStateFlow()

    private val _homeLayoutMode = MutableStateFlow(initialSaved.homeLayoutMode)
    val homeLayoutMode: StateFlow<Int> = _homeLayoutMode.asStateFlow()

    private val _nicknames = MutableStateFlow(prefs.loadNicknames())
    val nicknames: StateFlow<Map<String, String>> = _nicknames.asStateFlow()

    private val _completedMapMarkers = MutableStateFlow(prefs.loadCompletedMapMarkers())
    val completedMapMarkers: StateFlow<Set<String>> = _completedMapMarkers.asStateFlow()

    private val _toasts = MutableSharedFlow<String>(extraBufferCapacity = 8)
    val toasts: SharedFlow<String> = _toasts.asSharedFlow()

    // In-memory PNG byte cache (bounded to 24 recent captures)
    private val photoBytesCache = LinkedHashMap<String, ByteArray>(24, 0.75f, true)

    @Volatile
    private var token: String = initialSaved.token
    private var sseSource: EventSource? = null
    private var sseReconnectJob: Job? = null
    private var lanScanJob: Job? = null

    fun selectSim(simId: String?) {
        _selectedSimId.value = simId
    }

    fun setThemeOverride(themeId: Int?) {
        _themeOverride.value = themeId
        prefs.saveThemeOverride(themeId)
    }

    fun setKeepScreenAwake(enabled: Boolean) {
        _keepScreenAwake.value = enabled
        prefs.saveKeepScreenAwake(enabled)
    }

    fun setAppearanceMode(mode: Int) {
        _appearanceMode.value = mode.coerceIn(0, 2)
        prefs.saveAppearanceMode(_appearanceMode.value)
    }

    fun setWallpaperId(id: String) {
        _wallpaperId.value = id
        prefs.saveWallpaperId(id)
    }

    fun setHomeLayoutMode(mode: Int) {
        val clean = mode.coerceIn(0, 1)
        _homeLayoutMode.value = clean
        prefs.saveHomeLayoutMode(clean)
    }

    fun setNickname(id: String, name: String) {
        prefs.saveNickname(id, name)
        _nicknames.update { cur ->
            val next = cur.toMutableMap()
            if (name.isBlank()) next.remove(id) else next[id] = name
            next
        }
    }

    fun toggleMapMarkerCompleted(key: String, label: String = "") {
        if (key.isBlank()) return
        var nowDone = false
        _completedMapMarkers.update { cur ->
            val next = cur.toMutableSet()
            if (next.contains(key)) {
                next.remove(key)
                nowDone = false
            } else {
                next.add(key)
                nowDone = true
            }
            prefs.saveCompletedMapMarkers(next)
            next
        }
        if (label.isNotBlank()) {
            _toasts.tryEmit(if (nowDone) "Marked: $label" else "Unmarked: $label")
        }
    }

    fun resolveAppHex(slug: String, fallbackHex: String): String {
        return _snapshot.value.phone.homeApps
            .firstOrNull { it.slug.equals(slug, ignoreCase = true) && it.id.isNotBlank() }
            ?.id ?: fallbackHex
    }

    fun clearError() {
        _connection.update { it.copy(error = null) }
    }

    fun tryResumeSavedSession() {
        val saved = prefs.load()
        if (saved.token.isBlank() || saved.hostIp.isBlank()) return
        if (_connection.value.connected || _connection.value.connecting) return

        token = saved.token
        scope.launch {
            _connection.update {
                it.copy(
                    connecting = true,
                    hostIp = saved.hostIp,
                    hostName = saved.hostName,
                    port = saved.port,
                    error = null,
                )
            }
            client.fetchSnapshot(saved.hostIp, saved.port, saved.token)
                .onSuccess { snap ->
                    _snapshot.value = snap
                    _connection.update {
                        it.copy(
                            connected = true,
                            connecting = false,
                            hostIp = saved.hostIp,
                            hostName = snap.host.ifBlank { saved.hostName.ifBlank { saved.hostIp } },
                            port = saved.port,
                            error = null,
                            canRetryResume = false,
                        )
                    }
                    startSessionSync(skipInitialSnapshot = true)
                }
                .onFailure { err ->
                    if (err is UnauthorizedException) {
                        token = ""
                        prefs.clearToken()
                        _connection.update {
                            it.copy(
                                connected = false,
                                connecting = false,
                                canRetryResume = false,
                                error = null,
                            )
                        }
                    } else {
                        _connection.update {
                            it.copy(
                                connected = false,
                                connecting = false,
                                canRetryResume = true,
                                error = "Could not reach ${saved.hostIp}:${saved.port} — tap Reconnect when game is running",
                            )
                        }
                    }
                }
        }
    }

    fun scanLan() {
        lanScanJob?.cancel()
        lanScanJob = scope.launch {
            _connection.update { it.copy(scanning = true, error = null) }
            val savedIp = _connection.value.hostIp.trim()
            val savedPort = _connection.value.port
            val hosts = coroutineScope {
                val udpDeferred = async { LanDiscovery.scanOnce() }
                val usbDeferred = async {
                    client.probeInfo("127.0.0.1", 47620).getOrNull()?.copy(ip = "127.0.0.1", port = 47620)
                }
                val lastDeferred = async {
                    if (savedIp.isNotBlank() && savedIp != "127.0.0.1") {
                        client.probeInfo(savedIp, savedPort).getOrNull()?.copy(ip = savedIp, port = savedPort)
                    } else {
                        null
                    }
                }

                val merged = LinkedHashMap<String, DiscoveredHost>()
                for (h in udpDeferred.await()) merged["${h.ip}:${h.port}"] = h
                usbDeferred.await()?.let { merged.putIfAbsent("${it.ip}:${it.port}", it) }
                lastDeferred.await()?.let { merged.putIfAbsent("${it.ip}:${it.port}", it) }
                merged.values.sortedWith(
                    compareByDescending<DiscoveredHost> { it.pairingActive }
                        .thenByDescending { it.ip == "127.0.0.1" },
                )
            }
            _connection.update { st ->
                val picked = if (st.hostIp.isBlank() && hosts.isNotEmpty()) hosts.first().ip else st.hostIp
                val pickedName = if (st.hostName.isBlank() && hosts.isNotEmpty()) hosts.first().host else st.hostName
                st.copy(
                    scanning = false,
                    discoveredHosts = hosts,
                    hostIp = picked,
                    hostName = pickedName,
                )
            }
        }
    }

    fun selectHost(ip: String, port: Int = 47620, name: String = "") {
        _connection.update { it.copy(hostIp = ip.trim(), port = port, hostName = name, error = null) }
    }

    /** Parses `vitch://<ip>:<port>/<code>` from a QR code or deep link and starts pairing immediately. */
    fun pairFromUri(rawUri: String): Boolean {
        val trimmed = rawUri.trim()
        if (!trimmed.startsWith("vitch://", ignoreCase = true)) return false
        val body = trimmed.substring(8)
        val slash = body.indexOf('/')
        if (slash <= 0) return false
        val hostPort = body.substring(0, slash)
        val code = body.substring(slash + 1).filter { it.isDigit() }
        if (code.length != 6) return false
        val colon = hostPort.lastIndexOf(':')
        val ip = if (colon > 0) hostPort.substring(0, colon) else hostPort
        val port = if (colon > 0) hostPort.substring(colon + 1).toIntOrNull()?.coerceIn(1024, 65535) ?: 47620 else 47620
        if (ip.isBlank()) return false
        pairWithCode(ip, port, code)
        return true
    }

    fun pairWithCode(hostIp: String, port: Int, code: String, deviceName: String = defaultDeviceName()) {
        val cleanIp = hostIp.trim()
        val cleanCode = code.filter { it.isDigit() }
        if (cleanCode == PREVIEW_ACCESS_CODE) {
            enterPreviewMode()
            return
        }
        if (cleanIp.isBlank()) {
            _connection.update { it.copy(error = "Select a PC or enter its IP address first") }
            return
        }
        if (cleanCode.length != 6) {
            _connection.update { it.copy(error = "Enter the 6-digit code shown on your in-game phone") }
            return
        }

        scope.launch {
            _connection.update { it.copy(connecting = true, hostIp = cleanIp, port = port, error = null) }
            val res = client.pair(cleanIp, port, cleanCode, deviceName)
            res.onSuccess { pr ->
                if (pr.ok && pr.token.isNotBlank()) {
                    val resolvedHost = pr.host.ifBlank { cleanIp }
                    token = pr.token
                    prefs.saveConnection(cleanIp, port, resolvedHost, pr.token)
                    _connection.update {
                        it.copy(
                            connected = true,
                            connecting = false,
                            hostIp = cleanIp,
                            hostName = resolvedHost,
                            port = port,
                            error = null,
                            canRetryResume = false,
                        )
                    }
                    startSessionSync()
                } else {
                    val hint = if (pr.attemptsLeft > 0) " (${pr.attemptsLeft} tries left)" else ""
                    _connection.update {
                        it.copy(
                            connecting = false,
                            error = (pr.error.ifBlank { "Pairing rejected" }) + hint,
                        )
                    }
                }
            }.onFailure { err ->
                _connection.update {
                    it.copy(
                        connecting = false,
                        error = "Cannot reach $cleanIp:$port (${err.message ?: "check Wi-Fi/Firewall or USB ADB"})",
                    )
                }
            }
        }
    }

    private fun startSessionSync(skipInitialSnapshot: Boolean = false) {
        val st = _connection.value
        val tok = token
        if (!st.connected || tok.isBlank()) return

        scope.launch {
            if (!skipInitialSnapshot) {
                client.fetchSnapshot(st.hostIp, st.port, tok)
                    .onSuccess { _snapshot.value = it }
                    .onFailure { if (it is UnauthorizedException) handleRemoteDisconnect("Session expired") }
            }
            client.fetchCatalog(st.hostIp, st.port, tok)
                .onSuccess { _catalog.value = it }
                .onFailure { if (it is UnauthorizedException) handleRemoteDisconnect("Session expired") }
            client.fetchGallery(st.hostIp, st.port, tok)
                .onSuccess { _gallery.value = it }
                .onFailure { if (it is UnauthorizedException) handleRemoteDisconnect("Session expired") }
        }
        startEventStreamLoop()
    }

    private fun startEventStreamLoop() {
        sseReconnectJob?.cancel()
        sseSource?.cancel()
        sseReconnectJob = scope.launch {
            var backoffMs = 1000L
            while (isActive && _connection.value.connected && token.isNotBlank()) {
                val st = _connection.value
                val tok = token
                val closedSignal = kotlinx.coroutines.CompletableDeferred<Boolean>()

                sseSource = client.openEventStream(
                    host = st.hostIp,
                    port = st.port,
                    token = tok,
                    onOpen = {
                        backoffMs = 1000L
                        _connection.update { it.copy(sseLive = true) }
                    },
                    onEvent = { type, data ->
                        backoffMs = 1000L
                        _connection.update { if (!it.sseLive) it.copy(sseLive = true) else it }
                        handleSseEvent(type, data)
                    },
                    onClosed = { unauthorized ->
                        _connection.update { it.copy(sseLive = false) }
                        if (!closedSignal.isCompleted) closedSignal.complete(unauthorized)
                    },
                )

                val unauthorized = closedSignal.await()
                if (unauthorized) {
                    handleRemoteDisconnect("Disconnected by game")
                    break
                }
                delay(backoffMs)
                backoffMs = (backoffMs * 2).coerceAtMost(8000L)
            }
        }
    }

    private fun handleSseEvent(type: String, data: String) {
        when (type) {
            "snapshot" -> {
                runCatching { client.json.decodeFromString(GameSnapshot.serializer(), data) }
                    .onSuccess { _snapshot.value = it }
            }
            "call" -> {
                runCatching { client.json.decodeFromString(PhoneCallState.serializer(), data) }
                    .onSuccess { call ->
                        _snapshot.update { it.copy(phone = it.phone.copy(call = call)) }
                    }
            }
            "screenshot_ready" -> {
                runCatching { client.json.decodeFromString(ScreenshotReadyEvent.serializer(), data) }
                    .onSuccess { refreshGallery() }
            }
            "vehicle_parts" -> {
                runCatching { client.json.decodeFromString(VehiclePartsResponse.serializer(), data) }
                    .onSuccess { _vehicleParts.value = it.parts }
            }
            "wardrobe_pieces" -> {
                runCatching { client.json.decodeFromString(WornPiecesResponse.serializer(), data) }
                    .onSuccess { _wornPieces.value = it.pieces }
            }
            "nearby_entities" -> {
                runCatching { client.json.decodeFromString(NearbyEntitiesResponse.serializer(), data) }
                    .onSuccess { _nearbyEntities.value = it.entities }
            }
            "saves" -> {
                runCatching { client.json.decodeFromString(SaveBackupsResponse.serializer(), data) }
                    .onSuccess { _saveBackups.value = it.backups }
            }
            "toast" -> {
                runCatching { client.json.decodeFromString(ToastEvent.serializer(), data) }
                    .onSuccess { ev -> if (ev.message.isNotBlank()) _toasts.tryEmit(ev.message) }
            }
            "disconnected" -> handleRemoteDisconnect("Disconnected from PC")
        }
    }

    private fun clearSessionCaches() {
        _vehicleParts.value = emptyList()
        _wornPieces.value = emptyList()
        _nearbyEntities.value = emptyList()
        _saveBackups.value = emptyList()
        _gallery.value = emptyList()
        _catalog.value = CatalogResponse()
    }

    private fun handleRemoteDisconnect(reason: String) {
        sseSource?.cancel()
        sseSource = null
        sseReconnectJob?.cancel()
        token = ""
        prefs.clearToken()
        synchronized(photoBytesCache) { photoBytesCache.clear() }
        clearSessionCaches()
        _activeThread.value = null
        _connection.update { it.copy(connected = false, sseLive = false, pingMs = null, canRetryResume = false, error = reason) }
    }

    /** Closes local SSE stream without revoking the PC session token (used on backgrounding / teardown). */
    fun pauseStream() {
        sseSource?.cancel()
        sseSource = null
        sseReconnectJob?.cancel()
        _connection.update { it.copy(sseLive = false) }
    }

    /** Resumes SSE stream when returning to foreground while connected. */
    fun resumeStreamIfConnected() {
        if (_connection.value.connected && token.isNotBlank() && (sseReconnectJob == null || sseReconnectJob?.isActive != true)) {
            startEventStreamLoop()
            refreshAll()
        }
    }

    /** Cancels background coroutines and closes HTTP pools when ViewModel is cleared. */
    fun close() {
        pauseStream()
        lanScanJob?.cancel()
        scope.coroutineContext[Job]?.cancel()
        client.shutdown()
    }

    fun disconnect() {
        val st = _connection.value
        if (st.demoMode) {
            val saved = prefs.load()
            clearSessionCaches()
            _activeThread.value = null
            _connection.update {
                it.copy(
                    connected = false,
                    demoMode = false,
                    sseLive = false,
                    hostIp = saved.hostIp,
                    hostName = saved.hostName,
                    port = saved.port,
                    canRetryResume = saved.token.isNotBlank() && saved.hostIp.isNotBlank(),
                    error = null,
                )
            }
            return
        }
        val tok = token
        sseSource?.cancel()
        sseSource = null
        sseReconnectJob?.cancel()
        token = ""
        prefs.clearToken()
        synchronized(photoBytesCache) { photoBytesCache.clear() }
        clearSessionCaches()
        _activeThread.value = null
        _connection.update { it.copy(connected = false, demoMode = false, sseLive = false, pingMs = null, canRetryResume = false, error = null) }
        if (tok.isNotBlank() && st.hostIp.isNotBlank()) {
            scope.launch { client.disconnect(st.hostIp, st.port, tok) }
        }
    }

    fun refreshAll() {
        val st = _connection.value
        if (st.demoMode) {
            _toasts.tryEmit("Preview mode (offline)")
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.fetchSnapshot(st.hostIp, st.port, tok)
                .onSuccess { _snapshot.value = it }
                .onFailure { if (it is UnauthorizedException) handleRemoteDisconnect("Session expired") }
            client.fetchCatalog(st.hostIp, st.port, tok)
                .onSuccess { _catalog.value = it }
                .onFailure { if (it is UnauthorizedException) handleRemoteDisconnect("Session expired") }
            client.fetchGallery(st.hostIp, st.port, tok)
                .onSuccess { _gallery.value = it }
                .onFailure { if (it is UnauthorizedException) handleRemoteDisconnect("Session expired") }
        }
    }

    fun loadThread(threadId: String) {
        val st = _connection.value
        if (st.demoMode) {
            val summary = _snapshot.value.phone.threads.firstOrNull { it.id == threadId }
            _activeThread.value = ThreadMessagesResponse(
                threadId = threadId,
                title = summary?.title ?: "Preview Thread",
                messages = listOf(
                    PhoneMessage("demo_1", summary?.preview ?: "Meet at Vice Beach pier after dark.", unread = false),
                    PhoneMessage("demo_2", "Bring the Banshee — VCPD patrol clears out around 21:00.", unread = true),
                ),
            )
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.fetchThreadMessages(st.hostIp, st.port, tok, threadId)
                .onSuccess { _activeThread.value = it }
                .onFailure { err ->
                    if (err is UnauthorizedException) handleRemoteDisconnect("Session expired")
                    else _toasts.tryEmit("Failed to load thread")
                }
        }
    }

    fun clearActiveThread() {
        _activeThread.value = null
    }

    fun refreshGallery() {
        val st = _connection.value
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.fetchGallery(st.hostIp, st.port, tok)
                .onSuccess { _gallery.value = it }
                .onFailure { if (it is UnauthorizedException) handleRemoteDisconnect("Session expired") }
        }
    }

    suspend fun loadLivePreviewBytes(): ByteArray? {
        val st = _connection.value
        val tok = token
        if (!st.connected || tok.isBlank()) return null
        val res = client.fetchLivePreviewBytes(st.hostIp, st.port, tok)
        if (res.exceptionOrNull() is UnauthorizedException) {
            handleRemoteDisconnect("Session expired")
            return null
        }
        return res.getOrNull()
    }

    suspend fun loadPhotoBytes(filename: String): ByteArray? {
        synchronized(photoBytesCache) {
            photoBytesCache[filename]?.let { return it }
        }
        val st = _connection.value
        val tok = token
        if (!st.connected || tok.isBlank()) return null
        val res = client.fetchPhotoBytes(st.hostIp, st.port, tok, filename)
        if (res.exceptionOrNull() is UnauthorizedException) {
            handleRemoteDisconnect("Session expired")
            return null
        }
        val bytes = res.getOrNull() ?: return null
        synchronized(photoBytesCache) {
            photoBytesCache[filename] = bytes
            if (photoBytesCache.size > 24) {
                val eldest = photoBytesCache.entries.iterator().next().key
                photoBytesCache.remove(eldest)
            }
        }
        return bytes
    }

    private val previewRadioIcons = java.util.concurrent.ConcurrentHashMap<String, ByteArray>()

    suspend fun loadRadioIconBytes(stationId: String): ByteArray? {
        if (stationId.isBlank() || stationId == "vitch_fm") return null
        val st = _connection.value
        if (st.demoMode) return previewRadioIcons[stationId]
        val tok = token
        if (!st.connected || tok.isBlank()) return null
        return client.fetchRadioIconBytes(st.hostIp, st.port, tok, stationId).getOrNull()
    }

    suspend fun saveCustomRadioStation(
        id: String,
        name: String,
        sourceType: String,
        source: String,
        iconBytes: ByteArray?,
        iconIsJpeg: Boolean,
        removeIcon: Boolean,
    ): String? {
        val cleanName = name.trim()
        val cleanSource = source.trim()
        val st = _connection.value
        if (st.demoMode) {
            val targetId = id.ifBlank {
                cleanName.lowercase().replace(Regex("[^a-z0-9]+"), "_").trim('_').ifBlank { "radio" } +
                    "_" + (System.currentTimeMillis() % 9999)
            }
            if (iconBytes != null && targetId != "vitch_fm") {
                previewRadioIcons[targetId] = iconBytes
            } else if (removeIcon) {
                previewRadioIcons.remove(targetId)
            }
            _snapshot.update { cur ->
                val list = cur.radio.stations.toMutableList()
                val existingIdx = list.indexOfFirst { it.id == targetId }
                if (existingIdx >= 0) {
                    val old = list[existingIdx]
                    list[existingIdx] = old.copy(
                        name = if (old.builtin) "VItch FM" else cleanName,
                        sourceType = sourceType,
                        source = cleanSource,
                        resolvedPath = if (sourceType == "stream") cleanSource else "mods\\VItch\\radio\\${cleanSource.ifBlank { old.id }}",
                        hasCustomIcon = !old.builtin && previewRadioIcons.containsKey(targetId),
                        iconRev = old.iconRev + 1,
                    )
                } else {
                    list.add(
                        RadioStationItem(
                            idx = list.size,
                            id = targetId,
                            name = cleanName,
                            sourceType = sourceType,
                            source = cleanSource,
                            resolvedPath = if (sourceType == "stream") cleanSource else "mods\\VItch\\radio\\${cleanSource.ifBlank { targetId }}",
                            trackCount = 0,
                            builtin = false,
                            hasCustomIcon = previewRadioIcons.containsKey(targetId),
                            iconRev = 1,
                        ),
                    )
                }
                cur.copy(radio = cur.radio.copy(stations = list.mapIndexed { idx, s -> s.copy(idx = idx) }))
            }
            _toasts.tryEmit("[Preview] Saved $cleanName")
            return targetId
        }

        val tok = token
        if (!st.connected || tok.isBlank()) return null
        val res = client.upsertRadioStation(
            st.hostIp,
            st.port,
            tok,
            RadioStationUpsertRequest(id = id, name = cleanName, sourceType = sourceType, source = cleanSource),
        ).getOrElse {
            _toasts.tryEmit("Failed to save station: ${it.message}")
            return null
        }
        if (!res.ok || res.id.isBlank()) {
            _toasts.tryEmit(res.error.ifBlank { "Could not save station" })
            return null
        }
        val finalId = res.id
        if (iconBytes != null && finalId != "vitch_fm") {
            client.uploadRadioIcon(st.hostIp, st.port, tok, finalId, iconBytes, iconIsJpeg)
        } else if (removeIcon && finalId != "vitch_fm") {
            client.deleteRadioIcon(st.hostIp, st.port, tok, finalId)
        }
        _toasts.tryEmit("Saved station: $cleanName")
        return finalId
    }

    suspend fun deleteCustomRadioStation(stationId: String) {
        if (stationId.isBlank() || stationId == "vitch_fm") return
        val st = _connection.value
        if (st.demoMode) {
            previewRadioIcons.remove(stationId)
            _snapshot.update { cur ->
                val list = cur.radio.stations.filterNot { it.id == stationId }.mapIndexed { idx, s -> s.copy(idx = idx) }
                cur.copy(radio = cur.radio.copy(stations = list, activeIdx = 0.coerceAtMost(list.lastIndex)))
            }
            _toasts.tryEmit("[Preview] Deleted station")
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        client.deleteRadioStation(st.hostIp, st.port, tok, stationId)
            .onSuccess { if (it) _toasts.tryEmit("Deleted custom station") }
            .onFailure { _toasts.tryEmit("Delete failed: ${it.message}") }
    }

    fun deletePhoto(filename: String) {
        val st = _connection.value
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.deletePhoto(st.hostIp, st.port, tok, filename)
                .onSuccess { ok ->
                    if (ok) {
                        synchronized(photoBytesCache) { photoBytesCache.remove(filename) }
                        refreshGallery()
                        _toasts.tryEmit("Deleted $filename")
                    }
                }
                .onFailure { err ->
                    if (err is UnauthorizedException) handleRemoteDisconnect("Session expired")
                }
        }
    }

    private fun enterPreviewMode() {
        sseSource?.cancel()
        sseSource = null
        sseReconnectJob?.cancel()
        _activeThread.value = null
        _snapshot.value = GameSnapshot(
            version = "0.5.1",
            build = "Offline Preview",
            host = "Preview Mode",
            themeId = _themeOverride.value ?: 0,
            telemetry = TelemetryState(
                valid = true,
                inVehicle = true,
                x = 1284.5f,
                y = -2140.2f,
                z = 14.8f,
                heading = 112.0f,
                health = 185,
                maxHealth = 200,
                wanted = 2,
                speedKmh = 142.0f,
                hour = 19,
                minute = 45,
            ),
            phone = PhoneState(
                open = false,
                sims = listOf(
                    PhoneSim("sim_jason", "jason", "Jason", "th_lucia"),
                    PhoneSim("sim_lucia", "lucia", "Lucia", "th_brian"),
                ),
                threads = listOf(
                    PhoneThreadSummary("th_lucia", "sim_jason", 14, 1, "Lucia", "Meet by Ocean Beach pier at sunset."),
                    PhoneThreadSummary("th_brian", "sim_lucia", 6, 0, "Brian", "Garage key is under the mat."),
                    PhoneThreadSummary("th_cal", "sim_jason", 9, 0, "Cal Hampton", "Keys bridge is clear right now."),
                ),
                contacts = listOf(
                    PhoneContact("c_lucia", "Lucia", listOf("sim_jason")),
                    PhoneContact("c_brian", "Brian", listOf("sim_lucia")),
                    PhoneContact("c_cal", "Cal Hampton", listOf("sim_jason")),
                ),
                reminders = listOf(
                    PhoneReminder("th_lucia", "text", "Lucia", "New message"),
                    PhoneReminder("news_1", "news", "Weazel News", "Storm front moving off Leonida Keys"),
                ),
            ),
            bank = BankBalances(wallet = 42500, stash = 180000, checking = 315000, savings = 900000),
            radio = RadioState(
                activeIdx = 0,
                nowPlaying = "VItch FM",
                radioRootDir = "mods\\VItch\\radio",
                streamVolume = 0.75f,
                stations = listOf(
                    RadioStationItem(
                        idx = 0,
                        id = "vitch_fm",
                        name = "VItch FM",
                        sourceType = "folder",
                        source = "",
                        resolvedPath = "mods\\VItch\\radio",
                        trackCount = 12,
                        builtin = true,
                        hasCustomIcon = false,
                        iconRev = 0,
                    ),
                ),
            ),
            fitness = FitnessState(
                controls = listOf(
                    BodyControlItem(0, "muscle", "Muscle Definition", 0.35f),
                    BodyControlItem(1, "weight", "Body Mass", 0.0f),
                    BodyControlItem(2, "stamina", "Athletic Tone", 0.50f),
                ),
                outfits = listOf(
                    OutfitItem(0, "Vice Beach Linen"),
                    OutfitItem(1, "Night Heist Tactical"),
                ),
            ),
            spooner = SpoonerState(
                camActive = false,
                propCount = 3,
                selectedIdx = 0,
                scenes = listOf("beach_stunt_park.vscene", "keys_roadblock.vscene"),
            ),
            storyFlow = StoryFlowState(
                known = true,
                running = true,
                ticking = true,
                busy = false,
                activeNodes = 4,
            ),
            safety = SafetyState(
                autoBackupBeforeMods = true,
                sessionAutoBackedUp = false,
                rememberOptions = true,
                showSpeedometer = true,
                showMicroHud = false,
            ),
            favorites = emptyList(),
            gps = GpsState(
                favoriteVehicle = "",
                bookmarks = listOf(
                    BookmarkItem(0, "Ocean Beach Pier", 1412f, -2210f, 9f),
                    BookmarkItem(1, "Keys Bridge Overlook", -1890f, -4910f, 18f),
                ),
                waypointActive = true,
                waypointX = 1412f,
                waypointY = -2210f,
            ),
            garage = listOf(
                GarageVehicleItem(0, "Banshee GTS"),
                GarageVehicleItem(1, "Cheetah Classic"),
                GarageVehicleItem(2, "Comet Retro"),
            ),
            loadouts = listOf(
                LoadoutItem(0, "Street Kit"),
                LoadoutItem(1, "Heavy Loadout"),
            ),
            squad = SquadState(count = 2),
        )
        _catalog.value = CatalogResponse(
            weathers = listOf(
                WeatherPreset(0, "Extra Sunny"),
                WeatherPreset(1, "Clear"),
                WeatherPreset(2, "Clouds"),
                WeatherPreset(3, "Overcast"),
                WeatherPreset(4, "Rain"),
                WeatherPreset(5, "Thunder"),
                WeatherPreset(6, "Foggy"),
            ),
            landmarks = listOf(
                Landmark(0, "Ocean Beach", 1412f, -2210f, 9f),
                Landmark(1, "Vice City Downtown", 420f, -1180f, 24f),
                Landmark(2, "Leonida Keys", -1890f, -4910f, 18f),
                Landmark(3, "Port Gellhorn", -2650f, 1120f, 15f),
                Landmark(4, "Vice International Airport", -1040f, -2950f, 13f),
            ),
            vehicles = listOf(
                VehicleCatalogItem(0, "Banshee GTS", "Cars sport", "banshee"),
                VehicleCatalogItem(1, "Cheetah Classic", "Cars sport", "cheetah2"),
                VehicleCatalogItem(2, "Coquette D10", "Cars sport", "coquette4"),
                VehicleCatalogItem(3, "Infernus", "Cars super", "infernus"),
                VehicleCatalogItem(4, "Turismo Classic", "Cars super", "turismo2"),
                VehicleCatalogItem(5, "Dominator GT", "Cars muscle", "dominator9"),
                VehicleCatalogItem(6, "Sultan RS", "Cars sport", "sultanrs"),
                VehicleCatalogItem(7, "Maverick", "Helicopters", "maverick"),
            ),
            timecycles = listOf(
                NamedPreset(0, "Default"),
                NamedPreset(1, "Golden Hour"),
                NamedPreset(2, "Vice Neon"),
                NamedPreset(3, "Noir Contrast"),
                NamedPreset(4, "Tropical Haze"),
            ),
            handlingPresets = listOf(
                NamedPreset(0, "Stock"),
                NamedPreset(1, "Drift"),
                NamedPreset(2, "Grip"),
                NamedPreset(3, "Rally"),
                NamedPreset(4, "Super"),
            ),
            paints = listOf(
                PaintCatalogItem(0, "Midnight Black", 0x141418),
                PaintCatalogItem(1, "Pearl White", 0xF2F2F5),
                PaintCatalogItem(2, "Vice Red", 0xE53935),
                PaintCatalogItem(3, "Flamingo Pink", 0xFF3E72),
                PaintCatalogItem(4, "Ocean Cyan", 0x29B6F6),
                PaintCatalogItem(5, "Palm Green", 0x43A047),
                PaintCatalogItem(6, "Sunset Gold", 0xFFB300),
                PaintCatalogItem(7, "Neon Violet", 0xAB47BC),
                PaintCatalogItem(8, "Graphite Metallic", 0x424752),
                PaintCatalogItem(9, "Cobalt Blue", 0x1E56D9),
            ),
            peds = listOf(
                NamedPreset(0, "Jason"),
                NamedPreset(1, "Lucia"),
                NamedPreset(2, "VCPD Officer"),
                NamedPreset(3, "Beach Lifeguard"),
                NamedPreset(4, "Rottweiler (Dog)"),
                NamedPreset(5, "Leonida Gator"),
                NamedPreset(6, "Coastal Seagull (Bird)"),
            ),
            scenarios = listOf(
                NamedPreset(0, "Lean Against Wall"),
                NamedPreset(1, "Smoke Cigarette"),
                NamedPreset(2, "Check Smartphone"),
                NamedPreset(3, "Binoculars"),
            ),
            animScenes = listOf(
                NamedPreset(0, "Beach Lounge"),
                NamedPreset(1, "Club Dance"),
                NamedPreset(2, "Arms Folded Idle"),
            ),
            props = listOf(
                PropCatalogItem(0, "Stunt Ramp Large", "Stunt"),
                PropCatalogItem(1, "Concrete Barrier", "Street"),
                PropCatalogItem(2, "Beach Umbrella", "Beach"),
                PropCatalogItem(3, "Floodlight Tower", "Lighting"),
            ),
        )
        _gallery.value = emptyList()
        _connection.update {
            it.copy(
                connected = true,
                connecting = false,
                demoMode = true,
                hostIp = "offline",
                hostName = "Preview Mode",
                sseLive = false,
                error = null,
            )
        }
        _toasts.tryEmit("Offline UI Preview active (code 000000)")
    }

    private fun handlePreviewAction(
        kind: String,
        sub: String,
        str: String,
        i: Long,
        f: Double,
        b: Boolean,
        x: Double,
        y: Double,
        z: Double,
        feedback: String?,
    ) {
        _snapshot.update { cur ->
            when (kind) {
                "quick" -> when (sub) {
                    "god", "toggle_god" -> cur.copy(toggles = cur.toggles.copy(godMode = !cur.toggles.godMode))
                    "noclip", "toggle_noclip" -> cur.copy(toggles = cur.toggles.copy(noClip = !cur.toggles.noClip))
                    "clean_rec" -> cur.copy(toggles = cur.toggles.copy(cleanRecording = !cur.toggles.cleanRecording))
                    "never_wanted" -> cur.copy(toggles = cur.toggles.copy(neverWanted = !cur.toggles.neverWanted))
                    "super_jump" -> cur.copy(toggles = cur.toggles.copy(superJump = !cur.toggles.superJump))
                    "infinite_stamina" -> cur.copy(toggles = cur.toggles.copy(infiniteStamina = !cur.toggles.infiniteStamina))
                    "fast_regen" -> cur.copy(toggles = cur.toggles.copy(fastRegen = !cur.toggles.fastRegen))
                    "no_ragdoll" -> cur.copy(toggles = cur.toggles.copy(noRagdoll = !cur.toggles.noRagdoll))
                    "invisible" -> cur.copy(toggles = cur.toggles.copy(invisible = !cur.toggles.invisible))
                    "walk_on_water" -> cur.copy(toggles = cur.toggles.copy(walkOnWater = !cur.toggles.walkOnWater))
                    "police_ignore" -> cur.copy(toggles = cur.toggles.copy(policeIgnore = !cur.toggles.policeIgnore))
                    "everyone_ignore" -> cur.copy(toggles = cur.toggles.copy(everyoneIgnore = !cur.toggles.everyoneIgnore))
                    "big_head" -> cur.copy(toggles = cur.toggles.copy(bigHead = !cur.toggles.bigHead))
                    "always_clean" -> cur.copy(toggles = cur.toggles.copy(alwaysCleanPlayer = !cur.toggles.alwaysCleanPlayer))
                    "infinite_consumables" -> cur.copy(toggles = cur.toggles.copy(infiniteConsumables = !cur.toggles.infiniteConsumables))
                    "move_speed" -> cur.copy(toggles = cur.toggles.copy(moveSpeedMult = f.toFloat().coerceIn(1f, 3f)))
                    "noclip_speed" -> cur.copy(toggles = cur.toggles.copy(noClipSpeed = f.toFloat().coerceIn(5f, 80f)))
                    "super_jump_power" -> cur.copy(toggles = cur.toggles.copy(superJumpPower = f.toFloat().coerceIn(1.5f, 6f)))
                    "camera_view" -> cur.copy(toggles = cur.toggles.copy(cameraViewLock = i.toInt()))
                    "save_guard_mode" -> cur.copy(saveGuard = cur.saveGuard.copy(mode = i.toInt().coerceIn(0, 2)))
                    "speedo_unit" -> cur.copy(telemetry = cur.telemetry.copy(speedoUseMph = b))
                    "pc_speedo" -> cur.copy(safety = cur.safety.copy(showSpeedometer = b))
                    "pc_micro_hud" -> cur.copy(safety = cur.safety.copy(showMicroHud = b))
                    "remember_options" -> cur.copy(safety = cur.safety.copy(rememberOptions = b))
                    "esp_vehicles" -> cur.copy(safety = cur.safety.copy(espVehicles = b))
                    "esp_peds" -> cur.copy(safety = cur.safety.copy(espPeds = b))
                    "aim_inspector" -> cur.copy(safety = cur.safety.copy(aimInspector = b))
                    "fav_remove" -> {
                        val next = cur.favorites.filterNot { it.idx == i.toInt() }.mapIndexed { idx, f -> f.copy(idx = idx) }
                        cur.copy(favorites = next)
                    }
                    "apply_preset" -> when (str) {
                        "story" -> cur.copy(
                            toggles = TogglesState(),
                            arsenal = ArsenalState(),
                            vehicle = VehicleQuickState(),
                            sandbox = SandboxState(),
                            telemetry = cur.telemetry.copy(wanted = 0, health = cur.telemetry.maxHealth),
                        )
                        "cruise" -> cur.copy(
                            toggles = cur.toggles.copy(neverWanted = true),
                            vehicle = cur.vehicle.copy(godMode = true, autoRepair = true, alwaysClean = true, infiniteFuel = true, nitrous = true),
                            telemetry = cur.telemetry.copy(wanted = 0),
                        )
                        "cinema" -> cur.copy(
                            toggles = cur.toggles.copy(cleanRecording = true, freezeClock = true, ghostObserver = true),
                        )
                        "chaos" -> cur.copy(
                            toggles = cur.toggles.copy(godMode = true, superJump = true, infiniteStamina = true),
                            vehicle = cur.vehicle.copy(godMode = true),
                            arsenal = cur.arsenal.copy(infiniteAmmo = true, infiniteClip = true, gunMode = 1),
                        )
                        else -> cur
                    }
                    "heal" -> cur.copy(telemetry = cur.telemetry.copy(health = cur.telemetry.maxHealth))
                    "reset" -> cur.copy(toggles = TogglesState())
                    "panic_reset" -> cur.copy(
                        toggles = TogglesState(),
                        arsenal = ArsenalState(),
                        vehicle = VehicleQuickState(),
                        sandbox = SandboxState(),
                        telemetry = cur.telemetry.copy(wanted = 0),
                    )
                    else -> cur
                }
                "vehicle" -> when (sub) {
                    "god_mode" -> cur.copy(vehicle = cur.vehicle.copy(godMode = b))
                    "auto_repair" -> cur.copy(vehicle = cur.vehicle.copy(autoRepair = b))
                    "always_clean" -> cur.copy(vehicle = cur.vehicle.copy(alwaysClean = b))
                    "infinite_fuel" -> cur.copy(vehicle = cur.vehicle.copy(infiniteFuel = b))
                    "armour_install" -> cur.copy(vehicle = cur.vehicle.copy(armourInstalled = true))
                    "armour_remove" -> cur.copy(vehicle = cur.vehicle.copy(armourInstalled = false))
                    "siren_kit" -> cur.copy(vehicle = cur.vehicle.copy(sirenKitInstalled = !cur.vehicle.sirenKitInstalled))
                    "seatbelt" -> cur.copy(vehicle = cur.vehicle.copy(seatbelt = b))
                    "nitrous" -> cur.copy(vehicle = cur.vehicle.copy(nitrous = b))
                    "horn_boost" -> cur.copy(vehicle = cur.vehicle.copy(hornBoost = b))
                    "low_gravity" -> cur.copy(vehicle = cur.vehicle.copy(lowGravity = b))
                    "fly_mode" -> cur.copy(vehicle = cur.vehicle.copy(flyMode = b))
                    "no_burst" -> cur.copy(vehicle = cur.vehicle.copy(noBurstTyres = b))
                    "auto_flip" -> cur.copy(vehicle = cur.vehicle.copy(autoFlip = b))
                    "veh_jump" -> cur.copy(vehicle = cur.vehicle.copy(vehJump = b))
                    "doors_locked" -> cur.copy(vehicle = cur.vehicle.copy(doorsLocked = b))
                    "siren_traffic" -> cur.copy(vehicle = cur.vehicle.copy(sirenTraffic = b))
                    "lights" -> cur.copy(vehicle = cur.vehicle.copy(lightsMode = i.toInt().coerceIn(0, 2)))
                    "siren" -> cur.copy(vehicle = cur.vehicle.copy(sirenMode = i.toInt().coerceIn(0, 2)))
                    "handling_preset" -> cur.copy(vehicle = cur.vehicle.copy(handlingPresetIdx = i.toInt().coerceAtLeast(0)))
                    "set_paint" -> cur.copy(vehicle = cur.vehicle.copy(paintIdx = i.toInt().coerceAtLeast(0)))
                    "set_power" -> cur.copy(vehicle = cur.vehicle.copy(enginePower = f.toFloat().coerceIn(1f, 25f)))
                    "set_grip" -> cur.copy(vehicle = cur.vehicle.copy(grip = f.toFloat().coerceIn(0.2f, 4f)))
                    "set_brake" -> cur.copy(vehicle = cur.vehicle.copy(brake = f.toFloat().coerceIn(0.1f, 2.5f)))
                    "reset_handling" -> cur.copy(vehicle = cur.vehicle.copy(enginePower = 1f, grip = 1f, brake = 0.65f, handlingPresetIdx = 0))
                    "set_plate" -> cur.copy(vehicle = cur.vehicle.copy(customPlate = str.take(8)))
                    "autodrive_wp", "autodrive_cruise" -> cur.copy(vehicle = cur.vehicle.copy(autoDrive = true))
                    "autodrive_stop" -> cur.copy(vehicle = cur.vehicle.copy(autoDrive = false))
                    "reset" -> cur.copy(vehicle = VehicleQuickState(customPlate = cur.vehicle.customPlate))
                    else -> cur
                }
                "arsenal" -> when (sub) {
                    "infinite_ammo" -> cur.copy(arsenal = cur.arsenal.copy(infiniteAmmo = b))
                    "zero_recoil" -> cur.copy(arsenal = cur.arsenal.copy(zeroRecoil = b))
                    "infinite_clip" -> cur.copy(arsenal = cur.arsenal.copy(infiniteClip = b))
                    "one_shot" -> cur.copy(arsenal = cur.arsenal.copy(oneShotKill = b))
                    "aim_assist" -> cur.copy(arsenal = cur.arsenal.copy(aimAssist = b))
                    "aim_assist_headshot" -> cur.copy(arsenal = cur.arsenal.copy(aimAssistHeadshot = b))
                    "aim_assist_fov" -> cur.copy(arsenal = cur.arsenal.copy(aimAssistFov = f.toFloat().coerceIn(0.05f, 0.40f)))
                    "gun_mode" -> cur.copy(arsenal = cur.arsenal.copy(gunMode = i.toInt().coerceIn(0, 9)))
                    "set_wanted" -> cur.copy(telemetry = cur.telemetry.copy(wanted = i.toInt().coerceIn(0, 5)))
                    "wanted_up" -> cur.copy(telemetry = cur.telemetry.copy(wanted = (cur.telemetry.wanted + 1).coerceAtMost(5)))
                    "wanted_clear" -> cur.copy(telemetry = cur.telemetry.copy(wanted = 0))
                    "reset" -> cur.copy(arsenal = ArsenalState(), telemetry = cur.telemetry.copy(wanted = 0), squad = SquadState(0))
                    else -> cur
                }
                "weather" -> when (sub) {
                    "set_weather" -> cur.copy(toggles = cur.toggles.copy(weatherLocked = b, selectedWeatherIdx = i.toInt()))
                    "clear_weather" -> cur.copy(toggles = cur.toggles.copy(weatherLocked = false))
                    "random_weather" -> cur.copy(toggles = cur.toggles.copy(randomWeather = b))
                    "set_time" -> cur.copy(telemetry = cur.telemetry.copy(hour = i.toInt().coerceIn(0, 23), minute = f.toInt().coerceIn(0, 59)))
                    "freeze_clock" -> cur.copy(toggles = cur.toggles.copy(freezeClock = b))
                    "pc_clock" -> cur.copy(toggles = cur.toggles.copy(followPcClock = b))
                    "snow" -> cur.copy(toggles = cur.toggles.copy(snowActive = b, snowLevel = f.toFloat()))
                    "rain" -> cur.copy(toggles = cur.toggles.copy(rainActive = b, rainIntensity = f.toFloat()))
                    "wind" -> cur.copy(toggles = cur.toggles.copy(windActive = b, windSpeed = f.toFloat()))
                    "wetness" -> cur.copy(toggles = cur.toggles.copy(wetnessActive = b, wetnessLevel = f.toFloat()))
                    "waves" -> cur.copy(toggles = cur.toggles.copy(waveActive = b, waveHeightScale = f.toFloat()))
                    "traffic_density" -> cur.copy(toggles = cur.toggles.copy(trafficDensity = f.toFloat().coerceIn(0f, 2f)))
                    "ped_density" -> cur.copy(toggles = cur.toggles.copy(pedDensity = f.toFloat().coerceIn(0f, 2f)))
                    "timecycle" -> cur.copy(toggles = cur.toggles.copy(timecycleIdx = i.toInt().coerceAtLeast(0)))
                    "time_scale" -> cur.copy(toggles = cur.toggles.copy(timeScale = f.toFloat().coerceIn(0.1f, 1f)))
                    "night_vision" -> cur.copy(toggles = cur.toggles.copy(nightVision = b))
                    "reset" -> cur.copy(
                        toggles = cur.toggles.copy(
                            weatherLocked = false,
                            randomWeather = false,
                            freezeClock = false,
                            followPcClock = false,
                            timeScale = 1f,
                            nightVision = false,
                            timecycleIdx = 0,
                            snowActive = false,
                            snowLevel = 0f,
                            rainActive = false,
                            rainIntensity = 0f,
                            windActive = false,
                            windSpeed = 0f,
                            wetnessActive = false,
                            wetnessLevel = 0f,
                            waveActive = false,
                            waveHeightScale = 1f,
                            trafficDensity = 1f,
                            pedDensity = 1f,
                        ),
                    )
                    else -> cur
                }
                "director" -> when (sub) {
                    "freecam" -> cur.copy(toggles = cur.toggles.copy(freecam = b))
                    "ghost_observer" -> cur.copy(toggles = cur.toggles.copy(ghostObserver = b))
                    "orbit_cam" -> cur.copy(director = cur.director.copy(orbitCam = b))
                    "dolly_record" -> cur.copy(director = cur.director.copy(dollyKeyframes = cur.director.dollyKeyframes + 1))
                    "dolly_play" -> cur.copy(director = cur.director.copy(dollyPlaying = b))
                    "dolly_clear" -> cur.copy(director = cur.director.copy(dollyKeyframes = 0, dollyPlaying = false))
                    "dolly_loop" -> cur.copy(director = cur.director.copy(dollyLoop = b))
                    "dolly_duration" -> cur.copy(director = cur.director.copy(dollyDuration = f.toFloat().coerceIn(2f, 60f)))
                    "freecam_speed" -> cur.copy(director = cur.director.copy(freecamSpeed = f.toFloat().coerceIn(2f, 80f)))
                    "freecam_fov" -> cur.copy(director = cur.director.copy(freecamFov = f.toFloat().coerceIn(25f, 110f)))
                    "orbit_radius" -> cur.copy(director = cur.director.copy(orbitRadius = f.toFloat().coerceIn(2f, 30f)))
                    "orbit_height" -> cur.copy(director = cur.director.copy(orbitHeight = f.toFloat().coerceIn(-5f, 15f)))
                    "orbit_speed" -> cur.copy(director = cur.director.copy(orbitSpeed = f.toFloat().coerceIn(-90f, 90f)))
                    else -> cur
                }
                "spooner" -> when (sub) {
                    "toggle_cam" -> cur.copy(spooner = cur.spooner.copy(camActive = b))
                    "spawn_prop" -> cur.copy(spooner = cur.spooner.copy(propCount = cur.spooner.propCount + 1, selectedIdx = cur.spooner.propCount))
                    "delete_selected", "undo" -> cur.copy(spooner = cur.spooner.copy(propCount = (cur.spooner.propCount - 1).coerceAtLeast(0)))
                    "clear_all" -> cur.copy(spooner = cur.spooner.copy(propCount = 0, selectedIdx = -1))
                    "save_scene" -> {
                        val nextScene = "scene_${cur.spooner.scenes.size + 1}.vscene"
                        cur.copy(spooner = cur.spooner.copy(scenes = cur.spooner.scenes + nextScene))
                    }
                    else -> cur
                }
                "saves" -> when (sub) {
                    "auto_backup" -> cur.copy(safety = cur.safety.copy(autoBackupBeforeMods = b))
                    "backup" -> cur.copy(safety = cur.safety.copy(sessionAutoBackedUp = true))
                    else -> cur
                }
                "ped" -> when (sub) {
                    "become" -> {
                        val pedName = _catalog.value.peds.getOrNull(i.toInt())?.name ?: "Custom Ped"
                        val lower = pedName.lowercase()
                        val isBird = lower.contains("bird") || lower.contains("gull") || lower.contains("hawk")
                        val isAnim = isBird || lower.contains("dog") || lower.contains("gator") || lower.contains("cat") || lower.contains("deer")
                        cur.copy(fitness = cur.fitness.copy(modelSwapped = true, isAnimal = isAnim, isBird = isBird, activeModelName = pedName))
                    }
                    "become_nearest" -> cur.copy(fitness = cur.fitness.copy(modelSwapped = true, activeModelName = "Nearest NPC"))
                    "restore_lead" -> cur.copy(fitness = cur.fitness.copy(modelSwapped = false, isAnimal = false, isBird = false, activeModelName = ""))
                    else -> cur
                }
                "fitness" -> when (sub) {
                    "heal" -> cur.copy(telemetry = cur.telemetry.copy(health = cur.telemetry.maxHealth))
                    "armour" -> cur.copy(telemetry = cur.telemetry.copy(armor = 100))
                    "save_outfit" -> {
                        val next = cur.fitness.outfits + OutfitItem(cur.fitness.outfits.size, "Outfit #${cur.fitness.outfits.size + 1}")
                        cur.copy(fitness = cur.fitness.copy(outfits = next))
                    }
                    "delete_outfit" -> {
                        val next = cur.fitness.outfits.filterNot { it.idx == i.toInt() }.mapIndexed { idx, o -> o.copy(idx = idx) }
                        cur.copy(fitness = cur.fitness.copy(outfits = next))
                    }
                    "restore_lead" -> cur.copy(fitness = cur.fitness.copy(modelSwapped = false, isAnimal = false, isBird = false, activeModelName = ""))
                    "set_control" -> cur.copy(
                        fitness = cur.fitness.copy(
                            controls = cur.fitness.controls.map {
                                if (it.idx == i.toInt()) it.copy(value = f.toFloat()) else it
                            },
                        ),
                    )
                    else -> cur
                }
                "sandbox" -> when (sub) {
                    "black_hole" -> cur.copy(sandbox = cur.sandbox.copy(blackHole = b, vortex = if (b) false else cur.sandbox.vortex, repulsor = if (b) false else cur.sandbox.repulsor))
                    "vortex" -> cur.copy(sandbox = cur.sandbox.copy(vortex = b, blackHole = if (b) false else cur.sandbox.blackHole, repulsor = if (b) false else cur.sandbox.repulsor))
                    "repulsor" -> cur.copy(sandbox = cur.sandbox.copy(repulsor = b, blackHole = if (b) false else cur.sandbox.blackHole, vortex = if (b) false else cur.sandbox.vortex))
                    "super_punch" -> cur.copy(sandbox = cur.sandbox.copy(superPunch = b))
                    "freeze_traffic" -> cur.copy(sandbox = cur.sandbox.copy(freezeTraffic = b))
                    "street_riot" -> cur.copy(sandbox = cur.sandbox.copy(streetRiot = b, pedsFlee = if (b) false else cur.sandbox.pedsFlee))
                    "peds_flee" -> cur.copy(sandbox = cur.sandbox.copy(pedsFlee = b, streetRiot = if (b) false else cur.sandbox.streetRiot))
                    "ground_slam" -> cur.copy(sandbox = cur.sandbox.copy(groundSlam = b))
                    "gravity_invert" -> cur.copy(sandbox = cur.sandbox.copy(gravityInvert = b))
                    "car_rain" -> cur.copy(sandbox = cur.sandbox.copy(carRain = b))
                    "fire_trail" -> cur.copy(sandbox = cur.sandbox.copy(fireTrail = b))
                    "earthquake" -> cur.copy(sandbox = cur.sandbox.copy(earthquake = b))
                    "reset" -> cur.copy(sandbox = SandboxState())
                    else -> cur
                }
                "bank" -> when (sub) {
                    "wallet" -> cur.copy(bank = cur.bank.copy(wallet = (cur.bank.wallet + i).coerceAtLeast(0), modAddedWallet = (cur.bank.modAddedWallet + i.coerceAtLeast(0))))
                    "remove_wallet" -> cur.copy(bank = cur.bank.copy(wallet = (cur.bank.wallet - i).coerceAtLeast(0)))
                    "remove_mod_money" -> cur.copy(
                        bank = cur.bank.copy(
                            wallet = (cur.bank.wallet - cur.bank.modAddedWallet).coerceAtLeast(0),
                            checking = (cur.bank.checking - cur.bank.modAddedChecking).coerceAtLeast(0),
                            stash = (cur.bank.stash - cur.bank.modAddedStash).coerceAtLeast(0),
                            modAddedWallet = 0,
                            modAddedChecking = 0,
                            modAddedStash = 0,
                        ),
                    )
                    "checking" -> cur.copy(bank = cur.bank.copy(checking = cur.bank.checking + i, modAddedChecking = cur.bank.modAddedChecking + i.coerceAtLeast(0)))
                    "wallet_to_checking" -> {
                        val move = if (i <= 0) cur.bank.wallet else minOf(i, cur.bank.wallet)
                        cur.copy(bank = cur.bank.copy(wallet = cur.bank.wallet - move, checking = cur.bank.checking + move))
                    }
                    "checking_to_wallet" -> {
                        val move = if (i <= 0) cur.bank.checking else minOf(i, cur.bank.checking)
                        cur.copy(bank = cur.bank.copy(checking = cur.bank.checking - move, wallet = cur.bank.wallet + move))
                    }
                    "story_250k" -> cur.copy(bank = cur.bank.copy(wallet = cur.bank.wallet + 250000, modAddedWallet = cur.bank.modAddedWallet + 250000))
                    else -> cur
                }
                "squad" -> when (sub) {
                    "spawn_guard" -> cur.copy(squad = cur.squad.copy(count = (cur.squad.count + 1).coerceAtMost(7)))
                    "dismiss" -> cur.copy(squad = cur.squad.copy(count = 0))
                    else -> cur
                }
                "radio" -> when (sub) {
                    "tune" -> {
                        val idx = i.toInt().coerceIn(0, (cur.radio.stations.size - 1).coerceAtLeast(0))
                        val st = cur.radio.stations.getOrNull(idx)
                        cur.copy(
                            radio = cur.radio.copy(
                                activeIdx = idx,
                                nowPlaying = st?.name ?: cur.radio.nowPlaying,
                                streamPlaying = st?.sourceType == "stream",
                            ),
                        )
                    }
                    "radio_auto" -> cur.copy(radio = cur.radio.copy(activeIdx = -1, streamPlaying = false))
                    "stream_volume" -> cur.copy(radio = cur.radio.copy(streamVolume = f.toFloat().coerceIn(0f, 1f)))
                    "stream_stop" -> cur.copy(radio = cur.radio.copy(streamPlaying = false))
                    "boombox_car" -> cur.copy(radio = cur.radio.copy(boomboxActive = true, boomboxAttach = true, boomboxTrack = "Vice Sunset Mix"))
                    "boombox_world" -> cur.copy(radio = cur.radio.copy(boomboxActive = true, boomboxAttach = false, boomboxTrack = "Vice Sunset Mix"))
                    "boombox_stop" -> cur.copy(radio = cur.radio.copy(boomboxActive = false, boomboxTrack = ""))
                    "boombox_volume" -> cur.copy(radio = cur.radio.copy(boomboxVolume = f.toFloat().coerceIn(0f, 1f)))
                    "boombox_range" -> cur.copy(radio = cur.radio.copy(boomboxRange = f.toFloat().coerceIn(15f, 80f)))
                    else -> cur
                }
                "gps" -> when (sub) {
                    "bookmark_add" -> {
                        val next = cur.gps.bookmarks + BookmarkItem(
                            idx = cur.gps.bookmarks.size,
                            name = "Spot #${cur.gps.bookmarks.size + 1}",
                            x = cur.telemetry.x,
                            y = cur.telemetry.y,
                            z = cur.telemetry.z,
                        )
                        cur.copy(gps = cur.gps.copy(bookmarks = next))
                    }
                    "bookmark_add_at" -> {
                        val next = cur.gps.bookmarks + BookmarkItem(
                            idx = cur.gps.bookmarks.size,
                            name = str.ifBlank { "Saved Spot" },
                            x = x.toFloat(),
                            y = y.toFloat(),
                            z = z.toFloat(),
                        )
                        cur.copy(gps = cur.gps.copy(bookmarks = next))
                    }
                    "bookmark_del" -> {
                        val next = cur.gps.bookmarks.filterNot { it.idx == i.toInt() }.mapIndexed { idx, bm -> bm.copy(idx = idx) }
                        cur.copy(gps = cur.gps.copy(bookmarks = next))
                    }
                    else -> cur
                }
                "theme" -> cur.copy(themeId = i.toInt().coerceIn(0, 4))
                else -> cur
            }
        }
        if (feedback != null) _toasts.tryEmit("[Preview] $feedback")
    }

    fun scanVehicleParts() {
        val st = _connection.value
        if (st.demoMode) {
            _vehicleParts.value = listOf(
                VehiclePartItem(101, "Carbon Rear Wing", true),
                VehiclePartItem(102, "Twin Turbo Exhaust", false),
                VehiclePartItem(103, "Vice Neon Underglow", true),
                VehiclePartItem(104, "Forged Track Rims", false),
            )
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.sendAction(st.hostIp, st.port, tok, ActionRequest("vehicle", "scan_parts"))
            delay(220)
            client.fetchVehicleParts(st.hostIp, st.port, tok)
                .onSuccess { _vehicleParts.value = it }
        }
    }

    fun scanWornPieces() {
        val st = _connection.value
        if (st.demoMode) {
            _wornPieces.value = listOf(
                WornPieceItem(201, "Vice Street Jacket"),
                WornPieceItem(202, "Aviator Sunglasses"),
                WornPieceItem(203, "Gold Chain"),
            )
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.sendAction(st.hostIp, st.port, tok, ActionRequest("fitness", "scan_pieces"))
            delay(220)
            client.fetchWardrobePieces(st.hostIp, st.port, tok)
                .onSuccess { _wornPieces.value = it }
        }
    }

    fun scanNearbyEntities() {
        val st = _connection.value
        if (st.demoMode) {
            val px = _snapshot.value.telemetry.x
            val py = _snapshot.value.telemetry.y
            _nearbyEntities.value = listOf(
                NearbyEntityItem(1001, "ped", 6.4f, px + 4.5f, py + 4.5f, false),
                NearbyEntityItem(1002, "veh", 11.2f, px - 9.0f, py + 6.5f, false),
                NearbyEntityItem(1003, "ped", 18.7f, px + 14.0f, py - 12.0f, false),
            )
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.sendAction(st.hostIp, st.port, tok, ActionRequest("npc", "scan_nearby"))
            if (!_connection.value.sseLive) {
                delay(220)
                client.fetchNearbyEntities(st.hostIp, st.port, tok)
                    .onSuccess { _nearbyEntities.value = it }
            }
        }
    }

    fun toggleVehiclePart(id: Long, name: String) {
        _vehicleParts.update { list -> list.map { if (it.id == id) it.copy(installed = !it.installed) else it } }
        val st = _connection.value
        if (st.demoMode) {
            _toasts.tryEmit("[Preview] Toggled $name")
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.sendAction(st.hostIp, st.port, tok, ActionRequest("vehicle", "toggle_part", str = name, i = id))
                .onSuccess {
                    if (it.ok) {
                        _toasts.tryEmit("Toggled $name")
                        delay(200)
                        client.fetchVehicleParts(st.hostIp, st.port, tok).onSuccess { parts -> _vehicleParts.value = parts }
                    }
                }
        }
    }

    fun restoreVehicleParts() {
        _vehicleParts.update { list -> list.map { it.copy(installed = false) } }
        val st = _connection.value
        if (st.demoMode) {
            _toasts.tryEmit("[Preview] Restored stock parts")
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.sendAction(st.hostIp, st.port, tok, ActionRequest("vehicle", "restore_parts"))
                .onSuccess {
                    if (it.ok) {
                        _toasts.tryEmit("Restored stock parts")
                        delay(200)
                        client.fetchVehicleParts(st.hostIp, st.port, tok).onSuccess { parts -> _vehicleParts.value = parts }
                    }
                }
        }
    }

    fun removeWornPiece(id: Long, name: String) {
        val isReAdd = _wornPieces.value.firstOrNull { it.id == id }?.removed == true
        _wornPieces.update { list ->
            list.map { if (it.id == id) it.copy(removed = !isReAdd) else it }
        }
        val st = _connection.value
        if (st.demoMode) {
            _toasts.tryEmit(if (isReAdd) "[Preview] Re-equipped $name" else "[Preview] Removed $name")
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            val sub = if (isReAdd) "equip_piece" else "remove_piece"
            client.sendAction(st.hostIp, st.port, tok, ActionRequest("fitness", sub, i = id))
                .onSuccess {
                    if (it.ok) {
                        _toasts.tryEmit(if (isReAdd) "Re-equipping $name..." else "Removed $name")
                        delay(450)
                        client.fetchWardrobePieces(st.hostIp, st.port, tok).onSuccess { pieces -> _wornPieces.value = pieces }
                    }
                }
        }
    }

    fun deleteNpcEntity(handle: Long) {
        if (handle > 0L) {
            _nearbyEntities.update { list -> list.filterNot { it.handle == handle } }
        }
        val st = _connection.value
        if (st.demoMode) {
            _toasts.tryEmit("[Preview] Deleted target")
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.sendAction(st.hostIp, st.port, tok, ActionRequest("npc", "delete", i = handle))
                .onSuccess {
                    if (it.ok) {
                        _toasts.tryEmit("Deleted target")
                        delay(220)
                        client.fetchNearbyEntities(st.hostIp, st.port, tok).onSuccess { ents -> _nearbyEntities.value = ents }
                    }
                }
        }
    }

    fun createSaveBackup() {
        val st = _connection.value
        if (st.demoMode) {
            val stamp = "20261230-${(System.currentTimeMillis() / 1000) % 100000}"
            _saveBackups.update { listOf(SaveBackupItem(stamp, false, stamp, "manual", 2_510_000)) + it }
            _snapshot.update { it.copy(safety = it.safety.copy(sessionAutoBackedUp = true)) }
            _toasts.tryEmit("[Preview] Save backup created")
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.sendAction(st.hostIp, st.port, tok, ActionRequest("saves", "backup"))
                .onSuccess {
                    if (it.ok) {
                        _snapshot.update { cur -> cur.copy(safety = cur.safety.copy(sessionAutoBackedUp = true)) }
                        _toasts.tryEmit("Creating save backup")
                        delay(300)
                        client.fetchSaveBackups(st.hostIp, st.port, tok).onSuccess { bks -> _saveBackups.value = bks }
                    }
                }
        }
    }

    fun refreshSaveBackups() {
        val st = _connection.value
        if (st.demoMode) {
            _saveBackups.value = listOf(
                SaveBackupItem("20261230-210000", false, "20261230-210000", "auto", 2_450_000),
            )
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return
        scope.launch {
            client.sendAction(st.hostIp, st.port, tok, ActionRequest("saves", "refresh"))
            delay(220)
            client.fetchSaveBackups(st.hostIp, st.port, tok)
                .onSuccess { _saveBackups.value = it }
        }
    }

    fun sendAction(
        kind: String,
        sub: String = "",
        str: String = "",
        i: Long = 0,
        f: Double = 0.0,
        b: Boolean = false,
        x: Double = 0.0,
        y: Double = 0.0,
        z: Double = 0.0,
        feedback: String? = null,
    ) {
        val st = _connection.value
        if (st.demoMode) {
            handlePreviewAction(kind, sub, str, i, f, b, x, y, z, feedback)
            return
        }
        val tok = token
        if (!st.connected || tok.isBlank()) return

        scope.launch {
            val req = ActionRequest(kind, sub, str, i, f, b, x, y, z)
            val t0 = System.currentTimeMillis()
            client.sendAction(st.hostIp, st.port, tok, req)
                .onSuccess { resp ->
                    val rtt = (System.currentTimeMillis() - t0).toInt().coerceIn(1, 9999)
                    _connection.update { it.copy(pingMs = rtt) }
                    if (resp.ok) {
                        // Optimistically reflect toggle/state changes immediately so tiles flip ON/OFF
                        // without waiting for SSE, then reconcile with authoritative PC snapshot.
                        handlePreviewAction(kind, sub, str, i, f, b, x, y, z, feedback = null)
                        if (feedback != null) _toasts.tryEmit(feedback)
                        scope.launch {
                            delay(180)
                            client.fetchSnapshot(st.hostIp, st.port, tok)
                                .onSuccess { _snapshot.value = it }
                        }
                    } else if (resp.error.isNotBlank()) {
                        _toasts.tryEmit(resp.error)
                    }
                }
                .onFailure { err ->
                    if (err is UnauthorizedException) {
                        handleRemoteDisconnect("Session expired")
                    } else {
                        _toasts.tryEmit("Action failed: ${err.message ?: "network error"}")
                    }
                }
        }
    }

    companion object {
        const val PREVIEW_ACCESS_CODE = "000000"

        fun defaultDeviceName(): String {
            return runCatching {
                val m = Build.MODEL?.trim().orEmpty()
                val b = Build.MANUFACTURER?.trim().orEmpty()
                if (m.isBlank()) "Android Phone"
                else if (b.isNotBlank() && !m.startsWith(b, ignoreCase = true)) "$b $m"
                else m
            }.getOrDefault("Android Phone")
        }
    }
}
