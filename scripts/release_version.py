#!/usr/bin/env python3
"""Compute the version, tag and Android versionCode for a release channel.

Channels:
  beta    every push to main, published as a GitHub prerelease
  alpha   started by hand from any branch, published as a GitHub prerelease
  stable  started by hand, published as the latest GitHub release

Prereleases are numbered toward the next stable minor version, for example
v0.34.0-beta.3 or v0.34.0-alpha.4. Alpha and beta share one counter per base
version, so every prerelease gets a larger Android versionCode than the one
before it, and the stable release of that base is larger than all of them.
"""

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

STABLE = re.compile(r"v(\d+)\.(\d+)\.(\d+)")
PRERELEASE = re.compile(r"v(\d+)\.(\d+)\.(\d+)-(alpha|beta)\.(\d+)")
CHANNELS = ("alpha", "beta", "stable")
BUMPS = ("patch", "minor", "major")
STABLE_BUILD = 999
MAX_PRERELEASE = 998


def parse_core(text):
    match = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", text.strip())

    if not match:
        raise ValueError(f"Expected major.minor.patch, got {text!r}")

    return tuple(map(int, match.groups()))


def bump(version, kind):
    major, minor, patch = version

    if kind == "major":
        return (major + 1, 0, 0)

    if kind == "minor":
        return (major, minor + 1, 0)

    return (major, minor, patch + 1)


def android_code(core, build):
    major, minor, patch = core

    if not (0 <= major <= 20 and 0 <= minor <= 999 and 0 <= patch <= 99):
        raise ValueError(f"Version {core} does not fit the Android versionCode scheme")

    if not 1 <= build <= STABLE_BUILD:
        raise ValueError(f"Build number {build} is out of range")

    return major * 100_000_000 + minor * 100_000 + patch * 1_000 + build


def text(core):
    return ".".join(map(str, core))


def compute(channel, bump_kind, floor, tags, head_tags):
    if channel not in CHANNELS:
        raise ValueError(f"Unknown channel {channel!r}")

    if bump_kind not in BUMPS:
        raise ValueError(f"Unknown bump {bump_kind!r}")

    stables = sorted(tuple(map(int, m.groups())) for m in map(STABLE.fullmatch, tags) if m)
    prereleases = []

    for tag in tags:
        match = PRERELEASE.fullmatch(tag)

        if match:
            core = tuple(map(int, match.groups()[:3]))
            prereleases.append((core, match.group(4), int(match.group(5)), tag))

    if channel == "stable":
        reused = sorted(
            tuple(map(int, m.groups())) for m in map(STABLE.fullmatch, head_tags) if m
        )

        if reused:
            core = reused[-1]
        else:
            latest = stables[-1] if stables else None
            core = floor if latest is None else max(bump(latest, bump_kind), floor)

        older = [version for version in stables if version < core]
        previous = f"v{text(older[-1])}" if older else ""

        return {
            "version": text(core),
            "core": text(core),
            "tag": f"v{text(core)}",
            "previous": previous,
            "prerelease": "false",
            "channel": channel,
            "android_code": str(android_code(core, STABLE_BUILD)),
        }

    latest = stables[-1] if stables else None
    core = floor if latest is None else max(bump(latest, "minor"), floor)
    same_base = [entry for entry in prereleases if entry[0] == core]
    reused = [entry for entry in same_base if entry[1] == channel and entry[3] in head_tags]

    if reused:
        number = max(entry[2] for entry in reused)
    else:
        number = max((entry[2] for entry in same_base), default=0) + 1

    if number > MAX_PRERELEASE:
        raise ValueError(f"Too many prereleases for {text(core)}: publish a stable release first")

    earlier = [entry for entry in same_base if entry[2] < number]

    if earlier:
        previous = max(earlier, key=lambda entry: entry[2])[3]
    elif latest is not None:
        previous = f"v{text(latest)}"
    else:
        previous = ""

    version = f"{text(core)}-{channel}.{number}"

    return {
        "version": version,
        "core": text(core),
        "tag": f"v{version}",
        "previous": previous,
        "prerelease": "true",
        "channel": channel,
        "android_code": str(android_code(core, number)),
    }


def git_lines(*args):
    output = subprocess.check_output(["git", *args], text=True)

    return [line.strip() for line in output.splitlines() if line.strip()]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--channel", choices=CHANNELS, required=True)
    parser.add_argument("--bump", choices=BUMPS, default="minor", help="stable releases only")
    parser.add_argument("--version-file", default="VERSION")
    args = parser.parse_args()

    floor = parse_core(Path(args.version_file).read_text())
    tags = git_lines("tag", "--list", "v*")
    head_tags = git_lines("tag", "--points-at", "HEAD")
    result = compute(args.channel, args.bump, floor, tags, head_tags)
    lines = [f"{key}={value}" for key, value in result.items()]
    output = os.environ.get("GITHUB_OUTPUT")

    if output:
        with open(output, "a") as handle:
            handle.write("\n".join(lines) + "\n")

    print("\n".join(lines))

    return 0


if __name__ == "__main__":
    sys.exit(main())
