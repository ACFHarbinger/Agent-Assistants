package com.codingassistants.remotelauncher.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.codingassistants.remotelauncher.viewmodel.AppState

@Composable
fun DashboardScreen(
    state: AppState,
    onResolveWake: (String, Boolean) -> Unit,
    onRefreshWakes: () -> Unit,
    onConfigureTask: () -> Unit,
    onDisconnect: () -> Unit,
    onReconnect: () -> Unit = {},
    onOpenSnapshot: () -> Unit = {},
) {
    var showDisconnectDialog by remember { mutableStateOf(false) }
    val isLive = state.isConnected && !state.isConnectionLost

    // In-session root (#211): confirm before disconnect. See systemBack().
    BackHandler {
        showDisconnectDialog = true
    }

    if (showDisconnectDialog) {
        AlertDialog(
            onDismissRequest = { showDisconnectDialog = false },
            title = { Text("Disconnect") },
            text = { Text("Are you sure you want to disconnect from ${state.serverAddress}?") },
            confirmButton = {
                TextButton(
                    onClick = {
                        showDisconnectDialog = false
                        onDisconnect()
                    },
                ) {
                    Text("Disconnect", color = MaterialTheme.colorScheme.error)
                }
            },
            dismissButton = {
                TextButton(onClick = { showDisconnectDialog = false }) {
                    Text("Cancel")
                }
            },
        )
    }

    BoxWithConstraints(
        modifier =
            Modifier
                .fillMaxSize()
                .padding(horizontal = 16.dp, vertical = 12.dp),
    ) {
        val isExpandedWidth = maxWidth >= 680.dp

        Column(
            modifier =
                Modifier
                    .fillMaxSize()
                    .widthIn(max = 1040.dp)
                    .align(Alignment.TopCenter),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(
                    text = "Dashboard",
                    style = MaterialTheme.typography.headlineMedium,
                    fontWeight = FontWeight.Bold,
                    color = MaterialTheme.colorScheme.primary,
                    modifier = Modifier.weight(1f).padding(end = 8.dp),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                OutlinedButton(
                    onClick = { showDisconnectDialog = true },
                    modifier = Modifier.heightIn(min = 48.dp),
                ) {
                    Text("Disconnect", maxLines = 1, softWrap = false)
                }
            }

            Spacer(modifier = Modifier.height(12.dp))

            if (!isLive) {
                ConnectionLostBanner(
                    serverAddress = state.serverAddress,
                    isReconnecting = state.isReconnecting,
                    onReconnect = onReconnect,
                )
                Spacer(modifier = Modifier.height(12.dp))
            }

            if (isExpandedWidth) {
                Row(
                    modifier = Modifier.fillMaxWidth().weight(1f),
                    horizontalArrangement = Arrangement.spacedBy(16.dp),
                ) {
                    Column(modifier = Modifier.weight(1.1f).fillMaxHeight()) {
                        DashboardStatusCard(
                            state = state,
                            isLive = isLive,
                            onConfigureTask = onConfigureTask,
                            onOpenSnapshot = onOpenSnapshot,
                        )
                        Spacer(modifier = Modifier.height(16.dp))
                        PendingApprovalsSection(
                            state = state,
                            isLive = isLive,
                            onRefreshWakes = onRefreshWakes,
                            onResolveWake = onResolveWake,
                            modifier = Modifier.fillMaxWidth().weight(1f),
                        )
                    }
                    ActiveEventsSection(
                        state = state,
                        modifier = Modifier.weight(0.9f).fillMaxHeight(),
                    )
                }
            } else {
                DashboardStatusCard(
                    state = state,
                    isLive = isLive,
                    onConfigureTask = onConfigureTask,
                    onOpenSnapshot = onOpenSnapshot,
                )

                Spacer(modifier = Modifier.height(16.dp))

                PendingApprovalsSection(
                    state = state,
                    isLive = isLive,
                    onRefreshWakes = onRefreshWakes,
                    onResolveWake = onResolveWake,
                    modifier =
                        if (state.pendingWakes.isEmpty()) {
                            Modifier.fillMaxWidth()
                        } else {
                            Modifier.fillMaxWidth().weight(1.1f)
                        },
                )

                Spacer(modifier = Modifier.height(16.dp))

                ActiveEventsSection(
                    state = state,
                    modifier = Modifier.fillMaxWidth().weight(0.9f),
                )
            }
        }
    }
}

@Composable
internal fun ConnectionLostBanner(
    serverAddress: String,
    isReconnecting: Boolean,
    onReconnect: () -> Unit,
) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.errorContainer),
    ) {
        Row(
            modifier =
                Modifier
                    .fillMaxWidth()
                    .padding(16.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(modifier = Modifier.weight(1f).padding(end = 12.dp)) {
                Text(
                    text = "Connection Lost",
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.Bold,
                    color = MaterialTheme.colorScheme.onErrorContainer,
                )
                Text(
                    text =
                        if (isReconnecting) {
                            "Reconnecting to $serverAddress..."
                        } else {
                            "Disconnected from $serverAddress"
                        },
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onErrorContainer,
                )
            }
            if (isReconnecting) {
                CircularProgressIndicator(
                    modifier = Modifier.size(24.dp),
                    color = MaterialTheme.colorScheme.onErrorContainer,
                )
            } else {
                Button(
                    onClick = onReconnect,
                    modifier = Modifier.heightIn(min = 48.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = MaterialTheme.colorScheme.error),
                ) {
                    Text("Reconnect", maxLines = 1, softWrap = false)
                }
            }
        }
    }
}

@Composable
private fun DashboardStatusCard(
    state: AppState,
    isLive: Boolean,
    onConfigureTask: () -> Unit,
    onOpenSnapshot: () -> Unit,
) {
    Card(
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.surfaceVariant),
    ) {
        Column(modifier = Modifier.padding(16.dp)) {
            SelectionContainer {
                Text(
                    text =
                        if (isLive) {
                            "Connected to ${state.serverAddress}"
                        } else {
                            "Disconnected (${state.serverAddress})"
                        },
                    color =
                        if (isLive) {
                            MaterialTheme.colorScheme.secondary
                        } else {
                            MaterialTheme.colorScheme.error
                        },
                    style = MaterialTheme.typography.titleSmall,
                )
            }
            Spacer(modifier = Modifier.height(8.dp))
            Button(
                onClick = onConfigureTask,
                modifier = Modifier.fillMaxWidth().heightIn(min = 48.dp),
                enabled = isLive,
            ) {
                Text("Configure & Start Task", maxLines = 1, softWrap = false)
            }
            Spacer(modifier = Modifier.height(8.dp))
            OutlinedButton(
                onClick = onOpenSnapshot,
                modifier = Modifier.fillMaxWidth().heightIn(min = 48.dp),
            ) {
                Text("Restore snapshot", maxLines = 1, softWrap = false)
            }
        }
    }
}

@Composable
private fun PendingApprovalsSection(
    state: AppState,
    isLive: Boolean,
    onRefreshWakes: () -> Unit,
    onResolveWake: (String, Boolean) -> Unit,
    modifier: Modifier = Modifier,
) {
    Column(modifier = modifier) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = "Pending Human Approvals",
                style = MaterialTheme.typography.titleLarge,
                fontWeight = FontWeight.Bold,
                modifier = Modifier.weight(1f).padding(end = 8.dp),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            TextButton(
                onClick = onRefreshWakes,
                enabled = isLive,
                modifier = Modifier.heightIn(min = 48.dp),
            ) {
                Text("Refresh", maxLines = 1, softWrap = false)
            }
        }

        Spacer(modifier = Modifier.height(8.dp))

        if (state.pendingWakes.isEmpty()) {
            Box(
                modifier =
                    Modifier
                        .fillMaxWidth()
                        .height(88.dp)
                        .background(Color(0x1AFFFFFF), shape = MaterialTheme.shapes.medium),
                contentAlignment = Alignment.Center,
            ) {
                Text(
                    text = "No pending approvals.",
                    color = Color.LightGray,
                )
            }
        } else {
            LazyColumn(
                modifier = Modifier.fillMaxWidth().weight(1f),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                items(state.pendingWakes, key = { it.id }) { wake ->
                    WakeCard(
                        wake = wake,
                        enabled = isLive,
                        onResolve = onResolveWake,
                    )
                }
            }
        }
    }
}

@Composable
private fun ActiveEventsSection(
    state: AppState,
    modifier: Modifier = Modifier,
) {
    Column(modifier = modifier) {
        Text(
            text = "Active Events Log",
            style = MaterialTheme.typography.titleLarge,
            fontWeight = FontWeight.Bold,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )

        Spacer(modifier = Modifier.height(8.dp))

        Box(
            modifier =
                Modifier
                    .fillMaxWidth()
                    .weight(1f)
                    .background(Color(0xFF0F172A), shape = MaterialTheme.shapes.medium)
                    .padding(12.dp),
        ) {
            if (state.activeEvents.isEmpty()) {
                Text(
                    text = "No active events yet.",
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    fontSize = 12.sp,
                    modifier = Modifier.align(Alignment.Center),
                )
            } else {
                LazyColumn {
                    items(state.activeEvents.reversed()) { event ->
                        SelectionContainer {
                            Text(
                                text =
                                    "[${event.source}] ${event.event_type}: ${event.content.take(
                                        100,
                                    )}${if (event.content.length > 100) "..." else ""}",
                                color = Color.Green,
                                fontSize = 12.sp,
                                modifier = Modifier.padding(bottom = 4.dp),
                            )
                        }
                    }
                }
            }
        }
    }
}
