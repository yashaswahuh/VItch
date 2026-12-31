package com.yashaswahuh.vitch.ui.components

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import com.yashaswahuh.vitch.BuildConfig
import com.yashaswahuh.vitch.data.AppUpdateState
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette

private val kWhatsNewItems = listOf(
    "Fixed crash when searching locations on the Map tab",
    "Added Fluxer community invite link in Settings",
    "Synced PC Trainer & Android Companion to v0.5.1",
)

@Composable
fun WhatsNewDialog(onDismiss: () -> Unit) {
    val p = LocalVItchPalette.current
    Dialog(onDismissRequest = onDismiss) {
        Surface(
            shape = RoundedCornerShape(20.dp),
            color = p.surfaceElevated,
            border = BorderStroke(1.dp, p.hairline),
            shadowElevation = 8.dp,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Column(
                modifier = Modifier.padding(20.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Text(
                        text = "What's New",
                        style = MaterialTheme.typography.titleLarge,
                        fontWeight = FontWeight.Bold,
                        color = p.textPrimary,
                    )
                    Surface(
                        shape = RoundedCornerShape(999.dp),
                        color = p.accent.copy(alpha = 0.16f),
                        border = BorderStroke(1.dp, p.accent.copy(alpha = 0.45f)),
                    ) {
                        Text(
                            text = "v${BuildConfig.VERSION_NAME}",
                            style = MaterialTheme.typography.labelMedium,
                            fontWeight = FontWeight.SemiBold,
                            color = p.accent,
                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 3.dp),
                        )
                    }
                }

                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    kWhatsNewItems.forEach { line ->
                        Row(
                            verticalAlignment = Alignment.Top,
                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                        ) {
                            Box(
                                modifier = Modifier
                                    .padding(top = 7.dp)
                                    .size(6.dp)
                                    .clip(CircleShape)
                                    .background(p.accent),
                            )
                            Text(
                                text = line,
                                style = MaterialTheme.typography.bodyMedium,
                                color = p.textSecondary,
                            )
                        }
                    }
                }

                Spacer(modifier = Modifier.height(2.dp))

                Button(
                    onClick = onDismiss,
                    shape = RoundedCornerShape(12.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = p.accent,
                        contentColor = p.surface,
                    ),
                    modifier = Modifier.fillMaxWidth(),
                ) {
                    Text("Got it", fontWeight = FontWeight.SemiBold)
                }
            }
        }
    }
}

@Composable
fun UpdateAvailableDialog(
    state: AppUpdateState,
    onInstall: () -> Unit,
    onDismiss: () -> Unit,
) {
    val p = LocalVItchPalette.current
    val previewNotes = state.notes
        .lineSequence()
        .map { it.trim() }
        .filter { it.isNotEmpty() && !it.startsWith(">") && !it.startsWith("|") && !it.startsWith("**Full Changelog") }
        .take(10)
        .joinToString("\n")

    Dialog(onDismissRequest = { if (!state.downloading) onDismiss() }) {
        Surface(
            shape = RoundedCornerShape(20.dp),
            color = p.surfaceElevated,
            border = BorderStroke(1.dp, p.accent.copy(alpha = 0.55f)),
            shadowElevation = 10.dp,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Column(
                modifier = Modifier.padding(20.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Box(
                        modifier = Modifier
                            .size(10.dp)
                            .clip(CircleShape)
                            .background(p.accent),
                    )
                    Text(
                        text = "Update Available",
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.Bold,
                        color = p.textPrimary,
                    )
                    Spacer(Modifier.weight(1f))
                    Surface(
                        shape = RoundedCornerShape(999.dp),
                        color = p.accent.copy(alpha = 0.16f),
                        border = BorderStroke(1.dp, p.accent.copy(alpha = 0.45f)),
                    ) {
                        Text(
                            text = "v${BuildConfig.VERSION_NAME} → ${state.latestVersion}",
                            style = MaterialTheme.typography.labelSmall,
                            fontWeight = FontWeight.SemiBold,
                            color = p.accent,
                            modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp),
                        )
                    }
                }

                Text(
                    text = "A newer version of VItch Companion is ready to download and install.",
                    style = MaterialTheme.typography.bodySmall,
                    color = p.textSecondary,
                )

                if (previewNotes.isNotBlank()) {
                    Surface(
                        shape = RoundedCornerShape(12.dp),
                        color = p.surface,
                        border = BorderStroke(1.dp, p.hairline),
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        Text(
                            text = previewNotes,
                            style = MaterialTheme.typography.bodySmall,
                            color = p.textPrimary,
                            modifier = Modifier
                                .heightIn(max = 160.dp)
                                .verticalScroll(rememberScrollState())
                                .padding(12.dp),
                        )
                    }
                }

                if (state.downloading) {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        LinearProgressIndicator(
                            progress = { state.downloadProgress.coerceIn(0f, 1f) },
                            color = p.accent,
                            trackColor = p.hairline,
                            modifier = Modifier.fillMaxWidth().height(6.dp).clip(CircleShape),
                        )
                        Text(
                            text = "Downloading APK... ${(state.downloadProgress * 100).toInt()}%",
                            style = MaterialTheme.typography.labelSmall,
                            color = p.textSecondary,
                        )
                    }
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    OutlinedButton(
                        onClick = onDismiss,
                        enabled = !state.downloading,
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(12.dp),
                        border = BorderStroke(1.dp, p.hairline),
                    ) {
                        Text("Later", color = p.textSecondary, fontWeight = FontWeight.Medium)
                    }
                    Button(
                        onClick = onInstall,
                        enabled = !state.downloading,
                        modifier = Modifier.weight(1.4f),
                        shape = RoundedCornerShape(12.dp),
                        colors = ButtonDefaults.buttonColors(
                            containerColor = p.accent,
                            contentColor = p.surface,
                        ),
                    ) {
                        Text(
                            text = if (state.downloading) "Downloading..." else "Install Update",
                            fontWeight = FontWeight.SemiBold,
                        )
                    }
                }
            }
        }
    }
}
