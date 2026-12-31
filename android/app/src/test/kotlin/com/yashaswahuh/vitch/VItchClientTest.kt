package com.yashaswahuh.vitch

import com.yashaswahuh.vitch.data.ActionRequest
import com.yashaswahuh.vitch.data.InMemorySessionPrefs
import com.yashaswahuh.vitch.data.LanDiscovery
import com.yashaswahuh.vitch.data.SavedSession
import com.yashaswahuh.vitch.data.UnauthorizedException
import com.yashaswahuh.vitch.data.VItchClient
import com.yashaswahuh.vitch.data.VItchRepository
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.test.runTest
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test

class VItchClientTest {
    private lateinit var server: MockWebServer
    private lateinit var client: VItchClient

    @Before
    fun setUp() {
        server = MockWebServer()
        server.start()
        client = VItchClient()
    }

    @After
    fun tearDown() {
        server.shutdown()
    }

    @Test
    fun parseUdpDiscoveryReplyPreservesSenderIpAndPairingFlag() {
        val raw = """{"name":"VItch","version":"0.3.0","host":"VICE-PC","port":47620,"pairingActive":true,"connected":false}"""
        val host = LanDiscovery.parseDiscoveryReply(raw, "192.168.1.55")
        assertNotNull(host)
        assertEquals("192.168.1.55", host!!.ip)
        assertEquals("VICE-PC", host.host)
        assertEquals(47620, host.port)
        assertTrue(host.pairingActive)
        assertFalse(host.connected)
    }

    @Test
    fun pairWithValidOneTimeCodeReturnsBearerToken() = runTest {
        server.enqueue(
            MockResponse()
                .setResponseCode(200)
                .setBody("""{"ok":true,"token":"abcdef0123456789","version":"0.3.0","host":"PC1","build":"1.0.2.1"}"""),
        )

        val result = client.pair(server.hostName, server.port, "482917", "Pixel 9")
        assertTrue(result.isSuccess)
        val body = result.getOrThrow()
        assertTrue(body.ok)
        assertEquals("abcdef0123456789", body.token)
        assertEquals("PC1", body.host)

        val recorded = server.takeRequest()
        assertEquals("POST", recorded.method)
        assertEquals("/api/pair", recorded.path)
        assertTrue(recorded.body.readUtf8().contains("482917"))
    }

    @Test
    fun pairWithWrongCodeReturnsErrorAndRemainingAttempts() = runTest {
        server.enqueue(
            MockResponse()
                .setResponseCode(401)
                .setBody("""{"ok":false,"error":"Incorrect pairing code","attemptsLeft":4}"""),
        )

        val body = client.pair(server.hostName, server.port, "000000", "Pixel 9").getOrThrow()
        assertFalse(body.ok)
        assertEquals(4, body.attemptsLeft)
        assertEquals("Incorrect pairing code", body.error)
    }

    @Test
    fun fetchSnapshotSendsBearerHeaderAndParsesPhoneAppsAndBank() = runTest {
        server.enqueue(
            MockResponse()
                .setResponseCode(200)
                .setBody(
                    """{
                      "version":"0.3.0","build":"1.0.2.1","host":"PC1","themeId":3,
                      "telemetry":{"valid":true,"hour":21,"minute":45,"wanted":2,"health":190,"maxHealth":200},
                      "phone":{
                        "open":true,
                        "homeApps":[{"id":"de4c1007","slug":"messages","name":"Messages","badge":true}],
                        "threads":[{"id":"11223344","simId":"aaaa","messages":3,"unread":1,"title":"Brian","preview":"Meet at the docks"}],
                        "reminders":[{"source":"5566","kind":"social","title":"@Cal_zone","action":"View recent posts"}]
                      },
                      "bank":{"wallet":55000,"stash":10000,"checking":250000,"savings":0}
                    }""",
                ),
        )

        val snap = client.fetchSnapshot(server.hostName, server.port, "tok123").getOrThrow()
        assertEquals(3, snap.themeId)
        assertEquals(21, snap.telemetry.hour)
        assertEquals(2, snap.telemetry.wanted)
        assertEquals(55000L, snap.bank.wallet)
        assertEquals(1, snap.phone.homeApps.size)
        assertTrue(snap.phone.homeApps.first().badge)
        assertEquals("Brian", snap.phone.threads.first().title)
        assertEquals("@Cal_zone", snap.phone.reminders.first().title)

        val recorded = server.takeRequest()
        assertEquals("Bearer tok123", recorded.getHeader("Authorization"))
    }

    @Test
    fun unauthorizedSnapshotThrowsUnauthorizedException() = runTest {
        server.enqueue(MockResponse().setResponseCode(401).setBody("""{"ok":false,"error":"Unauthorized"}"""))
        val res = client.fetchSnapshot(server.hostName, server.port, "badtoken")
        assertTrue(res.isFailure)
        assertTrue(res.exceptionOrNull() is UnauthorizedException)
    }

    @Test
    fun sendActionPostsTypedCommandWithBearerAuth() = runTest {
        server.enqueue(MockResponse().setResponseCode(200).setBody("""{"ok":true}"""))
        val res = client.sendAction(
            server.hostName,
            server.port,
            "tok123",
            ActionRequest(kind = "quick", sub = "heal"),
        ).getOrThrow()
        assertTrue(res.ok)
        val req = server.takeRequest()
        assertEquals("/api/action", req.path)
        assertEquals("Bearer tok123", req.getHeader("Authorization"))
        assertTrue(req.body.readUtf8().contains("\"sub\":\"heal\""))
    }

    @Test
    fun sendActionParsesServerErrorBody() = runTest {
        server.enqueue(MockResponse().setResponseCode(400).setBody("""{"ok":false,"error":"Unsupported"}"""))
        val res = client.sendAction(
            server.hostName,
            server.port,
            "tok123",
            ActionRequest(kind = "bank", sub = "checking_to_wallet"),
        ).getOrThrow()
        assertFalse(res.ok)
        assertEquals("Unsupported", res.error)
    }

    @Test
    fun savedSessionAutoResumesOnValidTokenAndPauseKeepsToken() = runTest {
        server.enqueue(MockResponse().setResponseCode(200).setBody("""{"version":"0.3.0","host":"VICE-PC"}"""))
        server.enqueue(MockResponse().setResponseCode(200).setBody("""{"weathers":[],"landmarks":[]}"""))
        server.enqueue(MockResponse().setResponseCode(200).setBody("""{"photos":[]}"""))

        val prefs = InMemorySessionPrefs(
            SavedSession(hostIp = server.hostName, port = server.port, hostName = "VICE-PC", token = "savedtok"),
        )
        val repoScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val repo = VItchRepository(client = client, prefs = prefs, scope = repoScope)
        try {
            repo.tryResumeSavedSession()
            repeat(80) {
                if (repo.connection.value.connected) return@repeat
                Thread.sleep(25)
            }
            assertTrue(repo.connection.value.connected)
            assertEquals("VICE-PC", repo.connection.value.hostName)

            // Lifecycle pauseStream must NOT clear saved token
            repo.pauseStream()
            assertEquals("savedtok", prefs.load().token)

            // Explicit disconnect clears token
            server.enqueue(MockResponse().setResponseCode(200).setBody("""{"ok":true}"""))
            repo.disconnect()
            assertEquals("", prefs.load().token)
            assertFalse(repo.connection.value.connected)
        } finally {
            repoScope.cancel()
        }
    }

    @Test
    fun savedSessionClearsStaleTokenOn401ButKeepsHostIp() = runTest {
        server.enqueue(MockResponse().setResponseCode(401).setBody("""{"ok":false,"error":"Unauthorized"}"""))

        val prefs = InMemorySessionPrefs(
            SavedSession(hostIp = server.hostName, port = server.port, hostName = "VICE-PC", token = "expiredtok"),
        )
        val repoScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val repo = VItchRepository(client = client, prefs = prefs, scope = repoScope)
        try {
            repo.tryResumeSavedSession()
            repeat(80) {
                if (!repo.connection.value.connecting && prefs.load().token.isEmpty()) return@repeat
                Thread.sleep(25)
            }
            assertFalse(repo.connection.value.connected)
            assertFalse(repo.connection.value.canRetryResume)
            assertEquals("", prefs.load().token)
            assertEquals(server.hostName, prefs.load().hostIp)
        } finally {
            repoScope.cancel()
        }
    }

    @Test
    fun savedSessionPreservesTokenForRetryWhenHostUnreachable() = runTest {
        val deadPort = server.port
        server.shutdown()

        val prefs = InMemorySessionPrefs(
            SavedSession(hostIp = "127.0.0.1", port = deadPort, hostName = "VICE-PC", token = "goodtok"),
        )
        val repoScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val repo = VItchRepository(client = client, prefs = prefs, scope = repoScope)
        try {
            repo.tryResumeSavedSession()
            repeat(80) {
                if (!repo.connection.value.connecting && repo.connection.value.error != null) return@repeat
                Thread.sleep(25)
            }
            assertFalse(repo.connection.value.connected)
            assertTrue(repo.connection.value.canRetryResume)
            assertEquals("goodtok", prefs.load().token)
        } finally {
            repoScope.cancel()
        }
    }

    @Test
    fun homeLayoutModePersistsThroughRepository() {
        val prefs = InMemorySessionPrefs()
        val repoScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val repo = VItchRepository(client = client, prefs = prefs, scope = repoScope)
        try {
            assertEquals(0, repo.homeLayoutMode.value)
            repo.setHomeLayoutMode(1)
            assertEquals(1, repo.homeLayoutMode.value)
            assertEquals(1, prefs.load().homeLayoutMode)
        } finally {
            repoScope.cancel()
        }
    }

    @Test
    fun sendActionExecutesImmediatelyOnFirstTapWithoutDoubleConfirm() = runTest {
        val actionBodies = java.util.concurrent.CopyOnWriteArrayList<String>()
        server.dispatcher = object : okhttp3.mockwebserver.Dispatcher() {
            override fun dispatch(request: okhttp3.mockwebserver.RecordedRequest): MockResponse = when (request.path) {
                "/api/snapshot" -> MockResponse().setResponseCode(200).setBody("""{"version":"0.4.0","host":"VICE-PC"}""")
                "/api/catalog" -> MockResponse().setResponseCode(200).setBody("""{"weathers":[],"landmarks":[]}""")
                "/api/gallery" -> MockResponse().setResponseCode(200).setBody("""{"photos":[]}""")
                "/api/action" -> {
                    actionBodies.add(request.body.readUtf8())
                    MockResponse().setResponseCode(200).setBody("""{"ok":true}""")
                }
                else -> MockResponse().setResponseCode(204)
            }
        }

        val prefs = InMemorySessionPrefs(
            SavedSession(hostIp = server.hostName, port = server.port, hostName = "VICE-PC", token = "savedtok"),
        )
        val repoScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val repo = VItchRepository(client = client, prefs = prefs, scope = repoScope)
        try {
            repo.tryResumeSavedSession()
            repeat(80) {
                if (repo.connection.value.connected) return@repeat
                Thread.sleep(25)
            }
            assertTrue(repo.connection.value.connected)

            // Single call to sendAction (e.g. teleport / slider) must hit /api/action immediately
            repo.sendAction("gps", sub = "coords", x = 100.0, y = 200.0, z = 20.0)
            repeat(80) {
                if (actionBodies.isNotEmpty()) return@repeat
                Thread.sleep(25)
            }
            assertTrue("Expected immediate /api/action POST on first sendAction call", actionBodies.isNotEmpty())
            assertTrue(actionBodies.first().contains("\"sub\":\"coords\""))
        } finally {
            repoScope.cancel()
        }
    }

    @Test
    fun v045SnapshotAndCatalogParseSyncedState() = runTest {
        server.enqueue(
            MockResponse().setResponseCode(200).setBody(
                """{
                  "version":"0.4.5",
                  "saveGuard":{"mode":1,"engaged":true,"reason":"NoClip"},
                  "toggles":{"policeIgnore":true,"moveSpeedMult":2.25,"trafficDensity":0.5,"timecycleIdx":2,"freecam":true},
                  "vehicle":{"lightsMode":1,"sirenMode":2,"handlingPresetIdx":3,"paintIdx":4,"autoFlip":true},
                  "arsenal":{"aimAssist":true,"aimAssistHeadshot":false,"aimAssistFov":0.22},
                  "director":{"orbitCam":true,"dollyPlaying":false,"dollyKeyframes":3}
                }""",
            ),
        )
        server.enqueue(
            MockResponse().setResponseCode(200).setBody(
                """{
                  "weathers":[{"idx":0,"name":"Extra Sunny"}],
                  "landmarks":[],
                  "vehicles":[],
                  "timecycles":[{"idx":0,"name":"Default"},{"idx":2,"name":"Golden Hour"}],
                  "handlingPresets":[{"idx":3,"name":"Rally"}],
                  "paints":[{"idx":4,"name":"Vice Cyan","rgb":2733814}]
                }""",
            ),
        )

        val snap = client.fetchSnapshot(server.hostName, server.port, "tok").getOrThrow()
        assertEquals("0.4.5", snap.version)
        assertEquals(1, snap.saveGuard.mode)
        assertTrue(snap.toggles.policeIgnore)
        assertEquals(2.25f, snap.toggles.moveSpeedMult, 0.01f)
        assertEquals(1, snap.vehicle.lightsMode)
        assertEquals(2, snap.vehicle.sirenMode)
        assertEquals(3, snap.vehicle.handlingPresetIdx)
        assertEquals(4, snap.vehicle.paintIdx)
        assertTrue(snap.director.orbitCam)
        assertEquals(3, snap.director.dollyKeyframes)

        val cat = client.fetchCatalog(server.hostName, server.port, "tok").getOrThrow()
        assertEquals(2, cat.timecycles.size)
        assertEquals("Rally", cat.handlingPresets.first().name)
        assertEquals("Vice Cyan", cat.paints.first().name)
    }

    @Test
    fun previewModePopulatesV045CatalogsMutationsAndDisconnectClearsCaches() {
        val prefs = InMemorySessionPrefs()
        val repoScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val repo = VItchRepository(client = client, prefs = prefs, scope = repoScope)
        try {
            repo.pairWithCode("", 47620, VItchRepository.PREVIEW_ACCESS_CODE)
            assertTrue(repo.connection.value.demoMode)
            assertTrue(repo.catalog.value.peds.isNotEmpty())
            assertTrue(repo.catalog.value.props.isNotEmpty())
            assertTrue(repo.catalog.value.scenarios.isNotEmpty())
            assertTrue(repo.catalog.value.animScenes.isNotEmpty())
            assertTrue(repo.catalog.value.paints.isNotEmpty())
            assertTrue(repo.snapshot.value.storyFlow.known)
            assertTrue(repo.snapshot.value.spooner.scenes.isNotEmpty())

            // Optimistic sequential mutations in preview mode
            repo.scanVehicleParts()
            val firstPart = repo.vehicleParts.value.first()
            repo.toggleVehiclePart(firstPart.id, firstPart.name)
            assertEquals(!firstPart.installed, repo.vehicleParts.value.first().installed)
            repo.restoreVehicleParts()
            assertTrue(repo.vehicleParts.value.none { it.installed })

            repo.scanWornPieces()
            val firstPiece = repo.wornPieces.value.first()
            repo.removeWornPiece(firstPiece.id, firstPiece.name)
            assertTrue(repo.wornPieces.value.first { it.id == firstPiece.id }.removed)
            repo.removeWornPiece(firstPiece.id, firstPiece.name)
            assertFalse(repo.wornPieces.value.first { it.id == firstPiece.id }.removed)

            repo.scanNearbyEntities()
            val nearbyBefore = repo.nearbyEntities.value.size
            repo.deleteNpcEntity(repo.nearbyEntities.value.first().handle)
            assertEquals(nearbyBefore - 1, repo.nearbyEntities.value.size)

            repo.createSaveBackup()
            assertTrue(repo.saveBackups.value.isNotEmpty())
            assertTrue(repo.snapshot.value.safety.sessionAutoBackedUp)

            // Disconnect must wipe cached lists so stale data never leaks
            repo.disconnect()
            assertTrue(repo.vehicleParts.value.isEmpty())
            assertTrue(repo.wornPieces.value.isEmpty())
            assertTrue(repo.nearbyEntities.value.isEmpty())
            assertTrue(repo.saveBackups.value.isEmpty())
            assertTrue(repo.catalog.value.peds.isEmpty())
        } finally {
            repoScope.cancel()
        }
    }

    @Test
    fun qrDeepLinkUriParsingPresetsAndSpeedUnitSync() {
        val prefs = InMemorySessionPrefs()
        val repoScope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val repo = VItchRepository(client = client, prefs = prefs, scope = repoScope)
        try {
            // Invalid URIs rejected cleanly
            assertFalse(repo.pairFromUri("https://example.com"))
            assertFalse(repo.pairFromUri("vitch://192.168.1.5:47620/12"))
            // Preview code deep link works directly
            assertTrue(repo.pairFromUri("vitch://192.168.1.5:47620/000000"))
            assertTrue(repo.connection.value.demoMode)

            // Speed unit & Mode Presets update state optimistically
            repo.sendAction("quick", sub = "speedo_unit", b = true)
            assertTrue(repo.snapshot.value.telemetry.speedoUseMph)

            repo.sendAction("quick", sub = "apply_preset", str = "chaos")
            assertTrue(repo.snapshot.value.toggles.godMode)
            assertTrue(repo.snapshot.value.arsenal.infiniteAmmo)

            repo.sendAction("quick", sub = "apply_preset", str = "story")
            assertFalse(repo.snapshot.value.toggles.godMode)
            assertFalse(repo.snapshot.value.arsenal.infiniteAmmo)

            // Favorites & favorite vehicle start empty by default (no fake Banshee or pinned clutter)
            assertTrue(repo.snapshot.value.favorites.isEmpty())
            assertTrue(repo.snapshot.value.gps.favoriteVehicle.isEmpty())

            // Persistent Map Marker completion (Collected/Opened/Robbed/Done)
            repo.toggleMapMarkerCompleted("hidden cache|1412|-2210", "Hidden Cache")
            assertTrue(repo.completedMapMarkers.value.contains("hidden cache|1412|-2210"))
            assertTrue(prefs.loadCompletedMapMarkers().contains("hidden cache|1412|-2210"))
            repo.toggleMapMarkerCompleted("hidden cache|1412|-2210", "Hidden Cache")
            assertFalse(repo.completedMapMarkers.value.contains("hidden cache|1412|-2210"))

            repo.sendAction("quick", sub = "pc_micro_hud", b = true)
            repo.sendAction("quick", sub = "esp_vehicles", b = true)
            repo.sendAction("quick", sub = "aim_inspector", b = true)
            assertTrue(repo.snapshot.value.safety.showMicroHud)
            assertTrue(repo.snapshot.value.safety.espVehicles)
            assertTrue(repo.snapshot.value.safety.aimInspector)
        } finally {
            repoScope.cancel()
        }
    }
}
