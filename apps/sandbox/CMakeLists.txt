add_executable(wope_sandbox
    src/main.cpp
    src/gb_art.cpp
    src/game_systems.cpp
)

target_link_libraries(wope_sandbox
    PRIVATE
        wope::engine
        wope_project_options
)

if(WIN32)
    add_custom_command(TARGET wope_sandbox POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_sandbox>>,copy_if_different,true>
            $<TARGET_RUNTIME_DLLS:wope_sandbox>
            $<TARGET_FILE_DIR:wope_sandbox>
        COMMAND_EXPAND_LISTS
        COMMENT "Copying runtime DLLs for wope_sandbox if present"
    )
endif()

if(EMSCRIPTEN)
    set(WOPE_WEB_SHELL "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
    set_target_properties(wope_sandbox PROPERTIES
        SUFFIX ".html"
        LINK_DEPENDS "${WOPE_WEB_SHELL}"
    )
    target_link_options(wope_sandbox PRIVATE
        "--shell-file=${WOPE_WEB_SHELL}"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sMAX_WEBGL_VERSION=2"
        "$<$<CONFIG:Debug>:-sASSERTIONS=1>"
    )
    add_custom_command(TARGET wope_sandbox POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.css"
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.js"
            "${CMAKE_BINARY_DIR}/apps/"
        COMMENT "Copying shared mobile controls assets for wope_sandbox"
    )
endif()
