package com.yashaswahuh.vitch.ui.components

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.expandVertically
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkVertically
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBackIos
import androidx.compose.material.icons.automirrored.rounded.KeyboardArrowRight
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import com.yashaswahuh.vitch.ui.theme.contrastTextOn

/** Tactile spring-scale press feedback for cards, pills, and controls. */
fun Modifier.bounceClick(
    scaleDown: Float = 0.95f,
    haptic: Boolean = true,
    onClick: () -> Unit,
): Modifier = composed {
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val scale by animateFloatAsState(
        targetValue = if (pressed) scaleDown else 1f,
        animationSpec = spring(dampingRatio = 0.58f, stiffness = Spring.StiffnessMediumLow),
        label = "BounceScale",
    )
    val haptics = LocalHapticFeedback.current
    this
        .graphicsLayer {
            scaleX = scale
            scaleY = scale
        }
        .clickable(
            interactionSource = interactionSource,
            indication = null,
            onClick = {
                if (haptic) haptics.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                onClick()
            },
        )
}

/** Solid Material 3 background canvas (no radial glow or translucent overlays). */
@Composable
fun DeckAmbientCanvas(
    modifier: Modifier = Modifier,
    content: @Composable BoxScope.() -> Unit,
) {
    val p = LocalVItchPalette.current
    Box(
        modifier = modifier
            .fillMaxSize()
            .background(p.bg),
        content = content,
    )
}

/** Opaque matte elevated surface for overlays, map HUD, and pairing panels. */
@Composable
fun GlassCard(
    modifier: Modifier = Modifier,
    cornerRadius: Dp = 20.dp,
    strong: Boolean = false,
    onClick: (() -> Unit)? = null,
    content: @Composable ColumnScope.() -> Unit,
) {
    val p = LocalVItchPalette.current
    val bg = if (strong) p.glassStrong else p.glass
    val baseMod = if (onClick != null) modifier.bounceClick(scaleDown = 0.96f, onClick = onClick) else modifier
    Surface(
        modifier = baseMod,
        shape = RoundedCornerShape(cornerRadius),
        color = bg,
        border = BorderStroke(1.dp, p.glassBorder),
        shadowElevation = if (strong) 4.dp else 2.dp,
    ) {
        Column(content = content)
    }
}

/** Unified high-craft screen scaffold for standalone/modal views (Settings, Help, Thread viewer). */
@Composable
fun PhoneAppShell(
    title: String,
    subtitle: String? = null,
    onBack: (() -> Unit)? = null,
    actions: @Composable RowScope.() -> Unit = {},
    content: @Composable ColumnScope.() -> Unit,
) {
    val p = LocalVItchPalette.current
    DeckAmbientCanvas {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .navigationBarsPadding()
                .imePadding(),
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .statusBarsPadding()
                    .padding(start = if (onBack != null) 14.dp else 20.dp, end = 14.dp, top = 12.dp, bottom = 12.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                if (onBack != null) {
                    Surface(
                        onClick = onBack,
                        shape = CircleShape,
                        color = p.surfaceElevated,
                        border = BorderStroke(0.75.dp, p.hairline),
                        modifier = Modifier.size(38.dp),
                    ) {
                        Box(contentAlignment = Alignment.Center) {
                            Icon(
                                imageVector = Icons.AutoMirrored.Rounded.ArrowBackIos,
                                contentDescription = "Back",
                                tint = p.textPrimary,
                                modifier = Modifier.size(15.dp).padding(start = 4.dp),
                            )
                        }
                    }
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = title,
                        style = MaterialTheme.typography.headlineSmall,
                        color = p.textPrimary,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    if (!subtitle.isNullOrBlank()) {
                        Text(
                            text = subtitle,
                            style = MaterialTheme.typography.bodySmall,
                            color = p.textSecondary,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
                actions()
            }
            HorizontalDivider(thickness = 0.6.dp, color = p.hairline.copy(alpha = 0.65f))
            Column(modifier = Modifier.weight(1f).fillMaxWidth(), content = content)
        }
    }
}

/** Crisp workspace header inside the 5-tab deck (no back arrow, native status bar padding). */
@Composable
fun DeckWorkspaceHeader(
    title: String,
    subtitle: String? = null,
    sseLive: Boolean,
    trailing: @Composable RowScope.() -> Unit = {},
) {
    val p = LocalVItchPalette.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .statusBarsPadding()
            .padding(start = 18.dp, end = 14.dp, top = 10.dp, bottom = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Text(
                    text = title,
                    style = MaterialTheme.typography.headlineSmall,
                    color = p.textPrimary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Box(
                    modifier = Modifier
                        .size(7.dp)
                        .clip(CircleShape)
                        .background(if (sseLive) p.ok else p.warn),
                )
            }
            if (!subtitle.isNullOrBlank()) {
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodySmall,
                    color = p.textSecondary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
        trailing()
    }
}

/** Clean Material 3 single-choice segmented control. */
@Composable
fun SegmentedDeckTabs(
    tabs: List<String>,
    selectedIndex: Int,
    onSelect: (Int) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = LocalVItchPalette.current
    val haptic = LocalHapticFeedback.current
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = RoundedCornerShape(12.dp),
        color = p.surface,
        border = BorderStroke(1.dp, p.hairline),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(3.dp),
            horizontalArrangement = Arrangement.spacedBy(3.dp),
        ) {
            tabs.forEachIndexed { idx, label ->
                val selected = idx == selectedIndex
                val bg by animateColorAsState(
                    targetValue = if (selected) p.accent else Color.Transparent,
                    animationSpec = tween(140),
                    label = "SegBg",
                )
                val fg by animateColorAsState(
                    targetValue = if (selected) p.onAccent else p.textSecondary,
                    animationSpec = tween(140),
                    label = "SegFg",
                )
                Surface(
                    modifier = Modifier
                        .weight(1f)
                        .clip(RoundedCornerShape(9.dp))
                        .clickable {
                            haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                            onSelect(idx)
                        },
                    shape = RoundedCornerShape(9.dp),
                    color = bg,
                    border = null,
                ) {
                    Box(
                        modifier = Modifier.padding(vertical = 8.dp, horizontal = 6.dp),
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(
                            text = label,
                            style = MaterialTheme.typography.labelMedium,
                            fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Medium,
                            color = fg,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
            }
        }
    }
}

@Composable
fun SurfaceCard(
    modifier: Modifier = Modifier,
    cornerRadius: Dp = 16.dp,
    color: Color = LocalVItchPalette.current.surface,
    borderColor: Color = LocalVItchPalette.current.hairline,
    accentEdge: Boolean = false,
    content: @Composable ColumnScope.() -> Unit,
) {
    val p = LocalVItchPalette.current
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = RoundedCornerShape(cornerRadius),
        color = color,
        border = BorderStroke(
            width = 1.dp,
            color = if (accentEdge) p.hairline else borderColor,
        ),
    ) {
        Column(content = content)
    }
}

/** Collapsible section card with smooth height animation and rotating chevron to keep screens clean and scannable. */
@Composable
fun ExpandableSectionCard(
    title: String,
    subtitle: String? = null,
    badge: String? = null,
    initiallyExpanded: Boolean = false,
    modifier: Modifier = Modifier,
    content: @Composable ColumnScope.() -> Unit,
) {
    val p = LocalVItchPalette.current
    val haptic = LocalHapticFeedback.current
    var expanded by remember { mutableStateOf(initiallyExpanded) }
    val chevronDeg by animateFloatAsState(
        targetValue = if (expanded) 180f else 0f,
        animationSpec = tween(100, easing = FastOutSlowInEasing),
        label = "ExpandChevron",
    )

    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = RoundedCornerShape(16.dp),
        color = p.surface,
        border = BorderStroke(1.dp, p.hairline),
    ) {
        Column {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clickable {
                        haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                        expanded = !expanded
                    }
                    .padding(horizontal = 16.dp, vertical = 13.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(title, style = MaterialTheme.typography.titleMedium, color = p.textPrimary)
                    if (!subtitle.isNullOrBlank()) {
                        Text(subtitle, style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                    }
                }
                if (!badge.isNullOrBlank()) {
                    StatusChip(badge, p.accent)
                }
                Icon(
                    imageVector = Icons.Rounded.KeyboardArrowDown,
                    contentDescription = if (expanded) "Collapse" else "Expand",
                    tint = p.textSecondary,
                    modifier = Modifier
                        .size(20.dp)
                        .graphicsLayer { rotationZ = chevronDeg },
                )
            }
            AnimatedVisibility(
                visible = expanded,
                enter = expandVertically(tween(100, easing = FastOutSlowInEasing)) + fadeIn(tween(80)),
                exit = shrinkVertically(tween(85, easing = FastOutSlowInEasing)) + fadeOut(tween(65)),
            ) {
                Column {
                    DividerLine()
                    Column(
                        modifier = Modifier.padding(14.dp),
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                        content = content,
                    )
                }
            }
        }
    }
}

@Composable
fun SectionLabel(text: String, modifier: Modifier = Modifier) {
    val p = LocalVItchPalette.current
    Text(
        text = text.uppercase(),
        style = MaterialTheme.typography.titleSmall,
        color = p.textTertiary,
        modifier = modifier.padding(top = 10.dp, bottom = 4.dp, start = 4.dp),
    )
}

@Composable
fun DividerLine(modifier: Modifier = Modifier) {
    val p = LocalVItchPalette.current
    HorizontalDivider(
        thickness = 0.6.dp,
        color = p.hairline.copy(alpha = 0.6f),
        modifier = modifier.padding(horizontal = 14.dp),
    )
}

@Composable
fun ActionRow(
    title: String,
    subtitle: String? = null,
    trailing: String? = null,
    trailingColor: Color? = null,
    showChevron: Boolean = false,
    onClick: (() -> Unit)? = null,
) {
    val p = LocalVItchPalette.current
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .then(if (onClick != null) Modifier.clickable(onClick = onClick) else Modifier)
            .padding(horizontal = 16.dp, vertical = 13.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(
                text = title,
                style = MaterialTheme.typography.bodyMedium,
                fontWeight = FontWeight.Medium,
                color = p.textPrimary,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            if (!subtitle.isNullOrBlank()) {
                Spacer(Modifier.height(2.dp))
                Text(
                    text = subtitle,
                    style = MaterialTheme.typography.bodySmall,
                    color = p.textSecondary,
                    maxLines = 3,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
        if (!trailing.isNullOrBlank()) {
            Text(
                text = trailing,
                style = MaterialTheme.typography.bodySmall,
                fontWeight = FontWeight.SemiBold,
                color = trailingColor ?: p.textSecondary,
            )
        }
        if (showChevron) {
            Icon(
                imageVector = Icons.AutoMirrored.Rounded.KeyboardArrowRight,
                contentDescription = null,
                tint = p.textTertiary,
                modifier = Modifier.size(18.dp),
            )
        }
    }
}

@Composable
fun TactileSwitchRow(
    title: String,
    subtitle: String? = null,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
) {
    val p = LocalVItchPalette.current
    val haptic = LocalHapticFeedback.current
    val toggle: (Boolean) -> Unit = { next ->
        haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
        onCheckedChange(next)
    }
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clickable { toggle(!checked) }
            .padding(horizontal = 16.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.bodyMedium, fontWeight = FontWeight.Medium, color = p.textPrimary)
            if (!subtitle.isNullOrBlank()) {
                Spacer(Modifier.height(2.dp))
                Text(subtitle, style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
            }
        }
        Spacer(Modifier.width(12.dp))
        Switch(
            checked = checked,
            onCheckedChange = toggle,
            colors = SwitchDefaults.colors(
                checkedThumbColor = Color.White,
                checkedTrackColor = p.ok,
                uncheckedThumbColor = p.textSecondary,
                uncheckedTrackColor = p.surfaceElevated,
                uncheckedBorderColor = p.hairline,
            ),
        )
    }
}

@Composable
fun StatusChip(text: String, color: Color, modifier: Modifier = Modifier) {
    Surface(
        modifier = modifier,
        shape = RoundedCornerShape(8.dp),
        color = color.copy(alpha = 0.14f),
        border = BorderStroke(0.75.dp, color.copy(alpha = 0.30f)),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.5.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(5.dp),
        ) {
            Box(
                modifier = Modifier
                    .size(6.dp)
                    .clip(CircleShape)
                    .background(color),
            )
            Text(
                text = text,
                style = MaterialTheme.typography.labelMedium,
                fontWeight = FontWeight.Bold,
                color = color,
            )
        }
    }
}

/** Native OS Quick-Settings style tactile toggle tile with animated active state, icon badge, and status indicator. */
@Composable
fun ToggleTile(
    title: String,
    icon: ImageVector,
    active: Boolean,
    subtitle: String? = null,
    accentColor: Color = LocalVItchPalette.current.accent,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
) {
    val p = LocalVItchPalette.current
    val bg by animateColorAsState(
        targetValue = if (active) accentColor.copy(alpha = if (p.isDark) 0.18f else 0.12f) else p.surface,
        animationSpec = tween(160),
        label = "TileBg",
    )
    val border by animateColorAsState(
        targetValue = if (active) accentColor.copy(alpha = 0.72f) else p.hairline,
        animationSpec = tween(160),
        label = "TileBorder",
    )
    val wellBg by animateColorAsState(
        targetValue = if (active) accentColor else accentColor.copy(alpha = if (p.isDark) 0.14f else 0.11f),
        animationSpec = tween(160),
        label = "TileWell",
    )
    val iconTint by animateColorAsState(
        targetValue = if (active) contrastTextOn(accentColor) else accentColor,
        animationSpec = tween(160),
        label = "TileIcon",
    )
    Surface(
        modifier = modifier.bounceClick(scaleDown = 0.96f, onClick = onClick),
        shape = RoundedCornerShape(15.dp),
        color = bg,
        border = BorderStroke(if (active) 1.15.dp else 0.85.dp, border),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 11.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(9.dp),
        ) {
            Box(
                modifier = Modifier
                    .size(32.dp)
                    .clip(RoundedCornerShape(9.dp))
                    .background(wellBg),
                contentAlignment = Alignment.Center,
            ) {
                Icon(icon, contentDescription = null, tint = iconTint, modifier = Modifier.size(17.dp))
            }
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    style = MaterialTheme.typography.bodySmall,
                    fontWeight = FontWeight.SemiBold,
                    color = p.textPrimary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Text(
                    text = subtitle ?: if (active) "Active" else "Off",
                    fontSize = 10.5.sp,
                    fontWeight = if (active) FontWeight.SemiBold else FontWeight.Normal,
                    color = if (active) accentColor else p.textTertiary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Box(
                modifier = Modifier
                    .size(7.dp)
                    .clip(CircleShape)
                    .background(if (active) accentColor else p.hairline),
            )
        }
    }
}

/** Contrast-safe tactile pill button with smooth state transitions. */
@Composable
fun PillToggle(
    text: String,
    selected: Boolean = false,
    accentColor: Color = LocalVItchPalette.current.accent,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
) {
    val p = LocalVItchPalette.current
    val targetBg = if (selected) accentColor else p.surfaceElevated
    val targetBorder = if (selected) accentColor else p.hairline
    val targetFg = if (selected) {
        if (accentColor == p.accent) p.onAccent else contrastTextOn(accentColor)
    } else {
        p.textPrimary
    }
    val bg by animateColorAsState(targetValue = targetBg, animationSpec = tween(140), label = "PillBg")
    val border by animateColorAsState(targetValue = targetBorder, animationSpec = tween(140), label = "PillBorder")
    val fg by animateColorAsState(targetValue = targetFg, animationSpec = tween(140), label = "PillFg")
    Surface(
        modifier = modifier.bounceClick(scaleDown = 0.96f, onClick = onClick),
        shape = RoundedCornerShape(12.dp),
        color = bg,
        border = BorderStroke(0.85.dp, border),
    ) {
        Box(
            modifier = Modifier.padding(horizontal = 7.dp, vertical = 9.dp),
            contentAlignment = Alignment.Center,
        ) {
            Text(
                text = text,
                style = MaterialTheme.typography.bodySmall,
                fontSize = 11.5.sp,
                letterSpacing = (-0.15).sp,
                fontWeight = FontWeight.SemiBold,
                color = fg,
                maxLines = 1,
                softWrap = false,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

/**
 * Drag-guarded slider: immune to 500ms SSE snapshot resets while the user is actively dragging,
 * with live tabular numeric pill badge and commit haptic tick.
 */
@Composable
fun DragGuardedSlider(
    label: String,
    externalValue: Float,
    valueRange: ClosedFloatingPointRange<Float>,
    formatValue: (Float) -> String,
    accentColor: Color = LocalVItchPalette.current.accent,
    onCommit: (Float) -> Unit,
    onLivePreview: ((Float) -> Unit)? = null,
    modifier: Modifier = Modifier,
) {
    val p = LocalVItchPalette.current
    val haptic = LocalHapticFeedback.current
    var dragging by remember { mutableStateOf(false) }
    var localValue by remember { mutableFloatStateOf(externalValue.coerceIn(valueRange.start, valueRange.endInclusive)) }

    LaunchedEffect(externalValue) {
        if (!dragging) {
            localValue = externalValue.coerceIn(valueRange.start, valueRange.endInclusive)
        }
    }

    val badgeBg by animateColorAsState(
        targetValue = if (dragging) accentColor.copy(alpha = 0.18f) else p.surfaceElevated,
        animationSpec = tween(120),
        label = "SliderBadgeBg",
    )

    Column(modifier = modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(label, style = MaterialTheme.typography.bodySmall, fontWeight = FontWeight.Medium, color = p.textSecondary)
            Surface(
                shape = RoundedCornerShape(7.dp),
                color = badgeBg,
                border = BorderStroke(0.7.dp, if (dragging) accentColor.copy(alpha = 0.55f) else p.hairline),
            ) {
                Text(
                    text = formatValue(localValue),
                    fontFamily = FontFamily.Monospace,
                    fontSize = 11.5.sp,
                    fontWeight = FontWeight.Bold,
                    color = if (dragging) accentColor else p.textPrimary,
                    modifier = Modifier.padding(horizontal = 7.dp, vertical = 2.dp),
                )
            }
        }
        Slider(
            value = localValue,
            onValueChange = { next ->
                dragging = true
                localValue = next
                onLivePreview?.invoke(next)
            },
            onValueChangeFinished = {
                dragging = false
                haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                onCommit(localValue)
            },
            valueRange = valueRange,
            colors = SliderDefaults.colors(
                thumbColor = accentColor,
                activeTrackColor = accentColor,
                inactiveTrackColor = p.hairline,
            ),
        )
    }
}

/** Reusable confirmation dialog for destructive actions (Reset F8, Delete Photo, Disconnect, Clear Chaos). */
@Composable
fun ConfirmActionDialog(
    title: String,
    message: String,
    confirmLabel: String = "Confirm",
    destructive: Boolean = true,
    onConfirm: () -> Unit,
    onDismiss: () -> Unit,
) {
    val p = LocalVItchPalette.current
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = p.surface,
        titleContentColor = p.textPrimary,
        textContentColor = p.textSecondary,
        title = { Text(title, style = MaterialTheme.typography.headlineSmall) },
        text = { Text(message, style = MaterialTheme.typography.bodyMedium) },
        confirmButton = {
            TextButton(onClick = {
                onDismiss()
                onConfirm()
            }) {
                Text(
                    confirmLabel,
                    fontWeight = FontWeight.Bold,
                    color = if (destructive) p.danger else p.accent,
                )
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text("Cancel", color = p.textSecondary)
            }
        },
    )
}

data class DeckNavItem(
    val id: Int,
    val label: String,
    val icon: ImageVector,
    val badge: Boolean = false,
)

/** Native Material 3 bottom NavigationBar with crisp tonal pill indicator. */
@Composable
fun FloatingDeckNavBar(
    items: List<DeckNavItem>,
    selectedId: Int,
    onSelect: (Int) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = LocalVItchPalette.current
    val haptic = LocalHapticFeedback.current
    Column(modifier = modifier.fillMaxWidth()) {
        HorizontalDivider(thickness = 1.dp, color = p.hairline)
        NavigationBar(
            containerColor = p.surface,
            contentColor = p.textPrimary,
            tonalElevation = 0.dp,
        ) {
            items.forEach { item ->
                val selected = item.id == selectedId
                NavigationBarItem(
                    selected = selected,
                    onClick = {
                        haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                        onSelect(item.id)
                    },
                    icon = {
                        Box {
                            Icon(
                                imageVector = item.icon,
                                contentDescription = item.label,
                                modifier = Modifier.size(22.dp),
                            )
                            if (item.badge) {
                                Box(
                                    modifier = Modifier
                                        .size(7.dp)
                                        .align(Alignment.TopEnd)
                                        .clip(CircleShape)
                                        .background(p.accent),
                                )
                            }
                        }
                    },
                    label = {
                        Text(
                            text = item.label,
                            fontSize = 11.sp,
                            fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Medium,
                            maxLines = 1,
                        )
                    },
                    colors = NavigationBarItemDefaults.colors(
                        selectedIconColor = p.accent,
                        selectedTextColor = p.accent,
                        indicatorColor = p.accent.copy(alpha = if (p.isDark) 0.18f else 0.14f),
                        unselectedIconColor = p.textSecondary,
                        unselectedTextColor = p.textSecondary,
                    ),
                )
            }
        }
    }
}
