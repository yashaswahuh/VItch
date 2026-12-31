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
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.OpenInNew
import androidx.compose.material.icons.automirrored.rounded.Send
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.yashaswahuh.vitch.data.GameSnapshot
import com.yashaswahuh.vitch.data.NamedPreset
import com.yashaswahuh.vitch.data.PhoneReminder
import com.yashaswahuh.vitch.data.ThreadMessagesResponse
import com.yashaswahuh.vitch.data.WornPieceItem
import com.yashaswahuh.vitch.ui.components.ActionRow
import com.yashaswahuh.vitch.ui.components.DeckAmbientCanvas
import com.yashaswahuh.vitch.ui.components.DeckWorkspaceHeader
import com.yashaswahuh.vitch.ui.components.PhoneAppShell
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.SegmentedDeckTabs
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.SurfaceCard
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette

/**
 * Unified GTA VI Phone Workspace:
 * WhatUp (Messages + TextCard) | Feed (Reminders, Social, Weazel, Contacts) | Remote (D-Pad + Apps) | Body (Fitness)
 */
@Composable
fun PhoneWorkspaceScreen(
    subTab: Int,
    onSelectSubTab: (Int) -> Unit,
    sseLive: Boolean,
    snapshot: GameSnapshot,
    selectedSimId: String?,
    activeThread: ThreadMessagesResponse?,
    nicknames: Map<String, String>,
    onSetNickname: (id: String, name: String) -> Unit,
    onSelectSim: (String?) -> Unit,
    onOpenThread: (String) -> Unit,
    onCloseThread: () -> Unit,
    onSendTextCard: (sender: String, body: String) -> Unit,
    onOpenInGameApp: (slug: String, fallbackHex: String, label: String) -> Unit,
    onRemote: (sub: String, appHex: String) -> Unit,
    onHeal: () -> Unit,
    onClean: () -> Unit,
    onPreset: (Int) -> Unit,
    onAdjustBodyControl: (idx: Int, value: Float) -> Unit,
    onResetBody: () -> Unit,
    onRefreshBody: () -> Unit,
    onFitnessAction: (sub: String, idx: Int, label: String?) -> Unit = { _, _, _ -> },
    peds: List<NamedPreset> = emptyList(),
    wornPieces: List<WornPieceItem> = emptyList(),
    onScanWornPieces: () -> Unit = {},
    onRemoveWornPiece: (id: Long, name: String) -> Unit = { _, _ -> },
    onPedAction: (sub: String, idx: Int, behavior: Int, label: String?) -> Unit = { _, _, _, _ -> },
    onOpenSettings: () -> Unit,
) {
    val p = LocalVItchPalette.current
    var renameTargetId by remember { mutableStateOf<String?>(null) }
    var renameDraft by remember { mutableStateOf("") }

    fun displayNameFor(id: String, fallback: String): String {
        val nick = nicknames[id]?.trim().orEmpty()
        if (nick.isNotBlank()) return nick
        return fallback.ifBlank { "Contact #${id.take(4).uppercase()}" }
    }

    // Active thread detail view (full screen inside Phone tab, Rename Dialog composed below!)
    if (activeThread != null) {
        val resolvedTitle = displayNameFor(activeThread.threadId, activeThread.title)
        PhoneAppShell(
            title = resolvedTitle,
            subtitle = "${activeThread.messages.size} synced messages · ${activeThread.threadId}",
            onBack = onCloseThread,
            actions = {
                IconButton(onClick = {
                    renameTargetId = activeThread.threadId
                    renameDraft = nicknames[activeThread.threadId] ?: activeThread.title
                }) {
                    Icon(Icons.Rounded.Edit, contentDescription = "Rename Contact", tint = p.textPrimary)
                }
            },
        ) {
            LazyColumn(
                modifier = Modifier.fillMaxSize(),
                contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 12.dp, bottom = 104.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                if (activeThread.messages.isEmpty()) {
                    item {
                        SurfaceCard {
                            ActionRow(
                                title = "No messages decoded yet",
                                subtitle = "Open WhatUp in GTA VI once to populate message text.",
                            )
                        }
                    }
                } else {
                    items(activeThread.messages.size, key = { idx -> "msg_${idx}_${activeThread.messages[idx].key}" }) { idx ->
                        val msg = activeThread.messages[idx]
                        SurfaceCard(
                            cornerRadius = 15.dp,
                            borderColor = if (msg.unread) p.accent else p.hairline,
                        ) {
                            Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                Text(
                                    text = msg.text.ifBlank { "(Media / untranslated label ${msg.key})" },
                                    style = MaterialTheme.typography.bodyMedium,
                                    color = p.textPrimary,
                                )
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                ) {
                                    Text(
                                        text = if (msg.asksReply) "Awaits in-game reply" else msg.replyState.uppercase(),
                                        style = MaterialTheme.typography.labelMedium,
                                        color = if (msg.asksReply) p.accentWarm else p.textTertiary,
                                    )
                                    if (msg.unread) StatusChip("NEW", p.accent)
                                }
                            }
                        }
                    }
                }
            }
        }
    } else {
        DeckAmbientCanvas {
            Column(modifier = Modifier.fillMaxSize()) {
                DeckWorkspaceHeader(
                    title = "In-Game Phone",
                    subtitle = when (subTab) {
                        0 -> "${snapshot.phone.threads.size} WhatUp threads"
                        1 -> "${snapshot.phone.reminders.size} alerts · ${snapshot.phone.contacts.size} contacts"
                        2 -> if (snapshot.phone.open) "Phone Open · ${snapshot.phone.focusedApp.ifBlank { "Home" }}" else "Phone Standby"
                        else -> "Health & Body"
                    },
                    sseLive = sseLive,
                    trailing = {
                        Surface(
                            onClick = onOpenSettings,
                            shape = CircleShape,
                            color = p.surfaceElevated,
                            border = BorderStroke(0.75.dp, p.hairline),
                            modifier = Modifier.size(36.dp),
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(Icons.Rounded.Settings, contentDescription = "Settings", tint = p.textPrimary, modifier = Modifier.size(18.dp))
                            }
                        }
                    },
                )

                SegmentedDeckTabs(
                    tabs = listOf("WhatUp", "Feed", "Remote", "Body"),
                    selectedIndex = subTab.coerceIn(0, 3),
                    onSelect = onSelectSubTab,
                    modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp),
                )

                Box(modifier = Modifier.weight(1f).fillMaxWidth()) {
                    when (subTab) {
                        0 -> WhatUpContent(
                            snapshot = snapshot,
                            selectedSimId = selectedSimId,
                            displayNameFor = ::displayNameFor,
                            onSelectSim = onSelectSim,
                            onOpenThread = onOpenThread,
                            onRename = { id, cur ->
                                renameTargetId = id
                                renameDraft = nicknames[id] ?: cur
                            },
                            onSendTextCard = onSendTextCard,
                            onOpenInGame = { onOpenInGameApp("messages", "de4c1007", "Opening WhatUp in-game") },
                        )
                        1 -> UnifiedFeedContent(
                            snapshot = snapshot,
                            displayNameFor = ::displayNameFor,
                            onOpenReminder = { rem ->
                                if (rem.kind == "text" && rem.source.isNotBlank()) {
                                    onOpenThread(rem.source)
                                } else {
                                    val slug = when (rem.kind) {
                                        "social" -> "social"
                                        "news" -> "news"
                                        else -> "messages"
                                    }
                                    val hex = when (rem.kind) {
                                        "social" -> "590c3b27"
                                        "news" -> "6eaf6b7d"
                                        else -> "de4c1007"
                                    }
                                    onOpenInGameApp(slug, hex, "Opening in GTA VI")
                                }
                            },
                            onRenameContact = { id, cur ->
                                renameTargetId = id
                                renameDraft = nicknames[id] ?: cur
                            },
                            onOpenInGameApp = onOpenInGameApp,
                        )
                        2 -> PhoneRemoteContent(
                            snapshot = snapshot,
                            onRemote = onRemote,
                        )
                        else -> FitnessContent(
                            snapshot = snapshot,
                            peds = peds,
                            wornPieces = wornPieces,
                            onScanWornPieces = onScanWornPieces,
                            onRemoveWornPiece = onRemoveWornPiece,
                            onPedAction = onPedAction,
                            onHeal = onHeal,
                            onClean = onClean,
                            onPreset = onPreset,
                            onAdjustControl = onAdjustBodyControl,
                            onResetBody = onResetBody,
                            onRefreshBody = onRefreshBody,
                            onFitnessAction = onFitnessAction,
                            onOpenInGame = { onOpenInGameApp("fitness", "00945ad8", "Opening Fitness in-game") },
                        )
                    }
                }
            }
        }
    }

    // Rendered OUTSIDE the activeThread branch so Rename Contact ALWAYS works from thread, list, or Contacts!
    val targetId = renameTargetId
    if (targetId != null) {
        AlertDialog(
            onDismissRequest = { renameTargetId = null },
            containerColor = p.surface,
            titleContentColor = p.textPrimary,
            textContentColor = p.textSecondary,
            title = { Text("Contact Nickname", style = MaterialTheme.typography.headlineSmall) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(
                        text = "Assign a custom label for thread/contact $targetId (stored locally on this phone).",
                        style = MaterialTheme.typography.bodySmall,
                    )
                    OutlinedTextField(
                        value = renameDraft,
                        onValueChange = { renameDraft = it.take(36) },
                        singleLine = true,
                        placeholder = { Text("e.g. Brian, Lucia, Cal...") },
                        shape = RoundedCornerShape(12.dp),
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedBorderColor = p.accent,
                            unfocusedBorderColor = p.hairline,
                        ),
                    )
                }
            },
            confirmButton = {
                TextButton(onClick = {
                    onSetNickname(targetId, renameDraft.trim())
                    renameTargetId = null
                }) {
                    Text("Save", fontWeight = FontWeight.Bold, color = p.accent)
                }
            },
            dismissButton = {
                TextButton(onClick = { renameTargetId = null }) {
                    Text("Cancel", color = p.textSecondary)
                }
            },
        )
    }
}

@Composable
private fun WhatUpContent(
    snapshot: GameSnapshot,
    selectedSimId: String?,
    displayNameFor: (String, String) -> String,
    onSelectSim: (String?) -> Unit,
    onOpenThread: (String) -> Unit,
    onRename: (id: String, currentTitle: String) -> Unit,
    onSendTextCard: (sender: String, body: String) -> Unit,
    onOpenInGame: () -> Unit,
) {
    val p = LocalVItchPalette.current
    var cardSender by remember { mutableStateOf("VItch") }
    var cardBody by remember { mutableStateOf("") }

    val threads = remember(snapshot.phone.threads, selectedSimId) {
        if (selectedSimId.isNullOrBlank()) snapshot.phone.threads
        else snapshot.phone.threads.filter { it.simId == selectedSimId }
    }

    LazyColumn(
        modifier = Modifier.fillMaxSize().imePadding(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        // SIM Filter Row + Open in Game
        item {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                LazyRow(
                    modifier = Modifier.weight(1f),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    item {
                        PillToggle("All SIMs", selected = selectedSimId == null) { onSelectSim(null) }
                    }
                    items(snapshot.phone.sims, key = { "sim_${it.id}" }) { sim ->
                        PillToggle(
                            text = sim.leadName.ifBlank { sim.lead },
                            selected = selectedSimId == sim.id,
                        ) { onSelectSim(sim.id) }
                    }
                }
                IconButton(onClick = onOpenInGame) {
                    Icon(Icons.AutoMirrored.Rounded.OpenInNew, contentDescription = "Open WhatUp In-Game", tint = p.accent)
                }
            }
        }

        item { SectionLabel("SYNCED THREADS (${threads.size})") }
        if (threads.isEmpty()) {
            item {
                SurfaceCard {
                    ActionRow(
                        title = "No synced threads",
                        subtitle = "Open your in-game phone once to stream WhatUp conversations.",
                    )
                }
            }
        } else {
            items(threads, key = { "th_${it.id}_${it.simId}" }) { th ->
                val title = displayNameFor(th.id, th.title)
                SurfaceCard(
                    cornerRadius = 15.dp,
                    borderColor = if (th.unread > 0) p.accent else p.hairline,
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable { onOpenThread(th.id) }
                            .padding(horizontal = 14.dp, vertical = 12.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Box(
                            modifier = Modifier
                                .size(38.dp)
                                .clip(CircleShape)
                                .background(p.surfaceElevated),
                            contentAlignment = Alignment.Center,
                        ) {
                            Text(
                                text = title.take(1).uppercase(),
                                fontWeight = FontWeight.Bold,
                                color = p.textPrimary,
                            )
                        }
                        Column(modifier = Modifier.weight(1f)) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(6.dp),
                            ) {
                                Text(title, style = MaterialTheme.typography.titleMedium, color = p.textPrimary, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f, fill = false))
                                if (th.unread > 0) StatusChip("${th.unread}", p.accent)
                            }
                            Text(
                                text = th.preview.ifBlank { "${th.messages} messages" },
                                style = MaterialTheme.typography.bodySmall,
                                color = p.textSecondary,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                        IconButton(onClick = { onRename(th.id, th.title) }, modifier = Modifier.size(32.dp)) {
                            Icon(Icons.Rounded.Edit, contentDescription = "Rename", tint = p.textTertiary, modifier = Modifier.size(16.dp))
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun UnifiedFeedContent(
    snapshot: GameSnapshot,
    displayNameFor: (String, String) -> String,
    onOpenReminder: (PhoneReminder) -> Unit,
    onRenameContact: (id: String, name: String) -> Unit,
    onOpenInGameApp: (slug: String, fallbackHex: String, label: String) -> Unit,
) {
    val p = LocalVItchPalette.current
    var filter by remember { mutableIntStateOf(0) } // 0 = All Alerts, 1 = Social, 2 = Weazel, 3 = Contacts

    val filteredReminders = remember(snapshot.phone.reminders, filter) {
        when (filter) {
            1 -> snapshot.phone.reminders.filter { it.kind == "social" }
            2 -> snapshot.phone.reminders.filter { it.kind == "news" }
            else -> snapshot.phone.reminders
        }
    }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        item {
            LazyRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                item { PillToggle("All (${snapshot.phone.reminders.size})", selected = filter == 0) { filter = 0 } }
                item { PillToggle("Social", selected = filter == 1) { filter = 1 } }
                item { PillToggle("Weazel", selected = filter == 2) { filter = 2 } }
                item { PillToggle("Contacts (${snapshot.phone.contacts.size})", selected = filter == 3) { filter = 3 } }
            }
        }

        if (filter == 1 || filter == 2) {
            item {
                val isSocial = filter == 1
                SurfaceCard(accentEdge = true) {
                    ActionRow(
                        title = if (isSocial) "Open Social Feed in GTA VI" else "Open Weazel News in GTA VI",
                        subtitle = "Launches the stock in-game phone app directly on your PC",
                        trailing = "LAUNCH",
                        trailingColor = p.accent,
                        showChevron = true,
                        onClick = {
                            if (isSocial) onOpenInGameApp("social", "590c3b27", "Opening Social in-game")
                            else onOpenInGameApp("news", "6eaf6b7d", "Opening Weazel News in-game")
                        },
                    )
                }
            }
        }

        if (filter == 3) {
            item { SectionLabel("CONTACTS (${snapshot.phone.contacts.size})") }
            if (snapshot.phone.contacts.isEmpty()) {
                item {
                    SurfaceCard {
                        ActionRow(
                            title = "No contacts synced yet",
                            subtitle = "Tap below to open Contacts on your in-game phone.",
                            onClick = { onOpenInGameApp("contacts", "daaf4950", "Opening Contacts") },
                        )
                    }
                }
            } else {
                items(snapshot.phone.contacts, key = { "ct_${it.id}" }) { c ->
                    val name = displayNameFor(c.id, c.name)
                    SurfaceCard(cornerRadius = 14.dp) {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clickable { onRenameContact(c.id, c.name) }
                                .padding(horizontal = 14.dp, vertical = 12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(12.dp),
                        ) {
                            Column(modifier = Modifier.weight(1f)) {
                                Text(name, style = MaterialTheme.typography.titleMedium, color = p.textPrimary)
                                Text(
                                    text = c.id.ifBlank { "SIM Contact" },
                                    fontFamily = FontFamily.Monospace,
                                    fontSize = 11.sp,
                                    color = p.textTertiary,
                                )
                            }
                            Icon(Icons.Rounded.Edit, contentDescription = "Rename", tint = p.textTertiary, modifier = Modifier.size(16.dp))
                        }
                    }
                }
            }
        } else {
            item { SectionLabel("NOTIFICATIONS (${filteredReminders.size})") }
            if (filteredReminders.isEmpty()) {
                item {
                    SurfaceCard {
                        ActionRow(
                            title = "All caught up",
                            subtitle = "No active notifications for this filter.",
                        )
                    }
                }
            } else {
                items(filteredReminders.size, key = { idx -> "rem_${idx}_${filteredReminders[idx].source}_${filteredReminders[idx].title}" }) { idx ->
                    val rem = filteredReminders[idx]
                    SurfaceCard(cornerRadius = 14.dp) {
                        ActionRow(
                            title = rem.title.ifBlank { rem.kind.uppercase() },
                            subtitle = rem.action.ifBlank { rem.kind },
                            trailing = rem.kind.uppercase(),
                            trailingColor = p.accent,
                            showChevron = true,
                            onClick = { onOpenReminder(rem) },
                        )
                    }
                }
            }
        }
    }
}
