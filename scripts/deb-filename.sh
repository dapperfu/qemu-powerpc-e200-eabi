#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Print the Debian package filename for the e200/VLE fork of QEMU.
#
# This file belongs to the e200 fork and is not an upstream QEMU file.
#
#   scripts/deb-filename.sh [repo]
#
# The name is
#   <DEB_NAME>[-<tag>]~git<YYYYMMDD>.<commit>[.dirty].deb
# with stem powerpc-vle-qemu unless DEB_NAME is set. The tag is an exact
# tag on HEAD, never an ancestor. Several tags on HEAD fail unless DEB_TAG
# names one of them. The date is the committer date in UTC. The commit is
# the first 12 hex digits of HEAD. .dirty is appended when the worktree
# has staged, unstaged, untracked, or submodule changes. Missing Git
# metadata fails.

set -eu

repo=${1:-.}
name=${DEB_NAME:-powerpc-vle-qemu}

fail() {
    echo "deb-filename: $*" >&2
    exit 1
}

command -v git >/dev/null 2>&1 || fail "git was not found"

git -C "$repo" rev-parse --is-inside-work-tree >/dev/null 2>&1 ||
    fail "Git metadata is missing in $repo"

commit=$(git -C "$repo" rev-parse --verify HEAD 2>/dev/null) ||
    fail "Git metadata is missing: HEAD is not a commit"

short=$(printf '%s' "$commit" | cut -c1-12 | tr 'A-F' 'a-f')
if [ ${#short} -ne 12 ]; then
    fail "Git metadata is missing: HEAD is not a hex object id"
fi
case "$short" in
    *[!0-9a-f]*)
        fail "Git metadata is missing: HEAD is not a hex object id"
        ;;
esac

date=$(TZ=UTC git -C "$repo" log -1 --format=%cd --date=format-local:%Y%m%d) ||
    fail "Git metadata is missing: could not read the committer date"
case "$date" in
    [0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9])
        ;;
    *)
        fail "Git metadata is missing: committer date is not YYYYMMDD"
        ;;
esac

tags=$(git -C "$repo" tag --points-at HEAD)
tag=
if [ -n "${DEB_TAG:-}" ]; then
    printf '%s\n' "$tags" | grep -Fx -- "$DEB_TAG" >/dev/null ||
        fail "DEB_TAG=$DEB_TAG is not a tag on HEAD"
    tag=$DEB_TAG
elif [ -n "$tags" ]; then
    n=$(printf '%s\n' "$tags" | grep -c .)
    if [ "$n" -gt 1 ]; then
        listed=$(printf '%s' "$tags" | tr '\n' ' ')
        fail "several tags point at HEAD; set DEB_TAG to one of: $listed"
    fi
    tag=$tags
fi

dirty=
if [ -n "$(git -C "$repo" status --porcelain --ignore-submodules=none)" ]; then
    dirty=.dirty
fi

if [ -n "$tag" ]; then
    printf '%s-%s~git%s.%s%s.deb\n' "$name" "$tag" "$date" "$short" "$dirty"
else
    printf '%s~git%s.%s%s.deb\n' "$name" "$date" "$short" "$dirty"
fi
