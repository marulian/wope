# WOPE

An ECS-first C/C++20 game engine boilerplate built on **SDL3** and **EnTT**.

> **Status:** Project structure and minimal boilerplate templates only — engine runtime subsystems are stubbed for upcoming implementation phases.

## Directory Layout

```text
WOPE/
├── CMakeLists.txt              # Root build configuration (C17 / C++20)
├── CMakePresets.json           # Configure & build presets (debug, release, ninja-*)
├── cmake/
│   ├── CompilerWarnings.cmake  # Project-wide compiler warning options
│   └── Dependencies.cmake      # find_package + FetchContent for SDL3 & EnTT
├── engine/
│   ├── CMakeLists.txt          # wope_engine (wope::engine) static library
│   ├── include/wope/           # Public engine headers (no SDL3 leaks)
│   │   ├── wope.hpp            # Umbrella include for game/app code
│   │   ├── core/               # Types, assert, log, time, events, Application
│   │   ├── ecs/                # World, ISystem, components/, systems/
│   │   ├── math/               # Math POD placeholders
│   │   ├── platform/           # Window & Input boundaries
│   │   ├── renderer/           # Render handles & Renderer boundary
│   │   ├── resources/          # ResourceManager boundary
│   │   ├── audio/              # AudioDevice boundary
│   │   └── scene/              # Scene container owning an ECS World
│   └── src/                    # Stub implementations (SDL3 stays private here)
├── apps/
│   ├── crimson_survivor/       # wope_crimson_survivor Vampire Survivors-style roguelite
│   ├── tank_u/                 # wope_tank_u retro tank co-op game
│   ├── f1_racer/               # wope_f1_racer top-down 2D F1 car racer
│   ├── metal_gear_gb/          # wope_metal_gear GBC stealth demo
│   └── sandbox/                # wope_sandbox sample application
├── tests/                      # CTest smoke test (wope_smoke_test)
├── assets/                     # Shaders, textures, audio, fonts, scenes, configs
├── third_party/                # Dependency policy & vendoring notes
├── scripts/                    # Future build/tooling scripts
└── docs/
    └── architecture.md         # Module boundaries, ECS conventions, roadmap
```

## Prerequisites

- **CMake** `>= 3.24`
- **C++20** & **C17** compatible compiler (MSVC, Clang, or GCC; C++20 is required by EnTT v4.0.0)
- **Git** (if using `FetchContent` with `WOPE_FETCH_DEPS=ON`) or pre-installed `SDL3` and `EnTT` (e.g., via `vcpkg`)

## Building

### Using global `vcpkg` dependencies (`sdl3` + `entt`)

Ensure `VCPKG_ROOT` points to your `vcpkg` directory. For Ninja + MSVC builds in PowerShell, load the Visual Studio compiler environment first:

```powershell
. .\scripts\dev-env.ps1

# Configure & build with Ninja + vcpkg
cmake --preset vcpkg-ninja-debug
cmake --build --preset vcpkg-ninja-debug

# Or use the default Visual Studio generator (no dev-env.ps1 required)
cmake --preset vcpkg-debug
cmake --build --preset vcpkg-debug

# Run tests
ctest --test-dir build/vcpkg-ninja-debug --output-on-failure
```

### Using CMake `FetchContent` (no `vcpkg` required)

```bash
# Configure (default generator, e.g. Visual Studio on Windows)
cmake --preset debug

# Or configure with Ninja (run . .\scripts\dev-env.ps1 first on Windows)
cmake --preset ninja-debug

# Build
cmake --build --preset debug

# Run tests
ctest --test-dir build/debug --output-on-failure
```

### Building for Web (Emscripten)

Install and activate [Emscripten (`emsdk`)](https://emscripten.org/docs/getting_started/downloads.html) so `EMSDK` is set in your shell:

```powershell
# Activate emsdk in your PowerShell session (adjust path to your emsdk install)
.\emsdk_env.ps1

# Configure & build WebAssembly + HTML shell
cmake --preset web-release
cmake --build --preset web-release

# Serve locally and open http://localhost:8080/wope_sandbox.html
python -m http.server --directory build/web-release/apps/sandbox 8080
```

## Workflow & Git Hooks

WOPE uses a `master` ← `dev` ← `feat/*` branching model documented in [AGENTS.md](AGENTS.md) and `.agents/skills/`.

Install the tracked Git `pre-commit` hook (`scripts/git-hooks/pre-commit`) once per clone:

```powershell
.\scripts\install-hooks.ps1
```

## CI/CD & GitHub Pages

[ci-cd.yml](.github/workflows/ci-cd.yml) runs on pushes and PRs to `dev` and `master`:

1. **Native builds & tests** on Linux (`ubuntu-latest`) and Windows (`windows-latest`), plus public header encapsulation checks.
2. **WebAssembly build & headless Chromium smoke test** (`scripts/verify-web.mjs`) compiling `wope_sandbox`, `wope_tank_u`, `wope_metal_gear`, `wope_f1_racer`, and `wope_crimson_survivor` with Emscripten.
3. **GitHub Pages deployment & remote verification** (on pushes to `master` or manual dispatch): publishes `web/index.html`, `./sandbox/`, `./tank_u/`, `./metal_gear_gb/`, `./f1_racer/`, and `./crimson_survivor/` to GitHub Pages and runs Playwright against the live URL.

In GitHub **Settings → Pages**, set **Source** to **GitHub Actions** (note: GitHub Pages on GitHub Free requires the repository to be public).

## Multiplayer & Controller Support

- **4-Slot Gamepad & Action Mapping**: `wope::Input` + `wope::InputActionMap` + 4-byte `wope::PlayerInputFrame` (`engine/include/wope/platform/`).
- **Deterministic Rollback Netcode**: `wope::DeterministicRng`, `SnapshotBuffer`, `RollbackSession`, `SessionManager` (4–8 player room codes), `LoopbackTransport`, and console/desktop `UdpTransport` (`engine/include/wope/net/`).
- **Signaling / UDP Relay Server**: Run `node tools/signaling_server/server.mjs` for local or hosted room-code rendezvous.

See [docs/architecture.md](docs/architecture.md) for architecture rules and the phased implementation roadmap.
