package com.codingassistants.remotelauncher.viewmodel

const val DEFAULT_HEARTBEAT_INTERVAL_MS: Long = 5_000L
const val DEFAULT_HEARTBEAT_TIMEOUT_MS: Long = 15_000L
const val DEFAULT_RECONNECT_BASE_DELAY_MS: Long = 1_000L
const val DEFAULT_RECONNECT_MAX_DELAY_MS: Long = 8_000L

/**
 * Exponential backoff delay for reconnect attempt (1-indexed).
 * Attempt 1 retries immediately (0 ms); subsequent attempts double from [baseDelayMs] up to [maxDelayMs].
 */
fun reconnectBackoffMs(
    attempt: Int,
    baseDelayMs: Long = DEFAULT_RECONNECT_BASE_DELAY_MS,
    maxDelayMs: Long = DEFAULT_RECONNECT_MAX_DELAY_MS,
): Long {
    if (attempt <= 1) return 0L
    val shift = (attempt - 2).coerceAtMost(10)
    val delay = baseDelayMs shl shift
    return delay.coerceAtMost(maxDelayMs)
}

/** True when no server response has been observed within [timeoutMs]. */
fun isHeartbeatTimedOut(
    lastReceivedAtMs: Long,
    nowMs: Long,
    timeoutMs: Long = DEFAULT_HEARTBEAT_TIMEOUT_MS,
): Boolean = nowMs - lastReceivedAtMs >= timeoutMs

/**
 * Pure state transition when the TCP connection drops unexpectedly (#212).
 * Clears live execution state so buttons and spinners do not remain stuck while disconnected.
 */
fun onConnectionLostState(state: AppState): AppState =
    state.copy(
        isConnected = false,
        isConnectionLost = true,
        isExecutingTask = false,
    )
