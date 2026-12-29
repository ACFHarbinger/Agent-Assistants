"""Kimi Code config.toml parsing and OAuth token storage/refresh (kimi_auth.rs)."""

from __future__ import annotations

import json
import os
import urllib.parse
from dataclasses import dataclass
from pathlib import Path

from src.agents.providers import values as v
from src.agents.providers.deps import Deps, HttpRequest, TransportError
from src.agents.store.text import trim

DEFAULT_GLOBAL_BASE_URL = "https://api.kimi.ai/coding/v1"
DEFAULT_CN_BASE_URL = "https://api.kimi.com/coding/v1"
DEFAULT_GLOBAL_OAUTH_HOST = "https://auth.kimi.ai"
DEFAULT_CN_OAUTH_HOST = "https://auth.kimi.com"
KIMI_OAUTH_CLIENT_ID = "17e5f671-d194-4dfb-9706-5516cb48c098"
USER_AGENT = "kimi-code-cli/2.3.0"


@dataclass
class KimiProviderConfig:
    base_url: str | None = None
    oauth_key: str | None = None
    oauth_host: str | None = None
    api_key: str | None = None


def _unquote(raw: str) -> str | None:
    t = trim(raw)
    if len(t) >= 2 and t[0] == t[-1] and t[0] in "\"'":
        inner = trim(t[1:-1])
        return inner or None
    return None


_PROVIDER = ('providers."managed:kimi-code"', "providers.'managed:kimi-code'")
_OAUTH = ('providers."managed:kimi-code".oauth', "providers.'managed:kimi-code'.oauth")


def parse_kimi_config_toml(raw: str) -> KimiProviderConfig:
    """The few keys ``/usage`` needs, read line by line as the Rust adapter does."""
    section = ""
    cfg = KimiProviderConfig()
    for line in (trim(part) for part in v.rust_lines(raw)):
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]") and len(line) >= 2:
            section = trim(line[1:-1])
            continue
        key, sep, rest = line.partition("=")
        if not sep:
            continue
        value = _unquote(rest)
        if value is None:
            continue
        key = trim(key)
        if section in _PROVIDER and key == "base_url":
            cfg.base_url = value
        elif section in _PROVIDER and key == "api_key":
            cfg.api_key = value
        elif section in _OAUTH and key == "key":
            cfg.oauth_key = value
        elif section in _OAUTH and key == "oauth_host":
            cfg.oauth_host = value
    return cfg


def resolve_token_storage_name(oauth_key: str | None) -> str | None:
    key = trim(oauth_key if oauth_key is not None else "oauth/kimi-code")
    if key in ("kimi-code", "oauth/kimi-code"):
        return "kimi-code"
    stem = key.removeprefix("oauth/")
    return stem if stem and "/" not in stem and not stem.startswith(".") else None


def find_credential_file(home: Path, oauth_key: str | None) -> Path | None:
    creds = home / "credentials"
    stem = resolve_token_storage_name(oauth_key)
    if stem is not None and (creds / f"{stem}.json").is_file():
        return creds / f"{stem}.json"
    if (creds / "kimi-code.json").is_file():
        return creds / "kimi-code.json"
    try:
        entries = list(os.scandir(creds))
    except OSError:
        return None
    candidates = []
    for entry in entries:
        path = Path(entry.path)
        if v.extension(path) != "json":
            continue
        try:
            if not entry.is_file():
                continue
            modified = entry.stat().st_mtime_ns
        except OSError:
            continue
        candidates.append((modified, path))
    candidates.sort(key=lambda item: item[0], reverse=True)
    return candidates[0][1] if candidates else None


def resolve_base_urls(deps: Deps, home: Path, cfg: KimiProviderConfig) -> list[str]:
    for candidate in (deps.var("KIMI_CODE_BASE_URL"), cfg.base_url):
        if candidate is None:
            continue
        trimmed = trim(candidate).rstrip("/")
        if trimmed:
            return [trimmed]
    if cfg.oauth_host is not None:
        cn_first = "kimi.com" in cfg.oauth_host
    else:
        try:
            region = (home / "region").read_bytes().decode("utf-8")
            cn_first = v.eq_ascii(trim(region), "mainland-cn")
        except (OSError, UnicodeDecodeError):
            cn_first = False
    if cn_first:
        return [DEFAULT_CN_BASE_URL, DEFAULT_GLOBAL_BASE_URL]
    return [DEFAULT_GLOBAL_BASE_URL, DEFAULT_CN_BASE_URL]


def resolve_oauth_host(deps: Deps, cfg: KimiProviderConfig, base_url: str) -> str:
    for candidate in (deps.var("KIMI_CODE_OAUTH_HOST"), deps.var("KIMI_OAUTH_HOST"), cfg.oauth_host):
        if candidate is None:
            continue
        trimmed = trim(candidate).rstrip("/")
        if trimmed:
            return trimmed
    return DEFAULT_CN_OAUTH_HOST if "kimi.com" in base_url else DEFAULT_GLOBAL_OAUTH_HOST


# ---------------------------------------------------------------------------- stored token


@dataclass
class KimiStoredToken:
    access_token: str = ""
    refresh_token: str = ""
    expires_at: int = 0
    scope: str = ""
    token_type: str = "Bearer"
    expires_in: int = 0

    @classmethod
    def parse(cls, raw: str) -> KimiStoredToken:
        value = v.loads(raw)
        if not isinstance(value, dict):
            raise ValueError("invalid type: expected struct KimiStoredToken")  # noqa: TRY004
        out = cls()
        for key in ("access_token", "refresh_token", "scope", "token_type"):
            if key in value:
                if not isinstance(value[key], str):
                    raise ValueError(f"invalid type for {key}: expected a string")
                setattr(out, key, value[key])
        for key in ("expires_at", "expires_in"):
            if key in value:
                number = v.as_i64(value[key])
                if number is None:
                    raise ValueError(f"invalid type for {key}: expected i64")
                setattr(out, key, number)
        return out

    def to_json(self) -> dict:
        return {"access_token": self.access_token, "refresh_token": self.refresh_token,
                "expires_at": self.expires_at, "scope": self.scope,
                "token_type": self.token_type, "expires_in": self.expires_in}


def save_refreshed_token(path: Path, token: KimiStoredToken) -> None:
    """Best effort, as Rust: a 0600 temp, fsynced, renamed over the credential file.

    The temp is created already 0600 so the secret is never written into a
    world-readable file. A failed write or replace leaves the previous file.
    """
    tmp = path.with_name(f"{v.file_stem(path)}.json.tmp.{os.getpid()}")  # with_extension
    data = (json.dumps(token.to_json(), indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    fd = -1
    try:
        fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC | os.O_CLOEXEC, 0o600)
        os.fchmod(fd, 0o600)
        view = memoryview(data)
        while view:
            written = os.write(fd, view)
            if written <= 0:
                raise OSError("short write of refreshed token")
            view = view[written:]
        os.fsync(fd)
    except OSError:
        if fd >= 0:
            try:
                os.close(fd)
            except OSError:
                pass
            fd = -1
        try:
            tmp.unlink()
        except OSError:
            pass
        return
    try:
        os.close(fd)
    except OSError:
        try:
            tmp.unlink()
        except OSError:
            pass
        return
    try:
        os.replace(tmp, path)
    except OSError:
        try:
            tmp.unlink()
        except OSError:
            pass
        return


def refresh_oauth_token(deps: Deps, oauth_host: str, refresh_token: str) -> KimiStoredToken:
    from src.agents.providers.quota.kimi import KimiError

    url = f"{oauth_host.rstrip('/')}/api/oauth/token"
    body = urllib.parse.urlencode({"client_id": KIMI_OAUTH_CLIENT_ID, "grant_type": "refresh_token",
                                   "refresh_token": refresh_token}).encode()
    try:
        response = deps.transport(HttpRequest("POST", url, {
            "Accept": "application/json", "Content-Type": "application/x-www-form-urlencoded",
            "User-Agent": USER_AGENT, "X-Msh-Platform": "kimi_cli"}, body, 8.0))
    except TransportError as err:
        raise KimiError(f"Kimi OAuth token refresh failed: {err}") from err
    if not response.ok:
        if response.status in (401, 403):
            raise KimiError("Kimi Code OAuth session expired or was revoked; run `kimi login` "
                            "to re-authenticate")
        raise KimiError(f"Kimi OAuth token refresh returned HTTP {v.status_text(response.status)}")
    try:
        payload = response.json()
    except (ValueError, UnicodeDecodeError) as err:
        raise KimiError(f"Unexpected Kimi OAuth refresh response: {err}") from err
    access = v.trimmed_str(payload, "access_token")
    if access is None:
        raise KimiError("Kimi OAuth refresh response missing access_token")
    next_refresh = v.trimmed_str(payload, "refresh_token") or refresh_token
    raw_in = v.get(payload, "expires_in")
    expires_in = v.as_i64(raw_in)
    if expires_in is None and v.as_f64(raw_in) is not None:
        expires_in = v.to_i64(v.as_f64(raw_in))
    if expires_in is None or expires_in <= 0:
        expires_in = 900
    return KimiStoredToken(
        access_token=access, refresh_token=next_refresh, expires_at=deps.now() + expires_in,
        scope=v.as_str(v.get(payload, "scope")) or "",
        token_type=v.as_str(v.get(payload, "token_type")) or "Bearer", expires_in=expires_in)
