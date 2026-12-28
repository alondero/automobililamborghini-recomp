---
name: release
description: Cut a new Automobili Lamborghini Recompiled release with platform builds and the latest published HD texture pack.
disable-model-invocation: true
---

# Release

Cut a new release of **Automobili Lamborghini Recompiled**. The pattern is
intentionally narrow: this project's releases follow a fixed tag-and-build
sequence, and the only variable part is the release-notes body. Scripts in
`scripts/` do everything that's deterministic; Claude fills in the prose.

The expected output is a published GitHub release at
`https://github.com/alondero/automobililamborghini-recomp/releases/tag/<tag>`
with `draft: false, prerelease: false` (every published release, from v0.1.0
through v0.11.1), the workflow's
platform builds (Linux, Windows, Android, Miyoo Mini, and PS5), JP weather mod, and
HD texture pack with its metadata ZIP attached. Replace the workflow's generated
placeholder body with the release notes.

## When to invoke

The user says something like "create a release", "cut a v0.4.3", "ship what
we've got", "release 0.5.0", or references this skill by name (`/release`).

## Inputs

- **version** (required) — e.g. `v0.4.3`. Must match `v<MAJOR>.<MINOR>.<PATCH>`.
- **base tag** (optional, default: previous release tag) — for the diff
  ("Closed since v0.4.2"). If unspecified, use the most recent tag reachable
  from HEAD that isn't a release tag.

Before tagging, confirm the port repository has the Actions secret
`TEXTURE_PACK_READ_TOKEN`. Use a fine-grained token with **Contents: Read-only**
on `alondero/automobili-lamborghini-textures`. The `package-hd-textures`
job fails without it, and the `release` job depends on that job, so nothing
is published at all. The maintainer's own `gh` token also reads the private
texture repository; set it with

~~~text
gh secret set TEXTURE_PACK_READ_TOKEN --body "$(gh auth token)" -R alondero/automobililamborghini-recomp
~~~

Pass the token as an argument from a POSIX shell. A secret written by piping
one native command into another was rejected by the API, and the workflow
failed with `gh: Bad credentials (HTTP 401)`. See gotcha 5.

## Flow

The skill runs five scripts in order. After each, Claude reads the output and
either proceeds or surfaces a diagnostic. The scripts are designed to be
re-runnable; if one fails partway, fix the upstream issue and re-run.

### 1. List changes since the base tag

```
./scripts/list-changes.sh <base-tag>
```

Prints a structured summary of:
- merged PRs since `<base-tag>` (number, title, merge date)
- closed issues since `<base-tag>` (number, title)
- the merge commit at HEAD (where the new tag will land)

Use this to draft the "Closed since <prev-version>" section of the notes.
Read each PR's body via `gh pr view <N>` for the prose context.

### 2. Tag the merge commit and dispatch the workflow

```
./scripts/tag-and-dispatch.sh <version> "<changelog>"
```

Push the release commit to `main` first. The script refuses to tag a commit
that is not the tip of `origin/main`.

Does, in order:
1. Confirm HEAD on `main` is the tip of `origin/main` and is a merged pull
   request or a release commit
2. `git tag <version> <sha>`
3. `git push origin <version>`
4. `gh workflow run "Build & Release" --ref main \
        -f tag=<version> -f changelog=<changelog> \
        -f prerelease=false -f draft=false`

The workflow takes a required `changelog` input. The script reads it from its
second argument, or from the `CHANGELOG` / `CHANGELOG_FILE` variables. The
workflow writes it into the placeholder body, which step 5 replaces.

This port squash-merges pull requests, so the release commit is the squash
commit at the tip of `main` rather than a two-parent merge. The script accepts
both shapes.

The script does NOT take `--prerelease=true --draft=true`. Those flags trigger
the `untagged-<id>` URL trap documented in `references/gotchas.md` — every
prior release (v0.1.0 / v0.3.0 / v0.4.0 / v0.4.1 / v0.4.2) was dispatched
with `--prerelease=false --draft=false`.

Prints the workflow run ID — needed by step 3.

### 3. Wait for the build

```
./scripts/wait-for-build.sh <run-id>
```

`gh run watch <run-id> --exit-status --interval 30` — blocks until the run
finishes. Expected wall time: ~5 min for Linux, ~10-13 min for Windows, ~5 s
for the `release` job. Exits non-zero on build failure.

The `package-hd-textures` job downloads the full HD `.rtz` and matching
metadata ZIP from the companion repository's latest published release. It
verifies both SHA-256 digests before the workflow can publish. Use the source
tag in the workflow summary when writing the release notes.

### 4. Verify the release is properly bound

```
./scripts/verify-release.sh <version>
```

Checks, in order:
1. Git tag exists on origin (`git ls-remote --tags origin <version>`)
2. Release accessible via `gh api .../releases/tags/<version>` (not 404)
3. `html_url` ends with `releases/tag/<version>` (NOT `untagged-<id>`)
4. `isDraft: false`, `isPrerelease: false`
5. Platform builds, the Miyoo Mini package, the weather package and the HD
   texture pack files uploaded (`lamborghini-recomp-<version>-linux-x64.tar.gz`,
   `lamborghini-recomp-<version>-windows-x64.zip`,
   `lamborghini-recomp-<version>-android-arm64.apk`,
   `AutomobiliLamborghini-miyoo.zip`, `lamborghini-recomp-<version>-ps5.zip`,
   `lambo_jp_weather.nrm`,
   `automobili-lamborghini-rt64-hd.rtz`, and
   `automobili-lamborghini-rt64-hd-metadata.zip`)

If any check fails, prints a diagnostic and exits non-zero. Common failures:
- workflow hasn't finished → re-run after a moment
- URL is `untagged-<id>` → the `--draft` trap; see `references/gotchas.md`

### 5. Update the notes

```
./scripts/update-notes.sh <version> <path-to-notes.md>
```

`gh release edit <version> --title <title> --notes-file <path>` — replaces the workflow's
placeholder notes with the rich body **and** sets the release title. The
workflow creates the release with `--title` set to the bare tag, so without this
step the title is `v0.7.2` instead of `Automobili Lamborghini Recompiled v0.7.2`.
The script applies the project prefix; export `RELEASE_TITLE` to override it.
The notes file should match the
template in `references/release-notes-template.md`, which follows the section
shape of v0.11.0 and v0.11.1.

## Variable parts (handled by Claude)

- **Release-notes body** — drafted from `references/release-notes-template.md`,
  filled in with the PR/issue summary from step 1 and prose from each PR body.
  Output goes in `<drafts>/<version>-release-notes.md` for the user to review,
  then handed to step 5.
- **Headline of the "What's working" section** — pick the single most
  user-visible change since the base tag. For v0.4.2 this was "Intel Xe/Arc
  no longer needs a `graphics.json` edit". For a feature release, it's the
  headline feature.
- **"What's not done yet" follow-ups** — any open issues referenced in the
  PRs that ship as known gaps.

## Reference files

Read these when you need them — don't load them all upfront.

- `references/release-notes-template.md` — the skeleton with all required
  sections and placeholder text.
- `references/gotchas.md` — the four lessons from the v0.4.1 → v0.4.2
  release cycle (the `--draft` URL trap, the merge-commit tagging pattern,
  the actual GitHub flag values vs body copy, the workflow's placeholder
  notes). Read this before doing anything.
- `references/prior-release-format.md` — the v0.1.0 / v0.3.0 / v0.4.0 /
  v0.4.1 / v0.4.2 release bodies side-by-side. Those releases used an older
  section shape; the current shape is in
  `references/release-notes-template.md`.
