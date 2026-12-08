# WOPE Engine Architecture

WOPE is an **ECS-first** C/C++20 game engine built around **[EnTT](https://github.com/skypjack/entt)** (`EnTT::EnTT`) for entity-component-system data and **[SDL3](https://github.com/libsdl-org/SDL)** (`SDL3::SDL3`) for cross-platform windowing, input, GPU/2D rendering, and audio.

## Module Dependency Rules

1. **SDL3 Encapsulation Boundary**
   - `SDL3::SDL3` is linked **`PRIVATE`** to `wope_engine`.
   - Public headers under `engine/include/wope/` must **never** include `<SDL3/...>` headers.
   - All SDL3 types and calls belong inside `engine/src/platform/`, `engine/src/renderer/`, `engine/src/audio/`, and `engine/src/core/` (e.g., logging/timing).
   - Game/sandbox code (`apps/sandbox/`) interacts only with `wope::` abstractions and EnTT ECS types.

2. **EnTT as the Public Core**
   - `EnTT::EnTT` is linked **`PUBLIC`** on `wope_engine` (requiring C++20 for EnTT v4.0.0).
   - `wope::ecs::World` owns an `entt::registry` (`engine/include/wope/ecs/world.hpp`).
   - `wope::EventBus` wraps `entt::dispatcher` (`engine/include/wope/core/events.hpp`).
   - `wope::ResourceManager` is designed around `entt::resource_cache` and `entt::hashed_string`.

3. **Unidirectional Layering**
   - `core` / `math`: Foundational types, assertions, logging, timing, events, application loop.
   - `platform` / `renderer` / `audio` / `resources`: Engine subsystems wrapping SDL3 and asset caches.
   - `ecs`: `World`, `ISystem` phases, pure-data components (`wope::components`), and systems (`wope::systems`).
   - `scene`: `Scene` owning a `wope::ecs::World` and coordinating load/unload lifecycles.

## ECS Conventions

- **Components are pure data**: Keep structs in `engine/include/wope/ecs/components/` small, POD-friendly, and free of business logic. Use empty structs (e.g., `DisabledTag`) for EnTT zero-size tag pools.
- **Systems hold behavior**: Subclass `wope::ecs::ISystem` (or register callable systems in Phase 2) and operate on `entt::registry` views/groups (`registry.view<...>()`, `registry.group<...>()`).
- **Prefer `<entt/fwd.hpp>` in headers** where full definitions aren't needed (such as `system.hpp`) to keep compile times fast.
- **Opaque GPU handles**: Components such as `RenderableComponent` store lightweight typed handles (`MeshHandle`, `MaterialHandle`, `TextureHandle`) rather than raw backend pointers.

## Phased Implementation Roadmap

1. **Phase 1 — Core & Platform Foundation**
   - Implement `Log` (wrapping `SDL_Log`), `WOPE_ASSERT`, `Window` (`SDL_Window`), `Input` (SDL3 event pumping), and fixed-timestep main loop in `Application::run()`.
2. **Phase 2 — ECS World & System Scheduler**
   - Add phase-ordered system registration (`Startup`, `Input`, `FixedUpdate`, `Update`, `Render`, `Shutdown`), `TransformSystem` hierarchy propagation, and unit tests.
3. **Phase 3 — Renderer Backend**
   - Implement `Renderer` using SDL3 GPU API (`SDL_GPUDevice`) or SDL3 2D renderer, plus `RenderSystem` culling/submission.
4. **Phase 4 — Resources, Scenes & Audio**
   - Wire `ResourceManager` (`entt::resource_cache`), scene transitions/serialization, and `AudioDevice` (SDL3 audio streams).
