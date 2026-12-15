---
name: feature-workflow
description: >-
  Use this skill whenever starting, implementing, testing, committing, or merging a
  feature, bug fix, refactor, or chore in WOPE, or when promoting dev to master.
---

# WOPE Feature & Release Workflow

Follow this runbook to keep `master` release-ready and `dev` continuously green.

## 1. Prepare a Task Branch

1. Ensure the working tree is clean (`git status --short`).
2. Confirm repository hooks are installed (tracked source in `scripts/git-hooks/pre-commit`):
   ```powershell
   .\scripts\install-hooks.ps1
   ```
3. Sync/switch to `dev` and branch off it:
   ```powershell
   git switch dev
   git switch -c feat/<short-slug> dev   # or fix/, refactor/, chore/, docs/
   ```

## 2. Implement Within Scope

- Respect all invariants in [AGENTS.md](../../../AGENTS.md) (SDL3 private to `engine/src/`, EnTT ECS pure-data components, cutout-only transparency, unified 1:1 canvas rendering).
- Keep changes focused on the current task branch.

## 3. Build & Verify Before Committing

```powershell
. .\scripts\dev-env.ps1
cmake --preset vcpkg-ninja-debug
cmake --build --preset vcpkg-ninja-debug
ctest --test-dir build/vcpkg-ninja-debug --output-on-failure
```

Verify:
- Zero compiler warnings (`/W4` on MSVC).
- 100% `ctest` pass.
- Zero `#include <SDL3/...>` or `#include "SDL3/..."` lines in `engine/include/wope/`.

## 4. Review & Commit on the Task Branch

```powershell
git status --short
git diff --stat
git add <files>
git commit -m "<Imperative summary of the change>"
```

## 5. Integrate into `dev`

1. Switch to `dev` and merge with `--no-ff` to preserve feature history:
   ```powershell
   git switch dev
   git merge --no-ff feat/<short-slug> -m "Merge feat/<short-slug> into dev"
   ```
2. Re-run `cmake --build --preset vcpkg-ninja-debug` and `ctest --test-dir build/vcpkg-ninja-debug --output-on-failure`.
3. Clean up the merged task branch:
   ```powershell
   git branch -d feat/<short-slug>
   ```

## 6. Promote `dev` to `master` (Only When User Requests Release)

1. Confirm `dev` builds cleanly and all tests pass.
2. Merge `dev` into `master`:
   ```powershell
   git switch master
   git merge --no-ff dev -m "Release: merge dev into master"
   git switch dev
   ```
3. Never run `git push` unless the user explicitly asks to push.
