add_library(wope_f1_racer_core STATIC
    src/f1_tracks.cpp
    src/f1_art.cpp
    src/f1_systems.cpp
    src/f1_simulation.cpp
)

target_include_directories(wope_f1_racer_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(wope_f1_racer_core
    PUBLIC
        wope::engine
    PRIVATE
        wope_project_options
)

if(WOPE_BUILD_F1_RACER)
    add_executable(wope_f1_racer
        src/main.cpp
    )

    target_link_libraries(wope_f1_racer
        PRIVATE
            wope_f1_racer_core
            wope::engine
            wope_project_options
    )

    if(WIN32)
        add_custom_command(TARGET wope_f1_racer POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_f1_racer>>,copy_if_different,true>
                $<TARGET_RUNTIME_DLLS:wope_f1_racer>
                $<TARGET_FILE_DIR:wope_f1_racer>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying runtime DLLs for wope_f1_racer if present"
        )
    endif()

    if(EMSCRIPTEN)
        set(WOPE_F1_WEB_SHELL "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
        set_target_properties(wope_f1_racer PROPERTIES
            SUFFIX ".html"
            LINK_DEPENDS "${WOPE_F1_WEB_SHELL}"
        )
        target_link_options(wope_f1_racer PRIVATE
            "--shell-file=${WOPE_F1_WEB_SHELL}"
            "-sALLOW_MEMORY_GROWTH=1"
            "-sMAX_WEBGL_VERSION=2"
            "$<$<CONFIG:Debug>:-sASSERTIONS=1>"
        )
        add_custom_command(TARGET wope_f1_racer POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_SOURCE_DIR}/web/mobile-controls.css"
                "${CMAKE_SOURCE_DIR}/web/mobile-controls.js"
                "${CMAKE_SOURCE_DIR}/web/net-transport.js"
                "${CMAKE_SOURCE_DIR}/web/mp-drawer.css"
                "${CMAKE_SOURCE_DIR}/web/mp-drawer.js"
                "${CMAKE_BINARY_DIR}/apps/"
            COMMENT "Copying shared mobile controls, net transport, and MP drawer assets for wope_f1_racer"
        )
    endif()
endif()
