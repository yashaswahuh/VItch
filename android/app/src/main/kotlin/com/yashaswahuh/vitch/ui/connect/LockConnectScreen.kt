package com.yashaswahuh.vitch.ui.connect

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Backspace
import androidx.compose.material.icons.automirrored.rounded.HelpOutline
import androidx.compose.material.icons.rounded.Computer
import androidx.compose.material.icons.rounded.ContentPaste
import androidx.compose.material.icons.rounded.Radar
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Usb
import androidx.compose.material.icons.rounded.Wifi
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.yashaswahuh.vitch.BuildConfig
import com.yashaswahuh.vitch.R
import com.yashaswahuh.vitch.data.ConnectionUiState
import com.yashaswahuh.vitch.data.AppUpdateState
import com.yashaswahuh.vitch.data.VItchRepository
import com.yashaswahuh.vitch.ui.components.GlassCard
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.WallpaperBackdrop
import com.yashaswahuh.vitch.ui.components.bounceClick
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette

/**
 * Leonida Pairing Deck:
 * Clean, native-inset pairing experience with real VItch brand lockup, auto-discovered PCs,
 * one-tap session resume, and a crisp 6-slot OTP numeric pad (zero fake iOS lockscreen chrome).
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun LockConnectScreen(
    state: ConnectionUiState,
    wallpaperId: String,
    onScanLan: () -> Unit,
    onSelectHost: (ip: String, port: Int, name: String) -> Unit,
    onPair: (ip: String, port: Int, code: String) -> Unit,
    onRetryResume: () -> Unit,
    onOpenHelp: () -> Unit,
    onClearError: () -> Unit,
    updateState: AppUpdateState = AppUpdateState(),
    onCheckUpdates: () -> Unit = {},
    onInstallUpdate: () -> Unit = {},
) {
    val p = LocalVItchPalette.current
    @Suppress("DEPRECATION")
    val clipboard = LocalClipboardManager.current

    var ipText by rememberSaveable { mutableStateOf(state.hostIp) }
    var portText by rememberSaveable { mutableStateOf(state.port.toString()) }
    var codeDigits by rememberSaveable { mutableStateOf("") }
    var adbCopied by remember { mutableStateOf(false) }
    var showHostSheet by remember { mutableStateOf(false) }

    LaunchedEffect(Unit) {
        onScanLan()
    }

    LaunchedEffect(state.hostIp, state.port) {
        if (state.hostIp.isNotBlank() && ipText.isBlank()) {
            ipText = state.hostIp
        }
        if (state.port > 0) {
            portText = state.port.toString()
        }
    }

    LaunchedEffect(state.error) {
        if (state.error != null && codeDigits.length == 6) {
            codeDigits = ""
        }
    }

    fun tryAutoPair(nextIp: String = ipText, nextCode: String = codeDigits) {
        if (nextCode == VItchRepository.PREVIEW_ACCESS_CODE && !state.connecting) {
            onPair("", 47620, nextCode)
            return
        }
        val cleanIp = nextIp.trim()
        val cleanPort = portText.toIntOrNull() ?: 47620
        if (cleanIp.isNotBlank() && nextCode.length == 6 && !state.connecting) {
            onPair(cleanIp, cleanPort, nextCode)
        }
    }

    fun pushDigit(d: String) {
        if (state.connecting || codeDigits.length >= 6) return
        if (state.error != null) onClearError()
        val next = codeDigits + d
        codeDigits = next
        if (next.length == 6) {
            if (next == VItchRepository.PREVIEW_ACCESS_CODE || ipText.isNotBlank()) {
                tryAutoPair(ipText, next)
            } else {
                showHostSheet = true
            }
        }
    }

    Box(modifier = Modifier.fillMaxSize()) {
        WallpaperBackdrop(wallpaperId = wallpaperId, scrimAlpha = 1.25f)

        Column(
            modifier = Modifier
                .fillMaxSize()
                .statusBarsPadding()
                .navigationBarsPadding()
                .imePadding()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 20.dp, vertical = 14.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            // Top bar: Version badge + Update check + Help
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Row(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    StatusChip("v${BuildConfig.VERSION_NAME}", p.accent)
                    Surface(
                        onClick = if (updateState.available) onInstallUpdate else onCheckUpdates,
                        enabled = !updateState.checking && !updateState.downloading,
                        shape = CircleShape,
                        color = if (updateState.available) p.accent.copy(alpha = 0.16f) else p.surface,
                        border = BorderStroke(1.dp, if (updateState.available) p.accent else p.hairline),
                    ) {
                        Text(
                            text = when {
                                updateState.downloading -> "Downloading ${(updateState.downloadProgress * 100).toInt()}%"
                                updateState.checking -> "Checking..."
                                updateState.available -> "Update ${updateState.latestVersion}"
                                else -> "Check Updates"
                            },
                            style = MaterialTheme.typography.labelSmall,
                            fontWeight = FontWeight.SemiBold,
                            color = if (updateState.available) p.accent else p.textSecondary,
                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp),
                        )
                    }
                }
                Surface(
                    onClick = onOpenHelp,
                    shape = CircleShape,
                    color = p.surface,
                    border = BorderStroke(1.dp, p.hairline),
                    modifier = Modifier.size(38.dp),
                ) {
                    Box(contentAlignment = Alignment.Center) {
                        Icon(Icons.AutoMirrored.Rounded.HelpOutline, contentDescription = "Connection Guide", tint = p.textPrimary, modifier = Modifier.size(18.dp))
                    }
                }
            }

            // Brand Lockup
            Box(
                modifier = Modifier.fillMaxWidth().padding(top = 6.dp, bottom = 2.dp),
                contentAlignment = Alignment.Center,
            ) {
                Image(
                    painter = painterResource(id = R.drawable.vitch_logo),
                    contentDescription = "VItch",
                    contentScale = ContentScale.Fit,
                    modifier = Modifier.height(54.dp),
                )
            }

            // One-tap Reconnect Card when a saved token exists
            AnimatedVisibility(visible = state.canRetryResume && !state.connecting) {
                GlassCard(
                    cornerRadius = 18.dp,
                    strong = true,
                    onClick = onRetryResume,
                    modifier = Modifier.fillMaxWidth(),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                    ) {
                        Box(
                            modifier = Modifier
                                .size(38.dp)
                                .clip(RoundedCornerShape(12.dp))
                                .background(p.surfaceElevated),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(Icons.Rounded.Refresh, contentDescription = null, tint = p.ok, modifier = Modifier.size(20.dp))
                        }
                        Column(modifier = Modifier.weight(1f)) {
                            Text("Reconnect to ${state.hostName.ifBlank { state.hostIp }}", style = MaterialTheme.typography.titleMedium, color = p.textPrimary)
                            Text("${state.hostIp}:${state.port} · Tap to resume", style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                        }
                        StatusChip("RESUME", p.ok)
                    }
                }
            }

            // Active Target PC Selector Card
            GlassCard(
                cornerRadius = 18.dp,
                strong = true,
                onClick = { showHostSheet = true },
                modifier = Modifier.fillMaxWidth(),
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 13.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Box(
                        modifier = Modifier
                            .size(38.dp)
                            .clip(RoundedCornerShape(12.dp))
                            .background(p.surfaceElevated),
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(
                            imageVector = if (ipText == "127.0.0.1") Icons.Rounded.Usb else Icons.Rounded.Wifi,
                            contentDescription = null,
                            tint = p.accent,
                            modifier = Modifier.size(19.dp),
                        )
                    }
                    Column(modifier = Modifier.weight(1f)) {
                        val hostLabel = when {
                            ipText == "127.0.0.1" -> "USB ADB Loopback (127.0.0.1)"
                            state.hostName.isNotBlank() && state.hostName != ipText -> "${state.hostName} · $ipText"
                            ipText.isNotBlank() -> ipText
                            else -> "Tap to select PC or enter IP"
                        }
                        Text(hostLabel, style = MaterialTheme.typography.titleMedium, color = p.textPrimary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(
                            text = when {
                                state.scanning -> "Scanning LAN & USB..."
                                state.discoveredHosts.isNotEmpty() -> "${state.discoveredHosts.size} PC found · Port $portText"
                                else -> "Tap to scan LAN, pick USB, or type IP"
                            },
                            style = MaterialTheme.typography.bodySmall,
                            color = p.textSecondary,
                        )
                    }
                    val pairingHost = state.discoveredHosts.firstOrNull { it.ip == ipText }
                    if (pairingHost?.pairingActive == true) {
                        StatusChip("READY", p.ok)
                    } else if (state.scanning) {
                        CircularProgressIndicator(modifier = Modifier.size(16.dp), strokeWidth = 2.dp, color = p.accent)
                    } else {
                        IconButton(onClick = onScanLan, modifier = Modifier.size(32.dp)) {
                            Icon(Icons.Rounded.Radar, contentDescription = "Rescan", tint = p.textSecondary, modifier = Modifier.size(18.dp))
                        }
                    }
                }
            }

            // 6-Digit OTP Display + Clean Numeric Pad
            GlassCard(
                cornerRadius = 22.dp,
                strong = true,
                modifier = Modifier.fillMaxWidth(),
            ) {
                Column(
                    modifier = Modifier.fillMaxWidth().padding(18.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(14.dp),
                ) {
                    Text(
                        text = if (state.connecting) "CONNECTING..." else "PAIRING CODE",
                        style = MaterialTheme.typography.titleSmall,
                        color = if (state.connecting) p.accent else p.textSecondary,
                    )

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterHorizontally),
                    ) {
                        for (idx in 0 until 6) {
                            val ch = codeDigits.getOrNull(idx)?.toString().orEmpty()
                            val activeSlot = idx == codeDigits.length && !state.connecting
                            Surface(
                                modifier = Modifier.weight(1f).height(52.dp),
                                shape = RoundedCornerShape(13.dp),
                                color = if (ch.isNotEmpty()) p.surfaceElevated else p.bg,
                                border = BorderStroke(
                                    width = if (activeSlot || ch.isNotEmpty()) 1.25.dp else 0.85.dp,
                                    color = when {
                                        ch.isNotEmpty() -> p.accent
                                        activeSlot -> p.textSecondary
                                        else -> p.hairline
                                    },
                                ),
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Text(
                                        text = ch.ifEmpty { "·" },
                                        fontFamily = FontFamily.Monospace,
                                        fontSize = 24.sp,
                                        fontWeight = FontWeight.Bold,
                                        color = if (ch.isNotEmpty()) p.textPrimary else p.textTertiary,
                                    )
                                }
                            }
                        }
                    }

                    AnimatedVisibility(visible = state.error != null) {
                        Surface(
                            shape = RoundedCornerShape(12.dp),
                            color = p.surfaceElevated,
                            border = BorderStroke(1.dp, p.danger),
                            modifier = Modifier.fillMaxWidth(),
                        ) {
                            Text(
                                text = state.error.orEmpty(),
                                style = MaterialTheme.typography.bodySmall,
                                color = p.danger,
                                textAlign = TextAlign.Center,
                                modifier = Modifier.padding(horizontal = 12.dp, vertical = 9.dp),
                            )
                        }
                    }

                    // Clean 3x4 Numeric Pad (zero fake T9 phone letters, single bounceClick haptic)
                    val rows = listOf(
                        listOf("1", "2", "3"),
                        listOf("4", "5", "6"),
                        listOf("7", "8", "9"),
                    )
                    Column(verticalArrangement = Arrangement.spacedBy(9.dp), modifier = Modifier.fillMaxWidth()) {
                        rows.forEach { row ->
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.spacedBy(9.dp),
                            ) {
                                row.forEach { digit ->
                                    OtpKeyButton(
                                        label = digit,
                                        modifier = Modifier.weight(1f),
                                        onClick = { pushDigit(digit) },
                                    )
                                }
                            }
                        }
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(9.dp),
                        ) {
                            // Paste 6-digit code from clipboard
                            Surface(
                                modifier = Modifier
                                    .weight(1f)
                                    .height(54.dp)
                                    .bounceClick(scaleDown = 0.93f) {
                                        val pasted = clipboard.getText()?.text.orEmpty().filter { it.isDigit() }.take(6)
                                        if (pasted.isNotEmpty()) {
                                            if (state.error != null) onClearError()
                                            codeDigits = pasted
                                            if (pasted.length == 6) {
                                                if (ipText.isNotBlank()) tryAutoPair(ipText, pasted) else showHostSheet = true
                                            }
                                        }
                                    },
                                shape = RoundedCornerShape(14.dp),
                                color = p.surfaceElevated,
                                border = BorderStroke(0.85.dp, p.hairline),
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(Icons.Rounded.ContentPaste, contentDescription = "Paste Code", tint = p.textPrimary, modifier = Modifier.size(20.dp))
                                }
                            }
                            OtpKeyButton(
                                label = "0",
                                modifier = Modifier.weight(1f),
                                onClick = { pushDigit("0") },
                            )
                            Surface(
                                modifier = Modifier
                                    .weight(1f)
                                    .height(54.dp)
                                    .bounceClick(scaleDown = 0.93f) {
                                        if (codeDigits.isNotEmpty()) codeDigits = codeDigits.dropLast(1)
                                    },
                                shape = RoundedCornerShape(14.dp),
                                color = p.surfaceElevated,
                                border = BorderStroke(0.85.dp, p.hairline),
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    Icon(Icons.AutoMirrored.Rounded.Backspace, contentDescription = "Backspace", tint = p.textPrimary, modifier = Modifier.size(20.dp))
                                }
                            }
                        }
                    }

                    // Explicit Pair CTA so user is never stuck even if host was picked after typing digits
                    val canSubmit = codeDigits.length == 6 && (ipText.isNotBlank() || codeDigits == VItchRepository.PREVIEW_ACCESS_CODE) && !state.connecting
                    PillToggle(
                        text = when {
                            state.connecting -> "Connecting..."
                            codeDigits == VItchRepository.PREVIEW_ACCESS_CODE -> "Enter Offline Preview"
                            else -> "Pair with PC"
                        },
                        selected = canSubmit,
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        if (codeDigits == VItchRepository.PREVIEW_ACCESS_CODE) {
                            tryAutoPair("", codeDigits)
                        } else if (ipText.isBlank()) {
                            showHostSheet = true
                        } else {
                            tryAutoPair(ipText, codeDigits)
                        }
                    }
                }
            }

            Text(
                text = "In GTA VI: F6 → Settings → Android Phone → Pair.\nOffline UI preview code: 000000",
                style = MaterialTheme.typography.bodySmall,
                color = Color.White.copy(alpha = 0.72f),
                textAlign = TextAlign.Center,
                modifier = Modifier.fillMaxWidth().padding(horizontal = 8.dp),
            )
        }
    }

    if (showHostSheet) {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = { showHostSheet = false },
            sheetState = sheetState,
            containerColor = p.surface,
            contentColor = p.textPrimary,
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .imePadding()
                    .padding(horizontal = 20.dp)
                    .padding(bottom = 28.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text("Select Gaming PC", style = MaterialTheme.typography.headlineSmall, color = p.textPrimary)
                    PillToggle(if (state.scanning) "Scanning..." else "Rescan") { onScanLan() }
                }

                if (state.discoveredHosts.isNotEmpty()) {
                    SectionLabel("FOUND PCS")
                    state.discoveredHosts.forEach { host ->
                        val picked = host.ip == ipText
                        Surface(
                            shape = RoundedCornerShape(14.dp),
                            color = if (picked) p.accent.copy(alpha = 0.16f) else p.surfaceElevated,
                            border = BorderStroke(0.8.dp, if (picked) p.accent else p.hairline),
                            modifier = Modifier
                                .fillMaxWidth()
                                .clickable {
                                    ipText = host.ip
                                    portText = host.port.toString()
                                    onSelectHost(host.ip, host.port, host.host)
                                    showHostSheet = false
                                    tryAutoPair(host.ip, codeDigits)
                                },
                        ) {
                            Row(
                                modifier = Modifier.padding(14.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(12.dp),
                            ) {
                                Icon(
                                    imageVector = if (host.ip == "127.0.0.1") Icons.Rounded.Usb else Icons.Rounded.Computer,
                                    contentDescription = null,
                                    tint = p.accent,
                                )
                                Column(modifier = Modifier.weight(1f)) {
                                    Text(
                                        text = if (host.ip == "127.0.0.1") "USB ADB (${host.host.ifBlank { "Loopback" }})" else host.host.ifBlank { host.ip },
                                        style = MaterialTheme.typography.titleMedium,
                                        color = p.textPrimary,
                                    )
                                    Text("${host.ip}:${host.port} · v${host.version.ifBlank { "?" }}", style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                                }
                                if (host.pairingActive) StatusChip("PAIRING", p.ok)
                            }
                        }
                    }
                }

                SectionLabel("MANUAL CONNECTION")
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    OutlinedTextField(
                        value = ipText,
                        onValueChange = { ipText = it },
                        label = { Text("PC IP Address") },
                        placeholder = { Text("192.168.1.42") },
                        singleLine = true,
                        modifier = Modifier.weight(1.7f),
                        shape = RoundedCornerShape(14.dp),
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedBorderColor = p.accent,
                            unfocusedBorderColor = p.hairline,
                        ),
                    )
                    OutlinedTextField(
                        value = portText,
                        onValueChange = { portText = it.filter(Char::isDigit).take(5) },
                        label = { Text("Port") },
                        singleLine = true,
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                        modifier = Modifier.weight(0.9f),
                        shape = RoundedCornerShape(14.dp),
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedBorderColor = p.accent,
                            unfocusedBorderColor = p.hairline,
                        ),
                    )
                }

                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                    PillToggle(
                        text = "Use USB (127.0.0.1)",
                        selected = ipText == "127.0.0.1",
                        modifier = Modifier.weight(1f),
                    ) {
                        ipText = "127.0.0.1"
                        portText = "47620"
                        onSelectHost("127.0.0.1", 47620, "USB")
                        showHostSheet = false
                        tryAutoPair("127.0.0.1", codeDigits)
                    }
                    PillToggle(
                        text = "Save Target",
                        selected = ipText.isNotBlank(),
                        modifier = Modifier.weight(1f),
                    ) {
                        val prt = portText.toIntOrNull() ?: 47620
                        onSelectHost(ipText.trim(), prt, "")
                        showHostSheet = false
                        tryAutoPair(ipText.trim(), codeDigits)
                    }
                }
                PillToggle(
                    text = if (adbCopied) "Copied: adb reverse tcp:47620 tcp:47620" else "Copy USB ADB Command",
                    selected = adbCopied,
                    modifier = Modifier.fillMaxWidth(),
                ) {
                    clipboard.setText(AnnotatedString("adb reverse tcp:47620 tcp:47620"))
                    adbCopied = true
                }
            }
        }
    }
}

@Composable
private fun OtpKeyButton(
    label: String,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
) {
    val p = LocalVItchPalette.current
    Surface(
        modifier = modifier
            .height(54.dp)
            .bounceClick(scaleDown = 0.93f, onClick = onClick),
        shape = RoundedCornerShape(14.dp),
        color = p.surfaceElevated,
        border = BorderStroke(0.85.dp, p.hairline),
    ) {
        Box(contentAlignment = Alignment.Center) {
            Text(
                text = label,
                fontFamily = FontFamily.Monospace,
                fontSize = 23.sp,
                fontWeight = FontWeight.Bold,
                color = p.textPrimary,
            )
        }
    }
}
