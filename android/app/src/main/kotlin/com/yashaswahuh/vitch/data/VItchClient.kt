package com.yashaswahuh.vitch.data

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import okhttp3.sse.EventSource
import okhttp3.sse.EventSourceListener
import okhttp3.sse.EventSources
import java.net.URLEncoder
import java.util.concurrent.TimeUnit

class VItchClient(
    private val httpClient: OkHttpClient = OkHttpClient.Builder()
        .connectTimeout(4, TimeUnit.SECONDS)
        .readTimeout(8, TimeUnit.SECONDS)
        .writeTimeout(5, TimeUnit.SECONDS)
        .build(),
) {
    private val sseClient: OkHttpClient = httpClient.newBuilder()
        .readTimeout(0, TimeUnit.MILLISECONDS)
        .build()

    val json = Json {
        ignoreUnknownKeys = true
        isLenient = true
        encodeDefaults = true
    }

    private val jsonMedia = "application/json; charset=utf-8".toMediaType()

    private fun baseUrl(host: String, port: Int): String {
        val clean = host.trim()
            .removePrefix("http://")
            .removePrefix("https://")
            .substringBefore('/')
            .trim()
        val formattedHost = if (clean.contains(':') && !clean.startsWith('[')) "[$clean]" else clean
        return "http://$formattedHost:$port"
    }

    fun shutdown() {
        runCatching { httpClient.dispatcher.executorService.shutdown() }
        runCatching { httpClient.connectionPool.evictAll() }
    }

    suspend fun probeInfo(host: String, port: Int): Result<DiscoveredHost> = withContext(Dispatchers.IO) {
        runCatching {
            val req = Request.Builder()
                .url("${baseUrl(host, port)}/api/info")
                .get()
                .build()
            httpClient.newCall(req).execute().use { resp ->
                if (!resp.isSuccessful) error("HTTP ${resp.code}")
                val body = resp.body?.string().orEmpty()
                json.decodeFromString(DiscoveredHost.serializer(), body).copy(ip = host.trim())
            }
        }
    }

    suspend fun pair(host: String, port: Int, code: String, deviceName: String): Result<PairResponse> =
        withContext(Dispatchers.IO) {
            runCatching {
                val payload = json.encodeToString(PairRequest.serializer(), PairRequest(code, deviceName))
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/pair")
                    .post(payload.toRequestBody(jsonMedia))
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    val body = resp.body?.string().orEmpty()
                    if (body.isBlank()) {
                        PairResponse(ok = false, error = "Empty response (HTTP ${resp.code})")
                    } else {
                        json.decodeFromString(PairResponse.serializer(), body)
                    }
                }
            }
        }

    suspend fun disconnect(host: String, port: Int, token: String): Result<Unit> = withContext(Dispatchers.IO) {
        runCatching {
            val req = Request.Builder()
                .url("${baseUrl(host, port)}/api/disconnect")
                .header("Authorization", "Bearer $token")
                .post("{}".toRequestBody(jsonMedia))
                .build()
            httpClient.newCall(req).execute().close()
        }
    }

    suspend fun fetchSnapshot(host: String, port: Int, token: String): Result<GameSnapshot> =
        withContext(Dispatchers.IO) {
            runCatching {
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/snapshot")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    json.decodeFromString(GameSnapshot.serializer(), resp.body?.string().orEmpty())
                }
            }
        }

    suspend fun fetchCatalog(host: String, port: Int, token: String): Result<CatalogResponse> =
        withContext(Dispatchers.IO) {
            runCatching {
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/catalog")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    json.decodeFromString(CatalogResponse.serializer(), resp.body?.string().orEmpty())
                }
            }
        }

    suspend fun fetchThreadMessages(
        host: String,
        port: Int,
        token: String,
        threadId: String,
    ): Result<ThreadMessagesResponse> = withContext(Dispatchers.IO) {
        runCatching {
            val encoded = URLEncoder.encode(threadId, "UTF-8")
            val req = Request.Builder()
                .url("${baseUrl(host, port)}/api/messages/thread?id=$encoded")
                .header("Authorization", "Bearer $token")
                .get()
                .build()
            httpClient.newCall(req).execute().use { resp ->
                if (resp.code == 401) throw UnauthorizedException()
                if (!resp.isSuccessful) error("HTTP ${resp.code}")
                json.decodeFromString(ThreadMessagesResponse.serializer(), resp.body?.string().orEmpty())
            }
        }
    }

    suspend fun fetchGallery(host: String, port: Int, token: String): Result<List<GalleryPhoto>> =
        withContext(Dispatchers.IO) {
            runCatching {
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/gallery")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    json.decodeFromString(GalleryListResponse.serializer(), resp.body?.string().orEmpty()).photos
                }
            }
        }

    suspend fun fetchVehicleParts(host: String, port: Int, token: String): Result<List<VehiclePartItem>> =
        withContext(Dispatchers.IO) {
            runCatching {
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/vehicle/parts")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    json.decodeFromString(VehiclePartsResponse.serializer(), resp.body?.string().orEmpty()).parts
                }
            }
        }

    suspend fun fetchWardrobePieces(host: String, port: Int, token: String): Result<List<WornPieceItem>> =
        withContext(Dispatchers.IO) {
            runCatching {
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/wardrobe/pieces")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    json.decodeFromString(WornPiecesResponse.serializer(), resp.body?.string().orEmpty()).pieces
                }
            }
        }

    suspend fun fetchNearbyEntities(host: String, port: Int, token: String): Result<List<NearbyEntityItem>> =
        withContext(Dispatchers.IO) {
            runCatching {
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/world/nearby")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    json.decodeFromString(NearbyEntitiesResponse.serializer(), resp.body?.string().orEmpty()).entities
                }
            }
        }

    suspend fun fetchSaveBackups(host: String, port: Int, token: String): Result<List<SaveBackupItem>> =
        withContext(Dispatchers.IO) {
            runCatching {
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/saves")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    json.decodeFromString(SaveBackupsResponse.serializer(), resp.body?.string().orEmpty()).backups
                }
            }
        }

    suspend fun fetchLivePreviewBytes(host: String, port: Int, token: String): Result<ByteArray?> =
        withContext(Dispatchers.IO) {
            runCatching {
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/camera/preview")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (resp.code == 204) return@runCatching null
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    resp.body?.bytes()
                }
            }
        }

    suspend fun fetchPhotoBytes(host: String, port: Int, token: String, filename: String): Result<ByteArray> =
        withContext(Dispatchers.IO) {
            runCatching {
                val encoded = URLEncoder.encode(filename, "UTF-8")
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/gallery/file?name=$encoded")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    resp.body?.bytes() ?: error("Empty image body")
                }
            }
        }

    suspend fun deletePhoto(host: String, port: Int, token: String, filename: String): Result<Boolean> =
        withContext(Dispatchers.IO) {
            runCatching {
                val encoded = URLEncoder.encode(filename, "UTF-8")
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/gallery/file?name=$encoded")
                    .header("Authorization", "Bearer $token")
                    .delete()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    resp.isSuccessful
                }
            }
        }

    suspend fun upsertRadioStation(
        host: String,
        port: Int,
        token: String,
        reqBody: RadioStationUpsertRequest,
    ): Result<RadioStationUpsertResponse> = withContext(Dispatchers.IO) {
        runCatching {
            val payload = json.encodeToString(RadioStationUpsertRequest.serializer(), reqBody)
            val req = Request.Builder()
                .url("${baseUrl(host, port)}/api/radio/station")
                .header("Authorization", "Bearer $token")
                .post(payload.toRequestBody(jsonMedia))
                .build()
            httpClient.newCall(req).execute().use { resp ->
                if (resp.code == 401) throw UnauthorizedException()
                val body = resp.body?.string().orEmpty()
                if (body.isNotBlank()) {
                    json.decodeFromString(RadioStationUpsertResponse.serializer(), body)
                } else {
                    RadioStationUpsertResponse(ok = resp.isSuccessful, error = if (resp.isSuccessful) "" else "HTTP ${resp.code}")
                }
            }
        }
    }

    suspend fun deleteRadioStation(host: String, port: Int, token: String, id: String): Result<Boolean> =
        withContext(Dispatchers.IO) {
            runCatching {
                val encoded = URLEncoder.encode(id, "UTF-8")
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/radio/station?id=$encoded")
                    .header("Authorization", "Bearer $token")
                    .delete()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    resp.isSuccessful
                }
            }
        }

    suspend fun fetchRadioIconBytes(host: String, port: Int, token: String, id: String): Result<ByteArray?> =
        withContext(Dispatchers.IO) {
            runCatching {
                val encoded = URLEncoder.encode(id, "UTF-8")
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/radio/icon?id=$encoded")
                    .header("Authorization", "Bearer $token")
                    .get()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    if (resp.code == 404 || resp.code == 204) return@runCatching null
                    if (!resp.isSuccessful) error("HTTP ${resp.code}")
                    resp.body?.bytes()
                }
            }
        }

    suspend fun uploadRadioIcon(
        host: String,
        port: Int,
        token: String,
        id: String,
        bytes: ByteArray,
        isJpeg: Boolean,
    ): Result<Boolean> = withContext(Dispatchers.IO) {
        runCatching {
            val encoded = URLEncoder.encode(id, "UTF-8")
            val media = (if (isJpeg) "image/jpeg" else "image/png").toMediaType()
            val req = Request.Builder()
                .url("${baseUrl(host, port)}/api/radio/icon?id=$encoded")
                .header("Authorization", "Bearer $token")
                .post(bytes.toRequestBody(media))
                .build()
            httpClient.newCall(req).execute().use { resp ->
                if (resp.code == 401) throw UnauthorizedException()
                resp.isSuccessful
            }
        }
    }

    suspend fun deleteRadioIcon(host: String, port: Int, token: String, id: String): Result<Boolean> =
        withContext(Dispatchers.IO) {
            runCatching {
                val encoded = URLEncoder.encode(id, "UTF-8")
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/radio/icon?id=$encoded")
                    .header("Authorization", "Bearer $token")
                    .delete()
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    resp.isSuccessful
                }
            }
        }

    suspend fun sendAction(host: String, port: Int, token: String, action: ActionRequest): Result<ActionResponse> =
        withContext(Dispatchers.IO) {
            runCatching {
                val payload = json.encodeToString(ActionRequest.serializer(), action)
                val req = Request.Builder()
                    .url("${baseUrl(host, port)}/api/action")
                    .header("Authorization", "Bearer $token")
                    .post(payload.toRequestBody(jsonMedia))
                    .build()
                httpClient.newCall(req).execute().use { resp ->
                    if (resp.code == 401) throw UnauthorizedException()
                    val body = resp.body?.string().orEmpty()
                    if (body.isNotBlank()) {
                        runCatching { json.decodeFromString(ActionResponse.serializer(), body) }
                            .getOrElse { ActionResponse(ok = resp.isSuccessful, error = if (resp.isSuccessful) "" else "HTTP ${resp.code}") }
                    } else {
                        ActionResponse(ok = resp.isSuccessful, error = if (resp.isSuccessful) "" else "HTTP ${resp.code}")
                    }
                }
            }
        }

    fun openEventStream(
        host: String,
        port: Int,
        token: String,
        onOpen: () -> Unit = {},
        onEvent: (type: String, data: String) -> Unit,
        onClosed: (unauthorized: Boolean) -> Unit,
    ): EventSource {
        val req = Request.Builder()
            .url("${baseUrl(host, port)}/api/events")
            .header("Authorization", "Bearer $token")
            .header("Accept", "text/event-stream")
            .get()
            .build()

        return EventSources.createFactory(sseClient).newEventSource(
            req,
            object : EventSourceListener() {
                override fun onOpen(eventSource: EventSource, response: Response) {
                    onOpen()
                }

                override fun onEvent(eventSource: EventSource, id: String?, type: String?, data: String) {
                    onEvent(type ?: "message", data)
                }

                override fun onClosed(eventSource: EventSource) {
                    onClosed(false)
                }

                override fun onFailure(eventSource: EventSource, t: Throwable?, response: Response?) {
                    onClosed(response?.code == 401)
                }
            },
        )
    }
}

class UnauthorizedException : Exception("Session token expired or revoked")
