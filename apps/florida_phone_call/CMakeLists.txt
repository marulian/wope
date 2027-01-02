add_library(wope_florida_phone_call_core STATIC
    src/fpc_levels.cpp
    src/fpc_art.cpp
    src/fpc_audio.cpp
    src/fpc_simulation.cpp
    src/fpc_render.cpp
)

target_include_directories(wope_florida_phone_call_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(wope_florida_phone_call_core
    PUBLIC
        wope::engine
    PRIVATE
        wope_project_options
)

add_executable(wope_florida_phone_call
    src/main.cpp
)

target_link_libraries(wope_florida_phone_call
    PRIVATE
        wope_florida_phone_call_core
        wope::engine
        wope_project_options
)

if(WIN32)
    add_custom_command(TARGET wope_florida_phone_call POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_florida_phone_call>>,copy_if_different,true>
            $<TARGET_RUNTIME_DLLS:wope_florida_phone_call>
            $<TARGET_FILE_DIR:wope_florida_phone_call>
        COMMAND_EXPAND_LISTS
        COMMENT "Copying runtime DLLs for wope_florida_phone_call if present"
    )
endif()

if(EMSCRIPTEN)
    set(WOPE_FPC_WEB_SHELL "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
    set_target_properties(wope_florida_phone_call PROPERTIES
        SUFFIX ".html"
        LINK_DEPENDS "${WOPE_FPC_WEB_SHELL}"
    )
    target_link_options(wope_florida_phone_call PRIVATE
        "--shell-file=${WOPE_FPC_WEB_SHELL}"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sMAX_WEBGL_VERSION=2"
        "$<$<CONFIG:Debug>:-sASSERTIONS=1>"
    )
    add_custom_command(TARGET wope_florida_phone_call POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.css"
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.js"
            "${CMAKE_BINARY_DIR}/apps/"
        COMMENT "Copying shared mobile controls assets for wope_florida_phone_call"
    )
endif()
