# Agent-Assistants Documentation

Welcome to the documentation portal for **Agent-Assistants**, a Qt 6 dashboard
over a Python control service that orchestrates LLM coding-agent CLIs
(Claude, Gemini, ChatGPT, and more), with a Ratatui TUI and an optional
Kotlin/Android companion app for remote control over TCP. The knowledge
archive (Second-Mind native port) lands on the same dashboard.

## Where to Start

- [Architecture](ARCHITECTURE.md) — System design and module boundaries (frontend, backend, Android companion)
- [Development](DEVELOPMENT.md) — Local setup, build prerequisites, and workflow
- [Testing](TESTING.md) — How to run unit, integration, and benchmark tests
- [Dependencies](DEPENDENCIES.md) — Third-party library policies and dependency management
- [Roadmap](moon/ROADMAP.md) — Canonical priority order, including the Second-Mind native port
- [Second-Mind merge map](moon/roadmaps/second_mind_merge.md) — feature → screen → lane
- [Lab ADR-001](moon/research/lab/ADR-001-lab-architecture.md) — research-lab architecture
- [Python API (Sphinx)](api/sphinx.md) — knowledge-archive worker reference (after CAS lands)

## Proposals

- [Multi-agent ideas, December 2026](proposals/multi-agent-ideas-2026-12.md) — comparison with CCB and open-maestri; proposal only, no implementation

## Research notes

- [ASP benchmark harness](research/asp-benchmark/README.md) — design and implementation plan for the stitching evaluation harness; unpublished on the product website
