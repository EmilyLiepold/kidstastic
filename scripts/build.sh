#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
    echo "Usage: scripts/build.sh <upstream-release-tag> [output-dir]" >&2
    exit 2
fi

tag=$1
if [[ ! $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+([.-][A-Za-z0-9][A-Za-z0-9._-]*)?$ ]] ||
    ! git check-ref-format "refs/tags/$tag"; then
    echo "Invalid Meshtastic release tag: $tag" >&2
    exit 2
fi

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
output_dir=${2:-"$repo_dir/dist"}
if [[ -e $output_dir ]] && { [[ ! -d $output_dir ]] || [[ -n $(ls -A -- "$output_dir") ]]; }; then
    echo "Output location must be a fresh or empty directory: $output_dir" >&2
    exit 2
fi

upstream=https://github.com/meshtastic/firmware.git
patch=$repo_dir/patches/tlora-pager-family.patch
python=${PYTHON:-python3}
target=tlora-pager-family

build_tmp=$(mktemp -d "${TMPDIR:-/tmp}/family-pager.XXXXXXXX")
trap 'rm -rf -- "$build_tmp"' EXIT
checkout=$build_tmp/firmware
git clone --depth 1 --single-branch --branch "$tag" "$upstream" "$checkout"
commit=$(git -C "$checkout" rev-parse "refs/tags/$tag^{commit}")
[[ $(git -C "$checkout" rev-parse HEAD) == "$commit" ]]
if [[ -n ${EXPECTED_UPSTREAM_COMMIT:-} && $commit != "$EXPECTED_UPSTREAM_COMMIT" ]]; then
    echo "Tag $tag resolved to $commit, expected $EXPECTED_UPSTREAM_COMMIT" >&2
    exit 1
fi

git -C "$checkout" submodule update --init --recursive --depth 1
git -C "$checkout" apply --check --index "$patch"
git -C "$checkout" apply --index "$patch"

(
    cd -- "$checkout"
    "$python" -m platformio run --environment "$target" --target mtjson
)
if [[ ${VALIDATE_HOST:-0} == 1 ]]; then
    SANITIZE=1 "$repo_dir/tests/run.sh" "$checkout"
fi
"$python" "$repo_dir/scripts/package.py" pack "$tag" "$checkout" "$checkout/.pio/build/$target" "$output_dir"
