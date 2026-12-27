add_library(wope_engine STATIC
    src/core/application.cpp
    src/core/log.cpp
    src/ecs/spatial_query.cpp
    src/ecs/world.cpp
    src/ecs/systems/camera2d_system.cpp
    src/ecs/systems/collider_debug_render_system.cpp
    src/ecs/systems/collision_system.cpp
    src/ecs/systems/render_system.cpp
    src/ecs/systems/sprite_animation_system.cpp
    src/ecs/systems/transform_system.cpp
    src/math/sdf2d.cpp
    src/math/spline2d.cpp
    src/platform/window.cpp
    src/platform/input.cpp
    src/renderer/bitmap_font.cpp
    src/renderer/effects.cpp
    src/renderer/effects3d.cpp
    src/renderer/pixel_buffer.cpp
    src/renderer/pixel_canvas_stack.cpp
    src/renderer/renderer.cpp
    src/renderer/renderer3d.cpp
    src/renderer/ui.cpp
    src/renderer/weather_fx.cpp
    src/audio/audio_device.cpp
    src/net/loopback_transport.cpp
    src/net/online_controller.cpp
    src/net/protocol.cpp
    src/net/rollback_session.cpp
    src/net/session_manager.cpp
    src/net/snapshot_buffer.cpp
    src/net/udp_transport.cpp
    src/net/web_transport.cpp
    src/scene/scene.cpp
)

add_library(wope::engine ALIAS wope_engine)

target_include_directories(wope_engine
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(wope_engine
    PUBLIC
        EnTT::EnTT
    PRIVATE
        SDL3::SDL3
        wope_project_options
        $<$<PLATFORM_ID:Windows>:ws2_32>
)

target_compile_features(wope_engine
    PUBLIC
        cxx_std_20
)
