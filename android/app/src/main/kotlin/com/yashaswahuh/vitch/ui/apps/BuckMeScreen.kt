package com.yashaswahuh.vitch.ui.apps

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.yashaswahuh.vitch.data.GameSnapshot
import com.yashaswahuh.vitch.ui.components.ActionRow
import com.yashaswahuh.vitch.ui.components.ConfirmActionDialog
import com.yashaswahuh.vitch.ui.components.DividerLine
import com.yashaswahuh.vitch.ui.components.PillToggle
import com.yashaswahuh.vitch.ui.components.SectionLabel
import com.yashaswahuh.vitch.ui.components.StatusChip
import com.yashaswahuh.vitch.ui.components.SurfaceCard
import com.yashaswahuh.vitch.ui.components.bounceClick
import com.yashaswahuh.vitch.ui.theme.LocalVItchPalette
import java.text.NumberFormat
import java.util.Locale

/** Clean editorial BuckMe Bank ledger — zero fake EMV chip, contrast-safe in Dark & Light modes. */
@Composable
fun BuckMeContent(
    snapshot: GameSnapshot,
    onDeposit: (sub: String, amount: Long, label: String?) -> Unit,
) {
    val p = LocalVItchPalette.current
    val fmt = remember { NumberFormat.getCurrencyInstance(Locale.US).apply { maximumFractionDigits = 0 } }
    val totalNetWorth = snapshot.bank.wallet + snapshot.bank.checking + snapshot.bank.stash + snapshot.bank.savings
    var customAmount by remember { mutableStateOf("") }
    var removeAmount by remember { mutableStateOf("") }
    var showRemoveModConfirm by remember { mutableStateOf(false) }

    LazyColumn(
        modifier = Modifier.fillMaxSize().imePadding(),
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 8.dp, bottom = 104.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        // Net Worth & Live Balances Ledger
        item {
            SurfaceCard(accentEdge = true) {
                Column(modifier = Modifier.padding(18.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text("BUCKME", style = MaterialTheme.typography.titleSmall, color = p.accent)
                        StatusChip("CHECKING", p.ok)
                    }
                    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Text("TOTAL LIQUID ASSETS", style = MaterialTheme.typography.labelMedium, color = p.textTertiary)
                        Text(
                            text = fmt.format(totalNetWorth),
                            fontFamily = FontFamily.Monospace,
                            fontSize = 32.sp,
                            fontWeight = FontWeight.Black,
                            color = p.textPrimary,
                        )
                    }
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        BalanceTile("WALLET", fmt.format(snapshot.bank.wallet), p.ok, Modifier.weight(1f))
                        BalanceTile("CHECKING", fmt.format(snapshot.bank.checking), p.accent, Modifier.weight(1f))
                    }
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        BalanceTile("STASH", fmt.format(snapshot.bank.stash), p.accentWarm, Modifier.weight(1f))
                        BalanceTile("SAVINGS", fmt.format(snapshot.bank.savings), p.textSecondary, Modifier.weight(1f))
                    }
                }
            }
        }

        // Wallet Cash -> BuckMe Checking Transfer
        item { SectionLabel("DEPOSIT WALLET CASH TO CHECKING") }
        item {
            SurfaceCard {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text("Wallet Available", style = MaterialTheme.typography.bodySmall, color = p.textSecondary)
                        Text(
                            text = fmt.format(snapshot.bank.wallet),
                            fontFamily = FontFamily.Monospace,
                            fontWeight = FontWeight.Bold,
                            color = p.ok,
                        )
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("$1K → Bank", selected = false, modifier = Modifier.weight(1f)) {
                            onDeposit("wallet_to_checking", 1_000, null)
                        }
                        PillToggle("$10K → Bank", selected = false, modifier = Modifier.weight(1f)) {
                            onDeposit("wallet_to_checking", 10_000, null)
                        }
                        PillToggle("All → Bank", selected = snapshot.bank.wallet > 0, modifier = Modifier.weight(1f)) {
                            onDeposit("wallet_to_checking", 0, null)
                        }
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        OutlinedTextField(
                            value = customAmount,
                            onValueChange = { customAmount = it.filter(Char::isDigit).take(8) },
                            placeholder = { Text("Custom amount ($)") },
                            singleLine = true,
                            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                            modifier = Modifier.weight(1f),
                            shape = RoundedCornerShape(12.dp),
                            colors = OutlinedTextFieldDefaults.colors(
                                focusedBorderColor = p.accent,
                                unfocusedBorderColor = p.hairline,
                                focusedContainerColor = p.surfaceElevated,
                                unfocusedContainerColor = p.surfaceElevated,
                            ),
                        )
                        PillToggle("Deposit", selected = (customAmount.toLongOrNull() ?: 0L) > 0L) {
                            val amt = customAmount.toLongOrNull() ?: 0L
                            if (amt > 0L) {
                                onDeposit("wallet_to_checking", amt, null)
                                customAmount = ""
                            }
                        }
                    }
                    Text(
                        text = "Note: ViceHook currently supports Cash → Checking deposits only; bank withdrawals are not exposed yet.",
                        style = MaterialTheme.typography.bodySmall,
                        color = p.textTertiary,
                    )
                }
            }
        }

        // Direct Cash Drops
        item { SectionLabel("CASH") }
        item {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                CashDropTile("+$1K", "Wallet", p.ok, Modifier.weight(1f)) { onDeposit("wallet", 1_000, "Added $1K to Wallet") }
                CashDropTile("+$10K", "Wallet", p.ok, Modifier.weight(1f)) { onDeposit("wallet", 10_000, "Added $10K to Wallet") }
                CashDropTile("+$100K", "Wallet", p.ok, Modifier.weight(1f)) { onDeposit("wallet", 100_000, "Added $100K to Wallet") }
            }
        }
        item {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                CashDropTile("+$50K", "Checking", p.accent, Modifier.weight(1f)) { onDeposit("checking", 50_000, "Added $50K to Checking") }
                CashDropTile("+$250K", "Story Cash", p.accentWarm, Modifier.weight(1f)) { onDeposit("story_250k", 250_000, "Added $250K Story Cash") }
                CashDropTile("+$50K", "Stash", p.textPrimary, Modifier.weight(1f)) { onDeposit("stash", 50_000, "Added $50K to Stash") }
            }
        }

        item {
            SurfaceCard {
                ActionRow(
                    title = "Deposit +$1,000,000 to Checking",
                    subtitle = "Requires BuckMe unlocked in Chapter 1",
                    trailing = "+$1M",
                    trailingColor = p.accent,
                    onClick = { onDeposit("checking", 1_000_000, "Added $1M to Checking") },
                )
                DividerLine()
                ActionRow(
                    title = "Deposit +$500,000 to Wallet",
                    subtitle = "Add to wallet",
                    trailing = "+$500K",
                    trailingColor = p.ok,
                    onClick = { onDeposit("wallet", 500_000, "Added $500K to Wallet") },
                )
            }
        }

        // Remove Custom Amount from Wallet
        item { SectionLabel("REMOVE CASH (WALLET)") }
        item {
            SurfaceCard {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        PillToggle("-$1K", accentColor = p.warn, modifier = Modifier.weight(1f)) {
                            onDeposit("remove_wallet", 1_000, "Removed $1K from Wallet")
                        }
                        PillToggle("-$10K", accentColor = p.warn, modifier = Modifier.weight(1f)) {
                            onDeposit("remove_wallet", 10_000, "Removed $10K from Wallet")
                        }
                        PillToggle("-$100K", accentColor = p.danger, modifier = Modifier.weight(1f)) {
                            onDeposit("remove_wallet", 100_000, "Removed $100K from Wallet")
                        }
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        OutlinedTextField(
                            value = removeAmount,
                            onValueChange = { removeAmount = it.filter(Char::isDigit).take(9) },
                            placeholder = { Text("Amount to remove ($)") },
                            singleLine = true,
                            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                            modifier = Modifier.weight(1f),
                            shape = RoundedCornerShape(12.dp),
                            colors = OutlinedTextFieldDefaults.colors(
                                focusedBorderColor = p.danger,
                                unfocusedBorderColor = p.hairline,
                                focusedContainerColor = p.surfaceElevated,
                                unfocusedContainerColor = p.surfaceElevated,
                            ),
                        )
                        PillToggle(
                            text = "Remove",
                            selected = (removeAmount.toLongOrNull() ?: 0L) > 0L,
                            accentColor = p.danger,
                        ) {
                            val amt = removeAmount.toLongOrNull() ?: 0L
                            if (amt > 0L) {
                                onDeposit("remove_wallet", amt, "Removing ${fmt.format(amt)}")
                                removeAmount = ""
                            }
                        }
                    }
                }
            }
        }

        // Mod-Added Money Ledger (Removes ONLY cash injected via VItch, keeping legit cash intact)
        item { SectionLabel("MOD-ADDED MONEY LEDGER") }
        item {
            val modWallet = snapshot.bank.modAddedWallet
            val modBank = snapshot.bank.modAddedChecking + snapshot.bank.modAddedStash
            SurfaceCard {
                Column(modifier = Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        BalanceTile("MOD WALLET", fmt.format(modWallet), p.warn, Modifier.weight(1f))
                        BalanceTile("MOD BANK", fmt.format(modBank), p.textSecondary, Modifier.weight(1f))
                    }
                    PillToggle(
                        text = if (modWallet > 0L) "Remove Mod-Added Cash Only (${fmt.format(modWallet)})" else "No Mod-Added Wallet Cash",
                        selected = modWallet > 0L,
                        accentColor = p.danger,
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        if (modWallet > 0L || modBank > 0L) showRemoveModConfirm = true
                    }
                    Text(
                        text = "Strictly removes only cash added via VItch (persisted in VItch.ini). Money earned legitimately in-game is never touched.",
                        style = MaterialTheme.typography.bodySmall,
                        color = p.textTertiary,
                    )
                }
            }
        }
    }

    if (showRemoveModConfirm) {
        val modWallet = snapshot.bank.modAddedWallet
        val modBank = snapshot.bank.modAddedChecking + snapshot.bank.modAddedStash
        ConfirmActionDialog(
            title = "Remove Mod-Added Money?",
            message = buildString {
                append("Removes up to ${fmt.format(modWallet)} of VItch-added cash from your Wallet while keeping all legitimately earned money intact.")
                if (modBank > 0L) {
                    append("\n\nNote: ${fmt.format(modBank)} added to Checking/Stash cannot be withdrawn until ViceHook exposes bank withdrawals.")
                }
            },
            confirmLabel = "Remove Mod Cash",
            destructive = true,
            onConfirm = { onDeposit("remove_mod_money", 0, "Removing mod-added cash") },
            onDismiss = { showRemoveModConfirm = false },
        )
    }
}

@Composable
private fun BalanceTile(label: String, amount: String, accent: Color, modifier: Modifier = Modifier) {
    val p = LocalVItchPalette.current
    Surface(
        modifier = modifier,
        shape = RoundedCornerShape(12.dp),
        color = p.surfaceElevated,
        border = BorderStroke(0.65.dp, p.hairline),
    ) {
        Column(modifier = Modifier.padding(horizontal = 12.dp, vertical = 9.dp), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Text(label, fontSize = 9.5.sp, fontWeight = FontWeight.Bold, letterSpacing = 0.8.sp, color = p.textTertiary)
            Text(amount, fontFamily = FontFamily.Monospace, fontSize = 14.sp, fontWeight = FontWeight.Bold, color = accent)
        }
    }
}

@Composable
private fun CashDropTile(amount: String, dest: String, accent: Color, modifier: Modifier = Modifier, onClick: () -> Unit) {
    val p = LocalVItchPalette.current
    Surface(
        modifier = modifier.bounceClick(scaleDown = 0.94f, onClick = onClick),
        shape = RoundedCornerShape(14.dp),
        color = p.surface,
        border = BorderStroke(0.75.dp, p.hairline),
    ) {
        Column(
            modifier = Modifier.padding(vertical = 13.dp, horizontal = 8.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(2.dp),
        ) {
            Text(amount, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.ExtraBold, fontSize = 15.sp, color = accent)
            Text(dest, style = MaterialTheme.typography.labelMedium, color = p.textSecondary)
        }
    }
}
