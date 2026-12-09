#!/usr/bin/env bash
# tag-and-dispatch.sh — tag the merge commit at HEAD on main, push the tag,
# and dispatch the Build & Release workflow with prerelease=false and draft=false
# (the values that produce a properly-bound release).
#
# Usage: tag-and-dispatch.sh <version> [changelog]
#   version:   e.g. v0.12.0 (must match v<MAJOR>.<MINOR>.<PATCH>)
#   changelog: brief changelog for the workflow's release notes. The workflow
#              takes a required "changelog" input. The body is replaced later
#              by update-notes.sh, so a short summary is enough. It may also be
#              supplied through the CHANGELOG or CHANGELOG_FILE variables.

set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
  echo "Usage: $0 <version> [changelog]" >&2
  exit 2
fi

VERSION="$1"

# Validate version shape
if ! [[ "$VERSION" =~ ^v[0-9]+\.[0-9]+\.[0-9]+(-[a-zA-Z0-9.]+)?$ ]]; then
  echo "error: '$VERSION' does not match v<MAJOR>.<MINOR>.<PATCH>" >&2
  exit 1
fi

# Name the repository for gh. This checkout has several remotes, and gh
# refuses repo-scoped commands ("multiple remotes detected") unless the
# repository is named explicitly.
if [[ -z "${GH_REPO:-}" ]]; then
  ORIGIN_URL="$(git remote get-url origin)"
  GH_REPO="$(printf '%s' "$ORIGIN_URL" \
    | sed -E 's#^(https://[^/]+/|git@[^:]+:)##; s#\.git$##')"
  export GH_REPO
fi
echo "→ Repository: $GH_REPO"

# Make sure we're on main and HEAD is the commit main points at. The port
# squash-merges pull requests, so "the merge commit at HEAD" is the squash
# commit at the tip of main rather than a two-parent merge.
CURRENT_BRANCH="$(git rev-parse --abbrev-ref HEAD)"
if [[ "$CURRENT_BRANCH" != "main" ]]; then
  echo "error: must be on 'main' (currently on '$CURRENT_BRANCH')." >&2
  echo "       Switch with: git checkout main" >&2
  exit 1
fi

HEAD_SHA="$(git rev-parse HEAD)"
HEAD_SUBJECT="$(git log -1 --format='%s' HEAD)"
HEAD_PARENTS="$(git rev-list --parents -n 1 HEAD | wc -w | tr -d ' ')"
if [[ "$HEAD_PARENTS" != "3" ]] \
   && ! printf '%s' "$HEAD_SUBJECT" | grep -qE '\(#[0-9]+\)[[:space:]]*$' \
   && ! printf '%s' "$HEAD_SUBJECT" | grep -qE '^chore\(release\):'; then
  echo "error: HEAD ($HEAD_SHA) is neither a merge commit nor a merged pull request." >&2
  echo "       Land the pull request first, then tag the commit main points at." >&2
  exit 1
fi

# The tag must land on a commit that is already on origin/main, otherwise the
# release would be built from a commit that is not on main.
git fetch --quiet origin main
ORIGIN_MAIN="$(git rev-parse origin/main)"
if [[ "$ORIGIN_MAIN" != "$HEAD_SHA" ]]; then
  echo "error: HEAD ($HEAD_SHA) is not the tip of origin/main ($ORIGIN_MAIN)." >&2
  echo "       Push main before tagging: git push origin main" >&2
  exit 1
fi

# Refuse if tag already exists locally OR on origin
if git rev-parse -q --verify "refs/tags/$VERSION" >/dev/null; then
  echo "error: tag '$VERSION' already exists locally." >&2
  echo "       If you want to re-cut, delete first: git tag -d $VERSION" >&2
  exit 1
fi
if git ls-remote --tags origin "$VERSION" 2>/dev/null | grep -q "$VERSION"; then
  echo "error: tag '$VERSION' already exists on origin." >&2
  exit 1
fi

# The workflow's changelog input is required, so the dispatch must carry one.
CHANGELOG="${2:-${CHANGELOG:-}}"
if [[ -z "$CHANGELOG" && -n "${CHANGELOG_FILE:-}" ]]; then
  CHANGELOG="$(cat "$CHANGELOG_FILE")"
fi
if [[ -z "$CHANGELOG" ]]; then
  echo "error: a changelog is required (the workflow takes a required 'changelog' input)." >&2
  echo "       Pass it as the second argument, or set CHANGELOG / CHANGELOG_FILE." >&2
  exit 1
fi

echo "→ Tagging $VERSION at $HEAD_SHA"
git tag "$VERSION" "$HEAD_SHA"

echo "→ Pushing $VERSION to origin"
git push origin "$VERSION"

echo "→ Dispatching Build & Release workflow (prerelease=false, draft=false)"
# Capture the run ID — the dispatch returns immediately and prints nothing
# useful, so we fetch the most recent in_progress run afterwards.
gh workflow run "Build & Release" --ref main \
  -f "tag=$VERSION" \
  -f "changelog=$CHANGELOG" \
  -f "prerelease=false" \
  -f "draft=false"

# Brief settle before listing runs (gh workflow run is fire-and-forget)
sleep 3

RUN_ID="$(gh run list --workflow="Build & Release" --limit 1 --json databaseId,status \
          --jq '.[] | select(.status=="in_progress" or .status=="queued") | .databaseId' \
          | head -n 1)"

if [[ -z "$RUN_ID" ]]; then
  echo "warning: could not find the dispatched run. List with: gh run list --workflow='Build & Release' --limit 3" >&2
  exit 0
fi

echo
echo "✓ Workflow dispatched."
echo "  Version:    $VERSION"
echo "  Tag SHA:    $HEAD_SHA"
echo "  Run ID:     $RUN_ID"
echo
echo "Next: ./scripts/wait-for-build.sh $RUN_ID"
