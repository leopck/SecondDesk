#!/usr/bin/env python3
"""Download, verify, and stage the engine payloads in engines.lock."""

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import stat
import sys
import tempfile
import urllib.parse
import urllib.request
import zipfile


def parse_args():
    root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lock", type=Path, default=root / "engines.lock")
    parser.add_argument("--dest", type=Path, default=root / "dist" / "windows")
    parser.add_argument("--cache-dir", type=Path, default=default_cache_dir())
    parser.add_argument("--only", help="Stage only the asset with this lock id")
    return parser.parse_args()


def default_cache_dir():
    if os.name == "nt":
        base = Path(os.environ.get("LOCALAPPDATA", Path.home() / "AppData" / "Local"))
    else:
        base = Path(os.environ.get("XDG_CACHE_HOME", Path.home() / ".cache"))
    return base / "SecondDesk" / "engine-downloads"


def load_assets(lock_path, only):
    with lock_path.open("r", encoding="utf-8") as source:
        lock = json.load(source)
    if lock.get("schema") != 1:
        raise ValueError(f"Unsupported lock schema in {lock_path}")
    assets = lock.get("assets")
    if not isinstance(assets, list) or not assets:
        raise ValueError("The lock must contain at least one asset")
    required = {"id", "repository", "release", "asset", "sha256", "kind", "destination"}
    ids = set()
    selected = []
    for asset in assets:
        missing = required - asset.keys()
        if missing:
            raise ValueError(f"Lock asset is missing fields: {', '.join(sorted(missing))}")
        if asset["id"] in ids:
            raise ValueError(f"Duplicate lock id: {asset['id']}")
        ids.add(asset["id"])
        if len(asset["sha256"]) != 64 or any(c not in "0123456789abcdefABCDEF" for c in asset["sha256"]):
            raise ValueError(f"Invalid SHA-256 for {asset['id']}")
        if asset["kind"] not in {"file", "moonlight"}:
            raise ValueError(f"Unsupported kind for {asset['id']}: {asset['kind']}")
        destination = PurePosixPath(asset["destination"])
        if destination.is_absolute() or ".." in destination.parts:
            raise ValueError(f"Unsafe destination for {asset['id']}")
        if only is None or asset["id"] == only:
            selected.append(asset)
    if only is not None and not selected:
        raise ValueError(f"Unknown lock id: {only}")
    return selected


def remove_file(path):
    try:
        path.unlink()
    except FileNotFoundError:
        pass


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def cached_asset(asset, cache_dir):
    cache_path = cache_dir / asset["repository"] / asset["release"] / asset["asset"]
    if cache_path.is_file():
        return cache_path
    cache_path.parent.mkdir(parents=True, exist_ok=True)
    url = "https://github.com/{}/releases/download/{}/{}".format(
        asset["repository"],
        urllib.parse.quote(asset["release"], safe=""),
        urllib.parse.quote(asset["asset"], safe=""),
    )
    partial = cache_path.with_name(cache_path.name + ".part")
    request = urllib.request.Request(url, headers={"User-Agent": "SecondDesk-Engine-Stager/1"})
    print(f"Downloading {asset['id']} from {url}", flush=True)
    try:
        with urllib.request.urlopen(request, timeout=120) as response, partial.open("wb") as output:
            shutil.copyfileobj(response, output, length=1024 * 1024)
        partial.replace(cache_path)
    finally:
        remove_file(partial)
    return cache_path


def verify_asset(asset, path):
    actual = sha256(path)
    expected = asset["sha256"].lower()
    if actual != expected:
        raise ValueError(f"SHA-256 mismatch for {asset['id']}: expected {expected}, got {actual}")
    print(f"Verified {asset['asset']}: {actual}", flush=True)


def checked_member_path(info):
    path = PurePosixPath(info.filename)
    mode = info.external_attr >> 16
    if path.is_absolute() or ".." in path.parts or stat.S_ISLNK(mode):
        raise ValueError(f"Unsafe ZIP member: {info.filename}")
    return path


def stage_moonlight(archive, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=destination.name + ".", dir=destination.parent) as temporary:
        output = Path(temporary) / "payload"
        output.mkdir()
        with zipfile.ZipFile(archive) as bundle:
            members = [(info, checked_member_path(info)) for info in bundle.infolist() if not info.is_dir()]
            executables = [path for _, path in members if path.name.lower() == "moonlight.exe"]
            if len(executables) != 1:
                raise ValueError(f"Expected one Moonlight.exe in {archive}, found {len(executables)}")
            archive_root = executables[0].parent
            for info, path in members:
                try:
                    relative = path.relative_to(archive_root)
                except ValueError as error:
                    raise ValueError(f"Moonlight archive has files outside {archive_root}: {path}") from error
                if relative.name.lower() == "portable.dat":
                    continue
                target = output.joinpath(*relative.parts)
                target.parent.mkdir(parents=True, exist_ok=True)
                with bundle.open(info) as source, target.open("xb") as extracted:
                    shutil.copyfileobj(source, extracted, length=1024 * 1024)
        if not (output / "Moonlight.exe").is_file():
            raise ValueError(f"Staged Moonlight.exe is missing from {output}")
        if any(path.name.lower() == "portable.dat" for path in output.rglob("*")):
            raise ValueError("Staged Moonlight contains portable.dat")
        if destination.exists():
            shutil.rmtree(destination)
        output.replace(destination)
    print(f"Staged Moonlight at {destination} without portable.dat", flush=True)


def stage_file(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_name(destination.name + ".part")
    try:
        shutil.copyfile(source, temporary)
        temporary.replace(destination)
    finally:
        remove_file(temporary)
    print(f"Staged {destination}", flush=True)


def main():
    args = parse_args()
    destination_root = args.dest.resolve()
    assets = load_assets(args.lock.resolve(), args.only)
    verified = []
    for asset in assets:
        path = cached_asset(asset, args.cache_dir.resolve())
        verify_asset(asset, path)
        verified.append((asset, path))
    for asset, path in verified:
        destination = destination_root.joinpath(*PurePosixPath(asset["destination"]).parts)
        if asset["kind"] == "moonlight":
            stage_moonlight(path, destination)
        else:
            stage_file(path, destination)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, zipfile.BadZipFile, json.JSONDecodeError) as error:
        print(f"error: {error}", file=sys.stderr)
        sys.exit(1)
