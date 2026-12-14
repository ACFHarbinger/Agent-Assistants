package com.codingassistants.remotelauncher.viewmodel

import com.codingassistants.remotelauncher.network.ModelConfig
import com.codingassistants.remotelauncher.network.RoleConfig

enum class AgentResourceKind {
    PROMPT,
    RULE,
    WORKFLOW,
    SKILL,
}

fun addRoleConfig(roles: List<RoleConfig>): List<RoleConfig> =
    roles +
        RoleConfig(
            name = "New Role ${roles.size + 1}",
            config = ModelConfig(provider = "openai", model = "gpt-4o-mini"),
        )

fun updateRoleConfig(
    roles: List<RoleConfig>,
    index: Int,
    role: RoleConfig,
): List<RoleConfig> {
    if (index !in roles.indices) return roles
    return roles.toMutableList().apply { this[index] = role }
}

fun removeRoleConfig(
    roles: List<RoleConfig>,
    index: Int,
): List<RoleConfig> {
    if (index !in roles.indices) return roles
    return roles.toMutableList().apply { removeAt(index) }
}

fun assignRoleResource(
    role: RoleConfig,
    kind: AgentResourceKind,
    path: String?,
): RoleConfig {
    val updatedConfig =
        when (kind) {
            AgentResourceKind.PROMPT -> role.config.copy(prompt_file = path)
            AgentResourceKind.RULE -> role.config.copy(rule_file = path)
            AgentResourceKind.WORKFLOW -> role.config.copy(workflow_file = path)
            AgentResourceKind.SKILL -> role.config.copy(skill_file = path)
        }
    return role.copy(config = updatedConfig)
}

fun isRoleConfigValid(role: RoleConfig): Boolean =
    role.name.isNotBlank() &&
        role.config.provider.isNotBlank() &&
        role.config.model.isNotBlank()

fun areRolesReadyForTask(roles: List<RoleConfig>): Boolean = roles.isNotEmpty() && roles.all { isRoleConfigValid(it) }
