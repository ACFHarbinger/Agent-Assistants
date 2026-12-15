package com.codingassistants.remotelauncher.viewmodel

import com.codingassistants.remotelauncher.network.ModelConfig
import com.codingassistants.remotelauncher.network.RoleConfig
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class TaskConfigStateTest {
    @Test
    fun addUpdateAndRemoveRoles() {
        val initial = listOf(RoleConfig("Planner", ModelConfig("openai", "gpt-4o")))
        val added = addRoleConfig(initial)
        assertEquals(2, added.size)
        assertEquals("New Role 2", added[1].name)

        val renamed =
            updateRoleConfig(
                added,
                1,
                added[1].copy(
                    name = "Security Auditor",
                    config = added[1].config.copy(provider = "anthropic", model = "claude-sonnet-4-5"),
                ),
            )
        assertEquals("Security Auditor", renamed[1].name)
        assertEquals("anthropic", renamed[1].config.provider)
        assertEquals("claude-sonnet-4-5", renamed[1].config.model)

        val removed = removeRoleConfig(renamed, 0)
        assertEquals(1, removed.size)
        assertEquals("Security Auditor", removed[0].name)
    }

    @Test
    fun assignAndClearWorkspaceResourcesOnRole() {
        val base = RoleConfig("Developer", ModelConfig("google", "gemini-2.5-pro"))
        val withPrompt = assignRoleResource(base, AgentResourceKind.PROMPT, ".agent/prompts/dev.md")
        val withRule = assignRoleResource(withPrompt, AgentResourceKind.RULE, ".agent/rules/style.md")
        val withWorkflow = assignRoleResource(withRule, AgentResourceKind.WORKFLOW, ".agent/workflows/ship.md")
        val withSkill = assignRoleResource(withWorkflow, AgentResourceKind.SKILL, ".agent/skills/tdd.md")

        assertEquals(".agent/prompts/dev.md", withSkill.config.prompt_file)
        assertEquals(".agent/rules/style.md", withSkill.config.rule_file)
        assertEquals(".agent/workflows/ship.md", withSkill.config.workflow_file)
        assertEquals(".agent/skills/tdd.md", withSkill.config.skill_file)

        val clearedRule = assignRoleResource(withSkill, AgentResourceKind.RULE, null)
        assertNull(clearedRule.config.rule_file)
        assertEquals(".agent/prompts/dev.md", clearedRule.config.prompt_file)
    }

    @Test
    fun validatesNonEmptyRoleNameProviderAndModel() {
        val valid = RoleConfig("Reviewer", ModelConfig("openai", "gpt-4o"))
        val blankName = valid.copy(name = "   ")
        val blankModel = valid.copy(config = valid.config.copy(model = ""))

        assertTrue(isRoleConfigValid(valid))
        assertFalse(isRoleConfigValid(blankName))
        assertFalse(isRoleConfigValid(blankModel))

        assertTrue(areRolesReadyForTask(listOf(valid)))
        assertFalse(areRolesReadyForTask(emptyList()))
        assertFalse(areRolesReadyForTask(listOf(valid, blankName)))
        assertFalse(areRolesReadyForTask(listOf(valid, blankModel)))
    }
}
