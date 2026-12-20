add_executable(wope_metal_gear
    src/main.cpp
    src/mgs_art.cpp
    src/mgs_stages.cpp
    src/mgs_systems.cpp
)

target_link_libraries(wope_metal_gear
    PRIVATE
        wope::engine
        wope_project_options
)

if(WIN32)
    add_custom_command(TARGET wope_metal_gear POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_metal_gear>>,copy_if_different,true>
            $<TARGET_RUNTIME_DLLS:wope_metal_gear>
            $<TARGET_FILE_DIR:wope_metal_gear>
        COMMAND_EXPAND_LISTS
        COMMENT "Copying runtime DLLs for wope_metal_gear if present"
    )
endif()

if(EMSCRIPTEN)
    set(WOPE_MGS_WEB_SHELL "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
    set_target_properties(wope_metal_gear PROPERTIES
        SUFFIX ".html"
        LINK_DEPENDS "${WOPE_MGS_WEB_SHELL}"
    )
    target_link_options(wope_metal_gear PRIVATE
        "--shell-file=${WOPE_MGS_WEB_SHELL}"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sMAX_WEBGL_VERSION=2"
        "$<$<CONFIG:Debug>:-sASSERTIONS=1>"
    )
    add_custom_command(TARGET wope_metal_gear POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.css"
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.js"
            "${CMAKE_BINARY_DIR}/apps/"
        COMMENT "Copying shared mobile controls assets for wope_metal_gear"
    )
endif()
