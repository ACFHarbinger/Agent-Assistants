"""Catalog HTTP adapter. Roles/grants are resolved locally, never from request JSON."""

from __future__ import annotations

import re

from src.shared.errors import JobError

_IMAGE = re.compile(r"^/catalog/images/([^/]{1,256})$")
_ADULT_REVIEW = re.compile(r"^/catalog/images/([^/]{1,256})/adult-review$")
_CAST_REF = re.compile(r"^/catalog/cast-refs/([A-Za-z0-9._-]{1,64})$")
_READS = {"/catalog/images": "images", "/catalog/search": "search",
          "/catalog/stats": "stats", "/ingest/tag-vocab": "tag-vocab"}
_ALLOWED = {"query", "q", "source", "artist", "rating", "min_site_score", "limit", "cursor",
            "review_state", "content_tier", "source_site", "site_rating",
            "media_type", "dataset", "subreddit"}


def handle(handler, method, path, query):
    cast_ref = _CAST_REF.fullmatch(path) if method == "GET" else None
    if cast_ref:
        if query:
            raise JobError("unknown catalog query parameter")
        from src.dashboard.cast.catalog_library import image_bytes

        found = image_bytes(cast_ref.group(1))
        if found is None:
            raise JobError("not found", 404)
        body, content_type = found
        handler._send(200, body, content_type)
        return True
    adult = _ADULT_REVIEW.fullmatch(path) if method == "POST" else None
    if adult:
        if query:
            raise JobError("unknown catalog query parameter")
        from src.server.accounts import require_role
        from src.supervise.catalog_adult_review import record_adult_review

        require_role(handler.account)
        body = handler._read_json()
        unknown = set(body) - {"state", "notes"}
        if unknown:
            raise JobError("unknown adult-review field")
        reviewer = ""
        if isinstance(handler.account, dict):
            reviewer = str(handler.account.get("name") or "")
        result = record_adult_review(
            adult.group(1),
            state=body.get("state"),
            notes=body.get("notes", ""),
            reviewer=reviewer or "overseer",
        )
        handler._send(200, result)
        return True
    if method == "GET" and (path in _READS or _IMAGE.fullmatch(path)):
        unknown = set(query) - _ALLOWED - {"tag"}
        if unknown:
            raise JobError("unknown catalog query parameter")
        args = {key: value[-1] for key, value in query.items() if key != "tag"}
        for name in ("limit", "min_site_score"):
            if name in args:
                try:
                    args[name] = int(args[name])
                except ValueError as exc:
                    raise JobError(f"{name} must be an integer") from exc
        if "tag" in query:
            if "query" in args or "q" in args:
                raise JobError("use query/q or repeated tag parameters")
            args["query"] = {"include": query["tag"]}
        match = _IMAGE.fullmatch(path)
        if match:
            args["id"] = match[1]
        operation = "image" if match else _READS[path]
    elif method == "POST" and path in {"/pipeline/query/preview", "/catalog/datasets", "/catalog/search"}:
        args = handler._read_json()
        operation = {"/pipeline/query/preview": "preview", "/catalog/datasets": "dataset",
                     "/catalog/search": "search"}[path]
        if operation == "dataset":
            # Here, not at the top: the server package imports this module while it loads.
            from src.server.accounts import audit, require_grant

            handler.privileged_action = f"POST {path}"
            require_grant(handler.account, "dataset_export")
            audit(handler.account["name"], handler.privileged_action, "attempt")
    else:
        return False
    result = handler.server.catalog_bridge.call(operation, **args)
    if method == "POST" and operation == "search":
        # The existing Search screen predates the canonical GET row schema.
        result["hits"] = [{"image_id": row["id"], "sha256_prefix": row["sha256"][:12],
                           "tags": sorted({tag["tag"] for tag in row["tags"]})}
                          for row in result["hits"]]
        result["total_estimate"] = result["total"]  # Actual catalog count, not a synthetic estimate.
    handler._send(201 if operation == "dataset" else 200, result)
    return True
