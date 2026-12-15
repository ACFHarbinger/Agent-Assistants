package com.codingassistants.remotelauncher.viewmodel

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ConnectionStateTest {
    @Test
    fun reconnectBackoffStartsImmediateThenDoublesUpToCap() {
        assertEquals(0L, reconnectBackoffMs(1))
        assertEquals(1_000L, reconnectBackoffMs(2))
        assertEquals(2_000L, reconnectBackoffMs(3))
        assertEquals(4_000L, reconnectBackoffMs(4))
        assertEquals(8_000L, reconnectBackoffMs(5))
        assertEquals(8_000L, reconnectBackoffMs(10))
    }

    @Test
    fun heartbeatTimeoutTriggersAtBoundary() {
        assertFalse(isHeartbeatTimedOut(lastReceivedAtMs = 1_000L, nowMs = 15_999L))
        assertTrue(isHeartbeatTimedOut(lastReceivedAtMs = 1_000L, nowMs = 16_000L))
        assertTrue(isHeartbeatTimedOut(lastReceivedAtMs = 1_000L, nowMs = 25_000L))
    }

    @Test
    fun connectionLostClearsLiveAndExecutingFlags() {
        val active =
            AppState(
                currentScreen = Screen.TaskExecution,
                isConnected = true,
                isConnectionLost = false,
                isExecutingTask = true,
                serverAddress = "10.0.0.12:5555",
            )

        val lost = onConnectionLostState(active)

        assertFalse(lost.isConnected)
        assertTrue(lost.isConnectionLost)
        assertFalse(lost.isExecutingTask)
        assertEquals("10.0.0.12:5555", lost.serverAddress)
        assertEquals(Screen.TaskExecution, lost.currentScreen)
    }
}
