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
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.MenuBook
import androidx.compose.material.icons.rounded.ChevronLeft
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Dashboard
import androidx.compose.material.icons.rounded.DirectionsCar
import androidx.compose.material.icons.rounded.Map
import androidx.compose.material.icons.rounded.Movie
import androidx.compose.material.icons.rounded.Person
import androidx.compose.material.icons.rounded.Public
import androidx.compose.material.icons.rounded.Radio
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material.icons.rounded.Smartphone
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.yashaswahuh.vitch.BuildConfig
import com.yashaswahuh.vitch.ui.components.DividerLine
import com.yashaswahuh.vitch.ui.components.PhoneAppShell
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.SurfaceCard
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import kotlinx.coroutines.launch

internal data class GuideEntry(
    val title: String,
    val detail: String,
    val badge: String? = null,
)

internal data class GuideSection(
    val heading: String,
    val items: List<GuideEntry>,
)

internal data class GuideChapter(
    val id: String,
    val shortTitle: String,
    val title: String,
    val subtitle: String,
    val scope: String,
    val icon: ImageVector,
    val summary: String,
    val sections: List<GuideSection>,
)

internal data class GuideSearchHit(
    val chapterIndex: Int,
    val chapterShortTitle: String,
    val sectionHeading: String,
    val entry: GuideEntry,
)

internal fun searchGuideChapters(
    query: String,
    chapters: List<GuideChapter> = VItchGuideChapters,
): List<GuideSearchHit> {
    val q = query.trim().lowercase()
    if (q.isEmpty()) return emptyList()
    val hits = ArrayList<GuideSearchHit>()
    chapters.forEachIndexed { idx, ch ->
        val chapterMatches = ch.title.lowercase().contains(q) ||
            ch.shortTitle.lowercase().contains(q) ||
            ch.summary.lowercase().contains(q)
        ch.sections.forEach { sec ->
            val secMatches = sec.heading.lowercase().contains(q)
            sec.items.forEach { item ->
                if (
                    chapterMatches ||
                    secMatches ||
                    item.title.lowercase().contains(q) ||
                    item.detail.lowercase().contains(q) ||
                    item.badge?.lowercase()?.contains(q) == true
                ) {
                    hits += GuideSearchHit(idx, ch.shortTitle, sec.heading, item)
                }
            }
        }
    }
    return hits
}

/**
 * Complete 10-page interactive manual accessible from in-app Settings.
 * Covers every feature in the Android Companion Deck and the PC VItch Trainer Mod (VItch.asi).
 */
@Composable
fun VItchGuideScreen(onBack: () -> Unit) {
    val p = LocalVItchPalette.current
    val chapters = VItchGuideChapters
    val pagerState = rememberPagerState(initialPage = 0, pageCount = { chapters.size })
    val chipListState = rememberLazyListState()
    val scope = rememberCoroutineScope()

    var searchOpen by rememberSaveable { mutableStateOf(false) }
    var searchQuery by rememberSaveable { mutableStateOf("") }

    LaunchedEffect(pagerState.currentPage) {
        chipListState.animateScrollToItem(
            index = (pagerState.currentPage - 1).coerceAtLeast(0),
        )
    }

    val searchHits = remember(searchQuery) {
        if (searchQuery.isBlank()) emptyList() else searchGuideChapters(searchQuery, chapters)
    }

    PhoneAppShell(
        title = "Complete VItch Guide",
        subtitle = "Page ${pagerState.currentPage + 1} of ${chapters.size} · v${BuildConfig.VERSION_NAME}",
        onBack = onBack,
        actions = {
            IconButton(
                onClick = {
                    searchOpen = !searchOpen
                    if (!searchOpen) searchQuery = ""
                },
            ) {
                Icon(
                    imageVector = if (searchOpen) Icons.Rounded.Close else Icons.Rounded.Search,
                    contentDescription = if (searchOpen) "Close Search" else "Search Guide",
                    tint = if (searchOpen) p.accent else p.textPrimary,
                )
            }
        },
    ) {
        if (searchOpen) {
            OutlinedTextField(
                value = searchQuery,
                onValueChange = { searchQuery = it },
                placeholder = { Text("Search any app or mod feature (e.g. NoClip, Spooner, Dolly, ADB)") },
                leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null, tint = p.textSecondary) },
                trailingIcon = {
                    if (searchQuery.isNotEmpty()) {
                        IconButton(onClick = { searchQuery = "" }) {
                            Icon(Icons.Rounded.Close, contentDescription = "Clear", tint = p.textSecondary)
                        }
                    }
                },
                singleLine = true,
                shape = RoundedCornerShape(14.dp),
                colors = OutlinedTextFieldDefaults.colors(
                    focusedBorderColor = p.accent,
                    unfocusedBorderColor = p.hairline,
                    focusedContainerColor = p.surface,
                    unfocusedContainerColor = p.surface,
                ),
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 8.dp),
            )
        }

        if (searchOpen && searchQuery.isNotBlank()) {
            LazyColumn(
                modifier = Modifier.weight(1f).fillMaxWidth(),
                contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 4.dp, bottom = 24.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                item {
                    SectionLabel("${searchHits.size} MATCHING TOPICS")
                }
                if (searchHits.isEmpty()) {
                    item {
                        SurfaceCard {
                            Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                Text("No matches for \"$searchQuery\"", style = MaterialTheme.typography.titleMedium, color = p.textPrimary)
                                Text(
                                    "Try keywords like God Mode, Garage, Mod Shop, Gun Lab, Spooner, Pose Studio, Boombox, Save Guard, or ADB.",
                                    style = MaterialTheme.typography.bodySmall,
                                    color = p.textSecondary,
                                )
                            }
                        }
                    }
                } else {
                    items(searchHits.take(40)) { hit ->
                        SurfaceCard(
                            modifier = Modifier.clickable {
                                searchQuery = ""
                                searchOpen = false
                                scope.launch { pagerState.animateScrollToPage(hit.chapterIndex) }
                            },
                        ) {
                            Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                    verticalAlignment = Alignment.CenterVertically,
                                ) {
                                    Text(
                                        text = "Page ${hit.chapterIndex + 1} · ${hit.chapterShortTitle}",
                                        style = MaterialTheme.typography.labelMedium,
                                        color = p.accent,
                                        fontWeight = FontWeight.Bold,
                                    )
                                    Text(
                                        text = hit.sectionHeading,
                                        style = MaterialTheme.typography.labelSmall,
                                        color = p.textTertiary,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis,
                                    )
                                }
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                    verticalAlignment = Alignment.CenterVertically,
                                ) {
                                    Text(
                                        text = hit.entry.title,
                                        style = MaterialTheme.typography.titleMedium,
                                        color = p.textPrimary,
                                        modifier = Modifier.weight(1f),
                                    )
                                    if (!hit.entry.badge.isNullOrBlank()) {
                                        StatusChip(hit.entry.badge, p.accentWarm)
                                    }
                                }
                                Text(
                                    text = hit.entry.detail,
                                    style = MaterialTheme.typography.bodySmall,
                                    color = p.textSecondary,
                                )
                            }
                        }
                    }
                }
            }
        } else {
            // Chapter Selector Pill Strip
            LazyRow(
                state = chipListState,
                contentPadding = PaddingValues(horizontal = 16.dp, vertical = 10.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                itemsIndexed(chapters, key = { _, ch -> ch.id }) { idx, ch ->
                    val selected = pagerState.currentPage == idx
                    PillToggle(
                        text = "${idx + 1}. ${ch.shortTitle}",
                        selected = selected,
                    ) {
                        scope.launch { pagerState.animateScrollToPage(idx) }
                    }
                }
            }

            // Swipeable Multi-Page Content
            HorizontalPager(
                state = pagerState,
                modifier = Modifier.weight(1f).fillMaxWidth(),
            ) { pageIdx ->
                GuideChapterPage(
                    chapter = chapters[pageIdx],
                    pageNumber = pageIdx + 1,
                    totalPages = chapters.size,
                )
            }

            // Bottom Page Navigation Bar
            HorizontalDivider(thickness = 0.75.dp, color = p.hairline)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.surface)
                    .padding(horizontal = 16.dp, vertical = 10.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                val hasPrev = pagerState.currentPage > 0
                val hasNext = pagerState.currentPage < chapters.lastIndex

                Surface(
                    onClick = {
                        if (hasPrev) scope.launch { pagerState.animateScrollToPage(pagerState.currentPage - 1) }
                    },
                    enabled = hasPrev,
                    shape = RoundedCornerShape(12.dp),
                    color = if (hasPrev) p.surfaceElevated else p.surface,
                    border = BorderStroke(0.75.dp, if (hasPrev) p.hairline else p.hairline.copy(alpha = 0.35f)),
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(4.dp),
                    ) {
                        Icon(
                            Icons.Rounded.ChevronLeft,
                            contentDescription = "Previous Page",
                            tint = if (hasPrev) p.textPrimary else p.textTertiary,
                            modifier = Modifier.size(18.dp),
                        )
                        Text(
                            "Prev",
                            style = MaterialTheme.typography.labelMedium,
                            color = if (hasPrev) p.textPrimary else p.textTertiary,
                        )
                    }
                }

                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    Text(
                        text = "${pagerState.currentPage + 1} / ${chapters.size}",
                        fontFamily = FontFamily.Monospace,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.Bold,
                        color = p.accent,
                    )
                    Text(
                        text = chapters[pagerState.currentPage].shortTitle,
                        style = MaterialTheme.typography.labelSmall,
                        color = p.textSecondary,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }

                Surface(
                    onClick = {
                        if (hasNext) scope.launch { pagerState.animateScrollToPage(pagerState.currentPage + 1) }
                    },
                    enabled = hasNext,
                    shape = RoundedCornerShape(12.dp),
                    color = if (hasNext) p.accent else p.surface,
                    border = BorderStroke(0.75.dp, if (hasNext) p.accent else p.hairline.copy(alpha = 0.35f)),
                ) {
                    Row(
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(4.dp),
                    ) {
                        Text(
                            "Next",
                            style = MaterialTheme.typography.labelMedium,
                            fontWeight = FontWeight.Bold,
                            color = if (hasNext) p.onAccent else p.textTertiary,
                        )
                        Icon(
                            Icons.Rounded.ChevronRight,
                            contentDescription = "Next Page",
                            tint = if (hasNext) p.onAccent else p.textTertiary,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun GuideChapterPage(
    chapter: GuideChapter,
    pageNumber: Int,
    totalPages: Int,
) {
    val p = LocalVItchPalette.current
    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 4.dp, bottom = 24.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        // Chapter Hero Card
        item {
            SurfaceCard(accentEdge = true) {
                Column(
                    modifier = Modifier.padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Box(
                            modifier = Modifier
                                .size(42.dp)
                                .clip(RoundedCornerShape(12.dp))
                                .background(p.surfaceElevated),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(chapter.icon, contentDescription = null, tint = p.accent, modifier = Modifier.size(22.dp))
                        }
                        Column(modifier = Modifier.weight(1f)) {
                            Text(chapter.title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold, color = p.textPrimary)
                            Text(chapter.subtitle, style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                        }
                        StatusChip(
                            text = chapter.scope,
                            color = when (chapter.scope) {
                                "APP" -> p.ok
                                "PC MOD" -> p.accentWarm
                                else -> p.accent
                            },
                        )
                    }
                    Text(
                        text = chapter.summary,
                        style = MaterialTheme.typography.bodySmall,
                        color = p.textSecondary,
                        lineHeight = 18.sp,
                    )
                    Text(
                        text = "Swipe left or right to flip pages ($pageNumber of $totalPages).",
                        style = MaterialTheme.typography.labelSmall,
                        color = p.textTertiary,
                    )
                }
            }
        }

        // Structured Feature Sections
        chapter.sections.forEach { section ->
            item { SectionLabel(section.heading) }
            item {
                SurfaceCard {
                    section.items.forEachIndexed { idx, entry ->
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 16.dp, vertical = 12.dp),
                            verticalArrangement = Arrangement.spacedBy(4.dp),
                        ) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                Text(
                                    text = entry.title,
                                    style = MaterialTheme.typography.bodyMedium,
                                    fontWeight = FontWeight.SemiBold,
                                    color = p.textPrimary,
                                    modifier = Modifier.weight(1f),
                                )
                                if (!entry.badge.isNullOrBlank()) {
                                    Spacer(Modifier.size(8.dp))
                                    StatusChip(entry.badge, p.accent)
                                }
                            }
                            Text(
                                text = entry.detail,
                                style = MaterialTheme.typography.bodySmall,
                                color = p.textSecondary,
                                lineHeight = 18.sp,
                            )
                        }
                        if (idx < section.items.lastIndex) {
                            DividerLine()
                        }
                    }
                }
            }
        }
    }
}

internal val VItchGuideChapters: List<GuideChapter> = listOf(
    // PAGE 1 — OVERVIEW & SHORTCUTS
    GuideChapter(
        id = "overview",
        shortTitle = "Overview",
        title = "VItch Overview & Controls",
        subtitle = "Architecture, hotkeys & Command Palette",
        scope = "APP + MOD",
        icon = Icons.AutoMirrored.Rounded.MenuBook,
        summary = "VItch is a save-safe C++20 GTA VI story-mode trainer (VItch.asi on ViceHook SDK) paired with this real-time Android Companion Deck. Zero DX12 Present hooks, microsecond tick cost, and full WASD pass-through while navigating.",
        sections = listOf(
            GuideSection(
                heading = "CORE PC HOTKEYS & CONTROLLER",
                items = listOf(
                    GuideEntry("Toggle VItch Menu", "Opens or closes the in-game trainer deck. Drive and walk seamlessly with WASD while open; mouse cursor releases automatically.", "F6 / RB+A"),
                    GuideEntry("Command Palette", "Opens instant fuzzy search across actions and runs direct slash-style commands: spawn <model>, tp x y z, time hh, cash amt, speed 0.5.", "F5 / Ctrl+K"),
                    GuideEntry("Reset All Cheats (Sanitize)", "One-click panic clean: reverts every active cheat, restores original character/handling/recoil, clears spawned entities, and unlocks Save Guard.", "F8"),
                    GuideEntry("Clean Recording Mode", "Hides all VItch menus, speedometer, and micro-HUD layers for clean OBS or screenshot capture without disabling active features.", "F9"),
                    GuideEntry("Configurable Pad Combos", "Choose RB+A (default, avoids weapon wheel), R3+D-Pad Right, RB+D-Pad Right, or L3+R3 under PC Settings → Pad Toggle Combo."),
                ),
            ),
            GuideSection(
                heading = "ARCHITECTURE & PERFORMANCE",
                items = listOf(
                    GuideEntry("Zero DX12 Hooks", "Pure script-fiber overlay using cached ViceHook layers. Static menus, speedometer, and micro-HUD submit one cached draw per frame."),
                    GuideEntry("Lazy Module Guards", "Idle toggles skip Win32 SEH frames and native calls completely (0 µs idle). Inspect live avg/peak µs under PC Settings → VItch Tick Cost."),
                    GuideEntry("Live Companion Sync", "Changes made in this Android app update GTA VI immediately, and changes made on PC stream back to your phone over SSE in real time."),
                ),
            ),
        ),
    ),

    // PAGE 2 — COMMAND DECK (APP)
    GuideChapter(
        id = "command",
        shortTitle = "Command",
        title = "Command Deck & Live Telemetry",
        subtitle = "Home tab — instant cheats & status",
        scope = "APP",
        icon = Icons.Rounded.Dashboard,
        summary = "Your landing dashboard streams live vitals, wanted heat, vehicle speed, clock, active weather, and contextual banners while putting your 8 most-used actions one tap away.",
        sections = listOf(
            GuideSection(
                heading = "LIVE TELEMETRY & CONTEXTUAL BARS",
                items = listOf(
                    GuideEntry("Clock, Sky & Coordinates", "Displays live Leonida time (HH:MM), active weather or Snow/Rain override, player X/Y coordinates, and live Save Guard status (SAVE SAFE or GUARD ON)."),
                    GuideEntry("Health & Speed Readout", "Color-coded HP bar (green/amber/red) with exact HP/Max values plus live vehicle KM/H or ON FOOT locomotion status."),
                    GuideEntry("Interactive 5-Star Heat Bar", "Tap any star (1–5) to set your exact wanted level; tap the active star again or Clear to drop all heat instantly."),
                    GuideEntry("Active Call & Radio Strips", "Appears automatically when your in-game phone rings (Answer / Hang Up) or when Radio / 3D Boombox is playing (tap to open Radio or skip station)."),
                ),
            ),
            GuideSection(
                heading = "INSTANT COMMANDS & SAFETY BAR",
                items = listOf(
                    GuideEntry("God Mode & Infinite Ammo", "Toggle player invincibility and unlimited reserve ammo with live active state highlighting."),
                    GuideEntry("NoClip & Clean Rec (F9)", "Toggle free-flight NoClip (engages Save Guard) and Clean Recording Mode directly from your phone."),
                    GuideEntry("Heal & Clean / Repair Car", "Restores full HP + stamina and washes off blood/dirt, or instantly fixes and washes your current vehicle."),
                    GuideEntry("Summon Car & Warp Waypoint", "Delivers your saved favorite vehicle or warps straight to your active map waypoint."),
                    GuideEntry("Clean Shot & Reset All (F8)", "Captures an overlay-free PNG directly to your Gallery, or runs F8 Sanitize with confirmation."),
                ),
            ),
        ),
    ),

    // PAGE 3 — MAP & TELEPORT
    GuideChapter(
        id = "map_teleport",
        shortTitle = "Map & Warp",
        title = "Leonida GPS Map & Teleport",
        subtitle = "Exact live map, place icons, landmarks & bookmarks",
        scope = "APP + MOD",
        icon = Icons.Rounded.Map,
        summary = "Navigate Vice City and Leonida with exact Web Mercator game-world projection, district & neighborhood names, categorized place icons, follow-player lock, and 1-tap Teleport/Waypoint.",
        sections = listOf(
            GuideSection(
                heading = "ANDROID MAP TAB (LIVE MAP & FULL ATLAS)",
                items = listOf(
                    GuideEntry("Live Interactive Map", "Day/Night PMTiles satellite map with exact GTA VI projection, 96 Leonida district/neighborhood labels, and clickable place icons (Gun Stores, Mod Shops, Pay 'n' Spray, Garages, Gas Stations, Shops, Transit).", "TAP TO WARP"),
                    GuideEntry("Layers, Distance & Follow Lock", "Toggle Names, Places, and Landmarks with top filter chips. Tap the GPS target button to lock camera onto your live player arrow; tapping any icon or spot shows live distance for 1-tap Teleport, Waypoint, or Pin."),
                    GuideEntry("Bookmarks & Landmarks Sheet", "Save your current coordinates to VItch.ini, preview any bookmark or verified landmark on the map (eye icon), or tap to teleport immediately."),
                    GuideEntry("Full Web Atlas", "Embedded GTA VI community atlas (jeanropke.github.io/GTAVIMap) for collectibles and wildlife reference."),
                ),
            ),
            GuideSection(
                heading = "PC MOD TELEPORT MENU",
                items = listOf(
                    GuideEntry("Waypoint & Undo Warp", "Teleports safely to your active map waypoint and automatically saves your previous spot so Undo Last Teleport can return you anytime."),
                    GuideEntry("Nearest Car & Blink Nudges", "Warp into the nearest vehicle within 150m, or use Blink Forward (+12m) and Blink Up (+6m) to cross walls and rooftops."),
                    GuideEntry("Custom Map Pins", "Drop custom map markers at your current position or clear all VItch map pins in one click."),
                ),
            ),
        ),
    ),

    // PAGE 4 — VEHICLES, GARAGE & MOD SHOP
    GuideChapter(
        id = "vehicles",
        shortTitle = "Vehicles",
        title = "Vehicles, Garage & Mod Shop",
        subtitle = "325+ vehicles, live parts & handling tuner",
        scope = "APP + MOD",
        icon = Icons.Rounded.DirectionsCar,
        summary = "Spawn over 325 categorized vehicles and add-ons, customize compatible parts and 5-slot paint live, tune physics handling, save builds to your Persistent Garage, or let Auto-Drive chauffeur you.",
        sections = listOf(
            GuideSection(
                heading = "ANDROID OPS → GARAGE",
                items = listOf(
                    GuideEntry("Smart Keyfob", "Instant Repair & Wash, Flip Upright, +25 m/s Speed Boost, Instant Dead-Stop, Lock/Unlock Doors, and Force Start Engine."),
                    GuideEntry("Auto-Drive & Auto-Cruise", "Let AI drive your vehicle to the active waypoint (Calm, Normal, or Rush styles) or cruise freely around Leonida obeying traffic."),
                    GuideEntry("Saved Garage & 325+ Showroom", "Respawn your persistent saved builds or search and spawn any vehicle by class from the full catalog."),
                ),
            ),
            GuideSection(
                heading = "PC MOD SHOP, PAINT & HANDLING TUNER",
                items = listOf(
                    GuideEntry("Live Mod Shop & Persistent Garage", "Scans compatible visual/performance parts for your current car, supports Random Custom Look and Restore Stock, and saves full builds (parts, plate & handling) across sessions."),
                    GuideEntry("5-Slot Paint Studio & Plates", "Apply curated finishes to Paint Slots 1–5 (Body, Trim, Accent, Wheels) and set custom license plate presets."),
                    GuideEntry("Full Handling Tuner", "Adjust Engine Power (1x–25x), Handling Presets, Tire Grip, Brake Force, Top Speed Cap, Steering Lock, Traction Bias, Turn Rate Cap, Wheelspin Loss, and Wheel Mass (persisted) + Reset Stock."),
                    GuideEntry("Stunts, Protection & Cabin", "Vehicle God Mode, Smart Auto-Repair (750ms cooldown, zero flicker), Seatbelt, Bulletproof Tires, Nitrous (Shift/RB), Vehicle Fly + Speed, Horn Boost (E/L3), Vehicle Jump (Space/X), Auto-Flip, Low Gravity, Police Siren, Silent Siren, Headlights, Doors/Windows, and Cleanup."),
                ),
            ),
        ),
    ),

    // PAGE 5 — ARSENAL, SQUAD & BUCKME
    GuideChapter(
        id = "arsenal_squad",
        shortTitle = "Arsenal",
        title = "Arsenal, Squad & BuckMe",
        subtitle = "117 weapons, Gun Lab, bodyguards & cash",
        scope = "APP + MOD",
        icon = Icons.Rounded.Security,
        summary = "Manage all 117 categorized weapons, custom loadouts, 8-mode tactical gun modifiers, armed bodyguard squads & convoys, and Wallet / Story / BuckMe finances.",
        sections = listOf(
            GuideSection(
                heading = "ARSENAL & 8-MODE TACTICAL GUN LAB",
                items = listOf(
                    GuideEntry("117 Weapons & Loadout Vault", "Browse weapons by category with 3D previews, Give All Combat Weapons, Refill Ammo, and save/load up to 20 custom kits + 4 tactical presets."),
                    GuideEntry("Weapon Stat & Ammo Lab", "PC Mod subpage to tune spread, recoil bloom, recovery, and exact magazine/reserve ammo on your equipped weapon."),
                    GuideEntry("8-Mode Tactical Gun Lab", "Switch bullets between Normal, Explosive, Teleport, Delete, Push/Launch, Freeze, Ignite, and Gravity Hold.", "PC MOD"),
                    GuideEntry("Combat Toggles", "One-Shot Kill (aimed), Infinite Ammo, No Reload (infinite clip), and Sticky Zero Recoil & Laser Spread (auto-reverts on F8/unload)."),
                ),
            ),
            GuideSection(
                heading = "SQUAD & NPC CONTROLLER",
                items = listOf(
                    GuideEntry("Foot Bodyguards (Up to 6)", "Deploy armed bodyguards with selectable ped models and weapons, Copy My Outfit, Invincible Guards, Rally to Me, Heal, Dismiss, or Delete."),
                    GuideEntry("Armed Escort Convoy (Up to 3)", "Spawns armed bodyguard drivers in your favorite vehicle to escort you across Leonida."),
                    GuideEntry("Dual Aim + Nearest NPC Controller", "PC Mod inspector for aimed or nearest NPC/vehicle within 25m — displays mod owner badges and lets you control entities directly.", "PC MOD"),
                ),
            ),
            GuideSection(
                heading = "BUCKME BANKING & FINANCES",
                items = listOf(
                    GuideEntry("Live Balances & Deposits", "View live Wallet and BuckMe Checking balances in Ops → BuckMe, transfer wallet cash to Checking, or trigger direct cash drops (+$5k / +$50k Wallet, +$250k Story Cash, +$50k BuckMe)."),
                ),
            ),
        ),
    ),

    // PAGE 6 — WORLD, WEATHER & SANDBOX
    GuideChapter(
        id = "world_sandbox",
        shortTitle = "World",
        title = "World, Weather & Physics Sandbox",
        subtitle = "Sky, clock, visual studio & 0 µs toys",
        scope = "APP + MOD",
        icon = Icons.Rounded.Public,
        summary = "Control Leonida's clock, sky, weather physics, atmosphere filters, traffic density, police memory, and bounded physics sandbox toys that cost 0 µs when idle.",
        sections = listOf(
            GuideSection(
                heading = "CLOCK, WEATHER & ATMOSPHERE",
                items = listOf(
                    GuideEntry("Clock Controls", "Step ±1h, jump to Golden Sunset (18:30), High Noon (12:00), or Midnight (00:00), Freeze Clock, or Follow Real PC Clock (1 Hz sync)."),
                    GuideEntry("Weather & Atmosphere Sliders", "Lock any weather preset, trigger Lightning Flash, or override Snow Coverage, Rain Intensity, Wind Speed, Ground Wetness, and Ocean Wave Scale (0x–5x)."),
                    GuideEntry("Visual Studio & Slow-Mo", "Game Speed slider (0.1x–1.0x), Night Vision, Thermal Vision, Timecycle Screen Filters, Custom Exposure (-4 to +4 EV), and Custom Sunlight Intensity (0x–4x).", "PC MOD"),
                ),
            ),
            GuideSection(
                heading = "BOUNDED SANDBOX TOYS & LIVING WORLD",
                items = listOf(
                    GuideEntry("Physics Sandbox Toys", "Black Hole (pulls peds/cars within 50m, cap 24), Vortex Tornado, 14m Repulsor Shield, Super Punch, Freeze Nearby Traffic (55m, auto-unfreezes), Street Riot, and Peds Flee.", "PC MOD"),
                    GuideEntry("Traffic, Police & Story Fields", "Tune Traffic/Ped Density (0.0x–2.0x), toggle No Random Cops/Trains/Boats, Clear Police Heat, Wipe Police Known Description, adjust Jason & Lucia Bond (0–100), and Clear Area / Dead Peds.", "PC MOD"),
                ),
            ),
        ),
    ),

    // PAGE 7 — RADIO, CAMERA & PHONE SUITE
    GuideChapter(
        id = "media_phone",
        shortTitle = "Media & Phone",
        title = "Radio, Camera & Phone Suite",
        subtitle = "VItch FM, Boombox, Gallery, WhatUp & Remote",
        scope = "APP + MOD",
        icon = Icons.Rounded.Radio,
        summary = "Run custom audio stations and a 3D spatial boombox, capture and save overlay-free screenshots, read synced in-game messages, and operate the in-game phone from your Android screen.",
        sections = listOf(
            GuideSection(
                heading = "WORLD → RADIO & 3D BOOMBOX",
                items = listOf(
                    GuideEntry("VItch FM Custom Stations", "Drop audio tracks into VItch\\radio to create custom radio stations playable on the wheel or from World → Radio."),
                    GuideEntry("3D Spatial Boombox", "Spawn a 3D boombox attached to your vehicle or placed in the world, switch tracks, and control spatial playback volume."),
                ),
            ),
            GuideSection(
                heading = "WORLD → CAMERA & GALLERY",
                items = listOf(
                    GuideEntry("Live Preview & Clean Capture", "Stream a live game preview, snap overlay-free Clean Screenshots (or include HUD), trigger the in-game Snapmatic shutter, open In-Game Camera, or toggle F9 Clean Recording."),
                    GuideEntry("Photo Gallery", "Browse captured shots, open full-screen, save PNGs directly to your Android Photos (MediaStore), set any photo as your Companion Pairing Wallpaper, or delete."),
                ),
            ),
            GuideSection(
                heading = "PHONE TAB (WHATUP, FEED, REMOTE & BODY)",
                items = listOf(
                    GuideEntry("WhatUp Messenger", "Switch active SIMs, assign local custom contact nicknames, read full synced message threads, send custom HUD Text Cards into GTA VI, or open WhatUp in-game."),
                    GuideEntry("Unified Feed & Contacts", "View live phone alerts (texts, social, Weazel news, reminders) and browse your in-game Contacts directory."),
                    GuideEntry("In-Game Phone Remote", "Tactile D-Pad (Toggle, Back, Up/Down/Left/Right/OK) plus a 2-column Stock Phone App Launcher grid with live unread badges."),
                    GuideEntry("Body Sculptor (App)", "Quick Heal & Clean, 4 native pedBody presets, and live Body Sculptor morph sliders with Reset & Refresh."),
                ),
            ),
        ),
    ),

    // PAGE 8 — PLAYER, WARDROBE & BODY (PC MOD)
    GuideChapter(
        id = "player_wardrobe",
        shortTitle = "Player",
        title = "Player, Wardrobe & Model Changer",
        subtitle = "PC Mod Player category deep dive",
        scope = "PC MOD",
        icon = Icons.Rounded.Person,
        summary = "Full character survival, police stealth, free movement physics, save-safe model swapping, piece-by-piece wardrobe editing, and live native pedBody sculpting.",
        sections = listOf(
            GuideSection(
                heading = "SURVIVAL, POLICE & MOVEMENT",
                items = listOf(
                    GuideEntry("Vitals & Stealth", "Heal Player, God Mode, Fast Health Regen (natural recovery without full invincibility), Infinite Stamina, No Ragdoll, Always Clean, Never Wanted, Police Ignore, and Everyone Ignore."),
                    GuideEntry("Movement & Physics", "NoClip flight (WASD / Space / Ctrl / Shift + speed slider 5–100 m/s, Save-Guarded), Super Jump + Power (1x–5x), Move Speed (0.5x–3.0x), Walk on Water (0 µs when off), and Launch Up."),
                ),
            ),
            GuideSection(
                heading = "MODEL CHANGER, WARDROBE & LOOK",
                items = listOf(
                    GuideEntry("Save-Safe Model Changer", "Become any ped or animal or spawn NPCs. Automatically engages Save Guard while swapped; one-click Restore Original Character returns safely to Jason/Lucia.", "SAVE GUARD"),
                    GuideEntry("Wardrobe & Persistent Outfits", "Piece-by-piece clothing removal and persistent outfit records saved in VItch.ini, plus 3 Quick Outfit Slots."),
                    GuideEntry("Body Sculptor & Visual Toggles", "Scan and tune every native pedBody proportion slider, apply 4 Body Presets, toggle Invisible (Save-Guarded) or 2x Big Head, and lock First/Third-Person Camera View."),
                ),
            ),
        ),
    ),

    // PAGE 9 — SPOONER, DIRECTOR & MODS (PC MOD)
    GuideChapter(
        id = "spooner_director",
        shortTitle = "Director",
        title = "Spooner, Director, ESP & Mods",
        subtitle = "Scene building, cinematics & Lua host",
        scope = "PC MOD",
        icon = Icons.Rounded.Movie,
        summary = "Build custom prop scenes, shoot smooth spline dolly cinematics and multi-bone poses, inspect entities with ESP/Aim Inspector, and host third-party ViceHook/Lua mods inside VItch.",
        sections = listOf(
            GuideSection(
                heading = "SPOONER & PROP BUILDER",
                items = listOf(
                    GuideEntry("Curated Prop Spawner", "Raycast placement for cones, ramps, barriers, lights, and furniture right where you aim."),
                    GuideEntry("Precision Editor & 3D Gizmo", "Move/rotate props on XYZ axes with an optional 3D XYZ Axis Gizmo, level, freeze, clone, or attach props to vehicles and peds."),
                    GuideEntry("Scene Sets (.vscene)", "Save and reload complete multi-prop scenes in mods\\VItch\\scenes\\, with Undo Last Prop and Clear All cleanup."),
                ),
            ),
            GuideSection(
                heading = "DIRECTOR, POSE STUDIO, FREECAM & ESP",
                items = listOf(
                    GuideEntry("Keyframe Dolly & Orbit Cam", "Record up to 16 camera keyframes for smooth spline flight paths, or run an Orbit Cam around your subject."),
                    GuideEntry("Multi-Bone Pose Studio & Scenarios", "Atomic pedBonesSet Photo Mode poses with 12 live bone sliders, plus curated on-foot Scenarios and native .zas AnimScenes."),
                    GuideEntry("Ghost Observer & Freecam", "One-click Ghost Observer (Freecam + Invisible + Freeze + Ignored), Freecam with Speed (2–80 m/s) & FOV (25–110°), and Teleport to Freecam."),
                    GuideEntry("ESP & Aim Inspector", "Vehicle & Ped ESP (40–250m range) plus laser Aim Inspector: Teleport to Aim, Clone Aimed NPC Outfit, Enter/Repair Aimed Vehicle, Launch, or Delete (story-safe: VItch-owned only)."),
                ),
            ),
            GuideSection(
                heading = "NATIVE MOD HOST & LUA EXTENSIONS",
                items = listOf(
                    GuideEntry("Mods & Lua Tab", "Automatically hosts native ViceHook mod pages (ViceLua, ViceJS, ASI) with all 6 item types, plus zero-compile Lua event extensions registered via vitch:register_cmd."),
                ),
            ),
        ),
    ),

    // PAGE 10 — SETTINGS, SAFETY & CONNECTION
    GuideChapter(
        id = "settings_safety",
        shortTitle = "Safety",
        title = "Settings, Safety & Connection",
        subtitle = "Themes, Save Guard, System Manager & LAN/ADB",
        scope = "APP + MOD",
        icon = Icons.Rounded.Tune,
        summary = "Personalize themes and layouts across both PC and Android, protect your story saves with Save Guard and ViceHook backups, and troubleshoot LAN or USB ADB links.",
        sections = listOf(
            GuideSection(
                heading = "THEMES, HUD & CUSTOMIZATION",
                items = listOf(
                    GuideEntry("1:1 PC-Synced Themes", "5 editorial palettes (Vice, Carbon, Titanium, Leonida, Apex) synced live between PC and Android, plus Follow PC mode, System/Dark/Light appearance, Pairing Wallpapers, and Keep Screen Awake."),
                    GuideEntry("PC Layout, Hotkeys & Profiles", "Adjust Menu Anchor, Opacity, Width, X/Y Offsets, 3D Previews, Digital Speedometer (KM/H or MPH), Status Bar Micro-HUD, In-Game Phone App Tile, 16 Custom Action Hotkeys, and 8 Named Config Profiles."),
                ),
            ),
            GuideSection(
                heading = "SAFETY & VICEHOOK SYSTEM MANAGER",
                items = listOf(
                    GuideEntry("Save Guard Modes", "Unsafe Only (default — holds saves during Model Swap, NoClip, Freecam, Vehicle Fly, Invisible), Strict (holds whenever any cheat is active), or Off. Zero game-file writes ever."),
                    GuideEntry("System Manager Tools", "Plugin Profiler & Recovery (live .asi frame times + re-enable set-aside mods), Save Backup Browser & two-step Restore, Keybind Conflict Scanner, GitHub Update Check, Export Support Zip, Hot-Reload Plugins, and Per-Module SEH Fault Reset."),
                ),
            ),
            GuideSection(
                heading = "CONNECTION QUICK REFERENCE",
                items = listOf(
                    GuideEntry("Wi-Fi LAN Pairing", "In GTA VI press F6 → Settings → Android Phone → Pair Android Phone. Keep both devices on the same Private Wi-Fi and allow TCP 47620 + UDP 47621 in Windows Firewall."),
                    GuideEntry("Zero-Latency USB Cable (ADB)", "Connect USB with Debugging enabled, run: adb reverse tcp:47620 tcp:47620, then choose Use USB (127.0.0.1) on the Pairing screen."),
                    GuideEntry("Token Security", "Single-use 6-digit OTP (120s TTL, 5-attempt lockout) mints a 256-bit Bearer token excluded from Android cloud backups. Disconnect revokes it immediately."),
                ),
            ),
        ),
    ),

    // PAGE 11 — MOBILE MODS & OFFLINE PREVIEW
    GuideChapter(
        id = "mobile_expanded",
        shortTitle = "Mobile+",
        title = "v0.5.0 Upgrades & Offline Preview",
        subtitle = "Auto-Updater, What's New, Crash Logs, Mod Shop & Save Backups",
        scope = "APP + MOD",
        icon = Icons.Rounded.Smartphone,
        summary = "v0.5.0 brings in-app update checks and self-updating on both PC and Android, non-invasive What's New cards, rolling crash diagnostics, and full ViceHook 0.36.0 integration.",
        sections = listOf(
            GuideSection(
                heading = "v0.5.0 MOBILE & PC UPGRADES",
                items = listOf(
                    GuideEntry("Live Vehicle Mod Shop & 5-Slot Paint (Garage)", "Scan compatible spoilers, rims, neon, and liveries for your current car with 1-tap install/remove, restore stock parts, and customize all 5 vehicle paint slots with curated swatches or custom HSV tone."),
                    GuideEntry("Ped Studio, Animal Powers & Wardrobe (Phone → Body)", "Swap into any GTA VI character, NPC, or animal/bird with contextual Leap/Attack/Fly powers, spawn Neutral/Guard/Hostile peds, remove individual clothing pieces, and manage saved outfits."),
                    GuideEntry("Native HUD Broadcaster & Director Studio (World → Camera)", "Broadcast live GTA VI Mission Objectives, Subtitles, Hint Boxes, Toasts, Tips, and Text Cards straight from your phone, plus full Freecam/Orbit/Dolly sliders, Pose Presets, Scenarios, and .zas AnimScenes."),
                    GuideEntry("World Studio: Nearby Radar & Spooner Remote (World → Studio)", "Scan nearby peds & vehicles with instant Freeze/Recruit/Flee/Attack/Ignite/Launch/Become/Repair/Delete, plus Spooner Cam, Precision Nudge D-Pad, curated prop spawner, and .vscene save/load."),
                    GuideEntry("Save Backup Manager & Auto-Backup Safety (Settings)", "Auto-Backup Before Mods automatically snapshots your GTA VI saves once per session before the first mod activates, alongside 1-tap manual Backup Now, confirmed Queue Restore, Save Guard Mode, and live Story Flow Health."),
                ),
            ),
            GuideSection(
                heading = "OFFLINE UI PREVIEW MODE",
                items = listOf(
                    GuideEntry("Access Code: 000000", "Enter 000000 on the Pairing keypad (no PC IP required) to explore every tab, theme, toggle, and screen with local mock data. Disconnect in Settings to return to Pairing without losing your saved PC link.", "OFFLINE"),
                ),
            ),
        ),
    ),

    // PAGE 12 — PERFORMANCE & TROUBLESHOOTING
    GuideChapter(
        id = "performance_fixes",
        shortTitle = "Perf",
        title = "Performance & Troubleshooting",
        subtitle = "Zero-stutter architecture, perf console & network tips",
        scope = "APP + MOD",
        icon = Icons.Rounded.Speed,
        summary = "How VItch keeps GTA VI frame times smooth and how to diagnose any plugin stutter or connection issue.",
        sections = listOf(
            GuideSection(
                heading = "ZERO-STUTTER COMPANION DESIGN",
                items = listOf(
                    GuideEntry("Lock-Free Idle Ticks", "The PC companion bridge uses atomic flags on idle frames (zero mutex locks), caches contact names, incrementally updates only dirty message threads, and backs off disconnected gamepad polling to 2 Hz."),
                    GuideEntry("Opt-In Camera Viewfinder", "Live camera preview is off by default and throttled to 1 FPS when enabled so DX12 swapchain captures never stall gameplay."),
                ),
            ),
            GuideSection(
                heading = "QUICK DIAGNOSTICS",
                items = listOf(
                    GuideEntry("Check Plugin Frame Times", "Press ~ (tilde) in GTA VI to open the ViceHook console, type perf, and press Enter to view exact millisecond cost per plugin."),
                    GuideEntry("Can't Reach PC on Wi-Fi", "Confirm Windows network profile is set to Private, TCP 47620 + UDP 47621 are allowed in Windows Firewall, or switch to USB ADB (adb reverse tcp:47620 tcp:47620)."),
                ),
            ),
        ),
    ),
)
