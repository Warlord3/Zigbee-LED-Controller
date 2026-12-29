#!/usr/bin/env bash
set -euo pipefail

fail() {
  echo "::error::$*" >&2
  exit 1
}

if [[ ! "$LATEST_RELEASE_TAG" =~ ^v(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})(\.0)?$ ]]; then
  fail "Latest release tag must be vMAJOR.MINOR.PATCH or legacy vMAJOR.MINOR.PATCH.0."
fi
major="${BASH_REMATCH[1]}"
minor="${BASH_REMATCH[2]}"
patch="${BASH_REMATCH[3]}"
(( major <= 255 && minor <= 255 && patch <= 255 )) || fail "Latest release version exceeds Zigbee limits."

if [[ "$BUILD_TYPE" == "development" ]]; then
  part=patch
elif [[ "$BUILD_TYPE" == "release" ]]; then
  part="$RELEASE_PART"
else
  fail "Unknown build type."
fi

case "$part" in
  major) (( major += 1 )); minor=0; patch=0 ;;
  minor) (( minor += 1 )); patch=0 ;;
  patch) (( patch += 1 )) ;;
  *) fail "Unknown release component." ;;
esac
(( major <= 255 && minor <= 255 && patch <= 255 )) || fail "Incremented version exceeds Zigbee limits; select a higher component."
(( major != 255 || minor != 255 || patch != 255 )) || fail "The all-ones OTA version is reserved."
base="${major}.${minor}.${patch}"
development=0
version="$base"

if [[ "$BUILD_TYPE" == "development" ]]; then
  prefix="development/v${base}/"
  hashes=""
  while IFS= read -r tag; do
    [[ "$tag" == "$prefix"* ]] || continue
    suffix="${tag#"$prefix"}"
    if [[ ! "$suffix" =~ ^([1-9][0-9]{0,2})-([0-9a-f]{4})$ ]]; then
      fail "Invalid development bookkeeping tag: $tag"
    fi
    number="${BASH_REMATCH[1]}"
    (( number <= 254 )) || fail "Invalid development bookkeeping tag: $tag"
    (( number > development )) && development="$number"
    hashes+="${BASH_REMATCH[2]}"$'\n'
  done <<< "${DEVELOPMENT_TAGS:-}"
  (( development < 254 )) || fail "Development versions exhausted for $base; make a release."
  (( development += 1 ))
  while :; do
    hash="$(openssl rand -hex 2)"
    if ! grep -Fxq "$hash" <<< "$hashes"; then
      break
    fi
  done
  version="${base}-${hash}"
fi

{
  echo "version=$version"
  echo "development=$development"
  echo "previous_tag=$LATEST_RELEASE_TAG"
  echo "major=$major"
} >> "$GITHUB_OUTPUT"
