# WOPE Project Rules

These rules apply to all agents and contributors working in the `WOPE` repository.

## 1. Branch & Version Control Policy

- **Protected branches (`master`, `dev`)**:
  - **NEVER commit directly** to `master` or `dev`.
  - `master` is strictly release-ready; merge `dev` into `master` only when the user explicitly requests a release promotion.
  - `dev` is the integration branch; it must always compile with zero warnings and pass `ctest`.
- **Feature & task branches**:
  - Branch every task off `dev` using a descriptive prefix:
    `feat/<slug>`, `fix/<slug>`, `refactor/<slug>`, `chore/<slug>`, or `docs/<slug>`.
  - Merge completed task branches back into `dev` using `git merge --no-ff` after verification passes.
- **Safety**:
  - Never push (`git push`) or force-push unless explicitly instructed by the user.
  - Never commit secrets, API keys, `.env` files, private keys, `.worktrees/`, or `build/` artifacts.
- **Git hooks**: Ensure repo hooks are active via `.\scripts\install-hooks.ps1` (tracked hook source: `scripts/git-hooks/pre-commit`).

## 2. Multi-Agent Parallel Work Protocol

- **Workspace isolation**: Never run two writing agents in the same working tree. Use isolated Git worktrees under `.worktrees/<slug>` (`git worktree add -b feat/<slug> .worktrees/<slug> dev`) or subagents with `workspace: "share"` / `"branch"`.
- **Disjoint ownership**: Partition parallel tasks by module/files (e.g., `engine/src/audio/` vs. `apps/sandbox/`). Avoid simultaneous edits to shared wiring files (`engine/CMakeLists.txt`, `engine/include/wope/wope.hpp`, `apps/sandbox/src/main.cpp`, `tests/smoke_test.cpp`); reserve those for a single integrator step.
- **Sequential integration**: Merge finished branches into `dev` one at a time (`git merge --no-ff`), resolving shared glue files and running `cmake --build` + `ctest` after each merge.

## 3. Engine Architecture Invariants

- **SDL3 encapsulation**: `SDL3::SDL3` is linked `PRIVATE` to `wope_engine`. Public headers under `engine/include/wope/` must **never** `#include <SDL3/...>` or `"SDL3/..."`. Keep SDL3 types and calls inside `engine/src/`.
- **ECS-first (EnTT + C++20)**: Components are pure data structs; behavior lives in `wope::ecs::ISystem` implementations; cross-system notifications use `wope::EventBus` (flush after view iteration completes).
- **Cutout-only transparency**: `wope::Renderer` enforces `TextureAlphaMode::Opaque` or `TextureAlphaMode::Cutout` (no semi-transparent alpha blending).
- **Unified 1:1 pixel grid**: World tiles, sprites, and debug boxes render at 1:1 native art pixels onto `ScaleMode::PixelArt` offscreen render targets before scaling to the window.

## 4. Pre-Commit Verification Gates

Before committing on any task branch:
1. Build `vcpkg-ninja-debug` (dot-sourcing `. .\scripts\dev-env.ps1` in PowerShell) with **zero MSVC `/W4` warnings**.
2. Run `ctest --test-dir build/vcpkg-ninja-debug --output-on-failure` and confirm 100% pass.
3. Verify zero SDL3 includes in `engine/include/wope/`.
4. Inspect `git status` and `git diff` to confirm no secrets or unintended files are staged.

## 5. Workflow Runbooks (On-Demand Skills)

- Single-agent feature/fix/release flow: [feature-workflow](.agents/skills/feature-workflow/SKILL.md)
- Multi-agent parallel worktree coordination: [multi-agent-worktree](.agents/skills/multi-agent-worktree/SKILL.md)
