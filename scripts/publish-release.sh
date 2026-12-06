#!/usr/bin/env bash
set -euo pipefail

if ! { [[ $# -eq 1 && $1 =~ ^[1-9][0-9]*$ ]] || [[ $# -eq 4 && $1 == --launchpad-config ]]; }; then
    echo "Usage: scripts/publish-release.sh <source-build-run-id>" >&2
    echo "       scripts/publish-release.sh --launchpad-config <owner/repo> <release-tag> <firmware-version>" >&2
    exit 2
fi

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
exec python3 - "$repo_dir" "$@" <<'PY'
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(sys.argv[1])
RUN_ID = sys.argv[2]
GITHUB_REPO = os.environ.get("GITHUB_REPOSITORY", "")
CALLER_EVENT = os.environ.get("GITHUB_EVENT_NAME", "workflow_dispatch")
os.environ["GH_HOST"] = "github.com"
os.environ["GH_PROMPT_DISABLED"] = "1"

BUILD_WORKFLOW = ".github/workflows/build.yml"
TAG_PATTERN = r"v[0-9]+\.[0-9]+\.[0-9]+(?:[.-][A-Za-z0-9][A-Za-z0-9._-]*)?"
COMMIT_PATTERN = r"[0-9a-f]{40}"
REPO_PATTERN = r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+"
VERSION_PATTERN = r"([0-9]+\.[0-9]+\.[0-9]+)\.[0-9a-f]{7,40}"
LAUNCHPAD_ASSET = "launchpad.toml"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def api(path, *, paginate=False, missing_ok=False):
    command = ["gh", "api", "--hostname", "github.com"]
    if paginate:
        command.extend(("--paginate", "--slurp"))
    if missing_ok:
        command.append("--include")
    result = subprocess.run([*command, f"repos/{GITHUB_REPO}/{path}"], capture_output=True, text=True, check=False)
    output = result.stdout
    if missing_ok:
        headers, _, output = output.partition("\n\n")
        status = re.match(r"^HTTP/\S+ ([0-9]{3})(?:\s|$)", headers)
        if result.returncode == 1 and status and status[1] == "404":
            return None
    require(result.returncode == 0, f"GitHub API request failed for {path}: {result.stderr.strip() or 'no response'}")
    if missing_ok:
        require(status and status[1] == "200", f"Unexpected GitHub API response for {path}")
    return json.loads(output)


def source_run():
    run = api(f"actions/runs/{RUN_ID}")
    repo = GITHUB_REPO.lower()
    require(
        run["id"] == int(RUN_ID)
        and run["name"] == "Build Family Pager"
        and run["path"] in {BUILD_WORKFLOW, f"{BUILD_WORKFLOW}@main", f"{BUILD_WORKFLOW}@refs/heads/main"}
        and run["status"] == "completed"
        and run["conclusion"] == "success"
        and run["head_branch"] == "main"
        and run["repository"]["full_name"].lower() == repo
        and run["head_repository"]["full_name"].lower() == repo
        and run["event"] in {"push", "schedule", "workflow_dispatch"},
        f"Run {RUN_ID} is not a trusted, successful main-branch Build Family Pager run",
    )
    require(CALLER_EVENT != "workflow_run" or run["event"] == "schedule", "Automatic publishing requires a scheduled build")
    require(re.fullmatch(COMMIT_PATTERN, run["head_sha"]), "Build run returned an invalid commit")
    require(type(run["run_attempt"]) is int and run["run_attempt"] >= 1, "Build run returned an invalid attempt")
    return run


def find_artifact(run):
    pages = api(f"actions/runs/{RUN_ID}/artifacts?per_page=100", paginate=True)
    attempt = run["run_attempt"]
    suffix = f"-retry-{attempt}" if attempt > 1 and run["event"] != "schedule" else ""
    pattern = re.compile(rf"family-pager-({TAG_PATTERN})-{run['head_sha'][:12]}{suffix}")
    matches = []
    for page in pages:
        for artifact in page["artifacts"]:
            match = pattern.fullmatch(artifact["name"])
            if match and artifact["expired"] is False:
                details = artifact.get("workflow_run")
                if details is not None:
                    require(
                        details["id"] == run["id"]
                        and details["head_sha"] == run["head_sha"]
                        and details["head_branch"] == "main",
                        "Artifact GitHub metadata does not match its build run",
                    )
                matches.append((artifact["name"], match[1]))
    if not matches and CALLER_EVENT == "workflow_run" and run["event"] == "schedule":
        print(f"Scheduled build {RUN_ID} uploaded no eligible artifact. Skipping publication.")
        return None
    require(len(matches) == 1, f"Expected one unexpired firmware artifact for build {RUN_ID}, found {len(matches)}")
    return matches[0]


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def launchpad_config(repo, release_tag, firmware_version):
    require(re.fullmatch(REPO_PATTERN, repo), "Repository must be owner/repo")
    match = re.fullmatch(rf"family-pager-({TAG_PATTERN})-[0-9a-f]{{12}}", release_tag)
    require(match, "Expected a Family Pager release tag")
    version = re.fullmatch(VERSION_PATTERN, firmware_version)
    require(version, "Expected a Meshtastic firmware version with a commit hash")
    require(re.match(r"v([0-9]+\.[0-9]+\.[0-9]+)", match[1])[1] == version[1],
            "Release tag and firmware version differ")
    app = f"firmware-tlora-pager-family-{firmware_version}.bin"
    url = f"https://cors-proxy.espressif.tools/?url=https://github.com/{repo}/releases/download/{release_tag}/{app}"
    return f"""esp_toml_version = 1.0
firmware_images_url = ""
multipart = true
supported_apps = ["Family Pager"]

["Family Pager"]
chipsets = ["ESP32-S3"]
description = "Meshtastic {firmware_version} app update for the LilyGO T-LoRa Pager with the stock partition layout."
image.esp32-s3.parts = ["{url}"]
image.esp32-s3.addresses = ["0x10000"]
"""


def verify_provenance(bundle, upstream_tag, head_sha):
    subprocess.run([sys.executable, str(ROOT / "scripts/package.py"), "verify", str(bundle)], check=True)
    provenance = json.loads((bundle / "BUILD-PROVENANCE.json").read_text())
    require(provenance["upstream_tag"] == upstream_tag, "Artifact name and verified upstream tag differ")

    source = api(f"contents/patches/tlora-pager-family.patch?ref={head_sha}")
    require(source["type"] == "file" and source["encoding"] == "base64", "Build patch source was unavailable")
    patch = base64.b64decode("".join(source["content"].split()), validate=True)
    require(hashlib.sha256(patch).hexdigest() == provenance["patch_sha256"],
            "Artifact patch differs from the patch committed at the build revision")
    return provenance


def release_marker(provenance, build_commit):
    return (
        f"<!-- family-pager upstream={provenance['upstream_commit']} "
        f"patch={provenance['patch_sha256']} build={build_commit} -->"
    )


def release_state(release_tag, provenance, asset_names, source_commit):
    # The list endpoint includes drafts with the publishing token. The by-tag release endpoint only returns published releases.
    pages = api("releases?per_page=100", paginate=True)
    matches = [release for page in pages for release in page if release["tag_name"] == release_tag]
    require(len(matches) <= 1, f"Multiple releases claim {release_tag}")
    tag = api(f"git/ref/tags/{release_tag}", missing_ok=True)
    if tag is not None:
        require(tag["ref"] == f"refs/tags/{release_tag}" and tag["object"]["type"] == "commit",
                f"Release tag {release_tag} is not a lightweight commit tag")
    if not matches:
        # An older build commit can be pre-tagged when the workflow token cannot create its tag.
        require(tag is None or tag["object"]["sha"] == source_commit, f"Tag {release_tag} points to a different commit")
        return False, tag is not None

    release = matches[0]
    require(release["draft"] is False, f"Draft release {release_tag} requires manual review")
    require(tag is not None, f"Published release {release_tag} has no matching commit tag")
    build_commit = tag["object"]["sha"]
    require(re.fullmatch(COMMIT_PATTERN, build_commit) and release_marker(provenance, build_commit) in (release.get("body") or ""),
            f"Published release {release_tag} has conflicting build provenance")
    assets = release["assets"]
    actual_names = {asset["name"] for asset in assets}
    expected_names = set(asset_names)
    require(
        len(assets) == len(actual_names)
        and actual_names in (expected_names, expected_names - {LAUNCHPAD_ASSET})
        and all(asset["state"] == "uploaded" and asset["size"] > 0 for asset in assets),
        f"Published release {release_tag} is missing complete release assets",
    )
    print(f"Release {release_tag} is already published and complete. Skipping publication.")
    return True, True


def assemble_assets(bundle, directory, release_tag, provenance):
    archive = directory / f"{release_tag}.zip"
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED) as zip_file:
        for member in sorted(bundle.iterdir()):
            zip_file.write(member, arcname=member.name)
    version = provenance["firmware_version"]
    app = bundle / f"firmware-tlora-pager-family-{version}.bin"
    launchpad = directory / LAUNCHPAD_ASSET
    launchpad.write_text(launchpad_config(GITHUB_REPO, release_tag, version))
    sums = directory / "SHA256SUMS"
    files = sorted((archive, app, launchpad), key=lambda asset: asset.name)
    sums.write_text("".join(f"{sha256(asset)}  {asset.name}\n" for asset in files))
    return archive, app, launchpad, sums


def publish(bundle, directory, run, provenance):
    upstream_tag = provenance["upstream_tag"]
    release_tag = f"family-pager-{upstream_tag}-{provenance['patch_sha256'][:12]}"
    app = f"firmware-tlora-pager-family-{provenance['firmware_version']}.bin"
    asset_names = (f"{release_tag}.zip", app, LAUNCHPAD_ASSET, "SHA256SUMS")
    published, tag_exists = release_state(release_tag, provenance, asset_names, run["head_sha"])
    if published:
        return

    archive, app_file, launchpad, sums = assemble_assets(bundle, directory, release_tag, provenance)
    notes = directory / "RELEASE-NOTES.md"
    notes.write_text(
        f"Family Pager for the LilyGO T-LoRa Pager, built from Meshtastic {upstream_tag}.\n\n"
        "- **Full bundle** includes the factory image, app, LittleFS, manifest, and patched source.\n"
        "- **App update** is for an existing Meshtastic install with the stock Pager partition layout.\n"
        "- **launchpad.toml** configures Espressif ESP Launchpad to flash the app update.\n"
        "- **SHA256SUMS** verifies the ZIP, standalone app and Launchpad config. The ZIP includes checksums for its contents.\n\n"
        "The build passed host tests and image verification. Testing on physical Pager hardware is pending.\n\n"
        f"- [Build run and test logs](https://github.com/{GITHUB_REPO}/actions/runs/{RUN_ID})\n"
        f"- [Upstream Meshtastic release](https://github.com/meshtastic/firmware/releases/tag/{upstream_tag})\n\n"
        + release_marker(provenance, run["head_sha"]) + "\n"
    )
    tag_options = ("--verify-tag",) if tag_exists else ("--target", run["head_sha"])
    latest_options = ("--latest",) if CALLER_EVENT == "workflow_run" else ()
    subprocess.run(
        [
            "gh", "release", "create", release_tag, "--repo", GITHUB_REPO,
            *tag_options, *latest_options, "--title", f"Family Pager {upstream_tag}", "--notes-file", str(notes),
            f"{archive}#Full firmware and source bundle", f"{app_file}#App update for an existing Pager",
            str(launchpad), str(sums),
        ],
        check=True,
    )
    tag = api(f"git/ref/tags/{release_tag}", missing_ok=True)
    require(tag and tag["ref"] == f"refs/tags/{release_tag}" and tag["object"]["type"] == "commit"
            and tag["object"]["sha"] == run["head_sha"], f"Release {release_tag} did not tag the verified build commit")


def main():
    require(re.fullmatch(REPO_PATTERN, GITHUB_REPO), "GITHUB_REPOSITORY must be owner/repo")
    require(os.environ.get("GH_TOKEN"), "GH_TOKEN is required")
    run = source_run()
    artifact = find_artifact(run)
    if artifact is None:
        return
    artifact_name, upstream_tag = artifact
    with tempfile.TemporaryDirectory(prefix="family-pager-release-") as work:
        directory = Path(work)
        bundle = directory / "bundle"
        bundle.mkdir()
        subprocess.run(
            ["gh", "run", "download", RUN_ID, "--repo", GITHUB_REPO, "--name", artifact_name, "--dir", str(bundle)],
            check=True,
        )
        require(all(member.is_file() and not member.is_symlink() for member in bundle.iterdir()),
                "The artifact has unexpected entries")
        provenance = verify_provenance(bundle, upstream_tag, run["head_sha"])
        publish(bundle, directory, run, provenance)


try:
    if RUN_ID == "--launchpad-config":
        print(launchpad_config(*sys.argv[3:]), end="")
    else:
        main()
except (ValueError, KeyError, TypeError, OSError, subprocess.CalledProcessError) as error:
    sys.exit(f"Error: {error}")
PY
