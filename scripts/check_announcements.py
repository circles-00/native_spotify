"""Validate the public announcement feed before publishing it."""

import json
import re
import sys
from datetime import datetime
from pathlib import Path


def require(condition, message):
    if not condition:
        raise ValueError(message)


def unique(pairs):
    result = {}

    for key, value in pairs:
        require(key not in result, f"Duplicate field {key}")
        result[key] = value

    return result


def version(value):
    require(isinstance(value, str) and re.fullmatch(r"[0-9]{1,5}(\.[0-9]{1,5}){2}", value),
            f"Expected major.minor.patch, got {value!r}")
    return tuple(map(int, value.split(".")))


def timestamp(value):
    require(isinstance(value, str) and re.fullmatch(r"[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z", value),
            f"Expected a UTC date ending in Z, got {value!r}")
    date = datetime.strptime(value, "%Y-%m-%dT%H:%M:%SZ")
    require(date.year >= 1970, "Date must be in 1970 or later")
    return date


def check_entry(entry):
    fields = {"id", "revision", "title", "message", "severity", "target", "dismissible", "starts_at", "expires_at"}
    require(isinstance(entry, dict) and entry.keys() <= fields, "Unexpected announcement fields")
    require(re.fullmatch(r"[a-zA-Z0-9_.-]{1,60}", entry["id"]), "Invalid ID")
    require(type(entry["revision"]) is int and 0 < entry["revision"] < 2**32, "Invalid revision")
    require(entry["severity"] in ("info", "warning", "critical"), "Invalid severity")
    require(isinstance(entry.get("dismissible", True), bool), "Expected boolean dismissible")

    for field, limit in (("title", 80), ("message", 200)):
        text = entry[field]
        require(isinstance(text, str) and text.strip() and len(text.encode()) <= limit
                and not re.search(r"[\x00-\x1f\x7f]", text), f"Expected plain {field} up to {limit} UTF-8 bytes")

    start = timestamp(entry.get("starts_at", "1970-01-01T00:00:00Z"))
    require(start < timestamp(entry["expires_at"]), "Expiry must follow start")

    target = entry.get("target", {})
    choices = {"platforms": {"android", "windows", "linux"}, "architectures": {"arm64", "x86_64", "other"}}
    require(isinstance(target, dict) and target.keys() <= choices.keys() | {"min_version", "max_version_exclusive"},
            "Unknown targeting fields")

    for field, allowed in choices.items():
        if field in target:
            values = target[field]
            require(isinstance(values, list) and values and set(values) <= allowed, f"Invalid {field}")

    minimum = version(target.get("min_version", "0.0.0"))

    if "max_version_exclusive" in target:
        require(minimum < version(target["max_version_exclusive"]), "Empty version range")


def check(path):
    data = path.read_bytes()
    require(len(data) <= 65536, "Feed exceeds 64 KiB")
    root = json.loads(data.decode("utf-8"), object_pairs_hook=unique)
    require(isinstance(root, dict) and root.keys() == {"schema_version", "announcements"}
            and type(root["schema_version"]) is int and root["schema_version"] == 1, "Expected schema version 1")
    entries = root["announcements"]
    require(isinstance(entries, list) and len(entries) <= 32, "Expected up to 32 announcements")
    seen = set()

    for index, entry in enumerate(entries, 1):
        try:
            check_entry(entry)
            require(entry["id"] not in seen, "Duplicate ID")
            seen.add(entry["id"])
        except (KeyError, ValueError, TypeError) as error:
            raise ValueError(f"Announcement {index}: {error}") from error

    print(f"Validated {len(entries)} announcements")


if __name__ == "__main__":
    check(Path(sys.argv[1] if len(sys.argv) > 1 else "announcements.json"))
