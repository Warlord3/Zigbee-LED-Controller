#!/usr/bin/env bash
set -euo pipefail

script="$(cd "$(dirname "$0")/../.." && pwd)/.github/scripts/firmware-version.sh"
output="$(mktemp)"
trap 'rm -f "$output"' EXIT
export GITHUB_OUTPUT="$output"

run_version() {
  : > "$output"
  LATEST_RELEASE_TAG="$1" BUILD_TYPE="$2" RELEASE_PART="$3" DEVELOPMENT_TAGS="${4:-}" \
    bash "$script"
}

expect() {
  grep -Fxq "$1" "$output" || { echo "Missing output: $1" >&2; exit 1; }
}

run_version v1.2.3.0 release patch
expect version=1.2.4
expect development=0
expect previous_tag=v1.2.3.0
run_version v1.2.3 release minor
expect version=1.3.0
run_version v1.2.3 release major
expect version=2.0.0
expect major=2

run_version v1.2.3 development major $'development/v1.2.4/1-0000\ndevelopment/v1.2.4/5-abcd\ndevelopment/v1.2.5/9-1234'
expect development=6
grep -Eq '^version=1\.2\.4-[0-9a-f]{4}$' "$output"
if grep -Eq '^version=1\.2\.4-(0000|abcd)$' "$output"; then
  echo "Development hash was reused" >&2
  exit 1
fi

for case in 'v1.2.3.1 release patch' 'v1.2.255 release patch' 'v255.255.254 release patch' 'v1.2.3 release invalid'; do
  read -r tag type part <<< "$case"
  if run_version "$tag" "$type" "$part" 2>/dev/null; then
    echo "Invalid request was accepted: $case" >&2
    exit 1
  fi
done
if run_version v1.2.3 development patch 'development/v1.2.4/254-abcd' 2>/dev/null; then
  echo "Exhausted development sequence was accepted" >&2
  exit 1
fi
if run_version v1.2.3 development patch 'development/v1.2.4/invalid' 2>/dev/null; then
  echo "Invalid development bookkeeping tag was accepted" >&2
  exit 1
fi
