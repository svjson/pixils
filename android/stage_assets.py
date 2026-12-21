#!/usr/bin/env python3
"""Stage rooc distribution resources for Android APK packaging."""

import argparse
import filecmp
import os
import shutil
from pathlib import Path


def resource_paths(distribution):
    """Read the distribution's selected file paths."""
    manifest = distribution / ".rooc-resources"
    if not manifest.is_file():
        raise ValueError(f"rooc resource list is missing: {manifest}")
    content = manifest.read_bytes()
    if content and not content.endswith(b"\0"):
        raise ValueError(f"rooc resource list is malformed: {manifest}")
    names = content[:-1].split(b"\0") if content else []
    paths = []
    for name in names:
        path = Path(os.fsdecode(name))
        if not name or path.is_absolute() or any(part in ("", ".", "..") for part in path.parts):
            raise ValueError(f"Invalid distribution resource path: {path}")
        paths.append(path)
    return paths


def stage(distribution, output):
    """Copy changed resources and remove assets absent from this distribution."""
    paths = resource_paths(distribution) if distribution else []
    selected = set(paths)
    output.mkdir(parents=True, exist_ok=True)
    for path in sorted(output.rglob("*"), reverse=True):
        if path.is_file() or path.is_symlink():
            if path.is_symlink() or path.relative_to(output) not in selected:
                path.unlink()
        elif path.is_dir() and not any(path.iterdir()):
            path.rmdir()
    for path in paths:
        source = distribution / path
        if (source.is_symlink() or not source.is_file()
                or not source.resolve().is_relative_to(distribution.resolve())):
            raise ValueError(f"Distribution resource is missing or not a file: {source}")
        destination = output / path
        if destination.is_file() and filecmp.cmp(source, destination, shallow=False):
            continue
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, destination)


def main():
    """Stage one distribution, or clear assets when no distribution is supplied."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--distribution")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    stage(Path(args.distribution) if args.distribution else None, args.output)


if __name__ == "__main__":
    main()
