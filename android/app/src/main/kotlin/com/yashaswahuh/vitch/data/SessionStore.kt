package com.yashaswahuh.vitch.data

import android.content.Context

data class SavedSession(
    val hostIp: String = "",
    val port: Int = 47620,
    val hostName: String = "",
    val token: String = "",
    val keepScreenAwake: Boolean = true,
    val themeOverride: Int? = null,
    val appearanceMode: Int = 1, // 0 = System, 1 = Dark, 2 = Light
    val wallpaperId: String = "vice_sunset",
    val homeLayoutMode: Int = 0, // 0 = Paged OS, 1 = Bento OS
    val lastSeenVersion: String = "",
)

interface SessionPrefs {
    fun load(): SavedSession
    fun saveConnection(hostIp: String, port: Int, hostName: String, token: String)
    fun clearToken()
    fun saveKeepScreenAwake(enabled: Boolean)
    fun saveThemeOverride(themeId: Int?)
    fun saveAppearanceMode(mode: Int)
    fun saveWallpaperId(id: String)
    fun saveHomeLayoutMode(mode: Int) {}
    fun saveLastSeenVersion(version: String) {}
    fun loadNicknames(): Map<String, String> = emptyMap()
    fun saveNickname(id: String, name: String) {}
    fun loadPinnedMacros(): List<String> = emptyList()
    fun savePinnedMacros(ids: List<String>) {}
    fun loadCompletedMapMarkers(): Set<String> = emptySet()
    fun saveCompletedMapMarkers(keys: Set<String>) {}
}

class InMemorySessionPrefs(initial: SavedSession = SavedSession()) : SessionPrefs {
    private var state: SavedSession = initial
    private var completedMarkers: Set<String> = emptySet()

    override fun load(): SavedSession = state

    override fun saveConnection(hostIp: String, port: Int, hostName: String, token: String) {
        state = state.copy(hostIp = hostIp, port = port, hostName = hostName, token = token)
    }

    override fun clearToken() {
        state = state.copy(token = "")
    }

    override fun saveKeepScreenAwake(enabled: Boolean) {
        state = state.copy(keepScreenAwake = enabled)
    }

    override fun saveThemeOverride(themeId: Int?) {
        state = state.copy(themeOverride = themeId)
    }

    override fun saveAppearanceMode(mode: Int) {
        state = state.copy(appearanceMode = mode)
    }

    override fun saveWallpaperId(id: String) {
        state = state.copy(wallpaperId = id)
    }

    override fun saveHomeLayoutMode(mode: Int) {
        state = state.copy(homeLayoutMode = mode)
    }

    override fun saveLastSeenVersion(version: String) {
        state = state.copy(lastSeenVersion = version)
    }

    override fun loadCompletedMapMarkers(): Set<String> = completedMarkers

    override fun saveCompletedMapMarkers(keys: Set<String>) {
        completedMarkers = keys.toSet()
    }
}

class SessionStore(context: Context) : SessionPrefs {
    private val prefs = context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    override fun load(): SavedSession {
        val themeRaw = prefs.getInt(KEY_THEME, -1)
        return SavedSession(
            hostIp = prefs.getString(KEY_HOST_IP, "").orEmpty(),
            port = prefs.getInt(KEY_PORT, 47620),
            hostName = prefs.getString(KEY_HOST_NAME, "").orEmpty(),
            token = prefs.getString(KEY_TOKEN, "").orEmpty(),
            keepScreenAwake = prefs.getBoolean(KEY_KEEP_AWAKE, true),
            themeOverride = if (themeRaw >= 0) themeRaw else null,
            appearanceMode = prefs.getInt(KEY_APPEARANCE, 1),
            wallpaperId = prefs.getString(KEY_WALLPAPER, "vice_sunset").orEmpty().ifBlank { "vice_sunset" },
            homeLayoutMode = prefs.getInt(KEY_HOME_LAYOUT, 0),
            lastSeenVersion = prefs.getString(KEY_LAST_SEEN_VERSION, "").orEmpty(),
        )
    }

    override fun saveConnection(hostIp: String, port: Int, hostName: String, token: String) {
        prefs.edit()
            .putString(KEY_HOST_IP, hostIp)
            .putInt(KEY_PORT, port)
            .putString(KEY_HOST_NAME, hostName)
            .putString(KEY_TOKEN, token)
            .apply()
    }

    override fun clearToken() {
        prefs.edit().remove(KEY_TOKEN).apply()
    }

    override fun saveKeepScreenAwake(enabled: Boolean) {
        prefs.edit().putBoolean(KEY_KEEP_AWAKE, enabled).apply()
    }

    override fun saveThemeOverride(themeId: Int?) {
        prefs.edit().apply {
            if (themeId == null) remove(KEY_THEME) else putInt(KEY_THEME, themeId)
        }.apply()
    }

    override fun saveAppearanceMode(mode: Int) {
        prefs.edit().putInt(KEY_APPEARANCE, mode).apply()
    }

    override fun saveWallpaperId(id: String) {
        prefs.edit().putString(KEY_WALLPAPER, id).apply()
    }

    override fun saveHomeLayoutMode(mode: Int) {
        prefs.edit().putInt(KEY_HOME_LAYOUT, mode).apply()
    }

    override fun saveLastSeenVersion(version: String) {
        prefs.edit().putString(KEY_LAST_SEEN_VERSION, version).apply()
    }

    override fun loadNicknames(): Map<String, String> {
        val out = LinkedHashMap<String, String>()
        for ((k, v) in prefs.all) {
            if (k.startsWith(KEY_NICK_PREFIX) && v is String && v.isNotBlank()) {
                out[k.removePrefix(KEY_NICK_PREFIX)] = v
            }
        }
        return out
    }

    override fun saveNickname(id: String, name: String) {
        prefs.edit().apply {
            if (name.isBlank()) remove(KEY_NICK_PREFIX + id)
            else putString(KEY_NICK_PREFIX + id, name)
        }.apply()
    }

    override fun loadPinnedMacros(): List<String> {
        val raw = prefs.getString(KEY_PINNED_MACROS, "").orEmpty()
        if (raw.isBlank()) return emptyList()
        return raw.split(',').map { it.trim() }.filter { it.isNotEmpty() }
    }

    override fun savePinnedMacros(ids: List<String>) {
        prefs.edit().putString(KEY_PINNED_MACROS, ids.joinToString(",")).apply()
    }

    override fun loadCompletedMapMarkers(): Set<String> {
        return prefs.getStringSet(KEY_COMPLETED_MAP_MARKERS, emptySet())?.toSet() ?: emptySet()
    }

    override fun saveCompletedMapMarkers(keys: Set<String>) {
        prefs.edit().putStringSet(KEY_COMPLETED_MAP_MARKERS, keys.toSet()).apply()
    }

    private companion object {
        const val PREFS_NAME = "vitch_companion_session"
        const val KEY_HOST_IP = "host_ip"
        const val KEY_PORT = "port"
        const val KEY_HOST_NAME = "host_name"
        const val KEY_TOKEN = "token"
        const val KEY_KEEP_AWAKE = "keep_screen_awake"
        const val KEY_THEME = "theme_override"
        const val KEY_APPEARANCE = "appearance_mode"
        const val KEY_WALLPAPER = "wallpaper_id"
        const val KEY_HOME_LAYOUT = "home_layout_mode"
        const val KEY_LAST_SEEN_VERSION = "last_seen_version"
        const val KEY_NICK_PREFIX = "nick_"
        const val KEY_PINNED_MACROS = "pinned_macros"
        const val KEY_COMPLETED_MAP_MARKERS = "completed_map_markers"
    }
}
