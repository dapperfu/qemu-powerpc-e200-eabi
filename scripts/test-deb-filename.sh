#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Test scripts/deb-filename.sh against the packaging filename rule.
#
# This file belongs to the e200 fork and is not an upstream QEMU file.
#
# Covers the four names (untagged/tagged, clean/dirty), rejection of an
# ancestor tag, failure when several tags point at HEAD, and failure when
# Git metadata is missing. Does not build QEMU.

set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
helper=$root/scripts/deb-filename.sh
failn=0
passn=0

pass() {
    passn=$((passn + 1))
    echo "PASS: $1"
}

fail() {
    failn=$((failn + 1))
    echo "FAIL: $1: $2" >&2
}

need() {
    command -v "$1" >/dev/null 2>&1 || {
        echo "test-deb-filename: missing $1" >&2
        exit 1
    }
}

need git
need mktemp

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

git_init() {
    dir=$1
    mkdir -p "$dir"
    git -C "$dir" init -q
    git -C "$dir" config user.name 'deb-filename-test'
    git -C "$dir" config user.email 'deb-filename-test@example.invalid'
    git -C "$dir" config commit.gpgsign false
}

commit_file() {
    dir=$1
    GIT_AUTHOR_DATE='2026-12-08T12:00:00 +0000' \
    GIT_COMMITTER_DATE='2026-12-08T15:00:00 +0000' \
        git -C "$dir" commit -q --allow-empty -m "$2"
}

expect_name() {
    label=$1
    dir=$2
    want=$3
    got=$("$helper" "$dir") || {
        fail "$label" "helper exited $?"
        return
    }
    if [ "$got" = "$want" ]; then
        pass "$label"
    else
        fail "$label" "got $got, want $want"
    fi
}

expect_fail() {
    label=$1
    shift
    if "$@" >/dev/null 2>"$work/err"; then
        fail "$label" "helper succeeded, want failure"
    else
        pass "$label"
    fi
}

# Untagged, clean
untagged=$work/untagged
git_init "$untagged"
commit_file "$untagged" 'untagged'
short=$(git -C "$untagged" rev-parse HEAD | cut -c1-12 | tr 'A-F' 'a-f')
expect_name untagged-clean "$untagged" \
    "powerpc-vle-qemu~git20261208.${short}.deb"

# Untagged, dirty (untracked file)
: > "$untagged/untracked"
expect_name untagged-dirty "$untagged" \
    "powerpc-vle-qemu~git20261208.${short}.dirty.deb"
rm -f "$untagged/untracked"

# Tagged, clean. Tag is copied as Git records it, including a leading v.
tagged=$work/tagged
git_init "$tagged"
commit_file "$tagged" 'tagged'
git -C "$tagged" tag v1.0.0
short=$(git -C "$tagged" rev-parse HEAD | cut -c1-12 | tr 'A-F' 'a-f')
expect_name tagged-clean "$tagged" \
    "powerpc-vle-qemu-v1.0.0~git20261208.${short}.deb"

# Tagged, dirty (unstaged change)
echo dirty > "$tagged/file"
git -C "$tagged" add file
GIT_AUTHOR_DATE='2026-12-08T12:00:00 +0000' \
GIT_COMMITTER_DATE='2026-12-08T15:00:00 +0000' \
    git -C "$tagged" commit -q -m 'add file'
git -C "$tagged" tag -f v1.0.0 >/dev/null
short=$(git -C "$tagged" rev-parse HEAD | cut -c1-12 | tr 'A-F' 'a-f')
echo change >> "$tagged/file"
expect_name tagged-dirty "$tagged" \
    "powerpc-vle-qemu-v1.0.0~git20261208.${short}.dirty.deb"

# Ancestor tag is not copied into the name
ancestor=$work/ancestor
git_init "$ancestor"
commit_file "$ancestor" 'first'
git -C "$ancestor" tag v0.9.0
commit_file "$ancestor" 'second'
short=$(git -C "$ancestor" rev-parse HEAD | cut -c1-12 | tr 'A-F' 'a-f')
expect_name ancestor-tag "$ancestor" \
    "powerpc-vle-qemu~git20261208.${short}.deb"

# Several tags on HEAD fail until one is selected
multi=$work/multi
git_init "$multi"
commit_file "$multi" 'multi'
git -C "$multi" tag v1.0.0
git -C "$multi" tag v1.0.1
short=$(git -C "$multi" rev-parse HEAD | cut -c1-12 | tr 'A-F' 'a-f')
expect_fail multi-tag "$helper" "$multi"
got=$(DEB_TAG=v1.0.1 "$helper" "$multi") || got=
if [ "$got" = "powerpc-vle-qemu-v1.0.1~git20261208.${short}.deb" ]; then
    pass multi-tag-selected
else
    fail multi-tag-selected "got ${got:-<empty>}"
fi

# Missing Git metadata
nongit=$work/nongit
mkdir -p "$nongit"
expect_fail missing-git "$helper" "$nongit"

echo "test-deb-filename: $passn passed, $failn failed"
[ "$failn" -eq 0 ]
