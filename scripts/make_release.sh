#!/bin/bash
set -euo pipefail
export LC_ALL=C

die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

usage() {
    printf 'Usage: %s [major.revision | vmajor.revision]\n' "$0"
    printf 'With no argument, increment the revision. Push the current branch and release tag to origin.\n'
}

if [[ ${1-} == --help || ${1-} == -h ]]; then
    usage
    exit 0
fi
if [[ $# -gt 1 ]]; then
    usage >&2
    exit 2
fi

version_pattern='^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$'
version=${1-}
version=${version#v}
if [[ $# -eq 1 && ! $version =~ $version_pattern ]]; then
    die "Expected a version such as 0.6 or v0.6."
fi

cd "$(dirname "$0")/.."
# The common Git directory also serializes releases from linked worktrees.
lock=$(git rev-parse --git-common-dir)/make-release.lock
exec 9>"$lock"
flock -n 9 || die "Could not acquire the release lock."

branch_ref=$(git symbolic-ref -q HEAD) || die "Check out a branch before making a release."
base=$(git rev-parse --verify HEAD)
version_file=cmake/version.cmake

check_worktree() {
    local state operation
    for operation in MERGE_HEAD CHERRY_PICK_HEAD REVERT_HEAD rebase-merge rebase-apply sequencer; do
        [[ ! -e $(git rev-parse --git-path "$operation") ]] || die "Finish the in-progress Git operation first."
    done
    state=$(git status --porcelain --untracked-files=no --ignore-submodules=dirty)
    [[ -z $state ]] || die "Commit or stash tracked changes before making a release."
}
check_worktree

current=$(sed -n 's/^set(AOS_VERSION \([^)]*\))$/\1/p' "$version_file")
current_date=$(sed -n 's/^set(AOS_VERSION_DATE \([^)]*\))$/\1/p' "$version_file")
[[ $current =~ $version_pattern && $current_date =~ ^[0-9]{2}\.[0-9]{2}\.[0-9]{4}$ ]] ||
    die "Expected one AOS_VERSION and one AOS_VERSION_DATE in $version_file."

if [[ $# -eq 0 ]]; then
    revision=${current#*.}
    next_revision=$((revision + 1))
    [[ $((revision)) == "$revision" && $next_revision -gt 0 ]] || die "Revision is too large to increment."
    version=${current%.*}.$next_revision
fi
latest=$(printf '%s\n' "$current" "$version" | sort -V | tail -n 1)
[[ $version != "$current" && $version == "$latest" ]] || die "Version $version must be newer than $current."

tag=v$version
tag_ref=refs/tags/$tag
if git show-ref --verify --quiet "$tag_ref"; then
    die "Tag $tag already exists locally."
fi

push_url=$(git remote get-url --push --all origin)
[[ $push_url != *$'\n'* ]] || die "origin must have a single push URL for an atomic release."
remote_refs=$(git ls-remote --refs -- "$push_url" "$branch_ref" "$tag_ref")
while read -r oid ref; do
    if [[ $ref == "$tag_ref" ]]; then
        die "Tag $tag already exists on origin."
    fi
    if [[ $ref == "$branch_ref" ]] && ! git merge-base --is-ancestor "$oid" "$base" 2>/dev/null; then
        die "Fetch and integrate origin/${branch_ref#refs/heads/} before making a release."
    fi
done <<< "$remote_refs"

check_worktree
[[ $(git symbolic-ref -q HEAD) == "$branch_ref" && $(git rev-parse HEAD) == "$base" ]] ||
    die "HEAD changed while checking origin. Run the script again."

release_date=$(date +%d.%m.%Y)
sed -i -e "s/^set(AOS_VERSION [^)]*)$/set(AOS_VERSION $version)/" \
    -e "s/^set(AOS_VERSION_DATE [^)]*)$/set(AOS_VERSION_DATE $release_date)/" "$version_file"
release_blob=$(git hash-object --no-filters "$version_file")
if ! git commit --only -m "build: release $version" -- "$version_file"; then
    if [[ $(git rev-parse HEAD) == "$base" && $(git hash-object --no-filters "$version_file") == "$release_blob" ]]; then
        git restore --source="$base" --worktree -- "$version_file"
    fi
    die "Could not commit release $version."
fi

commit=$(git rev-parse "$branch_ref")
[[ $(git rev-parse "$commit^") == "$base" && $(git rev-parse "$commit:$version_file") == "$release_blob" ]] ||
    die "Unexpected release commit. Check $commit before tagging it."
git tag -a "$tag" -m "aos-linphone $version" "$commit" || die "Could not tag release commit $commit."

push=(git push --atomic --no-follow-tags origin "$commit:$branch_ref" "$tag_ref:$tag_ref")
if ! "${push[@]}"; then
    printf 'Release commit and tag %s are local. To retry the push, run:\n' "$tag" >&2
    printf ' %q' "${push[@]}" >&2
    printf '\n' >&2
    exit 1
fi
