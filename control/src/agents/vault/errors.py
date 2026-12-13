"""Vault errors, worded like Second-Mind's ``Error`` so routes can map them to HTTP."""

from __future__ import annotations

from src.shared.errors import JobError


class VaultError(Exception):
    def __init__(self, message: str, status: int = 400) -> None:
        super().__init__(message)
        self.status = status

    def job_error(self) -> JobError:
        return JobError(str(self), self.status)


def invalid(message: str) -> VaultError:
    return VaultError(message, 400)


def not_found(message: str) -> VaultError:
    return VaultError(message, 404)


def conflict(message: str) -> VaultError:
    return VaultError(message, 409)


def io_error(exc: OSError) -> VaultError:
    if exc.errno is not None and exc.strerror:
        return VaultError(f"{exc.strerror} (os error {exc.errno})", 500)
    return VaultError(str(exc), 500)
