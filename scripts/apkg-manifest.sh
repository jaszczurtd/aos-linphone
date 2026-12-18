#!/bin/bash
# Print the apkg manifest for a stripped mainline AROS release ZIP.
set -euo pipefail

version=${1:-}
revision=${2:-}
if [[ $# -lt 1 || $# -gt 2 || ! $version =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]] ||
   [[ $# -eq 2 && ! $revision =~ ^[1-9][0-9]*$ ]]; then
    echo "usage: $0 <version> [package revision]" >&2
    exit 2
fi
if [[ $version =~ ^0\.[0-3]$ ]]; then
    echo "error: version $version predates the supported AROS mainline ABI" >&2
    exit 2
fi
if [[ ${#version} -gt 63 || ${#revision} -gt 10 ]] ||
   [[ -n $revision && $revision -gt 2147483647 ]]; then
    echo "error: version or package revision exceeds the apkg limit" >&2
    exit 2
fi

repo=$(cd "$(dirname "$0")/.." && pwd)
printf 'version = "%s"\n' "$version"
if [ -n "$revision" ]; then
    printf 'revision = %s\n' "$revision"
fi
cat "$repo/packaging/apkg/aos-linphone.x86_64.v1.toml"
