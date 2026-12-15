include(FetchContent)

set(WOPE_SDL3_GIT_TAG "release-3.4.22" CACHE STRING "Git tag for SDL3 FetchContent fallback")
set(WOPE_ENTT_GIT_TAG "v4.0.0" CACHE STRING "Git tag for EnTT FetchContent fallback")

# --- SDL3 ---
find_package(SDL3 QUIET)
if(NOT SDL3_FOUND)
    if(NOT WOPE_FETCH_DEPS)
        message(FATAL_ERROR "SDL3 not found and WOPE_FETCH_DEPS is OFF. Install SDL3 or enable WOPE_FETCH_DEPS.")
    endif()

    message(STATUS "SDL3 not found via find_package; fetching ${WOPE_SDL3_GIT_TAG} via FetchContent")
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    if(EMSCRIPTEN)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
    endif()

    FetchContent_Declare(
        SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG ${WOPE_SDL3_GIT_TAG}
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(SDL3)
endif()

# --- EnTT ---
find_package(EnTT QUIET)
if(NOT EnTT_FOUND)
    if(NOT WOPE_FETCH_DEPS)
        message(FATAL_ERROR "EnTT not found and WOPE_FETCH_DEPS is OFF. Install EnTT or enable WOPE_FETCH_DEPS.")
    endif()

    message(STATUS "EnTT not found via find_package; fetching ${WOPE_ENTT_GIT_TAG} via FetchContent")
    FetchContent_Declare(
        EnTT
        GIT_REPOSITORY https://github.com/skypjack/entt.git
        GIT_TAG ${WOPE_ENTT_GIT_TAG}
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(EnTT)
endif()
