"""Check the Android Home and drawer labels in a built APK."""

import sys
from zipfile import ZipFile


def check_mixtape_labels(apk_path):
    with ZipFile(apk_path) as apk:
        code = [apk.read(name) for name in apk.namelist() if name.endswith(".dex")]

    for label in (b"Build a Mixtape", b"Create Mixtape"):
        if any(label in dex for dex in code):
            raise AssertionError(f"Unexpected Home banner label: {label!r}")

    for label in (b"Mixtape Builder", b"Your Mixtapes"):
        if not any(label in dex for dex in code):
            raise AssertionError(f"Missing Mixtape entry point: {label!r}")


if __name__ == "__main__":
    check_mixtape_labels(sys.argv[1])
