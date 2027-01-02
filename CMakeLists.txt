cmake_minimum_required(VERSION 3.24)

project(WOPE
    VERSION 0.1.0
    DESCRIPTION "WOPE ECS-first C/C++ Game Engine powered by SDL3 and EnTT"
    LANGUAGES C CXX
)

# Enforce C17 and C++20 (C++20 is required by EnTT v4.0.0)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(EMSCRIPTEN)
    # Emscripten EM_ASM macros used by SDL3 require GNU C extensions (-std=gnu17).
    set(CMAKE_C_EXTENSIONS ON)
else()
    set(CMAKE_C_EXTENSIONS OFF)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Project options
option(WOPE_BUILD_SANDBOX "Build the WOPE sandbox application" ON)
option(WOPE_BUILD_TANK_U "Build the WOPE Tank U retro tank co-op application" ON)
option(WOPE_BUILD_TANK_U_3D "Build the WOPE Tank U 3D top-down perspective tank application" ON)
option(WOPE_BUILD_METAL_GEAR "Build the WOPE Metal Gear Solid Game Boy stealth application" ON)
option(WOPE_BUILD_F1_RACER "Build the WOPE F1 top-down racing game application" ON)
option(WOPE_BUILD_F1_RACER_3D "Build the WOPE F1 Racer 3D top-down perspective racing application" ON)
option(WOPE_BUILD_CRIMSON_SURVIVOR "Build the WOPE Crimson Survivor vampire survival application" ON)
option(WOPE_BUILD_FLORIDA_PHONE_CALL "Build the WOPE Florida Phone Call top-down shooter application" ON)
option(WOPE_BUILD_TESTS "Build WOPE unit and smoke tests" ON)
option(WOPE_ENABLE_WARNINGS "Enable strict compiler warnings on WOPE targets" ON)
option(WOPE_FETCH_DEPS "Fetch missing dependencies via FetchContent if not found" ON)

include(cmake/CompilerWarnings.cmake)
include(cmake/Dependencies.cmake)

add_subdirectory(engine)

if(WOPE_BUILD_SANDBOX)
    add_subdirectory(apps/sandbox)
endif()

if(WOPE_BUILD_TANK_U)
    add_subdirectory(apps/tank_u)
endif()

if(WOPE_BUILD_TANK_U_3D)
    add_subdirectory(apps/tank_u_3d)
endif()

if(WOPE_BUILD_METAL_GEAR)
    add_subdirectory(apps/metal_gear_gb)
endif()

if(WOPE_BUILD_F1_RACER OR WOPE_BUILD_F1_RACER_3D)
    add_subdirectory(apps/f1_racer)
endif()

if(WOPE_BUILD_F1_RACER_3D)
    add_subdirectory(apps/f1_racer_3d)
endif()

if(WOPE_BUILD_CRIMSON_SURVIVOR)
    add_subdirectory(apps/crimson_survivor)
endif()

if(WOPE_BUILD_FLORIDA_PHONE_CALL)
    add_subdirectory(apps/florida_phone_call)
endif()

if(WOPE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
