"""Errors the planner / review services raise. Routes map them to ``JobError``."""

from __future__ import annotations

from src.shared.errors import JobError

_STATUS = {
    "invalid": 400,
    "not_found": 404,
    "constraint": 409,
    "recurrence": 400,
}


class KnowledgeError(Exception):
    def __init__(self, kind: str, message: str) -> None:
        super().__init__(message)
        self.kind = kind
        self.message = message

    def job_error(self) -> JobError:
        return JobError(self.message, _STATUS.get(self.kind, 400))


def invalid(message: str) -> KnowledgeError:
    return KnowledgeError("invalid", message)


def not_found(message: str) -> KnowledgeError:
    return KnowledgeError("not_found", message)


def constraint(message: str) -> KnowledgeError:
    return KnowledgeError("constraint", message)
