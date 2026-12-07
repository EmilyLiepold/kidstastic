#!/usr/bin/env python3
"""Validate and package an already-built Family Pager release."""

import argparse
from functools import reduce
import hashlib
from importlib.metadata import version as package_version
import json
from operator import xor
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import struct
import subprocess
import tarfile
import tempfile

TARGET = "tlora-pager-family"
UPSTREAM = "https://github.com/meshtastic/firmware.git"
FLASH_SIZE = 16 * 1024 * 1024
PARTITION_TABLE = 0x8000
PARTITION_TABLE_SIZE = 0xC00
APP_UPDATE_OFFSET = 0x10000
ESP32S3_CHIP_ID = 9
TAG = re.compile(r"v[0-9]+\.[0-9]+\.[0-9]+(?:[.-][A-Za-z0-9][A-Za-z0-9._-]*)?")
VERSION = re.compile(r"[0-9]+\.[0-9]+\.[0-9]+\.[0-9a-f]{7,40}")
COMMIT = re.compile(r"[0-9a-f]{40}")
SHA256 = re.compile(r"[0-9a-f]{64}")
REPO = Path(__file__).resolve().parent.parent
PATCH = Path("patches/tlora-pager-family.patch")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def md5(data):
    return hashlib.md5(data, usedforsecurity=False).hexdigest()


def digest_file(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def git(checkout, *args, env=None):
    return subprocess.check_output(["git", "-C", str(checkout), *args], env=env)


def esp_image_end(image, label):
    """Validate the ESP32-S3 image header, segments, checksum and digest."""
    require(len(image) >= 24 and image[0] == 0xE9, f"{label}: invalid ESP image header")
    require(1 <= image[1] <= 16 and image[23] == 1, f"{label}: invalid segment count or missing SHA-256")
    require(struct.unpack_from("<H", image, 12)[0] == ESP32S3_CHIP_ID, f"{label}: wrong chip ID")
    require(image[3] >> 4 == 4, f"{label}: expected 16 MB flash")

    checksum = 0xEF
    position = 24
    for _ in range(image[1]):
        require(position + 8 <= len(image), f"{label}: truncated segment header")
        _, size = struct.unpack_from("<II", image, position)
        position += 8
        require(size <= len(image) - position and size % 4 == 0, f"{label}: invalid segment length")
        checksum = reduce(xor, image[position : position + size], checksum)
        position += size

    checksum_end = (position + 16) & ~15
    digest_end = checksum_end + 32
    require(len(image) >= digest_end, f"{label}: truncated checksum or SHA-256")
    require(not any(image[position : checksum_end - 1]), f"{label}: invalid checksum padding")
    require(image[checksum_end - 1] == checksum, f"{label}: bad ESP checksum")
    require(hashlib.sha256(image[:checksum_end]).digest() == image[checksum_end:digest_end], f"{label}: bad ESP SHA-256")
    return digest_end


def read_partitions(factory, manifest):
    table = factory[PARTITION_TABLE : PARTITION_TABLE + PARTITION_TABLE_SIZE]
    entries = {}
    for position in range(0, len(table), 32):
        record = table[position : position + 32]
        if record[:2] == b"\xeb\xeb":
            require(record[2:16] == b"\xff" * 14 and md5(table[:position]) == record[16:].hex(),
                    "Factory image: bad partition table checksum")
            break
        magic, kind, subtype, offset, size, raw_name, _ = struct.unpack("<HBBII16sI", record)
        name = raw_name.split(b"\0", 1)[0].decode("ascii")
        require(magic == 0x50AA and name and name not in entries, "Factory image: invalid partition entry")
        require(size and offset >= PARTITION_TABLE + 0x1000 and offset + size <= FLASH_SIZE,
                f"Factory image: {name} partition outside flash")
        entries[name] = (kind, subtype, offset, size)
    else:
        raise ValueError("Factory image: missing partition table checksum")

    bounds = sorted((offset, offset + size) for _, _, offset, size in entries.values())
    require(all(previous[1] <= following[0] for previous, following in zip(bounds, bounds[1:])),
            "Factory image: overlapping partitions")
    reported = {
        partition["name"]: ({"app": 0, "data": 1}[partition["type"]], int(partition["offset"], 0), int(partition["size"], 0))
        for partition in manifest["part"]
    }
    require(len(reported) == len(manifest["part"]), "Manifest contains duplicate partition names")
    require(reported == {name: (kind, offset, size) for name, (kind, _, offset, size) in entries.items()},
            "Factory partitions do not match the manifest")
    for name, key in {"app0": (0, 0x10), "app1": (0, 0x11), "spiffs": (1, 0x82)}.items():
        require(name in entries and entries[name][:2] == key, f"Factory image: missing or wrong {name} partition")
    return entries


def artifact_names(version, target=TARGET):
    require(VERSION.fullmatch(version), f"Unexpected upstream firmware version {version!r}")
    basename = f"firmware-{target}-{version}"
    return f"{basename}.bin", f"{basename}.factory.bin", f"littlefs-{target}-{version}.bin", f"{basename}.mt.json"


def validate_firmware(directory, manifest, target=TARGET):
    require((manifest["platformioTarget"], manifest["mcu"], manifest["hwModel"], manifest["hwModelSlug"])
            == (target, "esp32s3", 103, "T_LORA_PAGER"), "Manifest targets a different board")
    require(manifest["repo"].lower() == "meshtastic/firmware", "Manifest names a different upstream repository")
    app_name, factory_name, filesystem_name, _ = artifact_names(manifest["version"], target)
    artifact_records = {file["name"]: file for file in manifest["files"]}
    require(len(artifact_records) == len(manifest["files"]), "Manifest contains duplicate file names")
    for name in (app_name, factory_name, filesystem_name):
        data = (directory / name).read_bytes()
        record = artifact_records[name]
        require(len(data) == record["bytes"] and md5(data) == record["md5"], f"{name}: does not match the build manifest")

    app = (directory / app_name).read_bytes()
    factory = (directory / factory_name).read_bytes()
    require(esp_image_end(app, app_name) == len(app), "Application contains trailing or incomplete image data")
    require(target.encode() + b"\0" in app and manifest["version"].encode() + b"\0" in app,
            "Application is missing the expected build target or version")
    require(PARTITION_TABLE + PARTITION_TABLE_SIZE < len(factory) <= FLASH_SIZE, "Factory image is incomplete or too large")
    require(esp_image_end(factory, "Factory bootloader") <= PARTITION_TABLE, "Bootloader overlaps the partition table")
    entries = read_partitions(factory, manifest)
    _, _, app_offset, app_size = entries["app0"]
    require(app_offset == APP_UPDATE_OFFSET, "Unexpected app0 address for the Pager update image")
    require(len(app) <= app_size and factory[app_offset : app_offset + len(app)] == app,
            "Factory app differs from the standalone application")
    require(all(byte == 0xFF for byte in factory[app_offset + len(app) :]), "Factory image contains unexpected trailing data")
    _, _, _, filesystem_size = entries["spiffs"]
    filesystem = directory / filesystem_name
    require(artifact_records[app_name].get("part_name") == "app0" and
            artifact_records[filesystem_name].get("part_name") == "spiffs", "Manifest names wrong flash partitions")
    with filesystem.open("rb") as stream:
        require(filesystem.stat().st_size == filesystem_size and b"littlefs" in stream.read(4096),
                "LittleFS image does not match the partition size or format")


def source_provenance(checkout, tag):
    require(TAG.fullmatch(tag), f"Invalid Meshtastic release tag {tag!r}")
    head = git(checkout, "rev-parse", "HEAD").decode().strip()
    tagged = git(checkout, "rev-parse", f"refs/tags/{tag}^{{commit}}").decode().strip()
    require(head == tagged and COMMIT.fullmatch(head), "Checkout is not at the requested release tag")
    patch_path = REPO / PATCH
    with tempfile.TemporaryDirectory(prefix="family-pager-index-") as index_dir:
        env = {**os.environ, "GIT_INDEX_FILE": str(Path(index_dir) / "index")}
        git(checkout, "read-tree", head, env=env)
        git(checkout, "apply", "--cached", str(patch_path), env=env)
        expected_tree = git(checkout, "write-tree", env=env)
    require(git(checkout, "write-tree") == expected_tree and not git(checkout, "diff", "--name-only", "--ignore-submodules=none"),
            "Checkout contains changes outside the release patch or unstaged tracked files")

    submodules = {}
    for line in git(checkout, "submodule", "status", "--recursive").decode().splitlines():
        match = re.fullmatch(r" ([0-9a-f]{40}) (.+?)(?: \(.*\))?", line)
        require(match, "Submodule must be initialized at its pinned commit: " + line)
        commit, submodule = match.groups()
        submodules[submodule] = commit

    return {
        "upstream_repository": UPSTREAM,
        "upstream_tag": tag,
        "upstream_commit": head,
        "submodules": submodules,
        "patch_sha256": digest_file(patch_path),
        "platformio_version": package_version("platformio"),
    }


def write_source_archive(checkout, path):
    # Git's tracked inventory excludes build outputs and preserves recursively pinned submodule sources.
    tracked = git(checkout, "ls-files", "--cached", "--recurse-submodules", "-z").split(b"\0")
    with tarfile.open(path, "w:gz") as archive:
        for raw in filter(None, tracked):
            name = os.fsdecode(raw)
            archive.add(checkout / name, arcname=f"firmware/{name}", recursive=False)
        build_files = [PATCH, Path("scripts/build.sh"), Path("scripts/package.py"), Path("requirements.txt"), Path("LICENSE"),
                       Path("README.md")]
        for folder in ("tests", ".github/workflows"):
            build_files.extend(path.relative_to(REPO) for path in (REPO / folder).rglob("*")
                               if path.is_file() and path.suffix in {".cpp", ".h", ".md", ".py", ".sh", ".yaml", ".yml"})
        for rel in sorted(set(build_files)):
            archive.add(REPO / rel, arcname=f"family-pager-build/{rel}", recursive=False)


def format_sums(directory, names):
    return "".join(f"{digest_file(directory / name)}  {name}\n" for name in sorted(names))


def verify(directory):
    provenance = json.loads((directory / "BUILD-PROVENANCE.json").read_text())
    tag = provenance["upstream_tag"]
    commit = provenance["upstream_commit"]
    require(provenance["upstream_repository"] == UPSTREAM and TAG.fullmatch(tag) and COMMIT.fullmatch(commit)
            and SHA256.fullmatch(provenance["patch_sha256"]), "Invalid upstream or patch provenance")
    require(all(COMMIT.fullmatch(value) for value in provenance["submodules"].values()), "Invalid submodule commit")
    version = provenance["firmware_version"]
    names = artifact_names(version)
    require(version.rsplit(".", 1)[0] == re.match(r"v([0-9]+\.[0-9]+\.[0-9]+)", tag).group(1)
            and commit.startswith(version.rsplit(".", 1)[1]), "Firmware version does not match tagged upstream commit")
    manifest = json.loads((directory / names[-1]).read_text())
    require(manifest["version"] == version and manifest["build_epoch"] == provenance["build_epoch"], "Build provenance mismatch")
    require(provenance["platformio_target"] == TARGET, "Build provenance targets a different board")
    require({file["name"] for file in manifest["files"]} == set(names[:-1]), "Manifest lists missing or extraneous artifacts")
    validate_firmware(directory, manifest)

    source_name = f"family-pager-{tag}-source.tar.gz"
    expected = {*names, source_name, "BUILD-PROVENANCE.json"}
    require({entry.name for entry in directory.iterdir()} == expected | {"SHA256SUMS"},
            "Package contains missing or extra files")
    require((directory / "SHA256SUMS").read_text() == format_sums(directory, expected), "Package SHA-256 mismatch")

    with tarfile.open(directory / source_name, "r:gz") as archive:
        members = archive.getmembers()
        for member in members:
            path = PurePosixPath(member.name)
            require(not path.is_absolute() and ".." not in path.parts and path.parts[0] in {"firmware", "family-pager-build"},
                    "Invalid source archive path")
        source_patch = archive.extractfile(f"family-pager-build/{PATCH}").read()
        require(hashlib.sha256(source_patch).hexdigest() == provenance["patch_sha256"], "Source archive patch differs from provenance")
        paths = {member.name for member in members}
        require({"firmware/LICENSE", "firmware/platformio.ini", "firmware/src/graphics/PagerFamilyUI.cpp"} <= paths,
                "Source archive is missing firmware inputs")
        for submodule in provenance["submodules"]:
            require(any(path.startswith(f"firmware/{submodule}/") for path in paths), f"Source archive is missing {submodule}")
    print(f"Verified {tag} for LilyGO T-LoRa Pager, upstream {commit}")


def verify_images(build_dir, target):
    candidates = list(build_dir.glob(f"firmware-{target}-*.mt.json"))
    require(len(candidates) == 1, f"Expected one {target} build manifest in {build_dir}")
    manifest = json.loads(candidates[0].read_text())
    names = artifact_names(manifest["version"], target)
    require(candidates[0].name == names[-1], "Build manifest filename differs from its version")
    validate_firmware(build_dir, manifest, target)
    return manifest, names


def pack(tag, checkout, build_dir, output):
    provenance = source_provenance(checkout, tag)
    manifest, names = verify_images(build_dir, TARGET)
    provenance.update(firmware_version=manifest["version"], platformio_target=TARGET, build_epoch=manifest["build_epoch"])
    source_name = f"family-pager-{tag}-source.tar.gz"
    require(not output.exists() or (output.is_dir() and not any(output.iterdir())), "Output directory must be empty")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".family-pager-package-", dir=output.parent) as temp:
        staged = Path(temp) / "release"
        staged.mkdir()
        for name in names[:-1]:
            shutil.copyfile(build_dir / name, staged / name)
        manifest["files"] = [file for file in manifest["files"] if file["name"] in names[:-1]]
        (staged / names[-1]).write_text(json.dumps(manifest, indent=2) + "\n")
        (staged / "BUILD-PROVENANCE.json").write_text(json.dumps(provenance, indent=2, sort_keys=True) + "\n")
        write_source_archive(checkout, staged / source_name)
        (staged / "SHA256SUMS").write_text(format_sums(staged, {*names, source_name, "BUILD-PROVENANCE.json"}))
        verify(staged)
        staged.rename(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    pack_args = commands.add_parser("pack")
    pack_args.add_argument("tag")
    pack_args.add_argument("checkout", type=Path)
    pack_args.add_argument("build_dir", type=Path)
    pack_args.add_argument("output", type=Path)
    verify_args = commands.add_parser("verify")
    verify_args.add_argument("output", type=Path)
    images_args = commands.add_parser("verify-images", help="Check a local Pager target's app, factory image and filesystem")
    images_args.add_argument("target", choices=(TARGET, "tlora-pager"))
    images_args.add_argument("build_dir", type=Path)
    args = parser.parse_args()
    try:
        if args.command == "pack":
            pack(args.tag, args.checkout.resolve(), args.build_dir.resolve(), args.output.resolve())
        elif args.command == "verify-images":
            verify_images(args.build_dir.resolve(), args.target)
            print(f"Verified images for {args.target}")
        else:
            verify(args.output.resolve())
    except (OSError, KeyError, ValueError, TypeError, subprocess.CalledProcessError, tarfile.TarError, struct.error) as error:
        parser.exit(1, f"Error: {error}\n")


if __name__ == "__main__":
    main()
