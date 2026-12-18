#!/usr/bin/env python3
"""Stage the native dependency closure of an Android Roo application."""

import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess


SYSTEM_LIBRARIES = {
    "libaaudio.so",
    "libandroid.so",
    "libc.so",
    "libdl.so",
    "libEGL.so",
    "libGLESv1_CM.so",
    "libGLESv2.so",
    "libGLESv3.so",
    "libjnigraphics.so",
    "liblog.so",
    "libm.so",
    "libmediandk.so",
    "libOpenSLES.so",
    "libvulkan.so",
    "libz.so",
}
NEEDED = re.compile(r"Shared library: \[([^\]]+)\]")


def digest(path):
    """Return a binary's SHA-256 digest."""
    checksum = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            checksum.update(chunk)
    return checksum.digest()


def library_info(readelf, path):
    """Read an ELF library's machine type and direct dependencies."""
    result = subprocess.run(
        [str(readelf), "--file-header", "--dynamic", str(path)],
        check=True,
        capture_output=True,
        text=True,
    )
    if not re.search(r"Machine:\s+AArch64\b", result.stdout):
        raise ValueError(f"Not an Android arm64 library: {path}")
    return NEEDED.findall(result.stdout)


def stage_libraries(seeds, search_dirs, output, readelf):
    """Copy every required target library into one APK ABI directory."""
    available = {}
    for directory in search_dirs:
        for path in sorted(directory.glob("*.so")):
            previous = available.setdefault(path.name, path)
            if previous != path and digest(previous) != digest(path):
                raise ValueError(f"Conflicting native libraries: {previous} and {path}")

    pending = list(seeds)
    selected = {}
    while pending:
        path = pending.pop()
        if path.name in selected:
            if digest(selected[path.name]) != digest(path):
                raise ValueError(f"Conflicting native libraries: {selected[path.name]} and {path}")
            continue
        selected[path.name] = path
        for name in library_info(readelf, path):
            if name in SYSTEM_LIBRARIES:
                continue
            dependency = available.get(name)
            if dependency is None:
                raise ValueError(f"Missing Android native dependency {name} required by {path}")
            pending.append(dependency)

    output.mkdir(parents=True, exist_ok=True)
    for path in output.iterdir():
        if path.name not in selected:
            if path.is_dir():
                shutil.rmtree(path)
            else:
                path.unlink()
    for name, path in sorted(selected.items()):
        destination = output / name
        if destination.is_file() and digest(destination) == digest(path):
            continue
        shutil.copy2(path, destination)
    return len(selected)


def main():
    """Read package inputs and stage the arm64 native library set."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-lib-dir", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--search-dir", type=Path, action="append", default=[])
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--readelf", type=Path, required=True)
    args = parser.parse_args()
    game_libraries = sorted(args.game_lib_dir.glob("*.so"))
    if not game_libraries or not args.bridge.is_file():
        parser.error("The game distribution and SDL bridge must be built first")
    seeds = game_libraries + [args.bridge]
    for directory in args.search_dir:
        if not directory.is_dir():
            parser.error(f"Native library directory is missing: {directory}")
    count = stage_libraries(
        seeds,
        [args.game_lib_dir, *args.search_dir],
        args.output,
        args.readelf,
    )
    print(f"Staged {count} Android arm64 native libraries in {args.output}")


if __name__ == "__main__":
    main()
