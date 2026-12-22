#!/usr/bin/env bash
#
# SecondDesk upstream rebase helper.
#
# Fetches upstream master for the three thin forks (Sunshine, Moonlight Qt,
# moonlight-common-c), reports behind/ahead status, rebases each fork branch
# onto upstream master, and verifies the clip board core mirror with cmp.
#
# Usage:
#   scripts/rebase-upstream.sh --check    # fetch and show commits behind/ahead
#   scripts/rebase-upstream.sh --rebase   # rebase forks and verify mirror
#   scripts/rebase-upstream.sh --help

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
COMMAND=""

usage() {
    cat <<'EOF'
Usage: scripts/rebase-upstream.sh [--check | --rebase | --help]

  --check   Fetch upstream master for Sunshine, moonlight-qt, and
            moonlight-common-c and print commits behind/ahead for each thin
            fork branch. Also reports clipboard mirror parity.
  --rebase  Fetch upstream master, rebase each clean thin fork branch onto
            upstream/master, then verify the byte-identical clipboard core
            mirror with cmp.
  --help    Show this help.

Upstream remotes:
  sunshine              https://github.com/LizardByte/Sunshine.git
  moonlight-qt          https://github.com/moonlight-stream/moonlight-qt.git
  moonlight-common-c    https://github.com/moonlight-stream/moonlight-common-c.git

The script never commits or pushes. After a successful --rebase, review and
commit the updated submodule pointers in the SecondDesk umbrella repo.
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --check)
            if [[ -n "$COMMAND" && "$COMMAND" != "check" ]]; then
                echo "error: --check and --rebase are mutually exclusive" >&2
                exit 2
            fi
            COMMAND="check"
            ;;
        --rebase)
            if [[ -n "$COMMAND" && "$COMMAND" != "rebase" ]]; then
                echo "error: --check and --rebase are mutually exclusive" >&2
                exit 2
            fi
            COMMAND="rebase"
            ;;
        --help|-h)
            usage
            exit 0
            ;;
        *)
            echo "error: unknown option '$1'" >&2
            usage >&2
            exit 2
            ;;
    esac
    shift
done

if [[ -z "$COMMAND" ]]; then
    usage >&2
    exit 2
fi

# Repository name, submodule path, and upstream URL.
REPOS=(
    "sunshine|upstream/sunshine|https://github.com/LizardByte/Sunshine.git"
    "moonlight-qt|upstream/moonlight-qt|https://github.com/moonlight-stream/moonlight-qt.git"
    "moonlight-common-c|upstream/moonlight-common-c|https://github.com/moonlight-stream/moonlight-common-c.git"
)

MIRROR_PAIRS=(
    "upstream/sunshine/src/productivity/clipboard.h|upstream/moonlight-qt/app/productivity/clipboard.h"
    "upstream/sunshine/src/productivity/clipboard.cpp|upstream/moonlight-qt/app/productivity/clipboard.cpp"
    "upstream/sunshine/src/productivity/DESIGN.md|upstream/moonlight-qt/app/productivity/DESIGN.md"
)

ensure_repo() {
    local name="$1"
    local relpath="$2"
    local dir="$ROOT/$relpath"
    if [[ ! -d "$dir/.git" && ! -f "$dir/.git" ]]; then
        echo "error: submodule '$name' is not initialized at $relpath" >&2
        echo "       run: git -C \"$ROOT\" submodule update --init --recursive" >&2
        exit 1
    fi
    if ! git -C "$dir" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        echo "error: '$relpath' is not a git working tree" >&2
        exit 1
    fi
}

configure_upstream_remote() {
    local name="$1"
    local dir="$2"
    local url="$3"
    if git -C "$dir" remote get-url upstream >/dev/null 2>&1; then
        local current
        current="$(git -C "$dir" remote get-url upstream)"
        if [[ "$current" != "$url" ]]; then
            echo "warning: $name upstream remote is $current (expected $url)" >&2
        fi
    else
        git -C "$dir" remote add upstream "$url"
    fi
}

fetch_upstream() {
    local name="$1"
    local dir="$2"
    echo "==> Fetching $name upstream/master..."
    if ! git -C "$dir" fetch --no-tags upstream master; then
        echo "error: failed to fetch $name upstream master from $(git -C "$dir" remote get-url upstream)" >&2
        exit 1
    fi
    if ! git -C "$dir" rev-parse --verify --quiet refs/remotes/upstream/master >/dev/null; then
        echo "error: upstream/master ref missing after fetch in $name" >&2
        exit 1
    fi
}

current_branch() {
    local dir="$1"
    git -C "$dir" symbolic-ref --quiet --short HEAD 2>/dev/null || echo "DETACHED"
}

verify_clipboard_mirror() {
    local strict="$1"
    local failed=0
    echo "==> Clipboard mirror verification (cmp)"
    local pair left right
    for pair in "${MIRROR_PAIRS[@]}"; do
        left="${pair%%|*}"
        right="${pair##*|}"
        if [[ ! -f "$ROOT/$left" || ! -f "$ROOT/$right" ]]; then
            echo "  [MISSING] $left <-> $right"
            failed=1
            continue
        fi
        if cmp -s "$ROOT/$left" "$ROOT/$right"; then
            echo "  [OK]      $left == $right"
        else
            echo "  [DIFF]    $left != $right"
            diff -u "$ROOT/$left" "$ROOT/$right" | head -n 30 || true
            failed=1
        fi
    done
    if [[ "$failed" -ne 0 ]]; then
        echo "Clipboard mirror check failed. Mirror clipboard.h, clipboard.cpp, and DESIGN.md byte-for-byte" >&2
        echo "between upstream/sunshine/src/productivity/ and upstream/moonlight-qt/app/productivity/." >&2
        if [[ "$strict" == "strict" ]]; then
            return 1
        fi
    else
        echo "Clipboard mirror is byte-identical across all three files."
    fi
    return 0
}

check_mode() {
    local entry name relpath url dir
    for entry in "${REPOS[@]}"; do
        IFS='|' read -r name relpath url <<<"$entry"
        ensure_repo "$name" "$relpath"
        dir="$ROOT/$relpath"
        configure_upstream_remote "$name" "$dir" "$url"
        fetch_upstream "$name" "$dir"

        local branch origin_url counts behind ahead
        branch="$(current_branch "$dir")"
        origin_url="$(git -C "$dir" remote get-url origin 2>/dev/null || echo '(no origin)')"
        counts="$(git -C "$dir" rev-list --left-right --count upstream/master...HEAD)"
        behind="$(awk '{print $1}' <<<"$counts")"
        ahead="$(awk '{print $2}' <<<"$counts")"

        echo ""
        echo "=== $name ==="
        echo "  submodule: $relpath"
        echo "  fork:      $branch @ $(git -C "$dir" rev-parse --short HEAD) ($origin_url)"
        echo "  upstream:  master @ $(git -C "$dir" rev-parse --short upstream/master) ($url)"
        echo "  behind upstream/master: $behind commit(s)"
        echo "  ahead of upstream/master: $ahead commit(s)"
    done
    echo ""
    verify_clipboard_mirror "report"
    echo ""
    echo "Run 'scripts/rebase-upstream.sh --rebase' to rebase clean thin fork branches onto upstream/master."
}

rebase_mode() {
    local entry name relpath url dir
    for entry in "${REPOS[@]}"; do
        IFS='|' read -r name relpath url <<<"$entry"
        ensure_repo "$name" "$relpath"
        dir="$ROOT/$relpath"
        configure_upstream_remote "$name" "$dir" "$url"
        fetch_upstream "$name" "$dir"

        local branch
        branch="$(current_branch "$dir")"
        if [[ "$branch" == "DETACHED" ]]; then
            echo "error: $name is on a detached HEAD; check out the thin fork branch first" >&2
            exit 1
        fi
        if [[ -n "$(git -C "$dir" status --porcelain --untracked-files=no)" ]]; then
            echo "error: $name has uncommitted changes; commit or stash them before --rebase" >&2
            git -C "$dir" status --short >&2
            exit 1
        fi
        if [[ -d "$dir/.git/rebase-merge" || -d "$dir/.git/rebase-apply" ]]; then
            echo "error: $name already has a rebase in progress; finish or abort it first" >&2
            exit 1
        fi

        echo ""
        echo "==> Rebasing $name ($branch) onto upstream/master..."
        if ! git -C "$dir" rebase upstream/master; then
            echo "" >&2
            echo "error: rebase stopped for $name. Resolve conflicts, then run:" >&2
            echo "  git -C \"$dir\" rebase --continue" >&2
            echo "or abort with:" >&2
            echo "  git -C \"$dir\" rebase --abort" >&2
            echo "Then rerun scripts/rebase-upstream.sh --rebase." >&2
            exit 1
        fi
        local counts behind ahead
        counts="$(git -C "$dir" rev-list --left-right --count upstream/master...HEAD)"
        behind="$(awk '{print $1}' <<<"$counts")"
        ahead="$(awk '{print $2}' <<<"$counts")"
        echo "  $name now at $(git -C "$dir" rev-parse --short HEAD): $ahead commit(s) ahead, $behind behind upstream/master."
    done

    echo ""
    if ! verify_clipboard_mirror "strict"; then
        exit 1
    fi
    echo ""
    echo "Rebase complete. Review and commit the updated submodule pointers in SecondDesk:"
    echo "  git -C \"$ROOT\" status"
    echo "  git -C \"$ROOT\" add upstream/sunshine upstream/moonlight-qt upstream/moonlight-common-c"
    echo "  git -C \"$ROOT\" commit -m \"Update upstream forks onto latest master\""
}

case "$COMMAND" in
    check)
        check_mode
        ;;
    rebase)
        rebase_mode
        ;;
esac
