add_library(wope_crimson_survivor_core STATIC
    src/cs_art.cpp
    src/cs_arena.cpp
    src/cs_simulation.cpp
    src/cs_render.cpp
)

target_include_directories(wope_crimson_survivor_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(wope_crimson_survivor_core
    PUBLIC
        wope::engine
    PRIVATE
        wope_project_options
)

add_executable(wope_crimson_survivor
    src/main.cpp
)

target_link_libraries(wope_crimson_survivor
    PRIVATE
        wope_crimson_survivor_core
        wope::engine
        wope_project_options
)

if(WIN32)
    add_custom_command(TARGET wope_crimson_survivor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_crimson_survivor>>,copy_if_different,true>
            $<TARGET_RUNTIME_DLLS:wope_crimson_survivor>
            $<TARGET_FILE_DIR:wope_crimson_survivor>
        COMMAND_EXPAND_LISTS
        COMMENT "Copying runtime DLLs for wope_crimson_survivor if present"
    )
endif()

if(EMSCRIPTEN)
    set(WOPE_CS_WEB_SHELL "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
    set_target_properties(wope_crimson_survivor PROPERTIES
        SUFFIX ".html"
        LINK_DEPENDS "${WOPE_CS_WEB_SHELL}"
    )
    target_link_options(wope_crimson_survivor PRIVATE
        "--shell-file=${WOPE_CS_WEB_SHELL}"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sMAX_WEBGL_VERSION=2"
        "$<$<CONFIG:Debug>:-sASSERTIONS=1>"
    )
    add_custom_command(TARGET wope_crimson_survivor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.css"
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.js"
            "${CMAKE_BINARY_DIR}/apps/"
        COMMENT "Copying shared mobile controls assets for wope_crimson_survivor"
    )
endif()
