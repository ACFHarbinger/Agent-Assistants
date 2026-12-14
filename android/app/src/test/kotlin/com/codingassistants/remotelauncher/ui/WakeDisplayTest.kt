package com.codingassistants.remotelauncher.ui

import com.codingassistants.remotelauncher.network.WakeRecord
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WakeDisplayTest {
    private fun wake(
        id: String = "12345678-aaaa-bbbb-cccc-1234567890ab",
        targetAgent: String = "claude",
        messageId: String? = "abcdef12-3456-7890-abcd-ef1234567890",
        reason: String? = null,
        status: String = "pending",
        requiresHumanGate: Boolean = true,
        createdAt: String = "2026-12-14T13:35:34.123456Z",
        fromAgent: String? = null,
        messagePreview: String? = null,
    ): WakeRecord =
        WakeRecord(
            id = id,
            target_agent = targetAgent,
            message_id = messageId,
            reason = reason,
            status = status,
            requires_human_gate = requiresHumanGate,
            created_at = createdAt,
            from_agent = fromAgent,
            message_preview = messagePreview,
        )

    @Test
    fun parsesTaggedChannelWakeWithoutRawTagLeak() {
        val ctx =
            wake(
                targetAgent = "gemini",
                reason = "tagged send: channel:general:kind:wake",
            ).toDisplayContext()

        assertEquals("Channel Wake Signal", ctx.actionLabel)
        assertEquals("Gemini", ctx.targetLabel)
        assertEquals("#general", ctx.scopeLabel)
        assertEquals("No additional payload.", ctx.preview)
        assertEquals("#msg-abcdef12", ctx.messageRef)
        assertEquals("2026-12-14 13:35 UTC", ctx.createdAt)
        assertTrue(ctx.requiresHumanGate)
    }

    @Test
    fun preservesTrailingPayloadAfterRoutingTag() {
        val ctx =
            wake(
                targetAgent = "claude",
                reason = "tagged send: channel:general:kind:task Please review PR #42 before merge",
            ).toDisplayContext()

        assertEquals("Channel Task Assignment", ctx.actionLabel)
        assertEquals("#general", ctx.scopeLabel)
        assertEquals("Please review PR #42 before merge", ctx.preview)
    }

    @Test
    fun parsesSessionThreadTaskTag() {
        val tag =
            "channel:session:99887766-1111-2222-3333-444455556666:" +
                "thread:aa11bb22-0000-0000-0000-000000000000:kind:task"
        val ctx =
            wake(
                targetAgent = tag,
                reason = "tagged send: $tag",
            ).toDisplayContext()

        assertEquals("Work Session Task", ctx.actionLabel)
        assertEquals("Session 99887766", ctx.targetLabel)
        assertEquals("Session 99887766", ctx.scopeLabel)
    }

    @Test
    fun recognizesScheduledTaskAndRequesterFields() {
        val ctx =
            wake(
                targetAgent = "codex",
                reason = "schedule nightly-build",
                fromAgent = "claude",
                messagePreview = "Run nightly CI sweep",
            ).toDisplayContext()

        assertEquals("Scheduled Task Wake", ctx.actionLabel)
        assertEquals("Codex", ctx.targetLabel)
        assertEquals("Claude", ctx.requesterLabel)
        assertEquals("Run nightly CI sweep", ctx.preview)
    }

    @Test
    fun extractsRequesterFromReasonWhenWireFieldAbsent() {
        val ctx =
            wake(
                targetAgent = "human",
                reason = "handoff requested by gemini: approve release cut",
            ).toDisplayContext()

        assertEquals("Agent Handoff Gate", ctx.actionLabel)
        assertEquals("Human (Overseer)", ctx.targetLabel)
        assertEquals("Gemini", ctx.requesterLabel)
        assertEquals("handoff requested by gemini: approve release cut", ctx.preview)
    }

    @Test
    fun formatsTimestampsAndFallsBackGracefully() {
        assertEquals("2026-12-14 13:35 UTC", formatWakeTimestamp("2026-12-14T13:35:34Z"))
        assertEquals("2026-12-14 15:35 +02:00", formatWakeTimestamp("2026-12-14T15:35:00.500+02:00"))
        assertEquals("just now", formatWakeTimestamp("just now"))
        assertEquals("", formatWakeTimestamp("   "))
    }

    @Test
    fun handlesMissingOptionalFields() {
        val ctx =
            wake(
                targetAgent = "custom-worker_2",
                messageId = null,
                reason = null,
                createdAt = "",
            ).toDisplayContext()

        assertEquals("Human Decision Required", ctx.actionLabel)
        assertEquals("Custom Worker 2", ctx.targetLabel)
        assertNull(ctx.requesterLabel)
        assertNull(ctx.scopeLabel)
        assertNull(ctx.messageRef)
        assertEquals("No additional payload.", ctx.preview)
        assertEquals("", ctx.createdAt)
    }
}
