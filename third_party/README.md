# Third-Party Dependencies

WOPE manages core dependencies in [`cmake/Dependencies.cmake`](../cmake/Dependencies.cmake).

## Resolution Order

1. **`find_package` first** (supports `vcpkg`, Conan, or system-installed packages).
2. **`FetchContent` fallback** (when `WOPE_FETCH_DEPS=ON`, the default):
   - **SDL3** (`libsdl-org/SDL`) pinned by `WOPE_SDL3_GIT_TAG` (default: `release-3.4.22`)
   - **EnTT** (`skypjack/entt`) pinned by `WOPE_ENTT_GIT_TAG` (default: `v4.0.0`, requires C++20)

## Overriding Versions or Disabling FetchContent

- Pin custom tags at configure time:
  ```bash
  cmake --preset debug -DWOPE_SDL3_GIT_TAG=release-3.4.22 -DWOPE_ENTT_GIT_TAG=v4.0.0
  ```
- Require pre-installed / `vcpkg` packages only (offline builds):
  ```bash
  cmake --preset debug -DWOPE_FETCH_DEPS=OFF
  ```

## Vendoring Guidelines

Prefer CMake `find_package` / `FetchContent` over committing external source trees. If a small single-header library must be vendored later, place it in a dedicated subfolder under `third_party/<name>/` with its license preserved and wire it cleanly through `cmake/Dependencies.cmake`.
