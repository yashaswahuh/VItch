package com.yashaswahuh.vitch.data

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.core.content.FileProvider
import com.yashaswahuh.vitch.BuildConfig
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import okhttp3.Request
import org.json.JSONObject
import java.io.File
import java.util.concurrent.TimeUnit

data class AppUpdateState(
    val checking: Boolean = false,
    val available: Boolean = false,
    val latestVersion: String = "",
    val apkUrl: String = "",
    val releaseUrl: String = "",
    val notes: String = "",
    val downloading: Boolean = false,
    val downloadProgress: Float = 0f,
    val statusText: String = "v${BuildConfig.VERSION_NAME}",
    val dismissedBanner: Boolean = false,
)

object SemverUtil {
    fun compare(a: String, b: String): Int {
        val pa = parseTriple(a)
        val pb = parseTriple(b)
        for (i in 0..2) {
            if (pa[i] != pb[i]) return pa[i].compareTo(pb[i])
        }
        return 0
    }

    private fun parseTriple(raw: String): IntArray {
        val clean = raw.trim().removePrefix("v").removePrefix("V").substringBefore('-')
        val parts = clean.split('.')
        return IntArray(3) { idx ->
            parts.getOrNull(idx)?.takeWhile { it.isDigit() }?.toIntOrNull() ?: 0
        }
    }
}

class UpdateManager(private val appContext: Context) {
    private val http = OkHttpClient.Builder()
        .connectTimeout(6, TimeUnit.SECONDS)
        .readTimeout(20, TimeUnit.SECONDS)
        .followRedirects(true)
        .build()

    private val _state = MutableStateFlow(AppUpdateState())
    val state: StateFlow<AppUpdateState> = _state.asStateFlow()

    fun dismissBanner() {
        _state.value = _state.value.copy(dismissedBanner = true)
    }

    suspend fun checkForUpdates(silent: Boolean = false): String? {
        if (_state.value.checking) return null
        _state.value = _state.value.copy(checking = true, statusText = "Checking...")

        return withContext(Dispatchers.IO) {
            try {
                val req = Request.Builder()
                    .url(RELEASES_API)
                    .header("Accept", "application/vnd.github+json")
                    .header("User-Agent", "VItchCompanion/${BuildConfig.VERSION_NAME}")
                    .build()
                http.newCall(req).execute().use { resp ->
                    if (resp.code == 404) {
                        _state.value = _state.value.copy(
                            checking = false,
                            available = false,
                            statusText = "Up to date (v${BuildConfig.VERSION_NAME})",
                        )
                        return@withContext if (silent) null else "Up to date (v${BuildConfig.VERSION_NAME})"
                    }
                    if (!resp.isSuccessful) {
                        _state.value = _state.value.copy(
                            checking = false,
                            statusText = "Check failed (HTTP ${resp.code})",
                        )
                        return@withContext if (silent) null else "Could not check for updates (HTTP ${resp.code})"
                    }
                    val body = resp.body?.string().orEmpty()
                    val json = JSONObject(body)
                    val tag = json.optString("tag_name", "").trim()
                    val htmlUrl = json.optString("html_url", "")
                    val notes = json.optString("body", "")
                    val assets = json.optJSONArray("assets")
                    var apkUrl = ""
                    if (assets != null) {
                        for (i in 0 until assets.length()) {
                            val item = assets.optJSONObject(i) ?: continue
                            val name = item.optString("name", "").lowercase()
                            if (name.endsWith(".apk")) {
                                apkUrl = item.optString("browser_download_url", "")
                                break
                            }
                        }
                    }

                    val newer = tag.isNotBlank() && SemverUtil.compare(tag, BuildConfig.VERSION_NAME) > 0
                    if (newer) {
                        _state.value = _state.value.copy(
                            checking = false,
                            available = true,
                            latestVersion = tag,
                            apkUrl = apkUrl,
                            releaseUrl = htmlUrl,
                            notes = notes,
                            statusText = "Update available: $tag",
                            dismissedBanner = false,
                        )
                        "Update $tag available"
                    } else {
                        _state.value = _state.value.copy(
                            checking = false,
                            available = false,
                            latestVersion = tag.ifBlank { BuildConfig.VERSION_NAME },
                            statusText = "Up to date (v${BuildConfig.VERSION_NAME})",
                        )
                        if (silent) null else "VItch Companion is up to date"
                    }
                }
            } catch (_: Exception) {
                _state.value = _state.value.copy(
                    checking = false,
                    statusText = "Offline / check failed",
                )
                if (silent) null else "Could not reach GitHub"
            }
        }
    }

    suspend fun downloadAndInstall(): String? {
        val cur = _state.value
        if (cur.downloading) return null
        if (cur.apkUrl.isBlank()) {
            if (cur.releaseUrl.isNotBlank()) {
                val intent = Intent(Intent.ACTION_VIEW, Uri.parse(cur.releaseUrl)).apply {
                    addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                }
                appContext.startActivity(intent)
                return "Opened release page"
            }
            return "No APK asset in latest release"
        }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O &&
            !appContext.packageManager.canRequestPackageInstalls()
        ) {
            val intent = Intent(
                Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                Uri.parse("package:${appContext.packageName}"),
            ).apply {
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            }
            appContext.startActivity(intent)
            return "Allow 'Install unknown apps' for VItch, then tap Install again"
        }

        _state.value = cur.copy(
            downloading = true,
            downloadProgress = 0f,
            statusText = "Downloading ${cur.latestVersion}...",
        )

        val apkFile = withContext(Dispatchers.IO) {
            try {
                val dir = File(appContext.cacheDir, "updates").apply { mkdirs() }
                val outFile = File(dir, "vitch-update.apk")
                val req = Request.Builder()
                    .url(cur.apkUrl)
                    .header("User-Agent", "VItchCompanion/${BuildConfig.VERSION_NAME}")
                    .build()
                http.newCall(req).execute().use { resp ->
                    if (!resp.isSuccessful) return@withContext null
                    val body = resp.body ?: return@withContext null
                    val total = body.contentLength()
                    body.byteStream().use { input ->
                        outFile.outputStream().use { output ->
                            val buf = ByteArray(16 * 1024)
                            var copied = 0L
                            while (true) {
                                val r = input.read(buf)
                                if (r <= 0) break
                                output.write(buf, 0, r)
                                copied += r
                                if (total > 0) {
                                    _state.value = _state.value.copy(
                                        downloadProgress = (copied.toFloat() / total.toFloat()).coerceIn(0f, 1f),
                                    )
                                }
                            }
                        }
                    }
                    outFile
                }
            } catch (_: Exception) {
                null
            }
        }

        if (apkFile == null || !apkFile.exists() || apkFile.length() < 1024) {
            _state.value = _state.value.copy(
                downloading = false,
                downloadProgress = 0f,
                statusText = "Download failed",
            )
            return "APK download failed"
        }

        _state.value = _state.value.copy(
            downloading = false,
            downloadProgress = 1f,
            statusText = "Ready to install ${cur.latestVersion}",
        )

        val uri = FileProvider.getUriForFile(
            appContext,
            "${appContext.packageName}.fileprovider",
            apkFile,
        )
        val installIntent = Intent(Intent.ACTION_VIEW).apply {
            setDataAndType(uri, "application/vnd.android.package-archive")
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        appContext.startActivity(installIntent)
        return null
    }

    private companion object {
        const val RELEASES_API = "https://api.github.com/repos/yashaswahuh/VItch/releases/latest"
    }
}
