---
name: multi-agent-worktree
description: >-
  Use this skill when splitting a WOPE task across multiple parallel agents, subagents,
  or Git worktrees so workers do not race on branches, index state, or CMake builds.
---

# WOPE Multi-Agent Worktree Coordination

Use isolated Git worktrees under `.worktrees/<slug>` (already ignored in `.gitignore`) or subagent isolated workspaces (`workspace: "share"` / `"branch"`) whenever two or more agents write code concurrently.

## 1. Partition Work by Disjoint Ownership

Before spawning workers, assign each worker a non-overlapping set of files/modules:

- **Worker slices**: e.g. `engine/src/audio/` (Audio) vs. `apps/sandbox/src/gb_art.*` (Art) vs. `engine/include/wope/ecs/components/` (New components).
- **Reserve shared glue files for the coordinator / integration step**:
  - `CMakeLists.txt`, `engine/CMakeLists.txt`, `apps/sandbox/CMakeLists.txt`, `tests/CMakeLists.txt`
  - `engine/include/wope/wope.hpp`
  - `apps/sandbox/src/main.cpp`
  - `tests/smoke_test.cpp`

Workers should avoid modifying reserved glue files when running in parallel; if a worker adds a new `.cpp` or test, it reports the file path back to the integrator unless explicitly assigned that glue file.

## 2. Create Isolated Worktrees from `dev`

```powershell
git worktree add -b feat/<slug-a> .worktrees/<slug-a> dev
git worktree add -b feat/<slug-b> .worktrees/<slug-b> dev
```

Each worktree gets:
- Its own checked-out branch (`feat/<slug>`), isolated from all other agents.
- Its own `build/` directory, preserving incremental Ninja compilation without rebuilding across branch switches.

## 3. Worker Build & Test Checklist

Inside `.worktrees/<slug>`:

```powershell
. .\scripts\dev-env.ps1
cmake --preset vcpkg-ninja-debug
cmake --build --preset vcpkg-ninja-debug
ctest --test-dir build/vcpkg-ninja-debug --output-on-failure
```

Workers commit their verified changes to their `feat/<slug>` branch and report the branch name + summary to the coordinator.

## 4. Sequential Integration into `dev`

The coordinator merges finished branches into `dev` one at a time:

```powershell
git switch dev
git merge --no-ff feat/<slug-a> -m "Merge feat/<slug-a> into dev"
# Wire shared glue files on a short integration branch if needed, then build & test:
cmake --build --preset vcpkg-ninja-debug
ctest --test-dir build/vcpkg-ninja-debug --output-on-failure
```

Repeat for `feat/<slug-b>`, resolving any integration edits cleanly before the final test pass.

## 5. Clean Up Worktrees

```powershell
git worktree remove .worktrees/<slug-a>
git worktree remove .worktrees/<slug-b>
git branch -d feat/<slug-a> feat/<slug-b>
git worktree prune
```
