#!/usr/bin/env python3
"""Verify that an APK contains every selected rooc distribution resource."""

import argparse
from pathlib import Path
from zipfile import ZipFile

from stage_assets import resource_paths


def main():
    """Check selected distribution paths against packaged APK asset entries."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--distribution")
    parser.add_argument("--apk", type=Path, required=True)
    args = parser.parse_args()
    selected = (set(resource_paths(Path(args.distribution)))
                if args.distribution else set())
    with ZipFile(args.apk) as apk:
        packaged = {name.removeprefix("assets/") for name in apk.namelist()
                    if name.startswith("assets/") and not name.endswith("/")}
    missing = selected - {Path(path) for path in packaged}
    if missing:
        parser.error("APK is missing selected resources: " +
                     ", ".join(str(path) for path in sorted(missing)))


if __name__ == "__main__":
    main()
