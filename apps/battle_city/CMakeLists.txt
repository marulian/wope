add_library(wope_battle_city_core STATIC
    src/bc_art.cpp
    src/bc_stages.cpp
    src/bc_systems.cpp
    src/bc_simulation.cpp
)

target_include_directories(wope_battle_city_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(wope_battle_city_core
    PUBLIC
        wope::engine
    PRIVATE
        wope_project_options
)

add_executable(wope_battle_city
    src/main.cpp
)

target_link_libraries(wope_battle_city
    PRIVATE
        wope_battle_city_core
        wope::engine
        wope_project_options
)

if(WIN32)
    add_custom_command(TARGET wope_battle_city POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:wope_battle_city>>,copy_if_different,true>
            $<TARGET_RUNTIME_DLLS:wope_battle_city>
            $<TARGET_FILE_DIR:wope_battle_city>
        COMMAND_EXPAND_LISTS
        COMMENT "Copying runtime DLLs for wope_battle_city if present"
    )
endif()

if(EMSCRIPTEN)
    set(WOPE_BC_WEB_SHELL "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
    set_target_properties(wope_battle_city PROPERTIES
        SUFFIX ".html"
        LINK_DEPENDS "${WOPE_BC_WEB_SHELL}"
    )
    target_link_options(wope_battle_city PRIVATE
        "--shell-file=${WOPE_BC_WEB_SHELL}"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sMAX_WEBGL_VERSION=2"
        "$<$<CONFIG:Debug>:-sASSERTIONS=1>"
    )
    add_custom_command(TARGET wope_battle_city POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.css"
            "${CMAKE_SOURCE_DIR}/web/mobile-controls.js"
            "${CMAKE_SOURCE_DIR}/web/net-transport.js"
            "${CMAKE_SOURCE_DIR}/web/mp-drawer.css"
            "${CMAKE_SOURCE_DIR}/web/mp-drawer.js"
            "${CMAKE_BINARY_DIR}/apps/"
        COMMENT "Copying shared mobile controls, net transport, and MP drawer assets for wope_battle_city"
    )
endif()
